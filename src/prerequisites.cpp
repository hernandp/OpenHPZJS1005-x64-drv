// SPDX-License-Identifier: GPL-2.0-or-later
// See LICENSE in the repository root for license terms.
#include "lj1005/ui_text.hpp"
#include "prerequisites.hpp"
#include "package_trust.hpp"
#include "lj1005/usb.hpp"
#include <windows.h>
#include <cfg.h>
#include <cfgmgr32.h>
#include <shlobj.h>
#include <wincrypt.h>
#include <winhttp.h>
#include <winspool.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <fstream>
#include <memory>
#include <span>
#include <stdexcept>
#include <string_view>
#include <system_error>

namespace Lj1005::Prerequisites {
    namespace {
        namespace Fs = std::filesystem;
        using namespace PackageTrust;

        constexpr std::size_t FIRMWARE_BYTES = 116892;
        constexpr std::size_t MAX_DOWNLOAD_BYTES = 16 * 1024 * 1024;
        constexpr std::size_t DOWNLOAD_BUFFER_BYTES = 16 * 1024;
        constexpr int REQUEST_TIMEOUT_MS = 5000;
        constexpr auto DOWNLOAD_TIMEOUT = std::chrono::seconds(60);
        constexpr DWORD HTTP_OK = 200;
        constexpr DWORD SPOOLER_PORT_LEVEL = 2;
        constexpr wchar_t HP_HOST[] = L"ftp.hp.com";
        constexpr wchar_t HP_PATH[] = L"/pub/softlib/software2/COL2222/lj-10067-2/lj1005hostbased-en.exe";
        constexpr wchar_t CATALOG_NAME[] = L"lj1005.cat";
        constexpr std::wstring_view USB_ID_PREFIX = L"USB\\VID_03F0&PID_1317\\";
        constexpr wchar_t USB_PORTS_KEY[] =
            L"SYSTEM\\CurrentControlSet\\Control\\Print\\Monitors\\USB Monitor\\Ports\\";
        constexpr std::array STORES{L"Root", L"TrustedPublisher"};

        void Require(BOOL success, UiText::Id action) {
            if (!success)
                throw UiText::NativeError(action, GetLastError());
        }

        void CheckCanceled(std::stop_token stop) {
            if (stop.stop_requested())
                throw UiText::Error(UiText::DownloadCanceled);
        }

        struct CloseHandleGuard {
            HANDLE handle;

            ~CloseHandleGuard() {
                if (handle != INVALID_HANDLE_VALUE)
                    CloseHandle(handle);
            }
        };

        struct Store {
            HCERTSTORE handle;

            ~Store() {
                if (handle)
                    CertCloseStore(handle, 0);
            }
        };

        Certificate VerifyCertificate(const Fs::path& directory) {
            if (!Fs::is_regular_file(directory / INF_NAME))
                throw UiText::Error(UiText::InfMissing);
            auto certificate = ReadTesterCertificate(directory);
            if (CertVerifyTimeValidity(nullptr, certificate->pCertInfo))
                throw UiText::Error(UiText::CertificateExpired);
            VerifyCatalog(ReadOrdinaryFile(directory / CATALOG_NAME), certificate.get());
            return certificate;
        }

        std::vector<std::wstring> MissingStores(PCCERT_CONTEXT certificate) {
            std::vector<std::wstring> missing;
            for (const auto* name : STORES) {
                const Store store{CertOpenStore(
                    CERT_STORE_PROV_SYSTEM_W, 0, 0,
                    CERT_SYSTEM_STORE_LOCAL_MACHINE | CERT_STORE_READONLY_FLAG | CERT_STORE_OPEN_EXISTING_FLAG, name)};
                if (!store.handle && GetLastError() != static_cast<DWORD>(CRYPT_E_NOT_FOUND) &&
                    GetLastError() != ERROR_FILE_NOT_FOUND)
                    throw UiText::NativeError(UiText::StoreRead, GetLastError());
                Certificate found(store.handle ? CertFindCertificateInStore(store.handle, X509_ASN_ENCODING, 0,
                                                                            CERT_FIND_EXISTING, certificate, nullptr)
                                               : nullptr,
                                  CertFreeCertificateContext);
                if (!found || Hash({found->pbCertEncoded, found->cbCertEncoded}) != CERTIFICATE_SHA256)
                    missing.emplace_back(name);
            }
            return missing;
        }

