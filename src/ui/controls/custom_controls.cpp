// SPDX-License-Identifier: Apache-2.0
#ifdef _WIN32
#include "ui/win32_main_window.hpp"
#include "ui/design/win32_theme_helpers.hpp"
#include "ui/localization.hpp"
#include "ui/render_cache.hpp"
#include "ui/startup_log_dialog.hpp"
#include "ui/extension_setup_dialog.hpp"
#include "security/admin_check.hpp"
#include "common/startup_diagnostic.hpp"
#include "brisk_engine/http_client.hpp"
#include "common/central_config.hpp"
#include "common/crypto_utils.hpp"
#include "common/json_mini.hpp"
#include "common/logger.hpp"
#include "common/path_sanitizer.hpp"
#include "common/semver.hpp"
#include "common/version.hpp"
#include "core/extension_installer.hpp"
#include "core/update_manager.hpp"
#include "platform/windows_integrations.hpp"
#include "storage/import_export.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <deque>
#include <fstream>
#include <iomanip>
#include <regex>
#include <sstream>
#include <thread>

#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <commdlg.h>
#include <dwmapi.h>
#include <objidl.h>
#include <gdiplus.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <winreg.h>
#include <uiautomation.h>

#include "ui/controls/custom_controls.hpp"
#include "ui/application/win32_window_context.hpp"
#include "ui/rendering/icon_renderer.hpp"

