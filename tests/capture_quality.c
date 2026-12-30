// SPDX-License-Identifier: GPL-2.0-or-later
// See LICENSE in the repository root for license terms.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <winspool.h>
#include "scale_ruler.h"

enum {
    TENTH_MM_PER_INCH = 254,
    RULER_LENGTH_TENTH_MM = 1000,
    RAMP_WIDTH = 256,
    RAMP_HEIGHT = 64,
    RGB_BYTES = 3,
    RAMP_BIT_DEPTH = 24
};

static void Report(const wchar_t* message) {
    char output[512];
    if (WideCharToMultiByte(CP_ACP, 0, message, -1, output, sizeof(output), NULL, NULL)) {
        DWORD written;
        WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), output, lstrlenA(output), &written, NULL);
    }
}

static void ReportResult(const wchar_t* operation, LONG result, DWORD error) {
    wchar_t message[192];
    wsprintfW(message, L"%s returned %ld (last Windows error %lu).\r\n", operation, result, error);
    Report(message);
}

static BOOL TextSample(HDC dc, int y, COLORREF color, const wchar_t* text) {
    return SetTextColor(dc, color) != CLR_INVALID && TextOutW(dc, 100, y, text, lstrlenW(text));
}

static const wchar_t blackSample[] = L"Black text ABC abc 123";

static void ReportFont(HDC dc, const wchar_t* mapping) {
    wchar_t face[LF_FACESIZE], message[256];
    TEXTMETRICW tm;
    SIZE extent;
    POINT span[2] = {{0, 0}, {0, 0}};
    if (!GetTextFaceW(dc, LF_FACESIZE, face) || !GetTextMetricsW(dc, &tm) ||
        !GetTextExtentPoint32W(dc, blackSample, lstrlenW(blackSample), &extent)) {
        Report(L"Font metrics unavailable.\r\n");
        return;
    }
    span[1].x = extent.cx;
    span[1].y = tm.tmHeight - tm.tmInternalLeading;
    if (!LPtoDP(dc, span, 2))
        return;
    wsprintfW(message, L"%s: face=%s logicalWidth=%ld logicalHeight=%ld internalLeading=%ld "
                       L"mappedWidth=%ld mappedEm=%ld aspect=%ld,%ld\r\n",
              mapping, face, extent.cx, tm.tmHeight, tm.tmInternalLeading,
              span[1].x - span[0].x, span[1].y - span[0].y, tm.tmDigitizedAspectX, tm.tmDigitizedAspectY);
    Report(message);
}

// Both diagnostic jobs have 600 logical dpi. Keep the original sample above
// and repeat it below the regular fixture at round(42 * 600 / 254) device dots.
static BOOL DrawFontControl(HDC dc) {
    if (!SetMapMode(dc, MM_TEXT))
        return FALSE;
    HFONT font = CreateFontW(-99, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, ANSI_CHARSET, OUT_DEFAULT_PRECIS,
                             CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY, DEFAULT_PITCH, L"Arial");
    if (!font)
        return FALSE;
    HGDIOBJ old = SelectObject(dc, font);
    ReportFont(dc, L"MM_TEXT");
    const BOOL ok = old && SetTextColor(dc, RGB(0, 0, 0)) != CLR_INVALID &&
                    TextOutW(dc, 236, 2900, blackSample, lstrlenW(blackSample));
    if (old)
        SelectObject(dc, old);
    DeleteObject(font);
    return ok;
}

