// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <windows.h>

// Keep the physical and FILE: tests on the same drawing path.
static BOOL DrawScaleRuler(HDC dc, int dx, int dy, BOOL bold) {
    if (!SetMapMode(dc, MM_ANISOTROPIC) || !SetWindowExtEx(dc, 254, 254, NULL) ||
        !SetViewportExtEx(dc, dx, dy, NULL))
        return FALSE;
    if (bold) {
        // 0.6 mm bars centered on the original ticks and crossbar.
        const RECT left = {97, 100, 103, 140}, right = {297, 100, 303, 140};
        const RECT bar = {100, 117, 300, 123};
        const RECT patch = {100, 240, 150, 290};
        HBRUSH black = (HBRUSH)GetStockObject(BLACK_BRUSH);
        return FillRect(dc, &left, black) && FillRect(dc, &right, black) &&
               FillRect(dc, &bar, black) && FillRect(dc, &patch, black);
    }
    return MoveToEx(dc, 100, 100, NULL) && LineTo(dc, 100, 140) &&
           MoveToEx(dc, 100, 120, NULL) && LineTo(dc, 300, 120) &&
           MoveToEx(dc, 300, 100, NULL) && LineTo(dc, 300, 140);
}
