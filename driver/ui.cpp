// SPDX-License-Identifier: GPL-2.0-or-later
// See LICENSE in the repository root for license terms.
#include "lj1005/ui_text.hpp"
#include <windows.h>
#include <objbase.h>
#include <commctrl.h>
#include <compstui.h>
#pragma warning(push)
#pragma warning(disable : 4005)
#include <winddi.h>
#pragma warning(pop)
#include <winddiui.h>
#include <printoem.h>
#include <initguid.h>
#include <prcomoem.h>
#include "alignment_devmode.hpp"
#include "alignment_resource.h"
#include "about.hpp"
#include "quality_resolution.hpp"
#include <atomic>
#include <map>
#include <memory>
#include <mutex>
#include <new>

namespace {
    namespace Alignment = Lj1005::Alignment;
    namespace Quality = Lj1005::Quality;
    namespace UiText = Lj1005::UiText;
    std::atomic<long> objects{0}, locks{0};
    constexpr int EDIT_LIMIT = 16;
    constexpr int LOCALE_SEPARATOR_CAPACITY = 8;
    constexpr UiText::Id DPI_CHOICES[] = {UiText::QualityDpi300, UiText::QualityDpi600};

    struct QualityCheck {
        int control;
        DWORD flag;
        UiText::Id label;
    };

    constexpr QualityCheck QUALITY_CHECKS[] = {
        {IDC_QUALITY_ECONOMODE, Alignment::QUALITY_ECONOMODE, UiText::QualityEconomode},
        {IDC_QUALITY_LIGHTER_HALFTONE, Alignment::QUALITY_LIGHTER_HALFTONE, UiText::QualityLighterHalftone},
        {IDC_QUALITY_RET, Alignment::QUALITY_RET, UiText::QualityRet},
        {IDC_QUALITY_BLACK_TEXT, Alignment::QUALITY_BLACK_TEXT, UiText::QualityBlackText}};

    struct NativeSettings {
        std::mutex mutex;
        std::map<const void*, Quality::NativeResolution> resolutions;
    };

    struct Page {
        Alignment::PrivateDevMode* target;
        Alignment::Units units;
        HANDLE parent;
        PFNCOMPROPSHEET callback;
        LONG_PTR handle = 0;
        wchar_t separator[LOCALE_SEPARATOR_CAPACITY] = L".";
        bool updating = false;
        LONG_PTR qualityHandle = 0;
        IPrintOemDriverUI* nativeUi = nullptr;
        NativeSettings* nativeSettings = nullptr;
        const DEVMODEW* publicMode = nullptr;
        bool readOnly = false;
    };

    void Display(HWND dialog, Page& page, Alignment::Shift shift) {
        const auto x = Alignment::Format(shift.x, page.units, page.separator);
        const auto y = Alignment::Format(shift.y, page.units, page.separator);
        page.updating = true;
        SetDlgItemTextW(dialog, IDC_HORIZONTAL_SHIFT, x.c_str());
        SetDlgItemTextW(dialog, IDC_VERTICAL_SHIFT, y.c_str());
        page.updating = false;
    }

    std::optional<Alignment::Shift> ReadShift(HWND dialog, const Page& page) {
        Alignment::Shift shift;
        for (const int field : {IDC_HORIZONTAL_SHIFT, IDC_VERTICAL_SHIFT}) {
            wchar_t value[EDIT_LIMIT + 1]{};
            GetDlgItemTextW(dialog, field, value, ARRAYSIZE(value));
            const auto parsed = Alignment::Parse(value, page.units, page.separator);
            if (!parsed) {
                const auto limit = Alignment::Format(Alignment::MAX_SHIFT_UM, page.units, page.separator);
                const auto message = UiText::Format(
                    page.units == Alignment::Units::inches ? UiText::ShiftRangeInches : UiText::ShiftRangeMillimeters,
                    {limit});
                MessageBoxW(dialog, message.c_str(), UiText::Text(UiText::AlignmentTitle).c_str(),
                            MB_OK | MB_ICONWARNING);
                SetFocus(GetDlgItem(dialog, field));
                return {};
            }
            (field == IDC_HORIZONTAL_SHIFT ? shift.x : shift.y) = *parsed;
        }
        return shift;
    }