namespace radium::ui {

struct ModernEditData {
    bool is_focused{false};
    bool is_hovered{false};
    int pad_x{8};
    int pad_y{4};
    int radius{6};
    ThemePalette palette{DesignSystem::GetRedesignPalette()};
};

LRESULT CALLBACK ModernEditSubclassProc(
    HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam,
    UINT_PTR uIdSubclass, DWORD_PTR dwRefData) {
    auto* data = reinterpret_cast<ModernEditData*>(dwRefData);
    if (!data) return DefSubclassProc(hWnd, uMsg, wParam, lParam);

    switch (uMsg) {
        case WM_SETFOCUS: {
            data->is_focused = true;
            InvalidateRect(hWnd, nullptr, FALSE);
            break;
        }
        case WM_KILLFOCUS: {
            data->is_focused = false;
            InvalidateRect(hWnd, nullptr, FALSE);
            break;
        }
        case WM_MOUSEMOVE: {
            if (!data->is_hovered) {
                data->is_hovered = true;
                TRACKMOUSEEVENT tme{sizeof(TRACKMOUSEEVENT), TME_LEAVE, hWnd, 0};
                TrackMouseEvent(&tme);
                InvalidateRect(hWnd, nullptr, FALSE);
            }
            break;
        }
        case WM_MOUSELEAVE: {
            data->is_hovered = false;
            InvalidateRect(hWnd, nullptr, FALSE);
            break;
        }
        case WM_PAINT: {
            LRESULT res = DefSubclassProc(hWnd, uMsg, wParam, lParam);
            // Draw modern rounded border over non-client / border region
            HDC hdc = GetWindowDC(hWnd);
            if (hdc) {
                RECT wr{};
                GetWindowRect(hWnd, &wr);
                int w = wr.right - wr.left;
                int h = wr.bottom - wr.top;
                bool is_enabled = IsWindowEnabled(hWnd) != FALSE;

                ColorRgba border_rgba = !is_enabled ? data->palette.border_subtle
                                        : (data->is_focused ? data->palette.accent_primary
                                        : (data->is_hovered ? data->palette.border_focus
                                                            : data->palette.border_subtle));

                Gdiplus::Graphics g(hdc);
                g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
                float r = static_cast<float>(std::max(2, data->radius));
                auto make_rrect = [&](float inset) {
                    auto path = std::make_unique<Gdiplus::GraphicsPath>();
                    float x = inset;
                    float y = inset;
                    float rw = std::max(1.0f, static_cast<float>(w) - 1.0f - inset * 2.0f);
                    float rh = std::max(1.0f, static_cast<float>(h) - 1.0f - inset * 2.0f);
                    float d = std::min(r * 2.0f, std::min(rw, rh));
                    path->AddArc(x, y, d, d, 180.0f, 90.0f);
                    path->AddArc(x + rw - d, y, d, d, 270.0f, 90.0f);
                    path->AddArc(x + rw - d, y + rh - d, d, d, 0.0f, 90.0f);
                    path->AddArc(x, y + rh - d, d, d, 90.0f, 90.0f);
                    path->CloseFigure();
                    return path;
                };

                if (data->is_focused && is_enabled) {
                    auto glow_path = make_rrect(0.5f);
                    Gdiplus::Pen glow_pen(Gdiplus::Color(60, border_rgba.r, border_rgba.g, border_rgba.b), 3.0f);
                    g.DrawPath(&glow_pen, glow_path.get());
                }
                auto border_path = make_rrect(0.75f);
                Gdiplus::Pen border_pen(Gdiplus::Color(255, border_rgba.r, border_rgba.g, border_rgba.b), 1.5f);
                g.DrawPath(&border_pen, border_path.get());

                ReleaseDC(hWnd, hdc);
            }
            return res;
        }
        case WM_NCPAINT: {
            // Suppress standard Windows 3D border painting
            return 0;
        }
        case WM_NCDESTROY: {
            RemoveWindowSubclass(hWnd, ModernEditSubclassProc, uIdSubclass);
            delete data;
            break;
        }
    }
    return DefSubclassProc(hWnd, uMsg, wParam, lParam);
}

void InstallModernEditControl(HWND hEdit, uint32_t dpi, const ThemePalette& palette) {
    if (!hEdit) return;
    int pad_x = DesignSystem::ScaleForDpi(8, dpi);
    int pad_y = DesignSystem::ScaleForDpi(4, dpi);
    int r = DesignSystem::ScaleForDpi(6, dpi);
    SendMessageW(hEdit, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(pad_x, pad_x));

    auto* data = new ModernEditData{false, false, pad_x, pad_y, r, palette};
    SetWindowSubclass(hEdit, ModernEditSubclassProc, SUBCLASS_MODERN_EDIT_ID, reinterpret_cast<DWORD_PTR>(data));
}

void UpdateModernEditPalette(HWND hEdit, uint32_t dpi, const ThemePalette& palette) {
    if (!hEdit) return;
    DWORD_PTR raw = 0;
    if (GetWindowSubclass(hEdit, ModernEditSubclassProc, SUBCLASS_MODERN_EDIT_ID, &raw) && raw != 0) {
        auto* data = reinterpret_cast<ModernEditData*>(raw);
        data->pad_x = DesignSystem::ScaleForDpi(8, dpi);
        data->pad_y = DesignSystem::ScaleForDpi(4, dpi);
        data->radius = DesignSystem::ScaleForDpi(6, dpi);
        data->palette = palette;
        SendMessageW(hEdit, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(data->pad_x, data->pad_x));
    }
}

// Modern ComboBox Subclass: custom dark rounded box + crisp Gdiplus chevron (replaces classic Windows dropdown arrow)
struct ModernComboData {
    bool is_focused{false};
    bool is_hovered{false};
    uint32_t dpi{96};
    int radius{6};
    ThemePalette palette{DesignSystem::GetRedesignPalette()};
    ColorRgba parent_bg{DesignSystem::GetRedesignPalette().app_background};
};

LRESULT CALLBACK ModernComboSubclassProc(
    HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam,
    UINT_PTR uIdSubclass, DWORD_PTR dwRefData) {
    auto* data = reinterpret_cast<ModernComboData*>(dwRefData);
    if (!data) return DefSubclassProc(hWnd, uMsg, wParam, lParam);

    switch (uMsg) {
        case WM_SETFOCUS:
            data->is_focused = true;
            InvalidateRect(hWnd, nullptr, FALSE);
            break;
        case WM_KILLFOCUS:
            data->is_focused = false;
            InvalidateRect(hWnd, nullptr, FALSE);
            break;
        case WM_MOUSEMOVE:
            if (!data->is_hovered) {
                data->is_hovered = true;
                TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hWnd, 0};
                TrackMouseEvent(&tme);
                InvalidateRect(hWnd, nullptr, FALSE);
            }
            break;
        case WM_MOUSELEAVE:
            data->is_hovered = false;
            InvalidateRect(hWnd, nullptr, FALSE);
            break;
        case CB_SETCURSEL: {
            LRESULT res = DefSubclassProc(hWnd, uMsg, wParam, lParam);
            InvalidateRect(hWnd, nullptr, FALSE);
            return res;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_NCPAINT:
            return 0;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hWnd, &ps);
            RECT rc{};
            GetClientRect(hWnd, &rc);
            int w = rc.right - rc.left;
            int h = rc.bottom - rc.top;
            if (w > 0 && h > 0) {
                HDC memDC = CreateCompatibleDC(hdc);
                HBITMAP hBmp = CreateCompatibleBitmap(hdc, w, h);
                HGDIOBJ oldBmp = SelectObject(memDC, hBmp);

                HBRUSH hParentBr = CreateSolidBrush(data->parent_bg.ToWin32ColorRef());
                FillRect(memDC, &rc, hParentBr);
                DeleteObject(hParentBr);

                bool is_enabled = IsWindowEnabled(hWnd) != FALSE;
                ColorRgba fill_rgba = data->palette.surface_elevated;
                ColorRgba border_rgba = !is_enabled ? data->palette.border_subtle
                                        : (data->is_focused ? data->palette.accent_primary
                                        : (data->is_hovered ? data->palette.border_focus
                                                            : data->palette.border_subtle));

                {
                    Gdiplus::Graphics g(memDC);
                    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
                    float r = static_cast<float>(std::max(2, data->radius));
                    float inset = 1.0f;
                    float rw = std::max(1.0f, static_cast<float>(w) - 1.0f - inset * 2.0f);
                    float rh = std::max(1.0f, static_cast<float>(h) - 1.0f - inset * 2.0f);
                    float d = std::min(r * 2.0f, std::min(rw, rh));

                    Gdiplus::GraphicsPath path;
                    path.AddArc(inset, inset, d, d, 180.0f, 90.0f);
                    path.AddArc(inset + rw - d, inset, d, d, 270.0f, 90.0f);
                    path.AddArc(inset + rw - d, inset + rh - d, d, d, 0.0f, 90.0f);
                    path.AddArc(inset, inset + rh - d, d, d, 90.0f, 90.0f);
                    path.CloseFigure();

                    Gdiplus::SolidBrush fill_brush(Gdiplus::Color(255, fill_rgba.r, fill_rgba.g, fill_rgba.b));
                    g.FillPath(&fill_brush, &path);

                    if (data->is_focused && is_enabled) {
                        Gdiplus::Pen glow_pen(Gdiplus::Color(55, border_rgba.r, border_rgba.g, border_rgba.b), 3.0f);
                        g.DrawPath(&glow_pen, &path);
                    }
                    Gdiplus::Pen border_pen(Gdiplus::Color(255, border_rgba.r, border_rgba.g, border_rgba.b), 1.3f);
                    g.DrawPath(&border_pen, &path);

                    // Draw downward chevron on right
                    float cx = static_cast<float>(w - DesignSystem::ScaleForDpi(14, data->dpi));
                    float cy = static_cast<float>(h) * 0.5f;
                    float arm = static_cast<float>(DesignSystem::ScaleForDpi(4, data->dpi));
                    ColorRgba chev_col = is_enabled ? data->palette.text_secondary : data->palette.text_muted;
                    Gdiplus::Pen chev_pen(Gdiplus::Color(255, chev_col.r, chev_col.g, chev_col.b), 1.6f);
                    chev_pen.SetStartCap(Gdiplus::LineCapRound);
                    chev_pen.SetEndCap(Gdiplus::LineCapRound);
                    chev_pen.SetLineJoin(Gdiplus::LineJoinRound);
                    Gdiplus::PointF pts[3] = {
                        {cx - arm, cy - arm * 0.45f},
                        {cx,       cy + arm * 0.55f},
                        {cx + arm, cy - arm * 0.45f}
                    };
                    g.DrawLines(&chev_pen, pts, 3);
                }

                int sel = static_cast<int>(SendMessageW(hWnd, CB_GETCURSEL, 0, 0));
                if (sel >= 0) {
                    int len = static_cast<int>(SendMessageW(hWnd, CB_GETLBTEXTLEN, sel, 0));
                    if (len > 0) {
                        std::wstring text(static_cast<size_t>(len) + 1, L'\0');
                        SendMessageW(hWnd, CB_GETLBTEXT, sel, reinterpret_cast<LPARAM>(text.data()));
                        text.resize(wcslen(text.c_str()));

                        HFONT hFont = reinterpret_cast<HFONT>(SendMessageW(hWnd, WM_GETFONT, 0, 0));
                        HGDIOBJ oldFont = hFont ? SelectObject(memDC, hFont) : nullptr;
                        SetBkMode(memDC, TRANSPARENT);
                        SetTextColor(memDC, (is_enabled ? data->palette.text_primary : data->palette.text_muted).ToWin32ColorRef());
                        RECT text_rc{
                            DesignSystem::ScaleForDpi(10, data->dpi), 0,
                            std::max(DesignSystem::ScaleForDpi(12, data->dpi), w - DesignSystem::ScaleForDpi(26, data->dpi)), h
                        };
                        DrawTextW(memDC, text.c_str(), -1, &text_rc,
                                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
                        if (oldFont) SelectObject(memDC, oldFont);
                    }
                }

                BitBlt(hdc, 0, 0, w, h, memDC, 0, 0, SRCCOPY);
                SelectObject(memDC, oldBmp);
                DeleteObject(hBmp);
                DeleteDC(memDC);
            }
            EndPaint(hWnd, &ps);
            return 0;
        }
        case WM_NCDESTROY:
            RemoveWindowSubclass(hWnd, ModernComboSubclassProc, uIdSubclass);
            delete data;
            break;
    }
    return DefSubclassProc(hWnd, uMsg, wParam, lParam);
}

