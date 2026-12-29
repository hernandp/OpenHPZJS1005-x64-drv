// SPDX-License-Identifier: GPL-2.0-or-later
// See LICENSE in the repository root for license terms.
#include <windows.h>
#include <objbase.h>
#pragma warning(push)
#pragma warning(disable : 4005)
#include <winddi.h>
#pragma warning(pop)
#include <compstui.h>
#define KERNEL_MODE
#include <printoem.h>
#include <initguid.h>
#include <prcomoem.h>
#include <iostream>
#include <stdexcept>
#include "lj1005/protocol.hpp"
#include "../driver/alignment_devmode.hpp"
#include "../driver/alignment_resource.h"
void CheckNativeResolution();

class Capture final : public IPrintOemDriverUni {
public:
    Lj1005::Bytes bytes;

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override {
        if (!out)
            return E_POINTER;
        *out = nullptr;
        if (id != IID_IUnknown && id != IID_IPrintOemDriverUni)
            return E_NOINTERFACE;
        *out = this;
        return S_OK;
    }

    ULONG STDMETHODCALLTYPE AddRef() override {
        return 2;
    }

    ULONG STDMETHODCALLTYPE Release() override {
        return 1;
    }

    HRESULT STDMETHODCALLTYPE DrvWriteSpoolBuf(PDEVOBJ, PVOID data, DWORD count, DWORD* written) override {
        auto* first = static_cast<std::uint8_t*>(data);
        bytes.insert(bytes.end(), first, first + count);
        *written = count;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE DrvGetDriverSetting(PVOID, PCSTR, PVOID, DWORD, PDWORD, PDWORD) override {
        return E_NOTIMPL;
    }

    HRESULT STDMETHODCALLTYPE DrvXMoveTo(PDEVOBJ, INT, DWORD, INT*) override {
        return E_NOTIMPL;
    }

    HRESULT STDMETHODCALLTYPE DrvYMoveTo(PDEVOBJ, INT, DWORD, INT*) override {
        return E_NOTIMPL;
    }

    HRESULT STDMETHODCALLTYPE DrvGetStandardVariable(PDEVOBJ, DWORD, PVOID, DWORD, PDWORD) override {
        return E_NOTIMPL;
    }

    HRESULT STDMETHODCALLTYPE DrvGetGPDData(PDEVOBJ, DWORD, PVOID, PVOID, DWORD, PDWORD) override {
        return E_NOTIMPL;
    }

    HRESULT STDMETHODCALLTYPE DrvUniTextOut(SURFOBJ*, STROBJ*, FONTOBJ*, CLIPOBJ*, RECTL*, RECTL*, BRUSHOBJ*, BRUSHOBJ*,
                                            POINTL*, MIX) override {
        return E_NOTIMPL;
    }

    HRESULT STDMETHODCALLTYPE DrvWriteAbortBuf(PDEVOBJ, PVOID, DWORD, DWORD) override {
        return E_NOTIMPL;
    }
};

void Check(HRESULT hr, const char* name) {
    if (FAILED(hr)) {
        std::cerr << name << " HRESULT=" << std::hex << hr << '\n';
        throw std::runtime_error(name);
    }
}

void CheckAlignment(IPrintOemUni& render, const wchar_t* uiPath) {
    namespace Alignment = Lj1005::Alignment;
    const auto library = LoadLibraryW(uiPath);
    if (!library || !FindResourceW(library, MAKEINTRESOURCEW(IDD_ALIGNMENT), RT_DIALOG) ||
        !FindResourceW(library, MAKEINTRESOURCEW(IDD_QUALITY), RT_DIALOG))
        throw std::runtime_error("Alignment or Quality dialog resource missing");
    using GetClass = HRESULT(__stdcall*)(REFCLSID, REFIID, void**);
    const auto get = reinterpret_cast<GetClass>(GetProcAddress(library, "DllGetClassObject"));
    if (!get)
        throw std::runtime_error("Alignment UI COM export missing");
    IClassFactory* factory = nullptr;
    Check(get(CLSID_OEMUI, IID_IClassFactory, reinterpret_cast<void**>(&factory)), "UI class factory");
    IUnknown* uiInterface = nullptr;
    Check(factory->CreateInstance(nullptr, IID_IPrintOemUI, reinterpret_cast<void**>(&uiInterface)),
          "Create alignment UI");
    factory->Release();
    IPrintOemCommon* ui = nullptr;
    Check(uiInterface->QueryInterface(IID_IPrintOemCommon, reinterpret_cast<void**>(&ui)), "Query alignment DevMode");
    uiInterface->Release();

    Alignment::PrivateDevMode settings{};
    OEMDMPARAM dm{};
    dm.cbSize = sizeof(dm);
    dm.pOEMDMOut = &settings;
    Check(ui->DevMode(OEMDM_SIZE, &dm), "UI DevMode size");
    if (dm.cbBufSize != sizeof(settings))
        throw std::runtime_error("Unexpected UI DevMode size");
    Check(ui->DevMode(OEMDM_DEFAULT, &dm), "UI DevMode defaults");
    if (settings.shift.x || settings.shift.y || settings.units != Alignment::Units::millimeters ||
        settings.quality != Alignment::QUALITY_RET)
        throw std::runtime_error("Incorrect Alignment or Quality defaults");
    if (settings.scale != 100)
        throw std::runtime_error("Default scale is not 100%");
    settings.scale = 125;
    settings.shift = {-200000, 2540};
    settings.units = Alignment::Units::inches;
    settings.quality = Alignment::QUALITY_BLACK_TEXT | Alignment::QUALITY_ECONOMODE;
    dm.pOEMDMIn = &settings;
    Check(render.DevMode(OEMDM_MERGE, &dm), "Renderer merges UI preferences");
    if (settings.scale != 125 || settings.shift.x != -200000 || settings.shift.y != 2540 ||
        settings.units != Alignment::Units::inches ||
        settings.quality != (Alignment::QUALITY_BLACK_TEXT | Alignment::QUALITY_ECONOMODE))
        throw std::runtime_error("Alignment or Quality preferences lost during merge");
    for (DWORD scale : {0u, 24u, 25u, 400u, 401u, 0xffffffffu}) {
        settings.scale = scale;
        Check(render.DevMode(OEMDM_MERGE, &dm), "Merge scale");
        if (settings.scale != (scale == 25 || scale == 400 ? scale : 100))
            throw std::runtime_error("Invalid scale normalization");
    }
    Alignment::QualityDevMode v3{
        {sizeof(v3), Alignment::SIGNATURE, 3}, settings.shift, settings.units, settings.quality};
    dm.pOEMDMIn = &v3;
    Check(render.DevMode(OEMDM_CONVERT, &dm), "Upgrade v3 settings");
    if (settings.scale != 100 || settings.shift.x != v3.shift.x || settings.shift.y != v3.shift.y ||
        settings.units != v3.units || settings.quality != v3.quality)
        throw std::runtime_error("Lost v3 preferences");
    Alignment::AlignmentDevMode legacy{
        {sizeof(legacy), Alignment::SIGNATURE, 2}, {1270, -2540}, Alignment::Units::inches};
    dm.pOEMDMIn = &legacy;
    Check(render.DevMode(OEMDM_CONVERT, &dm), "Upgrade Alignment-only DevMode");
    if (settings.shift.x != 1270 || settings.shift.y != -2540 || settings.units != Alignment::Units::inches ||
        settings.quality != Alignment::QUALITY_RET)
        throw std::runtime_error("Alignment-only DevMode did not preserve alignment and default Quality");
    OEM_DMEXTRAHEADER old{sizeof(old), settings.header.dwSignature, 1};
    dm.pOEMDMIn = &old;
    Check(render.DevMode(OEMDM_CONVERT, &dm), "Upgrade old DevMode");
    if (settings.shift.x || settings.shift.y || settings.units != Alignment::Units::millimeters)
        throw std::runtime_error("Old DevMode did not migrate to zero millimeters");
    ui->Release();
    FreeLibrary(library);

    for (const auto value : {-200000, -12345, -1, 0, 1, 2540, 12345, 200000}) {
        for (const auto unit : {Alignment::Units::millimeters, Alignment::Units::inches})
            if (Alignment::Parse(Alignment::Format(value, unit, L","), unit, L",") != value)
                throw std::runtime_error("Offset unit conversion lost precision");
    }
    if (Alignment::Parse(L"1,25", Alignment::Units::millimeters, L",") != 1250 ||
        Alignment::Parse(L"200.001", Alignment::Units::millimeters, L".") ||
        Alignment::Parse(L"-7.8741", Alignment::Units::inches, L".") ||
        Alignment::Parse(L"1.2.3", Alignment::Units::millimeters, L".") ||
        Alignment::DeviceDots({20, 22}, false).x != 0 || Alignment::DeviceDots({20, 22}, false).y != 1)
        throw std::runtime_error("Offset parsing, bounds or dot rounding failed");
}

namespace {
    // Draw the horizontal segment from CaptureQuality into a one-row monochrome DIB.
    // The vertical endpoint makes the last horizontal dot inclusive.
    Lj1005::Bytes RulerRow(const GDIINFO& info, int y) {
        struct {
            BITMAPINFOHEADER header;
            RGBQUAD colors[2];
        } bitmap{};

        bitmap.header.biSize = sizeof(BITMAPINFOHEADER);
        bitmap.header.biWidth = 4770;
        bitmap.header.biHeight = -1;
        bitmap.header.biPlanes = bitmap.header.biBitCount = 1;
        bitmap.colors[1] = {255, 255, 255, 0};
        Lj1005::Bytes row(600);
        auto dc = CreateCompatibleDC(nullptr);
        void* bits = nullptr;
        auto dib = CreateDIBSection(dc, reinterpret_cast<BITMAPINFO*>(&bitmap), DIB_RGB_COLORS, &bits, nullptr, 0);
        auto previous = dc && dib ? SelectObject(dc, dib) : nullptr;
        const bool drawn = previous && PatBlt(dc, 0, 0, 4770, 1, WHITENESS) && SetMapMode(dc, MM_ANISOTROPIC) &&
                           SetWindowExtEx(dc, 254, 254, nullptr) &&
                           SetViewportExtEx(dc, info.ulLogPixelsX, info.ulLogPixelsY, nullptr) &&
                           SetViewportOrgEx(dc, 0, -y, nullptr) && MoveToEx(dc, 100, 1020, nullptr) &&
                           LineTo(dc, 1100, 1020) && LineTo(dc, 1100, 970) && GdiFlush();
        if (drawn)
            for (std::size_t i = 0; i < row.size(); ++i)
                row[i] = static_cast<BYTE>(~static_cast<BYTE*>(bits)[i]);
        if (previous)
            SelectObject(dc, previous);
        if (dib)
            DeleteObject(dib);
        if (dc)
            DeleteDC(dc);
        if (!drawn)
            throw std::runtime_error("Could not draw the GDI ruler");
        return row;
    }