static BOOL DrawPage(HDC dc, BOOL fontTest) {
    const int dpiX = GetDeviceCaps(dc, LOGPIXELSX);
    const int dpiY = GetDeviceCaps(dc, LOGPIXELSY);
    if (!SetMapMode(dc, MM_ANISOTROPIC) || !SetWindowExtEx(dc, TENTH_MM_PER_INCH, TENTH_MM_PER_INCH, NULL) ||
        !SetViewportExtEx(dc, dpiX, dpiY, NULL) || !SetBkMode(dc, TRANSPARENT))
        return FALSE;

    // Logical drawing coordinates are in tenths of a millimeter.
    HFONT font = CreateFontW(-42, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, ANSI_CHARSET, OUT_DEFAULT_PRECIS,
                             CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY, DEFAULT_PITCH, L"Arial");
    if (!font)
        return FALSE;
    HGDIOBJ oldFont = SelectObject(dc, font);
    if (fontTest)
        ReportFont(dc, L"MM_ANISOTROPIC");
    BOOL textDrawn = oldFont && TextSample(dc, 100, RGB(0, 0, 0), blackSample) &&
                     TextSample(dc, 165, RGB(144, 144, 144), L"Gray text ABC abc 123") &&
                     TextSample(dc, 230, RGB(20, 145, 225), L"Blue text ABC abc 123");
    if (oldFont)
        SelectObject(dc, oldFont);
    DeleteObject(font);
    if (!textDrawn)
        return FALSE;

    BITMAPINFO ramp = {{sizeof(BITMAPINFOHEADER), RAMP_WIDTH, -RAMP_HEIGHT, 1, RAMP_BIT_DEPTH, BI_RGB}, {{0}}};
    // 256 RGB triples per row are already DWORD aligned.
    static BYTE pixels[RAMP_HEIGHT][RAMP_WIDTH][RGB_BYTES];
    for (int y = 0; y < RAMP_HEIGHT; ++y)
        for (int x = 0; x < RAMP_WIDTH; ++x)
            for (int channel = 0; channel < RGB_BYTES; ++channel)
                pixels[y][x][channel] = (BYTE)x;
    if (!SetStretchBltMode(dc, HALFTONE) || !SetBrushOrgEx(dc, 0, 0, NULL))
        return FALSE;
    const int scanlines = StretchDIBits(dc, 100, 350, RULER_LENGTH_TENTH_MM, 250, 0, 0, RAMP_WIDTH, RAMP_HEIGHT,
                                       pixels, &ramp, DIB_RGB_COLORS, SRCCOPY);
    if (scanlines <= 0)
        return FALSE;

    const RECT black = {100, 680, 340, 870};
    HBRUSH gray = CreateSolidBrush(RGB(144, 144, 144));
    const RECT grayControl = {400, 680, 640, 870};
    BOOL shapesDrawn = gray && FillRect(dc, &black, GetStockObject(BLACK_BRUSH)) && FillRect(dc, &grayControl, gray);
    if (gray)
        DeleteObject(gray);
    if (!shapesDrawn)
        return FALSE;

    return MoveToEx(dc, 700, 870, NULL) && LineTo(dc, 1100, 680) && MoveToEx(dc, 700, 680, NULL) &&
           LineTo(dc, 1100, 870) && MoveToEx(dc, 100, 970, NULL) && LineTo(dc, 100, 1020) &&
           LineTo(dc, 100 + RULER_LENGTH_TENTH_MM, 1020) && LineTo(dc, 100 + RULER_LENGTH_TENTH_MM, 970) &&
           TextSample(dc, 1060, RGB(0, 0, 0), L"100 mm");
}

static BOOL IsFileQueue(HANDLE printer) {
    DWORD needed = 0;
    GetPrinterW(printer, 5, NULL, 0, &needed);
    PRINTER_INFO_5W* info = HeapAlloc(GetProcessHeap(), 0, needed);
    if (!info)
        return FALSE;
    BOOL fileQueue = GetPrinterW(printer, 5, (BYTE*)info, needed, &needed) && info->pPortName &&
                     lstrcmpiW(info->pPortName, L"FILE:") == 0;
    HeapFree(GetProcessHeap(), 0, info);
    return fileQueue;
}

typedef struct {
    int paper, orientation, dpi, percent;
    BOOL flow, fontTest, ruler, bold;
} ScaleCase;

// A short ruler remains visible even at 400%. Use a separate mapping so
// the established quality fixture keeps its original drawing coordinates.
static BOOL DrawRuler(HDC dc) {
    const int state = SaveDC(dc);
    if (!state)
        return FALSE;
    const BOOL ok = SetMapMode(dc, MM_ANISOTROPIC) &&
                    SetWindowExtEx(dc, 254, 254, NULL) &&
                    SetViewportExtEx(dc, GetDeviceCaps(dc, LOGPIXELSX), GetDeviceCaps(dc, LOGPIXELSY), NULL) &&
                    MoveToEx(dc, 100, 60, NULL) && LineTo(dc, 100, 80) &&
                    LineTo(dc, 300, 80) && LineTo(dc, 300, 60);
    return RestoreDC(dc, state) && ok;
}