void InstallModernComboBox(HWND hCombo, uint32_t dpi, const ThemePalette& palette, ColorRgba parent_bg) {
    if (!hCombo) return;
    int r = DesignSystem::ScaleForDpi(6, dpi);
    auto* data = new ModernComboData{false, false, dpi, r, palette, parent_bg};
    SetWindowSubclass(hCombo, ModernComboSubclassProc, SUBCLASS_MODERN_COMBO_ID, reinterpret_cast<DWORD_PTR>(data));
}

// Modern CheckBox Subclass: custom 16x16 rounded box + Gdiplus checkmark + transparent parent_bg fill
struct ModernCheckBoxData {
    bool is_hovered{false};
    bool is_focused{false};
    uint32_t dpi{96};
    ThemePalette palette{DesignSystem::GetRedesignPalette()};
    ColorRgba parent_bg{DesignSystem::GetRedesignPalette().app_background};
};

LRESULT CALLBACK ModernCheckBoxSubclassProc(
    HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam,
    UINT_PTR uIdSubclass, DWORD_PTR dwRefData) {
    auto* data = reinterpret_cast<ModernCheckBoxData*>(dwRefData);
    if (!data) return DefSubclassProc(hWnd, uMsg, wParam, lParam);

    switch (uMsg) {
        case WM_SETFOCUS:
            data->is_focused = true;
            InvalidateRect(hWnd, nullptr, FALSE);
            break;
        case WM_KILLFOCUS:
            data->is_focused = false;
            InvalidateRect(hWnd, nullptr, FALSE);
            break;
        case WM_MOUSEMOVE:
            if (!data->is_hovered) {
                data->is_hovered = true;
                TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hWnd, 0};
                TrackMouseEvent(&tme);
                InvalidateRect(hWnd, nullptr, FALSE);
            }
            break;
        case WM_MOUSELEAVE:
            data->is_hovered = false;
            InvalidateRect(hWnd, nullptr, FALSE);
            break;
        case BM_SETCHECK: {
            LRESULT res = DefSubclassProc(hWnd, uMsg, wParam, lParam);
            InvalidateRect(hWnd, nullptr, FALSE);
            return res;
        }
        case WM_LBUTTONUP: {
            LRESULT res = DefSubclassProc(hWnd, uMsg, wParam, lParam);
            InvalidateRect(hWnd, nullptr, FALSE);
            return res;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hWnd, &ps);
            RECT rc{};
            GetClientRect(hWnd, &rc);
            int w = rc.right - rc.left;
            int h = rc.bottom - rc.top;
            if (w > 0 && h > 0) {
                HDC memDC = CreateCompatibleDC(hdc);
                HBITMAP hBmp = CreateCompatibleBitmap(hdc, w, h);
                HGDIOBJ oldBmp = SelectObject(memDC, hBmp);

                HBRUSH hParentBr = CreateSolidBrush(data->parent_bg.ToWin32ColorRef());
                FillRect(memDC, &rc, hParentBr);
                DeleteObject(hParentBr);

                bool checked = (SendMessageW(hWnd, BM_GETCHECK, 0, 0) == BST_CHECKED);
                bool is_enabled = IsWindowEnabled(hWnd) != FALSE;

                int box_sz = DesignSystem::ScaleForDpi(16, data->dpi);
                float bx = 1.0f;
                float by = (static_cast<float>(h) - static_cast<float>(box_sz)) * 0.5f;
                float bw = static_cast<float>(box_sz);
                float br = static_cast<float>(DesignSystem::ScaleForDpi(4, data->dpi));

                {
                    Gdiplus::Graphics g(memDC);
                    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);

                    Gdiplus::GraphicsPath path;
                    float d = br * 2.0f;
                    path.AddArc(bx, by, d, d, 180.0f, 90.0f);
                    path.AddArc(bx + bw - d, by, d, d, 270.0f, 90.0f);
                    path.AddArc(bx + bw - d, by + bw - d, d, d, 0.0f, 90.0f);
                    path.AddArc(bx, by + bw - d, d, d, 90.0f, 90.0f);
                    path.CloseFigure();

                    if (checked) {
                        ColorRgba acc = data->palette.accent_primary;
                        Gdiplus::SolidBrush fill_b(Gdiplus::Color(is_enabled ? 255 : 140, acc.r, acc.g, acc.b));
                        g.FillPath(&fill_b, &path);

                        Gdiplus::Pen chk_pen(Gdiplus::Color(255, 255, 255, 255), 1.8f);
                        chk_pen.SetStartCap(Gdiplus::LineCapRound);
                        chk_pen.SetEndCap(Gdiplus::LineCapRound);
                        chk_pen.SetLineJoin(Gdiplus::LineJoinRound);
                        Gdiplus::PointF pts[3] = {
                            {bx + bw * 0.24f, by + bw * 0.52f},
                            {bx + bw * 0.44f, by + bw * 0.72f},
                            {bx + bw * 0.78f, by + bw * 0.30f}
                        };
                        g.DrawLines(&chk_pen, pts, 3);
                    } else {
                        ColorRgba bg = data->palette.surface_elevated;
                        ColorRgba brd = data->is_hovered ? data->palette.border_focus : data->palette.border_subtle;
                        Gdiplus::SolidBrush fill_b(Gdiplus::Color(255, bg.r, bg.g, bg.b));
                        g.FillPath(&fill_b, &path);
                        Gdiplus::Pen brd_pen(Gdiplus::Color(255, brd.r, brd.g, brd.b), 1.3f);
                        g.DrawPath(&brd_pen, &path);
                    }

                    if (data->is_focused && is_enabled) {
                        ColorRgba acc = data->palette.accent_primary;
                        Gdiplus::Pen focus_pen(Gdiplus::Color(90, acc.r, acc.g, acc.b), 1.5f);
                        g.DrawPath(&focus_pen, &path);
                    }
                }

                wchar_t buf[256]{};
                int tlen = GetWindowTextW(hWnd, buf, 255);
                if (tlen > 0) {
                    HFONT hFont = reinterpret_cast<HFONT>(SendMessageW(hWnd, WM_GETFONT, 0, 0));
                    HGDIOBJ oldFont = hFont ? SelectObject(memDC, hFont) : nullptr;
                    SetBkMode(memDC, TRANSPARENT);
                    SetTextColor(memDC, (is_enabled ? data->palette.text_primary : data->palette.text_muted).ToWin32ColorRef());
                    RECT text_rc{
                        static_cast<LONG>(bx + bw) + DesignSystem::ScaleForDpi(8, data->dpi), 0, w, h
                    };
                    DrawTextW(memDC, buf, tlen, &text_rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
                    if (oldFont) SelectObject(memDC, oldFont);
                }

                BitBlt(hdc, 0, 0, w, h, memDC, 0, 0, SRCCOPY);
                SelectObject(memDC, oldBmp);
                DeleteObject(hBmp);
                DeleteDC(memDC);
            }
            EndPaint(hWnd, &ps);
            return 0;
        }
        case WM_NCDESTROY:
            RemoveWindowSubclass(hWnd, ModernCheckBoxSubclassProc, uIdSubclass);
            delete data;
            break;
    }
    return DefSubclassProc(hWnd, uMsg, wParam, lParam);
}

