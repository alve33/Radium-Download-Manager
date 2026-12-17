// SPDX-License-Identifier: Apache-2.0
#pragma once

#ifdef _WIN32
#include <windows.h>

namespace radium::ui {

class DesktopView;
struct Win32WindowContext;
struct RectI;

void PaintSettingsCenterOverlayWin32(HDC hdc, DesktopView& view, const RECT& client_rc, HFONT hFontBody, HFONT hFontBold);
void PaintDetailsPanelWin32(HDC hdc, DesktopView& view, const RectI& rect, HFONT hFontBody, HFONT hFontBold, HFONT hFontSmall);
void PaintMainWindow(HWND hwnd, DesktopView& view);

} // namespace radium::ui
#endif
