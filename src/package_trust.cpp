// SPDX-License-Identifier: GPL-2.0-or-later
// See LICENSE in the repository root for license terms.
#include "lj1005/ui_text.hpp"
#include "package_trust.hpp"
#include <bcrypt.h>
#include <softpub.h>
#include <wintrust.h>
#include <array>
#include <stdexcept>
#include <system_error>

namespace Lj1005::PackageTrust {
    namespace {
        namespace Fs = std::filesystem;
        constexpr std::size_t SHA256_BYTES = 32;

        void Require(BOOL success, UiText::Id action) {
            if (!success)
                throw UiText::NativeError(action, GetLastError());
        }

        struct CloseHandleGuard {
            HANDLE handle;

            ~CloseHandleGuard() {
                if (handle != INVALID_HANDLE_VALUE)
                    CloseHandle(handle);
            }
        };

        struct CatalogMessage {
            HCRYPTMSG handle = nullptr;

            explicit CatalogMessage(std::span<const BYTE> catalog) {
                CRYPT_DATA_BLOB blob{static_cast<DWORD>(catalog.size()), const_cast<BYTE*>(catalog.data())};
                Require(CryptQueryObject(CERT_QUERY_OBJECT_BLOB, &blob, CERT_QUERY_CONTENT_FLAG_PKCS7_SIGNED,
                                         CERT_QUERY_FORMAT_FLAG_BINARY, 0, nullptr, nullptr, nullptr, nullptr, &handle,
                                         nullptr),
                        UiText::CatalogOpen);
            }

            ~CatalogMessage() {
                CryptMsgClose(handle);
            }

            DWORD SignerCount() const {
                DWORD count = 0;
                DWORD size = sizeof(count);
                Require(CryptMsgGetParam(handle, CMSG_SIGNER_COUNT_PARAM, 0, &count, &size), UiText::CatalogInspect);
                if (!count)
                    throw UiText::Error(UiText::CatalogNoSigner);
                return count;
            }

            bool Matches(DWORD index, PCCERT_CONTEXT certificate) const {
                DWORD size = 0;
                Require(CryptMsgGetParam(handle, CMSG_SIGNER_CERT_INFO_PARAM, index, nullptr, &size),
                        UiText::CatalogSignerInspect);
                Bytes signer(size);
                Require(CryptMsgGetParam(handle, CMSG_SIGNER_CERT_INFO_PARAM, index, signer.data(), &size),
                        UiText::CatalogSignerRead);
                return CertCompareCertificate(X509_ASN_ENCODING, reinterpret_cast<CERT_INFO*>(signer.data()),
                                              certificate->pCertInfo);
            }
        };
    }