void InstallModernCheckBox(HWND hCheck, uint32_t dpi, const ThemePalette& palette, ColorRgba parent_bg) {
    if (!hCheck) return;
    auto* data = new ModernCheckBoxData{false, false, dpi, palette, parent_bg};
    SetWindowSubclass(hCheck, ModernCheckBoxSubclassProc, SUBCLASS_MODERN_CHECKBOX_ID, reinterpret_cast<DWORD_PTR>(data));
}

bool SyncTaskbarProgress(HWND hwnd, ITaskbarList3* pTaskbar, const DesktopView& view, Win32WindowContext* ctx) {
    if (!hwnd || !pTaskbar) return false;
    auto info = view.ComputeTaskbarProgress();
    
    // Prevent flickering: check if taskbar state or relevant values actually changed and were successfully applied previously
    if (ctx && ctx->taskbar_info_initialized) {
        if (ctx->last_taskbar_info.state == info.state &&
            ctx->last_taskbar_info.total_bytes == info.total_bytes) {
            if (info.state == TaskbarProgressState::kNoProgress ||
                info.state == TaskbarProgressState::kIndeterminate ||
                info.state == TaskbarProgressState::kError) {
                return true; // Nothing changed, skip redundant Win32 ITaskbarList3 COM dispatch
            }
            if (info.state == TaskbarProgressState::kNormal || info.state == TaskbarProgressState::kPaused) {
                // If progress value delta is identical or negligible, skip
                if (ctx->last_taskbar_info.completed_bytes == info.completed_bytes) {
                    return true;
                }
            }
        }
    }

    HRESULT hrState = S_OK;
    HRESULT hrVal = S_OK;

    switch (info.state) {
        case TaskbarProgressState::kNoProgress: {
            // Explicitly clear progress value and reset state to TBPF_NOPROGRESS with verification and retry
            bool reset_ok = false;
            for (int attempt = 0; attempt < 3; ++attempt) {
                hrVal = pTaskbar->SetProgressValue(hwnd, 0, 1);
                hrState = pTaskbar->SetProgressState(hwnd, TBPF_NOPROGRESS);
                if (SUCCEEDED(hrState) && SUCCEEDED(hrVal)) {
                    reset_ok = true;
                    break;
                }
                Sleep(10);
            }
            RADIUM_LOG_INFO("UI", "Taskbar progress cleared via TBPF_NOPROGRESS (hrState=" + 
                             std::to_string(static_cast<long>(hrState)) + ", success=" + (reset_ok ? "true" : "false") + ")");
            break;
        }
        case TaskbarProgressState::kIndeterminate:
            hrState = pTaskbar->SetProgressState(hwnd, TBPF_INDETERMINATE);
            break;
        case TaskbarProgressState::kNormal:
            hrState = pTaskbar->SetProgressState(hwnd, TBPF_NORMAL);
            hrVal = pTaskbar->SetProgressValue(hwnd, info.completed_bytes, std::max<uint64_t>(1ULL, info.total_bytes));
            break;
        case TaskbarProgressState::kPaused:
            hrState = pTaskbar->SetProgressState(hwnd, TBPF_PAUSED);
            if (info.total_bytes > 0) {
                hrVal = pTaskbar->SetProgressValue(hwnd, info.completed_bytes, info.total_bytes);
            }
            break;
        case TaskbarProgressState::kError:
            hrState = pTaskbar->SetProgressState(hwnd, TBPF_ERROR);
            break;
    }

    bool success = SUCCEEDED(hrState) && SUCCEEDED(hrVal);
    if (ctx) {
        if (success) {
            ctx->last_taskbar_info = info;
            ctx->taskbar_info_initialized = true;
        } else {
            // If the COM call failed (e.g., explorer restarting, E_FAIL, or invalid hwnd),
            // invalidate cached state so the next UI timer tick will retry.
            ctx->taskbar_info_initialized = false;
        }
    }

    return success;
}