// Let the reported device metrics determine line breaks and page breaks.
// Log the source paragraph and character at every break, including clipped text.
static BOOL DrawFlow(HDC dc) {
    const int dx = GetDeviceCaps(dc, LOGPIXELSX), dy = GetDeviceCaps(dc, LOGPIXELSY);
    const int x = MulDiv(dx, 10, 25), top = MulDiv(dy, 10, 25);
    const int width = GetDeviceCaps(dc, HORZRES) - 2 * x;
    const int bottom = GetDeviceCaps(dc, VERTRES) - top;
    const int step = MulDiv(dy, 14, 72);
    if (width <= 0 || step <= 0 || bottom < top + step)
        return FALSE;
    HFONT font = CreateFontW(-MulDiv(dy, 11, 72), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, ANSI_CHARSET,
                             OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY, DEFAULT_PITCH, L"Arial");
    if (!font)
        return FALSE;
    BOOL ok = TRUE;
    int page = 0, y = bottom;
    HGDIOBJ old = NULL;
    wchar_t line[200], log[128];
    for (int p = 1; ok && p <= 80; ++p) {
        const int length = wsprintfW(line, L"%02d. The quick brown fox jumps over the lazy dog. "
                                            L"Scale and alignment test 0123456789. Check the last word on each line.", p);
        for (int at = 0; ok && at < length;) {
            if (y + step > bottom) {
                if (old) {
                    SelectObject(dc, old);
                    old = NULL;
                    if (EndPage(dc) <= 0) {
                        ok = FALSE;
                        break;
                    }
                }
                if (++page > 12 || StartPage(dc) <= 0 || !(old = SelectObject(dc, font))) {
                    ok = FALSE;
                    break;
                }
                y = top;
            }
            SIZE extent;
            int fit = 0;
            if (!GetTextExtentExPointW(dc, line + at, length - at, width, &fit, NULL, &extent) || fit <= 0) {
                ok = FALSE;
                break;
            }
            if (at + fit < length) {
                int split = fit;
                while (split > 0 && line[at + split - 1] != L' ')
                    --split;
                if (split)
                    fit = split;
            }
            wsprintfW(log, L"Page %d y=%d paragraph=%d chars=%d..%d\r\n", page, y, p, at, at + fit - 1);
            Report(log);
            ok = TextOutW(dc, x, y, line + at, fit);
            at += fit;
            y += step;
        }
    }
    if (old) {
        SelectObject(dc, old);
        if (ok)
            ok = EndPage(dc) > 0;
    }
    DeleteObject(font);
    wsprintfW(log, L"Pages requested: %d\r\n", page);
    Report(log);
    return ok;
}

static BOOL WaitForJob(const wchar_t* path) {
    // Both the original XP and x64 drivers terminate their ZjStream with END_DOC.
    const BYTE end[16] = {0,0,0,16,0,0,0,1,0,0,0,0,0,0,'Z','Z'};
    for (int attempt = 0; attempt < 240; ++attempt) {
        HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        if (file != INVALID_HANDLE_VALUE) {
            BYTE tail[16];
            DWORD bytes = 0;
            BOOL ok = SetFilePointer(file, -16, NULL, FILE_END) != INVALID_SET_FILE_POINTER &&
                      ReadFile(file, tail, sizeof(tail), &bytes, NULL) && bytes == sizeof(tail);
            CloseHandle(file);
            for (int i = 0; ok && i < 16; ++i)
                ok = tail[i] == end[i];
            if (ok)
                return TRUE;
        }
        Sleep(500);
    }
    Report(L"Missing or incomplete ZjStream after 120 seconds. Keep this log and inspect the queue.\r\n");
    return FALSE;
}