        void VerifyFirmware(std::span<const BYTE> bytes) {
            if (bytes.size() != FIRMWARE_BYTES || Hash(bytes) != FIRMWARE_SHA256)
                throw UiText::Error(UiText::FirmwareMismatch);
        }

        struct TemporaryFile {
            Fs::path path;

            ~TemporaryFile() {
                if (!path.empty())
                    DeleteFileW(path.c_str());
            }
        };

        Fs::path UniquePath(const Fs::path& directory, const wchar_t* suffix) {
            GUID id{};
            if (FAILED(CoCreateGuid(&id)))
                throw UiText::Error(UiText::TemporaryName);
            wchar_t text[40]{};
            StringFromGUID2(id, text, ARRAYSIZE(text));
            return directory / (std::wstring(text) + suffix);
        }

        void SaveFirmware(const Fs::path& directory, std::span<const BYTE> bytes, std::stop_token stop = {}) {
            VerifyFirmware(bytes);
            CheckCanceled(stop);
            const auto staged = UniquePath(directory, L".tmp");
            TemporaryFile cleanup;
            {
                const CloseHandleGuard file{
                    CreateFileW(staged.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr)};
                Require(file.handle != INVALID_HANDLE_VALUE, UiText::ExtractedFolderWrite);
                cleanup.path = staged;
                DWORD written = 0;
                Require(WriteFile(file.handle, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr) &&
                            written == bytes.size(),
                        UiText::VerifiedFirmwareSave);
            }
            CheckCanceled(stop);
            const auto output = directory / FIRMWARE_NAME;
            if (!MoveFileW(staged.c_str(), output.c_str())) {
                if (GetLastError() != ERROR_ALREADY_EXISTS && GetLastError() != ERROR_FILE_EXISTS)
                    throw UiText::NativeError(UiText::FirmwarePlace, GetLastError());
                VerifyFirmware(ReadOrdinaryFile(output, FIRMWARE_BYTES));
            }
        }

        struct InternetHandle {
            HINTERNET handle;

            ~InternetHandle() {
                if (handle)
                    WinHttpCloseHandle(handle);
            }
        };

        struct Apartment {
            HRESULT result = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);

            ~Apartment() {
                if (SUCCEEDED(result))
                    CoUninitialize();
            }
        };