RECT ToWinRect(const RectI& r) {
    return RECT{r.left, r.top, r.right, r.bottom};
}

void FillRectSolid(HDC hdc, const RECT& rc, ColorRgba col) {
    HBRUSH br = GdiPrimitiveCache::Instance().GetSolidBrush(col.ToWin32ColorRef());
    FillRect(hdc, &rc, br);
}

void FrameRectBorder(HDC hdc, const RECT& rc, ColorRgba col, int thickness) {
    HBRUSH br = GdiPrimitiveCache::Instance().GetSolidBrush(col.ToWin32ColorRef());
    RECT top_r{rc.left, rc.top, rc.right, rc.top + thickness};
    RECT bot_r{rc.left, rc.bottom - thickness, rc.right, rc.bottom};
    RECT lft_r{rc.left, rc.top, rc.left + thickness, rc.bottom};
    RECT rgt_r{rc.right - thickness, rc.top, rc.right, rc.bottom};
    FillRect(hdc, &top_r, br);
    FillRect(hdc, &bot_r, br);
    FillRect(hdc, &lft_r, br);
    FillRect(hdc, &rgt_r, br);
}

void ApplyWindowGlassBackdropWin32(HWND hwnd, const ThemePalette& palette, bool is_transient_dialog) {
    if (!hwnd || !IsWindow(hwnd)) return;

    // Match native title bars and non-client controls to the active Radium theme.
    const bool use_dark = palette.mode != ThemeMode::kLight;
    ApplyDwmDarkModeAttribute(hwnd, use_dark);

    if (IsWindows11OrGreater()) {
        // 2. Windows 11 rounded corners (DWMWA_WINDOW_CORNER_PREFERENCE = 33, 2 = DWMWCP_ROUND)
        int corner_pref = 2;
        DwmSetWindowAttribute(hwnd, 33, &corner_pref, sizeof(corner_pref));
        if (use_dark) {
            COLORREF border_col = RGB(0x2E, 0x2E, 0x36);
            DwmSetWindowAttribute(hwnd, 34, &border_col, sizeof(border_col));
        }

        // 3. Titlebar styling
        COLORREF titlebar_col = palette.app_background.ToWin32ColorRef();
        DwmSetWindowAttribute(hwnd, 35, &titlebar_col, sizeof(titlebar_col));
        COLORREF titletext_col = palette.text_primary.ToWin32ColorRef();
        DwmSetWindowAttribute(hwnd, 36, &titletext_col, sizeof(titletext_col));

        // 4. Windows 11 Mica / Acrylic backdrop (DWMWA_SYSTEMBACKDROP_TYPE = 38)
        // 2 = DWMSBT_MAINWINDOW (Mica), 3 = DWMSBT_TRANSIENTWINDOW (Acrylic)
        int backdrop_type = is_transient_dialog ? 3 : 2;
        HRESULT hr = DwmSetWindowAttribute(hwnd, 38, &backdrop_type, sizeof(backdrop_type));
        if (FAILED(hr)) {
            // Fallback for Windows 11 21H2 (Build 22000): DWMWA_MICA_EFFECT = 1029
            BOOL mica_on = TRUE;
            DwmSetWindowAttribute(hwnd, 1029, &mica_on, sizeof(mica_on));
        }
    }
    ApplyNativeWindowTheme(hwnd, palette);
}