    UINT ReadScale(HWND dialog) {
        wchar_t value[EDIT_LIMIT + 1]{};
        GetDlgItemTextW(dialog, IDC_SCALE_VALUE, value, ARRAYSIZE(value));
        UINT scale = 0;
        for (const auto* p = value; *p; ++p) {
            if (*p < L'0' || *p > L'9')
                return 0;
            scale = scale * 10 + (*p - L'0');
            if (scale > Alignment::MAX_SCALE)
                return 0;
        }
        return scale;
    }

    INT_PTR CALLBACK AlignmentDialog(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam) try {
        if (message == WM_INITDIALOG) {
            auto& page = *reinterpret_cast<Page*>(reinterpret_cast<PROPSHEETPAGEW*>(lParam)->lParam);
            SetWindowLongPtrW(dialog, DWLP_USER, reinterpret_cast<LONG_PTR>(&page));
            if (!GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, LOCALE_SDECIMAL, page.separator, ARRAYSIZE(page.separator)))
                wcscpy_s(page.separator, L".");
            UiText::Set(dialog, IDC_ALIGNMENT_GROUP, UiText::AlignmentTitle);
            UiText::Set(dialog, IDC_SCALE_GROUP, UiText::ScaleTitle);
            UiText::Set(dialog, IDC_SCALE_LABEL, UiText::ScaleLabel);
            page.updating = true;
            SendDlgItemMessageW(dialog, IDC_SCALE_VALUE, EM_SETLIMITTEXT, EDIT_LIMIT, 0);
            SendDlgItemMessageW(dialog, IDC_SCALE_SLIDER, TBM_SETRANGE, TRUE,
                                MAKELPARAM(Alignment::MIN_SCALE, Alignment::MAX_SCALE));
            const auto scale = Alignment::ReadDevMode(page.target).scale;
            SendDlgItemMessageW(dialog, IDC_SCALE_SLIDER, TBM_SETPOS, TRUE, scale);
            SetDlgItemInt(dialog, IDC_SCALE_VALUE, scale, FALSE);
            page.updating = false;
            if (page.readOnly)
                for (const int id :
                     {IDC_SHIFT_UNITS, IDC_HORIZONTAL_SHIFT, IDC_VERTICAL_SHIFT, IDC_SCALE_VALUE, IDC_SCALE_SLIDER})
                    EnableWindow(GetDlgItem(dialog, id), FALSE);
            UiText::Set(dialog, IDC_UNITS_LABEL, UiText::UnitsLabel);
            UiText::Set(dialog, IDC_HORIZONTAL_LABEL, UiText::HorizontalShift);
            UiText::Set(dialog, IDC_VERTICAL_LABEL, UiText::VerticalShift);
            UiText::Set(dialog, IDC_SHIFT_DIRECTION, UiText::ShiftDirection);
            for (const auto id : {UiText::Millimeters, UiText::Inches}) {
                const auto name = UiText::Text(id);
                SendDlgItemMessageW(dialog, IDC_SHIFT_UNITS, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(name.c_str()));
            }
            SendDlgItemMessageW(dialog, IDC_SHIFT_UNITS, CB_SETCURSEL, static_cast<WPARAM>(page.units), 0);
            for (const int field : {IDC_HORIZONTAL_SHIFT, IDC_VERTICAL_SHIFT})
                SendDlgItemMessageW(dialog, field, EM_SETLIMITTEXT, EDIT_LIMIT, 0);
            Display(dialog, page, Alignment::ReadDevMode(page.target).shift);
            return TRUE;
        }
        auto* page = reinterpret_cast<Page*>(GetWindowLongPtrW(dialog, DWLP_USER));
        if (!page || page->updating)
            return FALSE;
        if (page->readOnly)
            return FALSE;
        if (message == WM_HSCROLL && reinterpret_cast<HWND>(lParam) == GetDlgItem(dialog, IDC_SCALE_SLIDER)) {
            const auto scale = SendDlgItemMessageW(dialog, IDC_SCALE_SLIDER, TBM_GETPOS, 0, 0);
            page->updating = true;
            SetDlgItemInt(dialog, IDC_SCALE_VALUE, static_cast<UINT>(scale), FALSE);
            page->updating = false;
            PropSheet_Changed(GetParent(dialog), dialog);
            return TRUE;
        }
        if (message == WM_COMMAND && LOWORD(wParam) == IDC_SCALE_VALUE && HIWORD(wParam) == EN_CHANGE) {
            const auto scale = ReadScale(dialog);
            if (Alignment::ValidScale(scale))
                SendDlgItemMessageW(dialog, IDC_SCALE_SLIDER, TBM_SETPOS, TRUE, scale);
            PropSheet_Changed(GetParent(dialog), dialog);
            return TRUE;
        }
        if (message == WM_COMMAND && LOWORD(wParam) == IDC_SHIFT_UNITS && HIWORD(wParam) == CBN_SELCHANGE) {
            if (const auto shift = ReadShift(dialog, *page)) {
                const auto selected = SendDlgItemMessageW(dialog, IDC_SHIFT_UNITS, CB_GETCURSEL, 0, 0);
                page->units = selected == static_cast<LRESULT>(Alignment::Units::inches)
                                  ? Alignment::Units::inches
                                  : Alignment::Units::millimeters;
                Display(dialog, *page, *shift);
                PropSheet_Changed(GetParent(dialog), dialog);
            }
            else {
                SendDlgItemMessageW(dialog, IDC_SHIFT_UNITS, CB_SETCURSEL, static_cast<WPARAM>(page->units), 0);
            }
            return TRUE;
        }
        if (message == WM_COMMAND && HIWORD(wParam) == EN_CHANGE &&
            (LOWORD(wParam) == IDC_HORIZONTAL_SHIFT || LOWORD(wParam) == IDC_VERTICAL_SHIFT)) {
            PropSheet_Changed(GetParent(dialog), dialog);
            return TRUE;
        }
        if (message == WM_NOTIFY && reinterpret_cast<const NMHDR*>(lParam)->code == PSN_APPLY) {
            const auto shift = ReadShift(dialog, *page);
            if (!shift) {
                SetWindowLongPtrW(dialog, DWLP_MSGRESULT, PSNRET_INVALID);
                return TRUE;
            }
            const auto previous = *page->target;
            auto updated = previous;
            const auto scale = ReadScale(dialog);
            if (!Alignment::ValidScale(scale)) {
                MessageBoxW(dialog, UiText::Text(UiText::ScaleRange).c_str(), UiText::Text(UiText::ScaleTitle).c_str(),
                            MB_OK | MB_ICONWARNING);
                SetFocus(GetDlgItem(dialog, IDC_SCALE_VALUE));
                SetWindowLongPtrW(dialog, DWLP_MSGRESULT, PSNRET_INVALID);
                return TRUE;
            }
            updated.scale = scale;
            updated.shift = *shift;
            updated.units = page->units;
            *page->target = updated;
            if (page->callback(page->parent, CPSFUNC_SET_RESULT, page->handle, CPSUI_OK) < 0) {
                *page->target = previous;
                SetWindowLongPtrW(dialog, DWLP_MSGRESULT, PSNRET_INVALID);
                return TRUE;
            }
            SetWindowLongPtrW(dialog, DWLP_MSGRESULT, PSNRET_NOERROR);
            return TRUE;
        }
        return FALSE;
    }

    catch (...) {
        if (message == WM_NOTIFY && reinterpret_cast<const NMHDR*>(lParam)->code == PSN_APPLY) {
            SetWindowLongPtrW(dialog, DWLP_MSGRESULT, PSNRET_INVALID);
            return TRUE;
        }
        return FALSE;
    }

    std::optional<Quality::NativeResolution> NativeResolution(const Page& page) {
        std::scoped_lock lock(page.nativeSettings->mutex);
        const auto& resolutions = page.nativeSettings->resolutions;
        const auto found = resolutions.find(page.target);
        return found == resolutions.end() ? std::nullopt : std::optional{found->second};
    }

    void DisplayResolution(HWND dialog, const Page& page) {
        const auto native = NativeResolution(page);
        const bool draft =
            native ? native->item->Sel == native->draftIndex
                   : page.publicMode && page.publicMode->dmPrintQuality == Lj1005::Protocol::DRAFT_RESOLUTION_DPI;
        SendDlgItemMessageW(dialog, IDC_QUALITY_DPI, CB_SETCURSEL, draft ? 0 : 1, 0);
        EnableWindow(GetDlgItem(dialog, IDC_QUALITY_DPI), native && page.nativeUi && !page.readOnly &&
                                                              !(native->item->Flags & (OPTIF_HIDE | OPTIF_DISABLED)));
    }

    INT_PTR CALLBACK QualityDialog(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam) try {
        if (message == WM_INITDIALOG) {
            auto& page = *reinterpret_cast<Page*>(reinterpret_cast<PROPSHEETPAGEW*>(lParam)->lParam);
            SetWindowLongPtrW(dialog, DWLP_USER, reinterpret_cast<LONG_PTR>(&page));
            UiText::Set(dialog, IDC_QUALITY_DPI_LABEL, UiText::QualityDpiLabel);
            for (const auto choice : DPI_CHOICES) {
                const auto name = UiText::Text(choice);
                SendDlgItemMessageW(dialog, IDC_QUALITY_DPI, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(name.c_str()));
            }
            DisplayResolution(dialog, page);
            const auto quality = Alignment::ReadDevMode(page.target).quality;
            for (const auto& check : QUALITY_CHECKS) {
                UiText::Set(dialog, check.control, check.label);
                CheckDlgButton(dialog, check.control, (quality & check.flag) ? BST_CHECKED : BST_UNCHECKED);
                EnableWindow(GetDlgItem(dialog, check.control), !page.readOnly);
            }
            return TRUE;
        }
        const auto* page = reinterpret_cast<Page*>(GetWindowLongPtrW(dialog, DWLP_USER));
        if (!page)
            return FALSE;
        if (message == WM_COMMAND && !page->readOnly) {
            if (LOWORD(wParam) == IDC_QUALITY_DPI && HIWORD(wParam) == CBN_SELCHANGE && page->nativeUi) {
                const auto selected = SendDlgItemMessageW(dialog, IDC_QUALITY_DPI, CB_GETCURSEL, 0, 0);
                const auto native = NativeResolution(*page);
                if (!native || selected < 0 || selected >= static_cast<LRESULT>(ARRAYSIZE(DPI_CHOICES)))
                    return TRUE;
                if (const auto hr = Quality::SelectNativeResolution(*page->nativeUi, *native, selected == 0);
                    FAILED(hr)) {
                    DisplayResolution(dialog, *page);
                    wchar_t error[] = L"0x00000000";
                    swprintf_s(error, L"0x%08lX", static_cast<unsigned long>(hr));
                    const auto errorText = UiText::Format(UiText::QualityResolutionError, {error});
                    MessageBoxW(dialog, errorText.c_str(), UiText::Text(UiText::QualityTitle).c_str(),
                                MB_OK | MB_ICONWARNING);
                    return TRUE;
                }
                PropSheet_Changed(GetParent(dialog), dialog);
                return TRUE;
            }
            if (HIWORD(wParam) == BN_CLICKED)
                for (const auto& check : QUALITY_CHECKS)
                    if (LOWORD(wParam) == check.control) {
                        PropSheet_Changed(GetParent(dialog), dialog);
                        return TRUE;
                    }
        }
        if (message == WM_NOTIFY) {
            const auto code = reinterpret_cast<const NMHDR*>(lParam)->code;
            if (code == PSN_SETACTIVE)
                DisplayResolution(dialog, *page);
            if (code == PSN_APPLY && !page->readOnly) {
                DWORD quality = 0;
                for (const auto& check : QUALITY_CHECKS)
                    if (IsDlgButtonChecked(dialog, check.control) == BST_CHECKED)
                        quality |= check.flag;
                const auto previous = page->target->quality;
                page->target->quality = quality;
                if (page->callback(page->parent, CPSFUNC_SET_RESULT, page->qualityHandle, CPSUI_OK) < 0) {
                    page->target->quality = previous;
                    SetWindowLongPtrW(dialog, DWLP_MSGRESULT, PSNRET_INVALID);
                    return TRUE;
                }
                SetWindowLongPtrW(dialog, DWLP_MSGRESULT, PSNRET_NOERROR);
                return TRUE;
            }
        }
        return FALSE;
    }

    catch (...) {
        if (message == WM_NOTIFY && reinterpret_cast<const NMHDR*>(lParam)->code == PSN_APPLY) {
            SetWindowLongPtrW(dialog, DWLP_MSGRESULT, PSNRET_INVALID);
            return TRUE;
        }
        return FALSE;
    }

    class Ui final : public IPrintOemUI {
        std::atomic<ULONG> refs{1};
        IPrintOemDriverUI* driverUi = nullptr;
        NativeSettings nativeSettings;

    public:
        Ui() {
            ++objects;
        }

        ~Ui() {
            if (driverUi)
                driverUi->Release();
            --objects;
        }

        HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override {
            if (!out)
                return E_POINTER;
            *out = nullptr;
            if (id != IID_IUnknown && id != IID_IPrintOemUI && id != IID_IPrintOemCommon)
                return E_NOINTERFACE;
            *out = static_cast<IPrintOemUI*>(this);
            AddRef();
            return S_OK;
        }

        ULONG STDMETHODCALLTYPE AddRef() override {
            return ++refs;
        }

        ULONG STDMETHODCALLTYPE Release() override {
            const auto remaining = --refs;
            if (!remaining)
                delete this;
            return remaining;
        }

        HRESULT STDMETHODCALLTYPE GetInfo(DWORD mode, PVOID buffer, DWORD size, PDWORD needed) override {
            return Alignment::GetInfo(mode, buffer, size, needed);
        }

        HRESULT STDMETHODCALLTYPE DevMode(DWORD mode, POEMDMPARAM param) override {
            return Alignment::DevMode(mode, param);
        }

        HRESULT STDMETHODCALLTYPE PublishDriverInterface(IUnknown* unknown) override {
            if (!unknown)
                return E_FAIL;
            return driverUi ? S_OK
                            : unknown->QueryInterface(IID_IPrintOemDriverUI, reinterpret_cast<void**>(&driverUi));
        }

        HRESULT STDMETHODCALLTYPE CommonUIProp(DWORD mode, POEMCUIPPARAM parameters) override {
            if (!parameters)
                return E_POINTER;
            if (!driverUi || mode != OEMCUIP_DOCPROP || (parameters->dwFlags & DM_ADVANCED))
                return E_NOTIMPL;
            const bool populate = parameters->pOEMOptItems && parameters->cOEMOptItems;
            // Publish one hidden item and a callback for the native option binding.
            Quality::PublishNativeBinding(*parameters);
            if (!populate)
                return S_OK;
            if (const auto native = Quality::FindNativeResolution(*parameters); native && parameters->pOEMDM) {
                try {
                    std::scoped_lock lock(nativeSettings.mutex);
                    nativeSettings.resolutions.insert_or_assign(parameters->pOEMDM, *native);
                }
                catch (...) {
                    // The native Advanced selector remains available if the Quality tab cannot bind it.
                }
            }
            return S_OK;
        }

        HRESULT STDMETHODCALLTYPE DocumentPropertySheets(PPROPSHEETUI_INFO info, LPARAM param) override {
            if (!info)
                return E_POINTER;
            switch (info->Reason) {
            case PROPSHEETUI_REASON_INIT: {
                const auto* input = reinterpret_cast<const OEMUIPSPARAM*>(info->lParamInit);
                if (!input || !Alignment::HasCurrentDevMode(input->pOEMDM) || !info->pfnComPropSheet)
                    return E_INVALIDARG;
                auto* target = static_cast<Alignment::PrivateDevMode*>(input->pOEMDM);
                std::unique_ptr<Page> page(new (std::nothrow) Page{target, Alignment::ReadDevMode(target).units,
                                                                   info->hComPropSheet, info->pfnComPropSheet});
                if (!page)
                    return E_OUTOFMEMORY;
                page->nativeUi = driverUi;
                page->nativeSettings = &nativeSettings;
                page->publicMode = input->pPublicDM;
                page->readOnly = (input->dwFlags & DM_NOPERMISSION) != 0;
                PROPSHEETPAGEW definition{};
                definition.dwSize = sizeof(definition);
                definition.hInstance = static_cast<HINSTANCE>(input->hModule);
                INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_BAR_CLASSES};
                if (!InitCommonControlsEx(&controls))
                    return E_FAIL;
                static const auto title = UiText::Text(UiText::ScaleAlignTitle);
                definition.dwFlags |= PSP_USETITLE;
                definition.pszTitle = title.c_str();
                definition.pszTemplate = MAKEINTRESOURCEW(IDD_ALIGNMENT);
                definition.pfnDlgProc = AlignmentDialog;
                definition.lParam = reinterpret_cast<LPARAM>(page.get());
                const auto handle = CreatePropertySheetPageW(&definition);
                if (!handle)
                    return E_FAIL;
                page->handle =
                    page->callback(page->parent, CPSFUNC_ADD_HPROPSHEETPAGE, reinterpret_cast<LPARAM>(handle), 0);
                if (!page->handle) {
                    DestroyPropertySheetPage(handle);
                    return E_FAIL;
                }
                static const auto qualityTitle = UiText::Text(UiText::QualityTitle);
                definition.pszTitle = qualityTitle.c_str();
                definition.pszTemplate = MAKEINTRESOURCEW(IDD_QUALITY);
                definition.pfnDlgProc = QualityDialog;
                if (const auto quality = CreatePropertySheetPageW(&definition)) {
                    page->qualityHandle =
                        page->callback(page->parent, CPSFUNC_ADD_HPROPSHEETPAGE, reinterpret_cast<LPARAM>(quality), 0);
                    if (!page->qualityHandle)
                        DestroyPropertySheetPage(quality);
                }
                if (const auto about = Lj1005::CreateAboutPage(definition.hInstance)) {
                    if (!page->callback(page->parent, CPSFUNC_ADD_HPROPSHEETPAGE, reinterpret_cast<LPARAM>(about), 0))
                        DestroyPropertySheetPage(about);
                }
                info->UserData = reinterpret_cast<ULONG_PTR>(page.release());
                info->Result = 1;
                return S_OK;
            }
            case PROPSHEETUI_REASON_SET_RESULT:
                info->Result = reinterpret_cast<const SETRESULT_INFO*>(param)->Result;
                return S_OK;
            case PROPSHEETUI_REASON_DESTROY: {
                std::unique_ptr<Page> page(reinterpret_cast<Page*>(info->UserData));
                if (page) {
                    std::scoped_lock lock(nativeSettings.mutex);
                    nativeSettings.resolutions.erase(page->target);
                }
                info->UserData = 0;
                return S_OK;
            }
            default:
                return E_NOTIMPL;
            }
        }

        HRESULT STDMETHODCALLTYPE DevicePropertySheets(PPROPSHEETUI_INFO, LPARAM) override {
            return E_NOTIMPL;
        }

        HRESULT STDMETHODCALLTYPE DevQueryPrintEx(POEMUIOBJ, PDEVQUERYPRINT_INFO, PDEVMODE, PVOID) override {
            return E_NOTIMPL;
        }

        HRESULT STDMETHODCALLTYPE DeviceCapabilities(POEMUIOBJ, HANDLE, PWSTR, WORD, PVOID, PDEVMODE, PVOID, DWORD,
                                                     DWORD*) override {
            return E_NOTIMPL;
        }

        HRESULT STDMETHODCALLTYPE UpgradePrinter(DWORD, PBYTE) override {
            return E_NOTIMPL;
        }

        HRESULT STDMETHODCALLTYPE PrinterEvent(PWSTR, INT, DWORD, LPARAM) override {
            return E_NOTIMPL;
        }

        HRESULT STDMETHODCALLTYPE DriverEvent(DWORD, DWORD, LPBYTE, LPARAM) override {
            return E_NOTIMPL;
        }

        HRESULT STDMETHODCALLTYPE QueryColorProfile(HANDLE, POEMUIOBJ, PDEVMODE, PVOID, ULONG, VOID*, ULONG*,
                                                    FLONG*) override {
            return E_NOTIMPL;
        }

        HRESULT STDMETHODCALLTYPE FontInstallerDlgProc(HWND, UINT, WPARAM, LPARAM) override {
            return E_NOTIMPL;
        }

        HRESULT STDMETHODCALLTYPE UpdateExternalFonts(HANDLE, HANDLE, PWSTR) override {
            return E_NOTIMPL;
        }
    };

    class Factory final : public IClassFactory {
        std::atomic<ULONG> refs{1};

    public:
        Factory() {
            ++objects;
        }

        ~Factory() {
            --objects;
        }

        HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override {
            if (!out)
                return E_POINTER;
            *out = nullptr;
            if (id != IID_IUnknown && id != IID_IClassFactory)
                return E_NOINTERFACE;
            *out = static_cast<IClassFactory*>(this);
            AddRef();
            return S_OK;
        }

        ULONG STDMETHODCALLTYPE AddRef() override {
            return ++refs;
        }

        ULONG STDMETHODCALLTYPE Release() override {
            const auto remaining = --refs;
            if (!remaining)
                delete this;
            return remaining;
        }

        HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown* outer, REFIID id, void** out) override {
            if (!out)
                return E_POINTER;
            *out = nullptr;
            if (outer)
                return CLASS_E_NOAGGREGATION;
            auto* ui = new (std::nothrow) Ui;
            if (!ui)
                return E_OUTOFMEMORY;
            const auto hr = ui->QueryInterface(id, out);
            ui->Release();
            return hr;
        }

        HRESULT STDMETHODCALLTYPE LockServer(BOOL lock) override {
            if (lock)
                ++locks;
            else
                --locks;
            return S_OK;
        }
    };
}

extern "C" HRESULT __stdcall DllGetClassObject(REFCLSID clsid, REFIID id, void** out) {
    if (!out)
        return E_POINTER;
    *out = nullptr;
    if (clsid != CLSID_OEMUI)
        return CLASS_E_CLASSNOTAVAILABLE;
    auto* factory = new (std::nothrow) Factory;
    if (!factory)
        return E_OUTOFMEMORY;
    const auto hr = factory->QueryInterface(id, out);
    factory->Release();
    return hr;
}

extern "C" HRESULT __stdcall DllCanUnloadNow() {
    return objects == 0 && locks == 0 ? S_OK : S_FALSE;
}