    std::string Hash(std::span<const BYTE> bytes) {
        BCRYPT_ALG_HANDLE algorithm = nullptr;
        if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0)
            throw UiText::Error(UiText::HashOpen);
        std::array<BYTE, SHA256_BYTES> digest{};
        const auto result =
            BCryptHash(algorithm, nullptr, 0, const_cast<BYTE*>(bytes.data()), static_cast<ULONG>(bytes.size()),
                       digest.data(), static_cast<ULONG>(digest.size()));
        BCryptCloseAlgorithmProvider(algorithm, 0);
        if (result < 0)
            throw UiText::Error(UiText::HashVerify);
        constexpr char HEX[] = "0123456789abcdef";
        std::string hash;
        for (const BYTE byte : digest) {
            hash += HEX[byte >> 4];
            hash += HEX[byte & 0xf];
        }
        return hash;
    }

    Bytes ReadOrdinaryFile(HANDLE file, std::size_t maximum) {
        BY_HANDLE_FILE_INFORMATION info{};
        Require(GetFileInformationByHandle(file, &info), UiText::RequiredFileInspect);
        if (info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT) || info.nFileSizeHigh ||
            info.nFileSizeLow > maximum)
            throw UiText::Error(UiText::RequiredFileType);
        Bytes bytes(info.nFileSizeLow);
        DWORD read = 0;
        Require(ReadFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &read, nullptr),
                UiText::RequiredFileRead);
        if (read != bytes.size())
            throw UiText::Error(UiText::RequiredFilePartial);
        return bytes;
    }

    Bytes ReadOrdinaryFile(const Fs::path& path, std::size_t maximum) {
        const CloseHandleGuard file{CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                                                FILE_FLAG_OPEN_REPARSE_POINT, nullptr)};
        Require(file.handle != INVALID_HANDLE_VALUE, UiText::RequiredFileOpen);
        return ReadOrdinaryFile(file.handle, maximum);
    }

    Certificate ReadTesterCertificate(const Fs::path& directory) {
        const auto bytes = ReadOrdinaryFile(directory / L"TEST-CERTIFICATE.cer");
        if (Hash(bytes) != CERTIFICATE_SHA256)
            throw UiText::Error(UiText::CertificateMismatch);
        Certificate certificate(
            CertCreateCertificateContext(X509_ASN_ENCODING, bytes.data(), static_cast<DWORD>(bytes.size())),
            CertFreeCertificateContext);
        Require(certificate != nullptr, UiText::CertificateDecode);
        return certificate;
    }

    Certificate VerifyReleaseCatalog(const Fs::path& path) {
        const CloseHandleGuard handle{CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                                                  FILE_FLAG_OPEN_REPARSE_POINT, nullptr)};
        Require(handle.handle != INVALID_HANDLE_VALUE, UiText::RequiredFileOpen);
        const auto bytes = ReadOrdinaryFile(handle.handle, MAX_PACKAGE_FILE_BYTES);
        Require(SetFilePointerEx(handle.handle, {}, nullptr, FILE_BEGIN), UiText::RequiredFileRead);

        WINTRUST_FILE_INFO file{};
        file.cbStruct = sizeof(file);
        file.pcwszFilePath = path.c_str();
        file.hFile = handle.handle;
        WINTRUST_DATA trust{};
        trust.cbStruct = sizeof(trust);
        trust.dwUIChoice = WTD_UI_NONE;
        trust.dwUnionChoice = WTD_CHOICE_FILE;
        trust.pFile = &file;
        trust.dwStateAction = WTD_STATEACTION_VERIFY;
        trust.dwProvFlags = WTD_REVOCATION_CHECK_CHAIN_EXCLUDE_ROOT;
        GUID policy = WINTRUST_ACTION_GENERIC_VERIFY_V2;
        const auto status = WinVerifyTrust(nullptr, &policy, &trust);
        Certificate certificate(nullptr, CertFreeCertificateContext);
        if (status == ERROR_SUCCESS) {
            auto* provider = WTHelperProvDataFromStateData(trust.hWVTStateData);
            const auto* signer = provider ? WTHelperGetProvSignerFromChain(provider, 0, FALSE, 0) : nullptr;
            if (signer && signer->csCertChain)
                certificate.reset(CertDuplicateCertificateContext(signer->pasCertChain[0].pCert));
        }
        trust.dwStateAction = WTD_STATEACTION_CLOSE;
        WinVerifyTrust(nullptr, &policy, &trust);
        if (status != ERROR_SUCCESS)
            throw UiText::NativeError(UiText::CatalogSignature, static_cast<DWORD>(status));
        if (!certificate || Hash({certificate->pbCertEncoded, certificate->cbCertEncoded}) != RELEASE_SIGNER_SHA256)
            throw UiText::Error(UiText::CatalogSignerMismatch);
        VerifyCatalog(bytes, certificate.get());
        return certificate;
    }

    void VerifyCatalog(std::span<const BYTE> catalog, PCCERT_CONTEXT certificate) {
        const CatalogMessage message(catalog);
        if (message.SignerCount() != 1 || !message.Matches(0, certificate))
            throw UiText::Error(UiText::CatalogSignerMismatch);
        Require(CryptMsgControl(message.handle, 0, CMSG_CTRL_VERIFY_SIGNATURE, certificate->pCertInfo),
                UiText::CatalogSignature);
    }

    bool CatalogUsesCertificate(std::span<const BYTE> catalog, PCCERT_CONTEXT certificate) {
        const CatalogMessage message(catalog);
        const auto count = message.SignerCount();
        for (DWORD index = 0; index < count; ++index) {
            if (message.Matches(index, certificate))
                return true;
        }
        return false;
    }
}
