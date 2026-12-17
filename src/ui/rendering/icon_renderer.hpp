// SPDX-License-Identifier: Apache-2.0
#pragma once

#ifdef _WIN32
#include <windows.h>
#include "ui/design_system.hpp"
#include "ui/win32_main_window.hpp"

namespace radium::ui {

void DrawRoundedBoxGdi(HDC hdc, const RECT& rc, int radius, ColorRgba bg, ColorRgba border, int border_w);
void DrawCheckboxGdi(HDC hdc, const RECT& rc, bool checked, const ThemePalette& pal);
void DrawCheckboxGdi(HDC hdc, const RECT& rc, bool checked, ColorRgba bg, ColorRgba border, ColorRgba check_col);
void DrawDocFileIconGdi(HDC hdc, int x, int y, int w, int h, ColorRgba col);
void DrawVideoFileIconGdi(HDC hdc, int x, int y, int w, int h, ColorRgba accent);
void DrawAudioFileIconGdi(HDC hdc, int x, int y, int w, int h, ColorRgba accent);
void DrawArchiveFileIconGdi(HDC hdc, int x, int y, int w, int h, ColorRgba accent);
void DrawPdfFileIconGdi(HDC hdc, int x, int y, int w, int h, ColorRgba accent);
void DrawImageFileIconGdi(HDC hdc, int x, int y, int w, int h, ColorRgba accent);
void DrawExecutableFileIconGdi(HDC hdc, int x, int y, int w, int h, ColorRgba accent);
void DrawDocumentFileIconGdi(HDC hdc, int x, int y, int w, int h, ColorRgba accent);
void DrawGenericFileIconGdi(HDC hdc, int x, int y, int w, int h, ColorRgba accent);
void DrawFileTypeIconGdi(HDC hdc, int x, int y, int w, int h, const FormattedTaskRow& r, const ThemePalette& pal);
void DrawPauseGlyphGdi(HDC hdc, const RECT& rc, ColorRgba col);
void DrawPlayGlyphGdi(HDC hdc, const RECT& rc, ColorRgba col);
void DrawTrashGlyphGdi(HDC hdc, const RECT& rc, ColorRgba col);
void DrawFolderGlyphGdi(HDC hdc, const RECT& rc, ColorRgba col);
void DrawCloseGlyphGdi(HDC hdc, const RECT& rc, ColorRgba col);
void DrawSearchGlassGdi(HDC hdc, int x, int y, int size, ColorRgba col);
void DrawGearGlyphGdi(HDC hdc, const RECT& rc, ColorRgba col);
void DrawGlobeGlyphGdi(HDC hdc, const RECT& rc, ColorRgba col);
void DrawThemeGlyphGdi(HDC hdc, const RECT& rc, ColorRgba col, ColorRgba cutout, bool show_moon);
void DrawSlidersGlyphGdi(HDC hdc, const RECT& rc, ColorRgba col);
void DrawCaretGlyphGdi(HDC hdc, int cx, int cy, ColorRgba col, bool up = false);
void DrawFunnelGlyphGdi(HDC hdc, int x, int y, int size, ColorRgba col);
void DrawHamburgerGlyphGdi(HDC hdc, int x, int y, int w, int h, ColorRgba col);
void DrawTimerClockGdi(HDC hdc, int x, int y, int radius, ColorRgba col);
std::wstring MiddleTruncateFilename(HDC hdc, const std::wstring& filename, int max_w);
HICON CreateRadiumAppIcon();

} // namespace radium::ui
#endif