    // Measured XP A4 metrics at 50% and 200%. At 100% keep the released GPD.
    void CheckScale(IPrintOemUni& render, Capture& capture) {
        struct Sample {
            DWORD scale, width, height;
            LONG paperWidth, paperHeight, origin;
            int rulerY, firstDot, lastDot;
        };

        for (auto sample : {Sample{50, 2381, 3409, 2480, 3508, 50, 1205, 118, 1299},
                            Sample{200, 9524, 13635, 9921, 14031, 198, 4819, 472, 4735},
                            Sample{100, 4770, 6826, 4960, 7016, 95, 2409, 236, 2598}}) {
            DEVMODEW mode{};
            mode.dmPaperSize = DMPAPER_A4;
            mode.dmOrientation = DMORIENT_PORTRAIT;
            auto settings = Lj1005::Alignment::DefaultDevMode();
            settings.scale = sample.scale;
            DEVOBJ dev{};
            dev.pPublicDM = &mode;
            dev.pOEMDM = &settings;
            GDIINFO info{};
            info.ulLogPixelsX = info.ulLogPixelsY = 600;
            info.ulHorzRes = 4770;
            info.ulVertRes = 6826;
            info.szlPhysSize = {4960, 7016};
            info.ptlPhysOffset = {95, 95};
            Check(render.EnablePDEV(&dev, nullptr, 0, nullptr, sizeof(info), &info, 0, nullptr, nullptr, &dev.pdevOEM),
                  "Enable scaled A4");
            if (info.ulLogPixelsX != 6 * sample.scale || info.ulLogPixelsY != 6 * sample.scale ||
                info.ulHorzRes != sample.width || info.ulVertRes != sample.height ||
                info.szlPhysSize.cx != sample.paperWidth || info.szlPhysSize.cy != sample.paperHeight ||
                info.ptlPhysOffset.x != sample.origin || info.ptlPhysOffset.y != sample.origin)
                throw std::runtime_error("Scaled A4 metrics mismatch");
            capture.bytes.clear();
            INT result = 0;
            Check(render.CommandCallback(&dev, 1, 0, nullptr, &result), "Start scaled document");
            Check(render.CommandCallback(&dev, 2, 0, nullptr, &result), "Start scaled page");
            auto ruler = RulerRow(info, sample.rulerY);
            DWORD destY = sample.rulerY;
            Check(render.CommandCallback(&dev, 6, 1, &destY, &result), "Move to ruler row");
            Check(render.FilterGraphics(&dev, ruler.data(), static_cast<DWORD>(ruler.size())), "Feed GDI ruler");
            // Exercise the fixed physical input pitch and both clipping edges.
            Lj1005::Bytes row(600, 0xff);
            for (DWORD y : {6816u, 6817u}) {
                Check(render.CommandCallback(&dev, 6, 1, &y, &result), "Move to physical row");
                Check(render.FilterGraphics(&dev, row.data(), static_cast<DWORD>(row.size())), "Feed scaled row");
            }
            Check(render.CommandCallback(&dev, 3, 0, nullptr, &result), "End scaled page");
            Check(render.CommandCallback(&dev, 4, 0, nullptr, &result), "End scaled document");
            Check(render.DisablePDEV(&dev), "Disable scaled A4");
            Lj1005::Raster expected{4960, 7016, Lj1005::Bytes(620 * 7016, 0)};
            for (int x = 95 + sample.firstDot; x <= 95 + sample.lastDot; ++x)
                expected.pixels[620 * (95 + sample.rulerY) + x / 8] |= static_cast<unsigned char>(128 >> (x % 8));
            for (auto y : {6816, 6817}) {
                if (sample.scale != 100 && y == 6817)
                    continue;
                for (int x = 95; x < 95 + (sample.scale == 100 ? 4770 : 4736); ++x)
                    expected.pixels[620 * (95 + y) + x / 8] |= static_cast<unsigned char>(128 >> (x % 8));
            }
            if (capture.bytes != Lj1005::EncodeJob(expected, {}))
                throw std::runtime_error("Scaled A4 physical pitch, clipping or resolution mismatch");
        }
    }