void DrawGlassPanelGdi(HDC hdc, const RECT& rc, int radius, ColorRgba fill, ColorRgba border, int border_w, bool add_top_specular) {
    if (rc.right <= rc.left || rc.bottom <= rc.top) return;

    int w = rc.right - rc.left;
    int h = rc.bottom - rc.top;

    HRGN hRgn = (radius > 0) ? CreateRoundRectRgn(rc.left, rc.top, rc.right + 1, rc.bottom + 1, radius, radius) : nullptr;
    if (hRgn) {
        SelectClipRgn(hdc, hRgn);
    }

    auto& cache = GdiPrimitiveCache::Instance();
    HDC memDC = nullptr;
    uint32_t* bits = nullptr;
    if (cache.EnsureGlassPixelSurface(hdc, memDC, bits)) {
        uint8_t a = fill.a;
        uint8_t pr = static_cast<uint8_t>((static_cast<uint32_t>(fill.r) * a) / 255u);
        uint8_t pg = static_cast<uint8_t>((static_cast<uint32_t>(fill.g) * a) / 255u);
        uint8_t pb = static_cast<uint8_t>((static_cast<uint32_t>(fill.b) * a) / 255u);
        *bits = (static_cast<uint32_t>(a) << 24) |
                (static_cast<uint32_t>(pr) << 16) |
                (static_cast<uint32_t>(pg) << 8) |
                static_cast<uint32_t>(pb);

        BLENDFUNCTION bf{};
        bf.BlendOp = AC_SRC_OVER;
        bf.BlendFlags = 0;
        bf.SourceConstantAlpha = 255;
        bf.AlphaFormat = AC_SRC_ALPHA;

        AlphaBlend(hdc, rc.left, rc.top, w, h, memDC, 0, 0, 1, 1, bf);

        if (add_top_specular && h > 6) {
            uint8_t ha = 36;
            *bits = (static_cast<uint32_t>(ha) << 24) |
                    (static_cast<uint32_t>(ha) << 16) |
                    (static_cast<uint32_t>(ha) << 8) |
                    static_cast<uint32_t>(ha);
            int hl_margin = (radius > 4) ? (radius / 2) : 2;
            int hl_w = std::max(2, w - hl_margin * 2);
            AlphaBlend(hdc, rc.left + hl_margin, rc.top + 1, hl_w, 1, memDC, 0, 0, 1, 1, bf);
        }
    }

    if (hRgn) {
        SelectClipRgn(hdc, nullptr);
        DeleteObject(hRgn);
    }

    if (border_w > 0) {
        HPEN hPen = cache.GetPen(border_w, border.ToWin32ColorRef());
        HGDIOBJ oldPen = SelectObject(hdc, hPen);
        HGDIOBJ oldBrush = SelectObject(hdc, GetStockObject(HOLLOW_BRUSH));

        if (radius > 0) {
            RoundRect(hdc, rc.left, rc.top, rc.right, rc.bottom, radius, radius);
        } else {
            Rectangle(hdc, rc.left, rc.top, rc.right, rc.bottom);
        }

        SelectObject(hdc, oldBrush);
        SelectObject(hdc, oldPen);
    }
}

