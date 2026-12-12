// SPDX-License-Identifier: GPL-2.0-or-later
// See LICENSE in the repository root for license terms.
#include <windows.h>
#include <objbase.h>
#include <compstui.h>
#pragma warning(push)
#pragma warning(disable : 4005)
#include <winddi.h>
#pragma warning(pop)
#include <winddiui.h>
#include <printoem.h>
#include <initguid.h>
#include <prcomoem.h>
#include "../driver/quality_resolution.hpp"
#include <stdexcept>

namespace {
    class NativeUi final : public IPrintOemDriverUI {
    public:
        POEMUIOBJ expectedContext = nullptr;
        POPTITEM expectedItem = nullptr;
        bool fail = false;
        bool called = false;

        HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override {
            if (!out)
                return E_POINTER;
            if (id != IID_IUnknown && id != IID_IPrintOemDriverUI) {
                *out = nullptr;
                return E_NOINTERFACE;
            }
            *out = this;
            return S_OK;
        }

        ULONG STDMETHODCALLTYPE AddRef() override {
            return 2;
        }

        ULONG STDMETHODCALLTYPE Release() override {
            return 1;
        }

        HRESULT STDMETHODCALLTYPE DrvGetDriverSetting(PVOID, PCSTR, PVOID, DWORD, PDWORD, PDWORD) override {
            return E_NOTIMPL;
        }

        HRESULT STDMETHODCALLTYPE DrvUpgradeRegistrySetting(HANDLE, PCSTR, PCSTR) override {
            return E_NOTIMPL;
        }

        HRESULT STDMETHODCALLTYPE DrvUpdateUISetting(PVOID context, PVOID item, DWORD previous, DWORD mode) override {
            called = context == expectedContext && item == expectedItem && mode == OEMCUIP_DOCPROP &&
                     expectedItem->Sel != static_cast<LONG>(previous) && (expectedItem->Flags & OPTIF_CHANGED);
            return called && !fail ? S_OK : E_FAIL;
        }
    };
}

void CheckNativeResolution() {
    namespace Quality = Lj1005::Quality;
    DEVMODEW mode{};
    mode.dmFields = DM_PRINTQUALITY;
    mode.dmPrintQuality = 600;
    OEMUIOBJ context{};
    OPTTYPE type{};
    type.Count = 2;
    OPTITEM items[2]{};
    items[0].DMPubID = DMPUB_FORMNAME;
    items[1].DMPubID = DMPUB_PRINTQUALITY;
    items[1].pOptType = &type;
    items[1].Sel = 0;
    OEMCUIPPARAM parameters{};
    parameters.pPublicDM = &mode;
    parameters.poemuiobj = &context;
    Quality::PublishNativeBinding(parameters);
    if (parameters.cOEMOptItems != 1 || parameters.OEMCUIPCallback)
        throw std::runtime_error("Native binding did not request its option slot on the first call");

    OPTITEM binding{};
    parameters.pOEMOptItems = &binding;
    Quality::PublishNativeBinding(parameters);
    if (parameters.cOEMOptItems != 1 || binding.cbSize != sizeof(OPTITEM) || binding.Flags != OPTIF_HIDE ||
        binding.DMPubID <= DMPUB_USER || !binding.pName || !parameters.OEMCUIPCallback)
        throw std::runtime_error("Native binding did not honor the promised option count and callback");
    CPSUICBPARAM callback{};
    callback.Reason = CPSUICB_REASON_SETACTIVE;
    if (parameters.OEMCUIPCallback(&callback, &parameters) != CPSUICB_ACTION_NONE)
        throw std::runtime_error("Native binding changed options during page activation");
    callback.Reason = CPSUICB_REASON_APPLYNOW;
    if (parameters.OEMCUIPCallback(&callback, &parameters) != CPSUICB_ACTION_ITEMS_APPLIED)
        throw std::runtime_error("Native binding did not acknowledge Apply");

    parameters.pDrvOptItems = items;
    parameters.cDrvOptItems = ARRAYSIZE(items);
    const auto resolution = Quality::FindNativeResolution(parameters);
    if (!resolution || resolution->item != &items[1] || resolution->draftIndex != 1)
        throw std::runtime_error("Native print-quality option was not mapped from the active DEVMODE");

    NativeUi ui;
    ui.expectedContext = &context;
    ui.expectedItem = &items[1];
    const auto updated = Quality::SelectNativeResolution(ui, *resolution, true);
    if (FAILED(updated) || !ui.called || items[1].Sel != 1 || items[0].Sel != 0)
        throw std::runtime_error("Changing Quality did not update the Advanced resolution option exclusively");

    items[1].Flags = 0;
    ui.fail = true;
    if (SUCCEEDED(Quality::SelectNativeResolution(ui, *resolution, false)) || items[1].Sel != 1 || items[1].Flags != 0)
        throw std::runtime_error("Failed native update did not preserve the previous selection");
}
