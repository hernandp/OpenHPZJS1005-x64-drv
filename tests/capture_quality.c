// SPDX-License-Identifier: GPL-2.0-or-later
// See LICENSE in the repository root for license terms.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <winspool.h>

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

static BOOL DrawPage(HDC dc) {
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
    BOOL textDrawn = oldFont && TextSample(dc, 100, RGB(0, 0, 0), L"Black text ABC abc 123") &&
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

static BOOL OpenPreferences(wchar_t* name, BOOL prompt, HDC* dc) {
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
                else if (mode->dmOrientation != DMORIENT_PORTRAIT ||
                         ((mode->dmFields & DM_COPIES) && mode->dmCopies != 1)) {
                    Report(L"Select portrait and one copy for the capture. No job was submitted.\r\n");
                }
                else if (!IsFileQueue(printer)) {
                    Report(L"The queue no longer uses FILE:. No job was submitted.\r\n");
                }
                else {
                    SetLastError(ERROR_SUCCESS);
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

static BOOL Capture(wchar_t* printer, const wchar_t* filename, BOOL prompt) {
    wchar_t output[MAX_PATH];
    const DWORD length = GetFullPathNameW(filename, ARRAYSIZE(output), output, NULL);
    if (length < 5 || length >= ARRAYSIZE(output) || lstrcmpiW(output + length - 4, L".prn") != 0 ||
        GetFileAttributesW(output) != INVALID_FILE_ATTRIBUTES || GetLastError() != ERROR_FILE_NOT_FOUND) {
        Report(L"Give a new .prn filename in an existing directory.\r\n");
        return FALSE;
    }

    HDC dc = NULL;
    if (!OpenPreferences(printer, prompt, &dc))
        return FALSE;
    wchar_t geometry[256];
    wsprintfW(geometry, L"DPI: %d x %d\r\nPhysical: %d x %d\r\nPrintable: %d x %d\r\nOrigin: %d, %d\r\n",
              GetDeviceCaps(dc, LOGPIXELSX), GetDeviceCaps(dc, LOGPIXELSY), GetDeviceCaps(dc, PHYSICALWIDTH),
              GetDeviceCaps(dc, PHYSICALHEIGHT), GetDeviceCaps(dc, HORZRES), GetDeviceCaps(dc, VERTRES),
              GetDeviceCaps(dc, PHYSICALOFFSETX), GetDeviceCaps(dc, PHYSICALOFFSETY));
    Report(geometry);
    const DOCINFOW doc = {sizeof(doc), L"Benteveo Quality fixture", output, NULL, 0};
    BOOL saved = FALSE;
    if (StartDocW(dc, &doc) > 0) {
        if (StartPage(dc) > 0 && DrawPage(dc) && EndPage(dc) > 0)
            saved = EndDoc(dc) > 0;
        if (!saved)
            AbortDoc(dc);
    }
    DeleteDC(dc);
    Report(saved ? L"Submitted one page to the FILE: queue. Wait for the .prn to finish writing.\r\n"
                 : L"File capture failed. Check the FILE: queue.\r\n");
    return saved;
}

// No CRT dependency so the x86 probe can run on XP without a redistributable.
void __cdecl CaptureQualityEntry(void) {
    int count = 0;
    wchar_t** args = CommandLineToArgvW(GetCommandLineW(), &count);
    const BOOL savedDefaults = args && count == 4 && lstrcmpiW(args[3], L"/DEFAULTS") == 0;
    if (!args || (count != 3 && !savedDefaults) || (savedDefaults && lstrcmpiW(args[2], L"/CHECK") == 0)) {
        if (args)
            LocalFree(args);
        Report(L"Usage: CaptureQuality.exe \"FILE: printer name\" {output.prn [/DEFAULTS] | /CHECK}\r\n");
        ExitProcess(2);
    }
    const BOOL saved = lstrcmpiW(args[2], L"/CHECK") == 0 ? OpenPreferences(args[1], TRUE, NULL)
                                                         : Capture(args[1], args[2], !savedDefaults);
    LocalFree(args);
    ExitProcess(saved ? 0 : 1);
}