bool SelectFolderWithDialogWin32(HWND hwnd, std::string& io_folder) {
    wchar_t display_name[MAX_PATH]{};
    BROWSEINFOW bi{};
    bi.hwndOwner = hwnd;
    bi.pszDisplayName = display_name;
    bi.lpszTitle = L"Select Default Download Directory for Radium";
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE | BIF_USENEWUI;
    PIDLIST_ABSOLUTE pidl = SHBrowseForFolderW(&bi);
    if (!pidl) return false;
    wchar_t path_buf[MAX_PATH]{};
    bool ok = (SHGetPathFromIDListW(pidl, path_buf) != FALSE);
    CoTaskMemFree(pidl);
    if (ok && path_buf[0] != L'\0') {
        io_folder = WToUtf8(path_buf);
        return true;
    }
    return false;
}


void InitWin32Theme(HWND hwnd, const ThemePalette& palette) {
    ApplyWindowGlassBackdropWin32(hwnd, palette, false /* is_transient_dialog */);
    ApplyNativeWindowTheme(hwnd, palette);
    if (HMODULE hUxTheme = LoadLibraryW(L"uxtheme.dll")) {
        using fnFlushMenuThemes = void(WINAPI*)();
        auto pfnFlushMenuThemes = reinterpret_cast<fnFlushMenuThemes>(GetProcAddress(hUxTheme, MAKEINTRESOURCEA(136)));
        if (pfnFlushMenuThemes) {
            pfnFlushMenuThemes();
        }
    }
}