        bool UsbPortName(std::wstring_view name) {
            return name.starts_with(L"USB") && name.size() > 3 &&
                   std::ranges::all_of(name.substr(3), [](wchar_t c) { return c >= L'0' && c <= L'9'; });
        }
    }

    void InstallTesterCertificate(const Fs::path& directory) {
        if constexpr (!TESTER_PACKAGE)
            throw UiText::Error(UiText::TesterTrustUnavailable);
        const auto certificate = VerifyCertificate(directory);
        for (const auto& name : MissingStores(certificate.get())) {
            const Store store{
                CertOpenStore(CERT_STORE_PROV_SYSTEM_REGISTRY_W, 0, 0, CERT_SYSTEM_STORE_LOCAL_MACHINE, name.c_str())};
            Require(store.handle != nullptr, UiText::StoreWrite);
            Require(
                CertAddCertificateContextToStore(store.handle, certificate.get(), CERT_STORE_ADD_USE_EXISTING, nullptr),
                UiText::CertificateAdd);
        }
        if (!MissingStores(certificate.get()).empty())
            throw UiText::Error(UiText::TrustStillMissing);
    }

    void SupplyFirmware(const Fs::path& directory, const Fs::path& image) {
        SaveFirmware(directory, ReadOrdinaryFile(image, FIRMWARE_BYTES));
    }

    void ExtractFirmware(const Fs::path& archive, const Fs::path& directory, std::stop_token stop) {
        const Apartment apartment;
        if (FAILED(apartment.result))
            throw UiText::Error(UiText::ShellZipInitialize);
        const auto entry = archive / FIRMWARE_NAME;
        IShellItem* item = nullptr;
        if (FAILED(SHCreateItemFromParsingName(entry.c_str(), nullptr, IID_PPV_ARGS(&item))))
            throw UiText::Error(UiText::ShellZipOpen);
        const std::unique_ptr<IShellItem, void (*)(IShellItem*)> itemOwner(item,
                                                                           [](IShellItem* value) { value->Release(); });
        IStream* stream = nullptr;
        if (FAILED(item->BindToHandler(nullptr, BHID_Stream, IID_PPV_ARGS(&stream))))
            throw UiText::Error(UiText::ShellZipRead);
        const std::unique_ptr<IStream, void (*)(IStream*)> streamOwner(stream,
                                                                       [](IStream* value) { value->Release(); });
        Bytes bytes(FIRMWARE_BYTES + 1);
        std::size_t total = 0;
        while (total < bytes.size()) {
            CheckCanceled(stop);
            ULONG count = 0;
            if (FAILED(stream->Read(bytes.data() + total, static_cast<ULONG>(bytes.size() - total), &count)))
                throw UiText::Error(UiText::ShellZipExtract);
            if (!count)
                break;
            total += count;
        }
        bytes.resize(total);
        SaveFirmware(directory, bytes, stop);
    }

    void DownloadFirmware(const Fs::path& directory, std::stop_token stop,
                          const std::function<void(std::size_t)>& progress) {
        const InternetHandle session{
            WinHttpOpen(L"Benteveo prerequisites", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0)};
        Require(session.handle != nullptr, UiText::WinHttpStart);
        Require(WinHttpSetTimeouts(session.handle, REQUEST_TIMEOUT_MS, REQUEST_TIMEOUT_MS, REQUEST_TIMEOUT_MS,
                                   REQUEST_TIMEOUT_MS),
                UiText::WinHttpTimeouts);
        const InternetHandle connection{WinHttpConnect(session.handle, HP_HOST, INTERNET_DEFAULT_HTTPS_PORT, 0)};
        Require(connection.handle != nullptr, UiText::HpConnect);
        const InternetHandle request{
            WinHttpOpenRequest(connection.handle, L"GET", HP_PATH, nullptr, nullptr, nullptr, WINHTTP_FLAG_SECURE)};
        Require(request.handle != nullptr, UiText::HpRequestCreate);
        DWORD redirects = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
        Require(WinHttpSetOption(request.handle, WINHTTP_OPTION_REDIRECT_POLICY, &redirects, sizeof(redirects)),
                UiText::HpRequestConfigure);
        CheckCanceled(stop);
        const auto deadline = std::chrono::steady_clock::now() + DOWNLOAD_TIMEOUT;
        Require(WinHttpSendRequest(request.handle, nullptr, 0, nullptr, 0, 0, 0), UiText::HpRequestSend);
        CheckCanceled(stop);
        Require(WinHttpReceiveResponse(request.handle, nullptr), UiText::HpReceive);
        DWORD status = 0;
        DWORD statusSize = sizeof(status);
        Require(WinHttpQueryHeaders(request.handle, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr,
                                    &status, &statusSize, nullptr),
                UiText::HpStatusRead);
        if (status != HTTP_OK)
            throw UiText::Error(UiText::Format(UiText::HpHttpStatus, {std::to_wstring(status)}));

        const auto temporary = UniquePath(Fs::temp_directory_path(), L".zip");
        TemporaryFile archive;
        {
            const CloseHandleGuard file{CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                                                    FILE_ATTRIBUTE_TEMPORARY, nullptr)};
            Require(file.handle != INVALID_HANDLE_VALUE, UiText::HpArchiveCreate);
            archive.path = temporary;
            std::array<BYTE, DOWNLOAD_BUFFER_BYTES> buffer{};
            std::size_t total = 0;
            for (;;) {
                CheckCanceled(stop);
                if (std::chrono::steady_clock::now() >= deadline)
                    throw UiText::Error(UiText::HpDownloadTimeout);
                DWORD bytes = 0;
                Require(WinHttpReadData(request.handle, buffer.data(), static_cast<DWORD>(buffer.size()), &bytes),
                        UiText::HpDownloadRead);
                if (!bytes)
                    break;
                total += bytes;
                if (total > MAX_DOWNLOAD_BYTES)
                    throw UiText::Error(UiText::HpDownloadTooLarge);
                DWORD written = 0;
                Require(WriteFile(file.handle, buffer.data(), bytes, &written, nullptr) && written == bytes,
                        UiText::HpArchiveSave);
                progress(total);
            }
        }
        ExtractFirmware(archive.path, directory, stop);
    }

    std::wstring FindPort() {
        std::vector<std::wstring> ids;
        for (auto device : GetUsbDevices()) {
            auto& id = device.instance;
            if (id.size() <= USB_ID_PREFIX.size() ||
                CompareStringOrdinal(id.data(), static_cast<int>(USB_ID_PREFIX.size()), USB_ID_PREFIX.data(),
                                     static_cast<int>(USB_ID_PREFIX.size()), TRUE) != CSTR_EQUAL)
                continue;
            DEVINST node = 0;
            ULONG status = 0;
            ULONG problem = 0;
            if (CM_Locate_DevNodeW(&node, id.data(), CM_LOCATE_DEVNODE_NORMAL) == CR_SUCCESS &&
                CM_Get_DevNode_Status(&status, &problem, node, 0) == CR_SUCCESS && (status & DN_STARTED) &&
                !(status & DN_HAS_PROBLEM))
                ids.push_back(id);
        }
        std::ranges::sort(ids);
        ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
        if (ids.empty())
            throw UiText::Error(UiText::UsbConnect);
        if (ids.size() != 1)
            throw UiText::Error(UiText::UsbMultiplePrinters);

        DWORD needed = 0;
        DWORD count = 0;
        if (EnumPortsW(nullptr, SPOOLER_PORT_LEVEL, nullptr, 0, &needed, &count) || !needed)
            throw UiText::Error(UiText::UsbNoSpoolerPort);
        Bytes buffer(needed);
        Require(EnumPortsW(nullptr, SPOOLER_PORT_LEVEL, buffer.data(), needed, &needed, &count), UiText::UsbPortList);
        const auto* ports = reinterpret_cast<PORT_INFO_2W*>(buffer.data());
        std::wstring match;
        for (DWORD index = 0; index < count; ++index) {
            const auto* name = ports[index].pPortName;
            if (!name || !UsbPortName(name))
                continue;
            wchar_t id[MAX_DEVICE_ID_LEN]{};
            DWORD size = sizeof(id);
            const auto key = std::wstring(USB_PORTS_KEY) + name;
            if (RegGetValueW(HKEY_LOCAL_MACHINE, key.c_str(), L"Device Id", RRF_RT_REG_SZ, nullptr, id, &size) !=
                    ERROR_SUCCESS ||
                CompareStringOrdinal(id, -1, ids.front().c_str(), -1, TRUE) != CSTR_EQUAL)
                continue;
            if (!match.empty())
                throw UiText::Error(UiText::UsbMultiplePorts);
            match = name;
        }
        if (match.empty())
            throw UiText::Error(UiText::UsbNoMatch);
        return match;
    }

    Status Inspect(const Fs::path& directory) {
        Status status;
        try {
            if constexpr (TESTER_PACKAGE) {
                status.missingStores = MissingStores(VerifyCertificate(directory).get());
                status.certificate = status.missingStores.empty() ? Check{true, UiText::Text(UiText::TrustPresent)}
                                                                  : Check{false, UiText::Text(UiText::TrustRequired)};
            }
            else {
                if (!Fs::is_regular_file(directory / INF_NAME))
                    throw UiText::Error(UiText::InfMissing);
                VerifyReleaseCatalog(directory / CATALOG_NAME);
                status.certificate = {true, UiText::Text(UiText::ReleaseCatalogVerified)};
            }
        }
        catch (const std::exception& error) {
            status.certificate.detail = UiText::Describe(error);
        }
        try {
            VerifyFirmware(ReadOrdinaryFile(directory / FIRMWARE_NAME, FIRMWARE_BYTES));
            status.firmware = {true, UiText::Text(UiText::FirmwareVerified)};
        }
        catch (const std::exception&) {
            std::error_code error;
            const auto file = Fs::symlink_status(directory / FIRMWARE_NAME, error);
            status.firmware.detail = file.type() == Fs::file_type::not_found ? UiText::Text(UiText::FirmwareMissing)
                                                                             : UiText::Text(UiText::FirmwareInvalid);
        }
        try {
            status.port = FindPort();
            status.usb = {true, UiText::Format(UiText::UseDetectedPort, {status.port})};
        }
        catch (const std::exception& error) {
            status.usb.detail = UiText::Describe(error);
        }
        return status;
    }
}