static BOOL OpenPreferences(wchar_t* name, BOOL prompt, HDC* dc, const ScaleCase* test) {
    HANDLE printer;
    if (!OpenPrinterW(name, &printer, NULL)) {
        ReportResult(L"OpenPrinterW", 0, GetLastError());
        return FALSE;
    }
    BOOL accepted = FALSE;
    if (!IsFileQueue(printer)) {
        Report(L"Choose a dedicated FILE: queue. No job was submitted.\r\n");
    }
    else {
        SetLastError(ERROR_SUCCESS);
        const LONG size = DocumentPropertiesW(NULL, printer, name, NULL, NULL, 0);
        if (size < (LONG)sizeof(DEVMODEW)) {
            ReportResult(L"DocumentPropertiesW (DEVMODE size)", size, GetLastError());
        }
        else {
            DEVMODEW* mode = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, (SIZE_T)size);
            if (!mode) {
                Report(L"Could not allocate the printer DEVMODE.\r\n");
            }
            else {
                HWND owner = prompt ? GetConsoleWindow() : NULL;
                const DWORD flags = DM_OUT_BUFFER | (prompt ? DM_IN_PROMPT : 0);
                SetLastError(ERROR_SUCCESS);
                const LONG result = DocumentPropertiesW(owner, printer, name, mode, NULL, flags);
                const DWORD error = GetLastError();
                if (result != IDOK) {
                    ReportResult(prompt ? L"DocumentPropertiesW (Printing Preferences)"
                                        : L"DocumentPropertiesW (saved settings)",
                                 result, error);
                    if (result == IDCANCEL)
                        Report(L"Preferences returned Cancel. No job was submitted.\r\n");
                }
                else if (!dc) {
                    wchar_t message[192];
                    wsprintfW(message, L"Printing Preferences accepted. DEVMODE: %d x %d dpi, paper %d.\r\n",
                              mode->dmPrintQuality, mode->dmYResolution, mode->dmPaperSize);
                    Report(message);
                    accepted = TRUE;
                }
                else if (mode->dmOrientation != (test ? test->orientation : DMORIENT_PORTRAIT) ||
                         (test && mode->dmPaperSize != test->paper) ||
                         ((mode->dmFields & DM_COPIES) && mode->dmCopies != 1)) {
                    Report(L"Check paper, orientation and one copy. No job was submitted.\r\n");
                }
                else if (!IsFileQueue(printer)) {
                    Report(L"The queue no longer uses FILE:. No job was submitted.\r\n");
                }
                else {
                    SetLastError(ERROR_SUCCESS);
                    if (test) {
                        wchar_t msg[180];
                        wsprintfW(msg, L"Selected paper=%d orientation=%d quality=%d yResolution=%d. Requested %d dpi %d%%.\r\n",
                                  mode->dmPaperSize, mode->dmOrientation, mode->dmPrintQuality,
                                  mode->dmYResolution, test->dpi, test->percent);
                        Report(msg);
                    }
                    *dc = CreateDCW(L"WINSPOOL", name, NULL, mode);
                    if (!*dc)
                        ReportResult(L"CreateDCW", 0, GetLastError());
                    accepted = *dc != NULL;
                }
                HeapFree(GetProcessHeap(), 0, mode);
            }
        }
    }
    ClosePrinter(printer);
    return accepted;
}

static BOOL Capture(wchar_t* printer, const wchar_t* filename, BOOL prompt, const ScaleCase* test) {
    wchar_t output[MAX_PATH];
    const DWORD length = GetFullPathNameW(filename, ARRAYSIZE(output), output, NULL);
    if (length < 5 || length >= ARRAYSIZE(output) || lstrcmpiW(output + length - 4, L".prn") != 0 ||
        GetFileAttributesW(output) != INVALID_FILE_ATTRIBUTES || GetLastError() != ERROR_FILE_NOT_FOUND) {
        Report(L"Give a new .prn filename in an existing directory.\r\n");
        return FALSE;
    }

    HDC dc = NULL;
    if (!OpenPreferences(printer, prompt, &dc, test))
        return FALSE;
    wchar_t geometry[256];
    wsprintfW(geometry, L"DPI: %d x %d\r\nPhysical: %d x %d\r\nPrintable: %d x %d\r\nOrigin: %d, %d\r\n",
              GetDeviceCaps(dc, LOGPIXELSX), GetDeviceCaps(dc, LOGPIXELSY), GetDeviceCaps(dc, PHYSICALWIDTH),
              GetDeviceCaps(dc, PHYSICALHEIGHT), GetDeviceCaps(dc, HORZRES), GetDeviceCaps(dc, VERTRES),
              GetDeviceCaps(dc, PHYSICALOFFSETX), GetDeviceCaps(dc, PHYSICALOFFSETY));
    Report(geometry);
    if (test && (GetDeviceCaps(dc, LOGPIXELSX) != test->dpi * test->percent / 100 ||
                 GetDeviceCaps(dc, LOGPIXELSY) != test->dpi * test->percent / 100))
        Report(L"WARNING: unexpected logical DPI. Keep this result and check the selected settings.\r\n");
    const DOCINFOW doc = {sizeof(doc), L"Benteveo Quality fixture", output, NULL, 0};
    BOOL saved = FALSE;
    if (StartDocW(dc, &doc) > 0) {
        BOOL drawn = FALSE;
        if (test && test->flow)
            drawn = DrawFlow(dc);
        else if (StartPage(dc) > 0) {
            if (test && test->ruler)
                drawn = DrawScaleRuler(dc, GetDeviceCaps(dc, LOGPIXELSX), GetDeviceCaps(dc, LOGPIXELSY), test->bold);
            else
                drawn = (!test || DrawRuler(dc)) && DrawPage(dc, test && test->fontTest) &&
                        (!test || !test->fontTest || DrawFontControl(dc));
            drawn = drawn && EndPage(dc) > 0;
        }
        if (drawn)
            saved = EndDoc(dc) > 0;
        if (!saved)
            AbortDoc(dc);
    }
    DeleteDC(dc);
    if (test && saved) {
        Report(L"Submitted to FILE:. Waiting for the complete print stream.\r\n");
        return WaitForJob(output);
    }
    Report(saved ? L"Submitted one page to the FILE: queue. Wait for the .prn to finish writing.\r\n"
                 : L"File capture failed. Check the FILE: queue.\r\n");
    return saved;
}

