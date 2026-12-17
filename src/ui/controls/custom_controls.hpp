// SPDX-License-Identifier: Apache-2.0
#pragma once

#ifdef _WIN32
#include <windows.h>
#include <commctrl.h>
#include <shobjidl.h>
#include <string>

#include "ui/design_system.hpp"

namespace radium::ui {

class DesktopView;
struct Win32WindowContext;

constexpr UINT_PTR SUBCLASS_MODERN_EDIT_ID = 9001;
constexpr UINT_PTR SUBCLASS_MODERN_COMBO_ID = 9002;
constexpr UINT_PTR SUBCLASS_MODERN_CHECKBOX_ID = 9003;

LRESULT CALLBACK ModernEditSubclassProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR dwRefData);
void InstallModernEditControl(HWND hEdit, uint32_t dpi, const ThemePalette& palette);
void UpdateModernEditPalette(HWND hEdit, uint32_t dpi, const ThemePalette& palette);

LRESULT CALLBACK ModernComboSubclassProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR dwRefData);
void InstallModernComboBox(HWND hCombo, uint32_t dpi, const ThemePalette& palette, ColorRgba parent_bg);

LRESULT CALLBACK ModernCheckBoxSubclassProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR dwRefData);
void InstallModernCheckBox(HWND hCheck, uint32_t dpi, const ThemePalette& palette, ColorRgba parent_bg);

RECT ToWinRect(const RectI& r);
bool SyncTaskbarProgress(HWND hwnd, ITaskbarList3* pTaskbar, const DesktopView& view, Win32WindowContext* ctx);
void FillRectSolid(HDC hdc, const RECT& rc, ColorRgba col);
void FrameRectBorder(HDC hdc, const RECT& rc, ColorRgba col, int thickness = 1);
void ApplyWindowGlassBackdropWin32(HWND hwnd, const ThemePalette& palette, bool is_transient_dialog = false);
void InitWin32Theme(HWND hwnd, const ThemePalette& palette);
void DrawGlassPanelGdi(HDC hdc, const RECT& rc, int radius, ColorRgba fill, ColorRgba border, int border_w = 1, bool add_top_specular = true);
bool SelectFolderWithDialogWin32(HWND hwnd, std::string& io_folder);

LRESULT CALLBACK SearchEditSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
void SyncSearchEditVisibility(Win32WindowContext* ctx);
void SyncSearchEditLayout(Win32WindowContext* ctx);
void SyncSearchEditControl(Win32WindowContext* ctx);

} // namespace radium::ui
#endif