    void CheckLandscapeClip(IPrintOemUni& render, Capture& capture) {
        for (DWORD scale : {50u, 100u, 200u}) {
            DEVMODEW mode{};
            mode.dmPaperSize = DMPAPER_A4;
            mode.dmOrientation = DMORIENT_LANDSCAPE;
            auto settings = Lj1005::Alignment::DefaultDevMode();
            settings.scale = scale;
            if (scale == 50)
                settings.shift = {-5000, 5000};
            DEVOBJ dev{};
            dev.pPublicDM = &mode;
            dev.pOEMDM = &settings;
            GDIINFO info{};
            info.ulLogPixelsX = info.ulLogPixelsY = 600;
            info.ulHorzRes = 6826;
            info.ulVertRes = 4770;
            info.ptlPhysOffset = {95, 95};
            Check(render.EnablePDEV(&dev, nullptr, 0, nullptr, sizeof(info), &info, 0, nullptr, nullptr, &dev.pdevOEM),
                  "Enable landscape A4");
            capture.bytes.clear();
            INT result = 0;
            Check(render.CommandCallback(&dev, 1, 0, nullptr, &result), "Start landscape document");
            Check(render.CommandCallback(&dev, 2, 0, nullptr, &result), "Start landscape page");
            Lj1005::Raster expected{4960, 7016, Lj1005::Bytes(620 * 7016, 0)};
            const int origin = scale == 50 ? 95 - 118 : 95;
            for (DWORD y : {200u, 6816u, 6817u}) {
                Check(render.CommandCallback(&dev, 6, 1, &y, &result), "Move to landscape row");
                Lj1005::Bytes row(y == 200 ? 597 : 600, 0xff);
                Check(render.FilterGraphics(&dev, row.data(), static_cast<DWORD>(row.size())), "Landscape row");
                if (scale != 100 && y == 6817)
                    continue;
                for (int x = origin + (scale == 100 ? 0 : 34); x < origin + 4770; ++x)
                    expected.pixels[620 * (origin + static_cast<int>(y)) + x / 8] |=
                        static_cast<unsigned char>(128 >> (x % 8));
            }
            Check(render.CommandCallback(&dev, 3, 0, nullptr, &result), "End landscape page");
            Check(render.CommandCallback(&dev, 4, 0, nullptr, &result), "End landscape document");
            Check(render.DisablePDEV(&dev), "Disable landscape A4");
            if (capture.bytes != Lj1005::EncodeJob(expected, {}))
                throw std::runtime_error("Landscape A4 clipping, anchor or alignment mismatch");
        }
    }

