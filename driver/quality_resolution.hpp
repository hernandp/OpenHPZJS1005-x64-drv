// SPDX-License-Identifier: GPL-2.0-or-later
// See LICENSE in the repository root for license terms.
#pragma once

#include "lj1005/protocol_constants.hpp"
#include <optional>

namespace Lj1005::Quality {
    inline constexpr LONG RESOLUTION_COUNT = 2;
    inline constexpr DWORD NATIVE_BINDING_ITEMS = 1;
    inline constexpr BYTE NATIVE_BINDING_ID = DMPUB_USER + 1;

    struct NativeResolution {
        POPTITEM item;
        POEMUIOBJ context;
        LONG draftIndex;
    };

    inline LONG APIENTRY NativeOptionsCallback(PCPSUICBPARAM callback, POEMCUIPPARAM) {
        return callback->Reason == CPSUICB_REASON_APPLYNOW ? CPSUICB_ACTION_ITEMS_APPLIED : CPSUICB_ACTION_NONE;
    }

    inline void PublishNativeBinding(OEMCUIPPARAM& parameters) {
        if (parameters.pOEMOptItems && parameters.cOEMOptItems) {
            static wchar_t bindingName[] = L"Benteveo";
            auto& item = parameters.pOEMOptItems[0];
            item = {};
            item.cbSize = sizeof(item);
            item.Level = 1;
            item.pName = bindingName;
            item.Flags = OPTIF_HIDE;
            item.DMPubID = NATIVE_BINDING_ID;
            parameters.OEMCUIPCallback = NativeOptionsCallback;
        }
        parameters.cOEMOptItems = NATIVE_BINDING_ITEMS;
    }

    inline std::optional<NativeResolution> FindNativeResolution(const OEMCUIPPARAM& parameters) {
        if (!parameters.poemuiobj || !parameters.pPublicDM || !parameters.pDrvOptItems ||
            !(parameters.pPublicDM->dmFields & DM_PRINTQUALITY))
            return {};
        const auto dpi = parameters.pPublicDM->dmPrintQuality;
        if (dpi != Protocol::DRAFT_RESOLUTION_DPI && dpi != Protocol::RESOLUTION_DPI)
            return {};
        for (DWORD i = 0; i < parameters.cDrvOptItems; ++i) {
            auto& item = parameters.pDrvOptItems[i];
            if (item.DMPubID == DMPUB_PRINTQUALITY && item.pOptType && item.pOptType->Count == RESOLUTION_COUNT &&
                item.Sel >= 0 && item.Sel < RESOLUTION_COUNT) {
                // The current DEVMODE identifies one entry in a two-option list without localized labels.
                const auto draft = dpi == Protocol::DRAFT_RESOLUTION_DPI ? item.Sel : RESOLUTION_COUNT - 1 - item.Sel;
                return NativeResolution{&item, parameters.poemuiobj, draft};
            }
        }
        return {};
    }

    inline HRESULT SelectNativeResolution(IPrintOemDriverUI& ui, const NativeResolution& resolution, bool draft) {
        auto& item = *resolution.item;
        if (item.Flags & (OPTIF_HIDE | OPTIF_DISABLED))
            return E_ACCESSDENIED;
        const auto previous = item.Sel;
        const auto flags = item.Flags;
        const auto selected = draft ? resolution.draftIndex : RESOLUTION_COUNT - 1 - resolution.draftIndex;
        if (previous == selected)
            return S_OK;

        item.Sel = selected;
        item.Flags |= OPTIF_CHANGED;
        const auto hr = ui.DrvUpdateUISetting(resolution.context, &item, static_cast<DWORD>(previous), OEMCUIP_DOCPROP);
        if (hr == S_OK && item.Sel == selected)
            return S_OK;

        item.Sel = previous;
        item.Flags = flags;
        return FAILED(hr) ? hr : E_FAIL;
    }
}
