// SPDX-License-Identifier: GPL-2.0-or-later
// Optional manual paper check. Never invoked by the FILE: collection script.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commdlg.h>

void __cdecl PrintRulerEntry(void) {
    PRINTDLGW dialog = {0};
    dialog.lStructSize = sizeof(dialog);
    dialog.Flags = PD_RETURNDC | PD_NOPAGENUMS | PD_NOSELECTION | PD_DISABLEPRINTTOFILE |
                   PD_HIDEPRINTTOFILE | PD_USEDEVMODECOPIESANDCOLLATE;
    dialog.nCopies = 1;
    if (!PrintDlgW(&dialog))
        ExitProcess(1);
    HDC dc = dialog.hDC;
    DEVNAMES* names = GlobalLock(dialog.hDevNames);
    DEVMODEW* mode = GlobalLock(dialog.hDevMode);
    if (!dc || !names || !mode || dialog.nCopies != 1 ||
        ((mode->dmFields & DM_COPIES) && mode->dmCopies != 1) ||
        mode->dmPaperSize != DMPAPER_A4 || mode->dmOrientation != DMORIENT_PORTRAIT) {
        MessageBoxW(NULL, L"Select A4 portrait, one copy. No page submitted.", L"Scale test", MB_OK);
        ExitProcess(2);
    }
    const int dx = GetDeviceCaps(dc, LOGPIXELSX), dy = GetDeviceCaps(dc, LOGPIXELSY);
    wchar_t message[512];
    wsprintfW(message, L"Print one ruler page on %.180s?\r\nReported DPI: %d x %d\r\n"
                       L"Check the printer name and load A4 paper first.",
              (wchar_t*)names + names->wDeviceOffset, dx, dy);
    if (MessageBoxW(NULL, message, L"Physical print test", MB_YESNO | MB_DEFBUTTON2) != IDYES)
        ExitProcess(1);
    const DOCINFOW doc = {sizeof(doc), L"Benteveo physical ruler", NULL, NULL, 0};
    BOOL ok = FALSE;
    if (StartDocW(dc, &doc) > 0) {
        // Horizontal 20 mm between tick centers, 10 mm from printable left.
        ok = StartPage(dc) > 0 && SetMapMode(dc, MM_ANISOTROPIC) &&
             SetWindowExtEx(dc, 254, 254, NULL) && SetViewportExtEx(dc, dx, dy, NULL) &&
             MoveToEx(dc, 100, 100, NULL) && LineTo(dc, 100, 140) &&
             MoveToEx(dc, 100, 120, NULL) && LineTo(dc, 300, 120) &&
             MoveToEx(dc, 300, 100, NULL) && LineTo(dc, 300, 140) && EndPage(dc) > 0 && EndDoc(dc) > 0;
        if (!ok)
            AbortDoc(dc);
    }
    DeleteDC(dc);
    MessageBoxW(NULL, ok ? L"Submitted one page. Measure between tick centers." : L"Could not submit the ruler.",
                L"Scale test", MB_OK);
    ExitProcess(ok ? 0 : 3);
}