    ULONG glyphColor = 0;
    ULONG opaqueColor = 0;

    BOOL APIENTRY CaptureText(SURFOBJ*, STROBJ*, FONTOBJ*, CLIPOBJ*, RECTL*, RECTL*, BRUSHOBJ* foreground,
                              BRUSHOBJ* background, POINTL*, MIX) {
        glyphColor = foreground->iSolidColor;
        opaqueColor = background->iSolidColor;
        return TRUE;
    }

    void CheckDraft(IPrintOemUni& render, const DRVENABLEDATA& hooks, Capture& capture) {
        namespace Alignment = Lj1005::Alignment;
        if (hooks.c != 1 || hooks.pdrvfn[0].iFunc != INDEX_DrvTextOut)
            throw std::runtime_error("Text hook missing");
        DRVFN originalText{INDEX_DrvTextOut, reinterpret_cast<PFN>(CaptureText)};
        DRVENABLEDATA original{DDI_DRIVER_VERSION_NT5, 1, &originalText};
        const auto textOut = reinterpret_cast<PFN_DrvTextOut>(hooks.pdrvfn[0].pfn);
        capture.bytes.clear();
        INT result = 0;
        for (DWORD scale : {25u, 50u, 125u, 200u, 400u, 100u})
            for (const bool letter : {false, true}) {
                DEVMODEW publicDm{};
                publicDm.dmPaperSize = letter ? DMPAPER_LETTER : DMPAPER_A4;
                publicDm.dmOrientation = letter ? DMORIENT_LANDSCAPE : DMORIENT_PORTRAIT;
                auto settings = Alignment::DefaultDevMode();
                settings.scale = scale;
                if (letter) {
                    settings.quality = Alignment::QUALITY_BLACK_TEXT | Alignment::QUALITY_LIGHTER_HALFTONE |
                                       Alignment::QUALITY_ECONOMODE;
                    settings.shift = {2540, 0};
                }
                DEVOBJ dev{};
                dev.pPublicDM = &publicDm;
                dev.pOEMDM = &settings;
                GDIINFO info{};
                info.ulLogPixelsX = info.ulLogPixelsY = 300;
                info.ulHorzRes = letter ? 3198 : 2368;
                info.ulVertRes = letter ? 2432 : 3409;
                info.ptlPhysOffset = letter ? POINTL{51, 51} : POINTL{48, 48};
                Check(render.EnablePDEV(&dev, nullptr, 0, nullptr, sizeof(info), &info, 0, nullptr, &original,
                                        &dev.pdevOEM),
                      "Enable 300 dpi PDEV");
                if (info.ulLogPixelsX != 3 * scale || info.ulLogPixelsY != 3 * scale ||
                    (scale != 100 && (info.ulHorzRes > info.ulVertRes) != letter))
                    throw std::runtime_error("Scaled draft metrics or orientation mismatch");
                if (info.flHTFlags != (letter ? HT_FLAG_HIGH_INK_ABSORPTION : 0))
                    throw std::runtime_error("Lighter halftoning must only change GDI when selected");
                SURFOBJ surface{};
                surface.dhpdev = reinterpret_cast<DHPDEV>(&dev);
                BRUSHOBJ foreground{1, nullptr, 0};
                BRUSHOBJ background{1, nullptr, 0};
                if (!textOut(&surface, nullptr, nullptr, nullptr, nullptr, nullptr, &foreground, &background, nullptr,
                             0) ||
                    glyphColor != (letter ? 0u : 1u) || foreground.iSolidColor != 1 || opaqueColor != 1)
                    throw std::runtime_error("Black text must only replace the foreground glyph brush when selected");
                Check(render.CommandCallback(&dev, 1, 0, nullptr, &result), "Start 300 dpi document");
                Check(render.CommandCallback(&dev, 2, 0, nullptr, &result), "Start 300 dpi page");
                DWORD destY = 40; // 20 raster rows in 600 dpi master units.
                Check(render.CommandCallback(&dev, 6, 1, &destY, &result), "Move to 300 dpi row");
                Lj1005::Bytes row((letter ? 2432 : 2368) / 8, 0);
                row.front() = 0x80;
                Check(render.FilterGraphics(&dev, row.data(), static_cast<DWORD>(row.size())), "Feed 300 dpi row");
                Check(render.CommandCallback(&dev, 3, 0, nullptr, &result), "End 300 dpi page");
                Check(render.CommandCallback(&dev, 4, 0, nullptr, &result), "End 300 dpi document");
                Check(render.DisablePDEV(&dev), "Disable 300 dpi PDEV");
                const auto pages = Lj1005::DecodeJob(capture.bytes);
                const std::uint32_t width = letter ? 2432 : 2368;
                const std::uint32_t height = letter ? 3198 : 3409;
                Lj1005::Raster expected{width, height, Lj1005::Bytes(std::size_t(width / 8) * height, 0)};
                const auto stride = width / 8;
                const auto offset = letter ? 30u : 0u;
                expected.pixels[stride * (20 + offset)] = 0x80;
                Lj1005::PageOptions options;
                options.paper = letter ? 1 : 9;
                options.dpi = 300;
                options.economode = letter;
                options.ret = !letter;
                if (pages.size() != 1 || pages.front().width != width || pages.front().height != height ||
                    capture.bytes != Lj1005::EncodeJob(expected, options))
                    throw std::runtime_error("300 dpi raster geometry, shift or ZJS quality options mismatch");
                Lj1005::ValidatePrintJob(capture.bytes);
                capture.bytes.clear();
            }
    }
}

int wmain(int argc, wchar_t** argv) {
    if (argc != 3)
        return 1;
    auto library = LoadLibraryW(argv[1]);
    if (!library) {
        std::cerr << "LoadLibrary=" << GetLastError() << '\n';
        return 1;
    }
    try {
        using GetClass = HRESULT(__stdcall*)(REFCLSID, REFIID, void**);
        auto get = reinterpret_cast<GetClass>(GetProcAddress(library, "DllGetClassObject"));
        if (!get)
            throw std::runtime_error("Missing DllGetClassObject export");
        IClassFactory* factory = nullptr;
        Check(get(CLSID_OEMRENDER, IID_IClassFactory, reinterpret_cast<void**>(&factory)), "Class factory");
        IPrintOemUni* render = nullptr;
        Check(factory->CreateInstance(nullptr, IID_IPrintOemUni, reinterpret_cast<void**>(&render)), "CreateInstance");
        factory->Release();
        for (DWORD mode = 1; mode <= 3; ++mode) {
            DWORD value = 0, size = 0;
            Check(render->GetInfo(mode, &value, sizeof(value), &size), "GetInfo");
            std::cout << "GetInfo(" << mode << ")=" << std::hex << value << '\n';
        }
        CheckAlignment(*render, argv[2]);
        CheckNativeResolution();
        DRVENABLEDATA enabled{};
        Check(render->EnableDriver(PRINTER_OEMINTF_VERSION, sizeof(enabled), &enabled), "EnableDriver");
        if (enabled.iDriverVersion != PRINTER_OEMINTF_VERSION)
            throw std::runtime_error("Unidrv hook table must use the OEM interface version");
        Capture capture;
        Check(render->PublishDriverInterface(&capture), "Publish helper");
        DEVMODEW publicDm[3]{};
        DEVOBJ device[3]{};
        auto zero = Lj1005::Alignment::DefaultDevMode();
        auto landscape = zero;
        landscape.shift = {2540, -1270};
        auto clipped = zero;
        clipped.shift = {-5080, 2540};
        device[0].pOEMDM = &zero;
        device[1].pOEMDM = &landscape;
        device[2].pOEMDM = &clipped;
        for (int i = 0; i < 3; ++i) {
            publicDm[i].dmPaperSize = i == 1 ? DMPAPER_A4 : DMPAPER_LETTER;
            publicDm[i].dmOrientation = i == 1 ? DMORIENT_LANDSCAPE : DMORIENT_PORTRAIT;
            device[i].pPublicDM = &publicDm[i];
            GDIINFO info{};
            info.ulLogPixelsX = info.ulLogPixelsY = 600;
            info.ulHorzRes = i == 1 ? 6826 : 4896;
            info.ulVertRes = i == 1 ? 4770 : 6396;
            const auto margin = i == 1 ? 95 : 102;
            info.ptlPhysOffset = {margin, margin};
            Check(render->EnablePDEV(&device[i], nullptr, 0, nullptr, sizeof(info), &info, 0, nullptr, nullptr,
                                     &device[i].pdevOEM),
                  "Enable PDEV");
            if (i)
                Check(render->ResetPDEV(&device[i - 1], &device[i]), "Reset PDEV");
            INT result = 0;
            // DOC_SETUP may be reissued by Unidrv following ResetDC, without EndDoc.
            Check(render->CommandCallback(&device[i], 1, 0, nullptr, &result), "Start/reset document");
            Check(render->CommandCallback(&device[i], 2, 0, nullptr, &result), "Start page");
            Lj1005::Bytes row(i == 1 ? (4770 + 7) / 8 : 4896 / 8, 0xff);
            Check(render->FilterGraphics(&device[i], row.data(), static_cast<DWORD>(row.size())), "Raster row");
            Check(render->CommandCallback(&device[i], 3, 0, nullptr, &result), "End page");
        }
        INT result = 0;
        Check(render->CommandCallback(&device[2], 4, 0, nullptr, &result), "End document");
        const auto pages = Lj1005::DecodeJob(capture.bytes);
        if (pages.size() != 3 || pages[0].width != 4896 || pages[0].height != 6396 || pages[1].width != 4960 ||
            pages[1].height != 7016 || pages[2].width != 4896 || pages[2].height != 6396)
            throw std::runtime_error("Paper reset damaged document geometry");
        auto expected = Lj1005::BeginDocument();
        const int startX[] = {0, 125, 0};
        const int endX[] = {4896, 4895, 4776};
        const int y[] = {0, 155, 60};
        for (std::size_t i = 0; i < pages.size(); ++i) {
            Lj1005::PageOptions options;
            options.paper = i == 1 ? 9 : 1;
            auto expectedPage = pages[i];
            expectedPage.pixels.assign(expectedPage.pixels.size(), 0);
            const auto stride = (expectedPage.width + 7) / 8;
            for (auto x = startX[i]; x < endX[i]; ++x)
                expectedPage.pixels[std::size_t(y[i]) * stride + x / 8] |= static_cast<std::uint8_t>(0x80 >> (x % 8));
            const auto encoded = Lj1005::EncodePage(expectedPage, options, static_cast<std::uint32_t>(i + 1));
            expected.insert(expected.end(), encoded.begin(), encoded.end());
        }
        const auto end = Lj1005::EndDocument();
        expected.insert(expected.end(), end.begin(), end.end());
        if (expected != capture.bytes)
            throw std::runtime_error("Zero shift, landscape shift, or clipping differs from expected output");
        // A second independent job on the same PDEV must still get its own header.
        capture.bytes.clear();
        for (DWORD command : {1, 2, 3, 4})
            Check(render->CommandCallback(&device[2], command, 0, nullptr, &result), "Second job");
        if (Lj1005::DecodeJob(capture.bytes).size() != 1)
            throw std::runtime_error("Second job lost its header");
        for (auto& dev : device)
            Check(render->DisablePDEV(&dev), "Disable PDEV");
        CheckDraft(*render, enabled, capture);
        CheckScale(*render, capture);
        CheckLandscapeClip(*render, capture);
        render->DisableDriver();
        render->Release();
        FreeLibrary(library);
        std::cout << "Render COM initialization passed\n";
        return 0;
    }
    catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