LRESULT CALLBACK SearchEditSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* ctx = reinterpret_cast<Win32WindowContext*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!ctx || !ctx->orig_search_proc) {
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
    LRESULT res = CallWindowProcW(ctx->orig_search_proc, hwnd, msg, wParam, lParam);
    if (msg == WM_PAINT && GetWindowTextLengthW(hwnd) == 0 && ctx->view) {
        HDC hdc = GetDC(hwnd);
        if (hdc) {
            RECT rc{};
            GetClientRect(hwnd, &rc);
            const auto& pal = ctx->view->GetPalette();
            HFONT hFont = reinterpret_cast<HFONT>(SendMessageW(hwnd, WM_GETFONT, 0, 0));
            HGDIOBJ old_f = hFont ? SelectObject(hdc, hFont) : nullptr;
            SetBkMode(hdc, TRANSPARENT);
            SetTextColor(hdc, pal.text_muted.ToWin32ColorRef());
            const wchar_t* cue = (rc.right - rc.left < DesignSystem::ScaleForDpi(150, ctx->view->GetMetrics().dpi))
                ? L"Search..."
                : L"Search downloads...";
            DrawTextW(hdc, cue, -1, &rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            if (old_f) SelectObject(hdc, old_f);
            ReleaseDC(hwnd, hdc);
        }
    } else if (msg == WM_SETFOCUS || msg == WM_KILLFOCUS) {
        InvalidateRect(hwnd, nullptr, FALSE);
    }
    return res;
}

void SyncSearchEditVisibility(Win32WindowContext* ctx) {
    if (!ctx || !ctx->view || !ctx->hSearchEdit) return;
    const bool should_hide = ctx->view->IsSettingsCenterOpen() || !ctx->conflict_dialog_task_id.empty();
    const bool is_visible = (IsWindowVisible(ctx->hSearchEdit) != FALSE);
    if (should_hide && is_visible) {
        ShowWindow(ctx->hSearchEdit, SW_HIDE);
        EnableWindow(ctx->hSearchEdit, FALSE);
    } else if (!should_hide && !is_visible) {
        ShowWindow(ctx->hSearchEdit, SW_SHOW);
        EnableWindow(ctx->hSearchEdit, TRUE);
    }
}

void SyncSearchEditLayout(Win32WindowContext* ctx) {
    if (!ctx || !ctx->view || !ctx->hSearchEdit) return;
    SyncSearchEditVisibility(ctx);
    auto geom = ctx->view->ComputeLayoutGeometry(ctx->view->GetScrollOffset());
    const int dpi = ctx->view->GetMetrics().dpi;
    const int edit_pad = DesignSystem::ScaleForDpi(32, dpi);
    const int outer_pad = DesignSystem::ScaleForDpi(14, dpi);
    const int edit_h = DesignSystem::ScaleForDpi(22, dpi);
    const int edit_y = geom.search_box_rect.top + (geom.search_box_rect.height() - edit_h) / 2;
    const int edit_x = geom.search_box_rect.left + edit_pad;
    const int edit_w = std::max(10, geom.search_box_rect.width() - edit_pad - outer_pad);
    MoveWindow(ctx->hSearchEdit, edit_x, edit_y, edit_w, edit_h, TRUE);
}

} // namespace radium::ui
#endif