// No CRT dependency so the x86 probe can run on XP without a redistributable.
static int Choice(const wchar_t* value, const wchar_t* first, const wchar_t* second, int a, int b) {
    return !lstrcmpiW(value, first) ? a : !lstrcmpiW(value, second) ? b : 0;
}

void __cdecl CaptureQualityEntry(void) {
    int count = 0;
    wchar_t** args = CommandLineToArgvW(GetCommandLineW(), &count);
    const BOOL defaults = args && count == 4 && !lstrcmpiW(args[3], L"/DEFAULTS");
    const BOOL check = args && count >= 3 && !lstrcmpiW(args[2], L"/CHECK");
    ScaleCase test = {0};
    BOOL valid = args && (count == 3 || (defaults && !check));
    if (args && count == 8 && !check) {
        test.flow = !lstrcmpiW(args[3], L"/FLOW");
        test.fontTest = !lstrcmpiW(args[3], L"/FONT");
        test.bold = !lstrcmpiW(args[3], L"/BOLD");
        test.ruler = test.bold || !lstrcmpiW(args[3], L"/RULER");
        test.paper = Choice(args[4], L"A4", L"Letter", DMPAPER_A4, DMPAPER_LETTER);
        test.orientation = Choice(args[5], L"Portrait", L"Landscape", DMORIENT_PORTRAIT, DMORIENT_LANDSCAPE);
        test.dpi = Choice(args[6], L"300", L"600", 300, 600);
        for (const wchar_t* p = args[7]; *p && test.percent <= 400; ++p) {
            if (*p < L'0' || *p > L'9') {
                test.percent = 0;
                break;
            }
            test.percent = test.percent * 10 + (*p - L'0');
        }
        valid = (test.flow || !lstrcmpiW(args[3], L"/SCALE") ||
                 (test.ruler && test.paper == DMPAPER_A4 && test.orientation == DMORIENT_PORTRAIT) ||
                 (test.fontTest && test.paper == DMPAPER_A4 && test.orientation == DMORIENT_PORTRAIT &&
                  test.dpi * test.percent == 60000)) && test.paper && test.orientation &&
                test.dpi && test.percent >= 25 && test.percent <= 400;
    }
    if (!valid) {
        Report(L"Usage: CaptureQuality.exe \"FILE: printer name\" {output.prn [/DEFAULTS] | /CHECK}\r\n"
               L"Or: CaptureQuality.exe \"FILE: printer name\" output.prn /SCALE|/FLOW|/FONT|/RULER|/BOLD A4|Letter "
               L"Portrait|Landscape 300|600 percent\r\n");
        ExitProcess(2);
    }
    const BOOL saved = check ? OpenPreferences(args[1], TRUE, NULL, NULL)
                             : Capture(args[1], args[2], !defaults, count == 8 ? &test : NULL);
    LocalFree(args);
    ExitProcess(saved ? 0 : 1);
}
