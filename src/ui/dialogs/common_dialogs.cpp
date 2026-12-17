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

#include "ui/dialogs/common_dialogs.hpp"
#include "ui/application/win32_window_context.hpp"
#include "ui/controls/custom_controls.hpp"
#include "ui/rendering/icon_renderer.hpp"

namespace radium::ui {

void CopyTextToClipboardWin32(HWND hwnd, const std::string& text) {
    if (text.empty()) return;
    std::wstring wtext = Utf8ToW(text);
    if (!OpenClipboard(hwnd)) return;
    EmptyClipboard();
    size_t bytes = (wtext.size() + 1) * sizeof(wchar_t);
    HGLOBAL hGlob = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (hGlob) {
        void* p = GlobalLock(hGlob);
        if (p) {
            std::memcpy(p, wtext.c_str(), bytes);
            GlobalUnlock(hGlob);
            SetClipboardData(CF_UNICODETEXT, hGlob);
        }
    }
    CloseClipboard();
}

struct SimpleInputDialogContext {
    std::wstring title;
    std::wstring prompt;
    std::wstring initial_value;
    std::wstring result_value;
    bool submitted{false};
    HWND hEdit{nullptr};
    HWND hOkBtn{nullptr};
    HWND hCancelBtn{nullptr};
    HFONT hFontBody{nullptr};
    HFONT hFontBold{nullptr};
    HBRUSH hBgBrush{nullptr};
    HBRUSH hEditBrush{nullptr};
    ThemePalette palette{DesignSystem::GetRedesignPalette()};
};

LRESULT CALLBACK SimpleInputDlgProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* ctx = reinterpret_cast<SimpleInputDialogContext*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        ctx = static_cast<SimpleInputDialogContext*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(ctx));
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
    if (!ctx) return DefWindowProcW(hwnd, msg, wParam, lParam);

    switch (msg) {
        case WM_CREATE: {
            uint32_t dpi = GetDpiForWindow(hwnd);
            if (dpi == 0) dpi = 96;

            ctx->hFontBody = CreateFontW(-DesignSystem::ScaleForDpi(15, dpi), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
            ctx->hFontBold = CreateFontW(-DesignSystem::ScaleForDpi(15, dpi), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
            ctx->hBgBrush = CreateSolidBrush(ctx->palette.app_background.ToWin32ColorRef());
            ctx->hEditBrush = CreateSolidBrush(ctx->palette.surface_elevated.ToWin32ColorRef());

            HINSTANCE hInst = GetModuleHandleW(nullptr);
            int pad_x = DesignSystem::ScaleForDpi(24, dpi);
            int edit_y = DesignSystem::ScaleForDpi(60, dpi);
            int edit_h = DesignSystem::ScaleForDpi(28, dpi);
            int edit_w = DesignSystem::ScaleForDpi(432, dpi);

            ctx->hEdit = CreateWindowExW(0, L"EDIT", ctx->initial_value.c_str(),
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
                pad_x, edit_y, edit_w, edit_h, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(7001)), hInst, nullptr);
            SendMessageW(ctx->hEdit, WM_SETFONT, reinterpret_cast<WPARAM>(ctx->hFontBody), TRUE);
            SendMessageW(ctx->hEdit, EM_SETSEL, 0, -1);
            InstallModernEditControl(ctx->hEdit, dpi, ctx->palette);

            int btn_y = DesignSystem::ScaleForDpi(108, dpi);
            int btn_w = DesignSystem::ScaleForDpi(100, dpi);
            int btn_h = DesignSystem::ScaleForDpi(32, dpi);
            int cancel_x = pad_x + edit_w - btn_w;
            int ok_x = cancel_x - btn_w - DesignSystem::ScaleForDpi(12, dpi);

            ctx->hOkBtn = CreateWindowExW(0, L"BUTTON", L"OK",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON | BS_OWNERDRAW,
                ok_x, btn_y, btn_w, btn_h, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(7002)), hInst, nullptr);

            ctx->hCancelBtn = CreateWindowExW(0, L"BUTTON", L"Cancel",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON | BS_OWNERDRAW,
                cancel_x, btn_y, btn_w, btn_h, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(7003)), hInst, nullptr);
            return 0;
        }
        case WM_SIZE: {
            if (!ctx || !ctx->hEdit) break;
            RECT rc{};
            GetClientRect(hwnd, &rc);
            int client_w = rc.right - rc.left;
            int client_h = rc.bottom - rc.top;
            uint32_t dpi = GetDpiForWindow(hwnd);
            if (dpi == 0) dpi = 96;

            int pad_x = DesignSystem::ScaleForDpi(24, dpi);
            int edit_y = DesignSystem::ScaleForDpi(60, dpi);
            int edit_h = DesignSystem::ScaleForDpi(28, dpi);
            int edit_w = std::max(DesignSystem::ScaleForDpi(200, dpi), client_w - pad_x * 2);
            SetWindowPos(ctx->hEdit, nullptr, pad_x, edit_y, edit_w, edit_h, SWP_NOZORDER | SWP_NOACTIVATE);

            int btn_h = DesignSystem::ScaleForDpi(32, dpi);
            int btn_w = DesignSystem::ScaleForDpi(100, dpi);
            int btn_y = client_h - btn_h - DesignSystem::ScaleForDpi(18, dpi);
            int cancel_x = pad_x + edit_w - btn_w;
            int ok_x = cancel_x - btn_w - DesignSystem::ScaleForDpi(12, dpi);
            SetWindowPos(ctx->hCancelBtn, nullptr, cancel_x, btn_y, btn_w, btn_h, SWP_NOZORDER | SWP_NOACTIVATE);
            SetWindowPos(ctx->hOkBtn, nullptr, ok_x, btn_y, btn_w, btn_h, SWP_NOZORDER | SWP_NOACTIVATE);
            InvalidateRect(hwnd, nullptr, TRUE);
            return 0;
        }
        case WM_DRAWITEM: {
            auto* dis = reinterpret_cast<DRAWITEMSTRUCT*>(lParam);
            if (!dis) return FALSE;
            HDC hdc = dis->hDC;
            RECT rc = dis->rcItem;
            bool is_sel = (dis->itemState & ODS_SELECTED) != 0;
            if (dis->CtlID == 7002) { // OK button (Coral Red accent #FF4757)
                ColorRgba bg = is_sel ? ColorRgba{0xE0, 0x43, 0x4B, 255} : ColorRgba{0xFF, 0x4F, 0x57, 255};
                DrawRoundedBoxGdi(hdc, rc, 16, bg, bg, 0);
                SelectObject(hdc, ctx->hFontBold);
                SetTextColor(hdc, RGB(255, 255, 255));
                SetBkMode(hdc, TRANSPARENT);
                DrawTextW(hdc, L"OK", -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                return TRUE;
            } else if (dis->CtlID == 7003) { // Cancel button
                ColorRgba bg = is_sel ? ctx->palette.surface_pressed : ctx->palette.surface_primary;
                ColorRgba border = ctx->palette.border_subtle;
                DrawRoundedBoxGdi(hdc, rc, 16, bg, border, 1);
                SelectObject(hdc, ctx->hFontBody);
                SetTextColor(hdc, ctx->palette.text_primary.ToWin32ColorRef());
                SetBkMode(hdc, TRANSPARENT);
                DrawTextW(hdc, L"Cancel", -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                return TRUE;
            }
            break;
        }
        case WM_CTLCOLOREDIT: {
            HDC hdcEdit = reinterpret_cast<HDC>(wParam);
            SetTextColor(hdcEdit, ctx->palette.text_primary.ToWin32ColorRef());
            SetBkColor(hdcEdit, ctx->palette.surface_elevated.ToWin32ColorRef());
            return reinterpret_cast<LRESULT>(ctx->hEditBrush);
        }
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc{};
            GetClientRect(hwnd, &rc);
            FillRect(hdc, &rc, ctx->hBgBrush);

            uint32_t dpi = GetDpiForWindow(hwnd);
            if (dpi == 0) dpi = 96;

            int pad_x = DesignSystem::ScaleForDpi(24, dpi);
            int prompt_y = DesignSystem::ScaleForDpi(20, dpi);
            int prompt_h = DesignSystem::ScaleForDpi(32, dpi);

            SetBkMode(hdc, TRANSPARENT);
            SelectObject(hdc, ctx->hFontBold);
            SetTextColor(hdc, ctx->palette.text_primary.ToWin32ColorRef());
            RECT prc{pad_x, prompt_y, rc.right - pad_x, prompt_y + prompt_h};
            DrawTextW(hdc, ctx->prompt.c_str(), -1, &prc, DT_LEFT | DT_TOP | DT_SINGLELINE | DT_END_ELLIPSIS);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_COMMAND: {
            int id = LOWORD(wParam);
            if (id == 7002) { // OK
                wchar_t buf[2048]{};
                GetWindowTextW(ctx->hEdit, buf, 2047);
                ctx->result_value = buf;
                ctx->submitted = true;
                DestroyWindow(hwnd);
                return 0;
            } else if (id == 7003) { // Cancel
                ctx->submitted = false;
                DestroyWindow(hwnd);
                return 0;
            }
            break;
        }
        case WM_DESTROY: {
            if (ctx->hFontBody) DeleteObject(ctx->hFontBody);
            if (ctx->hFontBold) DeleteObject(ctx->hFontBold);
            if (ctx->hBgBrush) DeleteObject(ctx->hBgBrush);
            if (ctx->hEditBrush) DeleteObject(ctx->hEditBrush);
            return 0;
        }
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

bool ShowSimpleInputDialogWin32(HWND hwnd_parent, const std::wstring& title, const std::wstring& prompt, const std::wstring& initial_value, std::wstring& out_value) {
    HINSTANCE hInst = GetModuleHandleW(nullptr);
    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(WNDCLASSEXW);
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = SimpleInputDlgProc;
        wc.hInstance = hInst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        HICON hAppIcon = CreateRadiumAppIcon();
        wc.hIcon = hAppIcon ? hAppIcon : LoadIconW(nullptr, IDI_APPLICATION);
        wc.hIconSm = hAppIcon;
        wc.lpszClassName = L"Radium_SimpleInputDialogClass";
        RegisterClassExW(&wc);
        registered = true;
    }

    SimpleInputDialogContext ctx;
    ctx.title = title;
    ctx.prompt = prompt;
    ctx.initial_value = initial_value;
    if (hwnd_parent && IsWindow(hwnd_parent)) {
        auto* owner_ctx = reinterpret_cast<Win32WindowContext*>(GetWindowLongPtrW(hwnd_parent, GWLP_USERDATA));
        if (owner_ctx && owner_ctx->view) ctx.palette = owner_ctx->view->GetPalette();
    }

    UINT dpi = 96;
    if (hwnd_parent && IsWindow(hwnd_parent)) {
        dpi = GetDpiForWindow(hwnd_parent);
    }
    if (dpi == 0) dpi = 96;

    RECT prc{};
    GetWindowRect(hwnd_parent, &prc);
    int dlg_w = DesignSystem::ScaleForDpi(480, dpi);
    int dlg_h = DesignSystem::ScaleForDpi(190, dpi);
    int dlg_x = prc.left + (prc.right - prc.left - dlg_w) / 2;
    int dlg_y = prc.top + (prc.bottom - prc.top - dlg_h) / 2;

    HWND hDlg = CreateWindowExW(
        (hwnd_parent ? 0 : WS_EX_APPWINDOW) | WS_EX_CONTROLPARENT,
        L"Radium_SimpleInputDialogClass",
        title.c_str(),
        WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
        dlg_x, dlg_y, dlg_w, dlg_h,
        hwnd_parent, nullptr, hInst, &ctx);

    if (!hDlg) return false;

    HICON hDlgIcon = CreateRadiumAppIcon();
    if (hDlgIcon) {
        SendMessageW(hDlg, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(hDlgIcon));
        SendMessageW(hDlg, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(hDlgIcon));
    }

    ApplyWindowGlassBackdropWin32(hDlg, ctx.palette, true /* is_transient_dialog */);

    EnableWindow(hwnd_parent, FALSE);
    SetForegroundWindow(hDlg);
    SetFocus(ctx.hEdit);

    MSG msg{};
    while (IsWindow(hDlg) && GetMessageW(&msg, nullptr, 0, 0)) {
        if (msg.message == WM_KEYDOWN) {
            if (msg.wParam == VK_ESCAPE) {
                DestroyWindow(hDlg);
                break;
            } else if (msg.wParam == VK_RETURN) {
                SendMessageW(hDlg, WM_COMMAND, MAKEWPARAM(7002, BN_CLICKED), reinterpret_cast<LPARAM>(ctx.hOkBtn));
                if (!IsWindow(hDlg)) break;
            }
        }
        if (!IsDialogMessageW(hDlg, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    if (msg.message == WM_QUIT) {
        PostQuitMessage(static_cast<int>(msg.wParam));
    }
    if (IsWindow(hDlg)) {
        DestroyWindow(hDlg);
    }

    EnableWindow(hwnd_parent, TRUE);
    SetForegroundWindow(hwnd_parent);
    if (ctx.submitted) {
        out_value = ctx.result_value;
        return true;
    }
    return false;
}

struct DeleteConfirmDialogContext {
    DesktopView* view{nullptr};
    DownloadController* controller{nullptr};
    std::vector<std::string> task_ids;
    std::vector<std::pair<std::string, std::string>> files_info;
    UINT dpi{96};
    HWND hDlg{nullptr};
    HWND owner{nullptr};
    HWND hRemoveBtn{nullptr};
    HWND hPermanentBtn{nullptr};
    HWND hCancelBtn{nullptr};
    HFONT hFontBody{nullptr};
    HFONT hFontBold{nullptr};
    HFONT hFontTitle{nullptr};
    HFONT hFontSmall{nullptr};
    HBRUSH hBgBrush{nullptr};
};

LRESULT CALLBACK DeleteConfirmDlgProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* ctx = reinterpret_cast<DeleteConfirmDialogContext*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        ctx = static_cast<DeleteConfirmDialogContext*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(ctx));
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
    if (!ctx) return DefWindowProcW(hwnd, msg, wParam, lParam);

    switch (msg) {
        case WM_CREATE: {
            ctx->hDlg = hwnd;
            ctx->dpi = GetDpiForWindow(hwnd);
            if (ctx->dpi == 0) ctx->dpi = 96;

            ctx->hFontBody = CreateFontW(-DesignSystem::ScaleForDpi(14, ctx->dpi), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
            ctx->hFontBold = CreateFontW(-DesignSystem::ScaleForDpi(14, ctx->dpi), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
            ctx->hFontTitle = CreateFontW(-DesignSystem::ScaleForDpi(18, ctx->dpi), 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
            ctx->hFontSmall = CreateFontW(-DesignSystem::ScaleForDpi(12, ctx->dpi), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
            ctx->hBgBrush = CreateSolidBrush(ctx->view->GetPalette().app_background.ToWin32ColorRef());

            HINSTANCE hInst = GetModuleHandleW(nullptr);

            int btn_h = DesignSystem::ScaleForDpi(36, ctx->dpi);
            int pad = DesignSystem::ScaleForDpi(18, ctx->dpi);
            int perm_w = DesignSystem::ScaleForDpi(158, ctx->dpi);
            int remove_w = DesignSystem::ScaleForDpi(138, ctx->dpi);
            int cancel_w = DesignSystem::ScaleForDpi(90, ctx->dpi);
            int spacing = DesignSystem::ScaleForDpi(8, ctx->dpi);

            RECT client_rc{};
            GetClientRect(hwnd, &client_rc);
            int btn_y = (client_rc.bottom > 0) ? (client_rc.bottom - btn_h - pad) : DesignSystem::ScaleForDpi(180, ctx->dpi);
            int buttons_w = perm_w + remove_w + cancel_w + spacing * 2;
            int btn_x = std::max(pad, (static_cast<int>(client_rc.right) - buttons_w) / 2);

            // 1. Permanently Delete Button (Coral Red Accent #FF4757)
            ctx->hPermanentBtn = CreateWindowExW(0, L"BUTTON", L"Permanently Delete",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON | BS_OWNERDRAW,
                btn_x, btn_y, perm_w, btn_h, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(6001)), hInst, nullptr);

            // 2. Remove from List Button (keeps output files)
            ctx->hRemoveBtn = CreateWindowExW(0, L"BUTTON", L"Remove from List",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON | BS_OWNERDRAW,
                btn_x + perm_w + spacing, btn_y, remove_w, btn_h, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(6004)), hInst, nullptr);

            // 3. Cancel Button (Safe Default, Initially Focused)
            ctx->hCancelBtn = CreateWindowExW(0, L"BUTTON", L"Cancel",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON | BS_OWNERDRAW,
                btn_x + perm_w + spacing + remove_w + spacing, btn_y, cancel_w, btn_h, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(6003)), hInst, nullptr);

            return 0;
        }
        case WM_CTLCOLORBTN: {
            return reinterpret_cast<LRESULT>(ctx->hBgBrush);
        }
        case WM_SIZE: {
            if (!ctx || !ctx->hPermanentBtn) break;
            RECT rc{};
            GetClientRect(hwnd, &rc);
            (void)rc;
            int client_h = rc.bottom - rc.top;
            uint32_t dpi = ctx->dpi ? ctx->dpi : 96;

            int btn_h = DesignSystem::ScaleForDpi(36, dpi);
            int pad = DesignSystem::ScaleForDpi(18, dpi);
            int spacing = DesignSystem::ScaleForDpi(8, dpi);
            int btn_y = client_h - btn_h - pad;

            int perm_w = DesignSystem::ScaleForDpi(158, dpi);
            int remove_w = DesignSystem::ScaleForDpi(138, dpi);
            int cancel_w = DesignSystem::ScaleForDpi(90, dpi);
            int buttons_w = perm_w + remove_w + cancel_w + spacing * 2;
            int btn_x = std::max(pad, (static_cast<int>(rc.right - rc.left) - buttons_w) / 2);
            SetWindowPos(ctx->hPermanentBtn, nullptr, btn_x, btn_y, perm_w, btn_h, SWP_NOZORDER | SWP_NOACTIVATE);
            SetWindowPos(ctx->hRemoveBtn, nullptr, btn_x + perm_w + spacing, btn_y, remove_w, btn_h, SWP_NOZORDER | SWP_NOACTIVATE);
            SetWindowPos(ctx->hCancelBtn, nullptr, btn_x + perm_w + spacing + remove_w + spacing, btn_y, cancel_w, btn_h, SWP_NOZORDER | SWP_NOACTIVATE);
            InvalidateRect(hwnd, nullptr, TRUE);
            return 0;
        }
        case WM_DRAWITEM: {
            auto* dis = reinterpret_cast<DRAWITEMSTRUCT*>(lParam);
            if (!dis) return FALSE;
            HDC hdc = dis->hDC;
            RECT rc = dis->rcItem;
            bool is_sel = (dis->itemState & ODS_SELECTED) != 0;
            bool is_focused = (dis->itemState & ODS_FOCUS) != 0;
            int r = DesignSystem::ScaleForDpi(6, ctx->dpi);
            FillRect(hdc, &rc, ctx->hBgBrush);

            if (dis->CtlID == 6001) { // Permanently Delete (Coral Red Accent #FF4757)
                const auto& accent = ctx->view->GetPalette().accent_primary;
                ColorRgba bg = is_sel ? accent.Interpolate(ColorRgba{0, 0, 0, 255}, 0.15f) : (is_focused ? accent.Interpolate(ColorRgba{255, 255, 255, 255}, 0.12f) : accent);
                ColorRgba border = is_focused ? accent.Interpolate(ColorRgba{255, 255, 255, 255}, 0.32f) : bg;
                DrawRoundedBoxGdi(hdc, rc, r, bg, border, is_focused ? 1 : 0);
                SelectObject(hdc, ctx->hFontBold);
                SetTextColor(hdc, RGB(255, 255, 255));
                SetBkMode(hdc, TRANSPARENT);
                DrawTextW(hdc, L"Permanently Delete", -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                return TRUE;
            } else if (dis->CtlID == 6003) { // Cancel
                const auto& pal = ctx->view->GetPalette();
                ColorRgba bg = is_sel ? pal.surface_pressed : pal.surface_primary;
                ColorRgba border = is_focused ? pal.border_focus : pal.border_subtle;
                DrawRoundedBoxGdi(hdc, rc, r, bg, border, 1);
                SelectObject(hdc, ctx->hFontBody);
                SetTextColor(hdc, pal.text_primary.ToWin32ColorRef());
                SetBkMode(hdc, TRANSPARENT);
                DrawTextW(hdc, L"Cancel", -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                return TRUE;
            } else if (dis->CtlID == 6004) { // Remove from List
                const auto& pal = ctx->view->GetPalette();
                ColorRgba bg = is_sel ? pal.surface_pressed : pal.surface_primary;
                ColorRgba border = is_focused ? pal.border_focus : pal.border_subtle;
                DrawRoundedBoxGdi(hdc, rc, r, bg, border, 1);
                SelectObject(hdc, ctx->hFontBold);
                SetTextColor(hdc, pal.text_primary.ToWin32ColorRef());
                SetBkMode(hdc, TRANSPARENT);
                DrawTextW(hdc, L"Remove from List", -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                return TRUE;
            }
            break;
        }
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc{};
            GetClientRect(hwnd, &rc);
            FillRect(hdc, &rc, ctx->hBgBrush);

            int pad = DesignSystem::ScaleForDpi(18, ctx->dpi);
            int content_x = pad;
            int content_w = rc.right - rc.left - pad * 2;

            // Title: choose how to remove the selected download(s)
            SetBkMode(hdc, TRANSPARENT);
            SelectObject(hdc, ctx->hFontTitle);
            SetTextColor(hdc, ctx->view->GetPalette().text_primary.ToWin32ColorRef());
            int title_y = pad;
            RECT title_rc{content_x, title_y, content_x + content_w, title_y + DesignSystem::ScaleForDpi(26, ctx->dpi)};
            DrawTextW(hdc, L"Remove Download", -1, &title_rc, DT_LEFT | DT_TOP | DT_SINGLELINE);
            const auto& pal = ctx->view->GetPalette();
            RECT divider{content_x, title_y + DesignSystem::ScaleForDpi(26, ctx->dpi), content_x + content_w,
                         title_y + DesignSystem::ScaleForDpi(27, ctx->dpi)};
            FillRectSolid(hdc, divider, pal.border_subtle);
            RECT accent_divider{divider.left, divider.top, divider.left + DesignSystem::ScaleForDpi(38, ctx->dpi), divider.bottom};
            FillRectSolid(hdc, accent_divider, pal.accent_primary);

            // Subtitle / question with middle truncation
            SelectObject(hdc, ctx->hFontBody);
            SetTextColor(hdc, ctx->view->GetPalette().text_secondary.ToWin32ColorRef());
            std::wstring q_text;
            if (ctx->files_info.size() == 1) {
                std::string fname = ctx->files_info[0].first;
                if (fname.size() > 42) {
                    auto dot = fname.rfind('.');
                    std::string ext = (dot != std::string::npos) ? fname.substr(dot) : "";
                    std::string stem = (dot != std::string::npos) ? fname.substr(0, dot) : fname;
                    if (stem.size() > 28) {
                        stem = stem.substr(0, 20) + "..." + stem.substr(stem.size() - 6);
                    }
                    fname = stem + ext;
                }
                q_text = L"Choose how to remove \u201c" + Utf8ToW(fname) + L"\u201d.";
            } else {
                q_text = L"Choose how to remove " + std::to_wstring(ctx->files_info.size()) + L" selected downloads.";
            }
            int q_y = title_y + DesignSystem::ScaleForDpi(28, ctx->dpi);
            RECT q_rc{content_x, q_y, content_x + content_w, q_y + DesignSystem::ScaleForDpi(22, ctx->dpi)};
            DrawTextW(hdc, q_text.c_str(), -1, &q_rc, DT_LEFT | DT_TOP | DT_SINGLELINE | DT_END_ELLIPSIS);

            // Path & hint
            if (!ctx->files_info.empty()) {
                std::wstring path_str;
                if (ctx->files_info.size() == 1) {
                    path_str = L"Location: " + Utf8ToW(ctx->files_info[0].second) + (ctx->files_info[0].second.empty() || ctx->files_info[0].second.back() == '\\' || ctx->files_info[0].second.back() == '/' ? L"" : L"\\") + Utf8ToW(ctx->files_info[0].first);
                } else {
                    path_str = L"Target Folder: " + Utf8ToW(ctx->files_info[0].second) + L" (" + std::to_wstring(ctx->files_info.size()) + L" items)";
                }
                SelectObject(hdc, ctx->hFontSmall);
                SetTextColor(hdc, pal.text_muted.ToWin32ColorRef());
                int path_y = q_y + DesignSystem::ScaleForDpi(22, ctx->dpi);
                RECT p_rc{content_x, path_y, content_x + content_w, path_y + DesignSystem::ScaleForDpi(20, ctx->dpi)};
                DrawTextW(hdc, path_str.c_str(), -1, &p_rc, DT_LEFT | DT_TOP | DT_SINGLELINE | DT_PATH_ELLIPSIS);
            }

            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_COMMAND: {
            int id = LOWORD(wParam);
            if (id == 6001) { // Permanently Delete
                auto res = ctx->view->ActionDeleteSelectedWithFile();
                if (!res.ok()) {
                    std::string err = res.error.has_value() ? res.error->message : "Unknown error";
                    MessageBoxW(hwnd, Utf8ToW("Deletion failed: " + err).c_str(),
                        L"Error \u2014 Radium", MB_ICONERROR | MB_OK);
                }
                if (ctx->owner && IsWindow(ctx->owner)) {
                    EnableWindow(ctx->owner, TRUE);
                    SetActiveWindow(ctx->owner);
                    SetForegroundWindow(ctx->owner);
                }
                DestroyWindow(hwnd);
                return 0;
            } else if (id == 6003) { // Cancel
                if (ctx->owner && IsWindow(ctx->owner)) {
                    EnableWindow(ctx->owner, TRUE);
                    SetActiveWindow(ctx->owner);
                    SetForegroundWindow(ctx->owner);
                }
                DestroyWindow(hwnd);
                return 0;
            } else if (id == 6004) { // Remove from List
                auto res = ctx->view->ActionRemoveSelectedFromList();
                if (!res.ok()) {
                    std::string err = res.error.has_value() ? res.error->message : "Unknown error";
                    MessageBoxW(hwnd, Utf8ToW("Remove failed: " + err).c_str(), L"Error \u2014 Radium", MB_ICONERROR | MB_OK);
                }
                if (ctx->owner && IsWindow(ctx->owner)) {
                    EnableWindow(ctx->owner, TRUE);
                    SetActiveWindow(ctx->owner);
                    SetForegroundWindow(ctx->owner);
                }
                DestroyWindow(hwnd);
                return 0;
            }
            break;
        }
        case WM_DESTROY: {
            if (ctx->hFontBody) DeleteObject(ctx->hFontBody);
            if (ctx->hFontBold) DeleteObject(ctx->hFontBold);
            if (ctx->hFontTitle) DeleteObject(ctx->hFontTitle);
            if (ctx->hFontSmall) DeleteObject(ctx->hFontSmall);
            if (ctx->hBgBrush) DeleteObject(ctx->hBgBrush);
            return 0;
        }
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void ShowDeleteConfirmationDialogWin32(HWND hwnd_parent, DesktopView& view, DownloadController& controller) {
    auto checked = view.GetCheckedTaskIds();
    std::vector<std::string> ids;
    if (!checked.empty()) {
        ids.assign(checked.begin(), checked.end());
    } else if (!view.GetSelectedTaskId().empty()) {
        ids.push_back(view.GetSelectedTaskId());
    }
    if (ids.empty()) return;

    HINSTANCE hInst = GetModuleHandleW(nullptr);
    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(WNDCLASSEXW);
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = DeleteConfirmDlgProc;
        wc.hInstance = hInst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        HICON hAppIcon = CreateRadiumAppIcon();
        wc.hIcon = hAppIcon ? hAppIcon : LoadIconW(nullptr, IDI_APPLICATION);
        wc.hIconSm = hAppIcon;
        wc.lpszClassName = L"Radium_DeleteConfirmDlgClass";
        RegisterClassExW(&wc);
        registered = true;
    }

    DeleteConfirmDialogContext ctx;
    ctx.owner = hwnd_parent;
    ctx.view = &view;
    ctx.controller = &controller;
    ctx.task_ids = ids;
    for (const auto& tid : ids) {
        auto t = controller.GetTask(tid);
        if (t.has_value()) {
            ctx.files_info.push_back({t->file_name, t->save_dir});
        }
    }

    UINT dpi = GetDpiForWindow(hwnd_parent);
    if (dpi == 0) dpi = 96;
    ctx.dpi = dpi;
    int dlg_w = DesignSystem::ScaleForDpi(500, dpi);
    int dlg_h = DesignSystem::ScaleForDpi(220, dpi);

    RECT work_rc{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work_rc, 0);
    int screen_w = work_rc.right - work_rc.left;
    int screen_h = work_rc.bottom - work_rc.top;
    if (screen_w <= 0) screen_w = GetSystemMetrics(SM_CXSCREEN);
    if (screen_h <= 0) screen_h = GetSystemMetrics(SM_CYSCREEN);

    RECT prc{};
    bool parent_is_interactive = (hwnd_parent && IsWindow(hwnd_parent) && IsWindowVisible(hwnd_parent) && !IsIconic(hwnd_parent));
    if (parent_is_interactive) {
        GetWindowRect(hwnd_parent, &prc);
    }
    int dlg_x = 0;
    int dlg_y = 0;
    if (!parent_is_interactive || prc.left < -10000 || prc.top < -10000 ||
        (prc.right - prc.left) < 200 || (prc.bottom - prc.top) < 200) {
        dlg_x = work_rc.left + (screen_w - dlg_w) / 2;
        dlg_y = work_rc.top + (screen_h - dlg_h) / 2;
    } else {
        dlg_x = prc.left + (prc.right - prc.left - dlg_w) / 2;
        dlg_y = prc.top + (prc.bottom - prc.top - dlg_h) / 2;
    }
    if (dlg_x < work_rc.left) dlg_x = work_rc.left + 20;
    if (dlg_y < work_rc.top) dlg_y = work_rc.top + 20;

    HWND owner_hwnd = parent_is_interactive ? hwnd_parent : nullptr;
    DWORD ex_style = (owner_hwnd ? 0 : WS_EX_APPWINDOW) | WS_EX_CONTROLPARENT;

    HWND hDlg = CreateWindowExW(
        ex_style,
        L"Radium_DeleteConfirmDlgClass",
        L"Remove Download \u2014 Radium",
        WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
        dlg_x, dlg_y, dlg_w, dlg_h,
        owner_hwnd, nullptr, hInst, &ctx);

    if (!hDlg) return;

    HICON hDlgIcon = CreateRadiumAppIcon();
    if (hDlgIcon) {
        SendMessageW(hDlg, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(hDlgIcon));
        SendMessageW(hDlg, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(hDlgIcon));
    }

    ApplyWindowGlassBackdropWin32(hDlg, ctx.view->GetPalette(), true /* is_transient_dialog */);

    if (owner_hwnd && IsWindow(owner_hwnd)) {
        EnableWindow(owner_hwnd, FALSE);
    }
    SetWindowPos(hDlg, HWND_TOP, dlg_x, dlg_y, dlg_w, dlg_h, SWP_SHOWWINDOW);
    ShowWindow(hDlg, SW_SHOWNORMAL);
    BringWindowToTop(hDlg);
    SetForegroundWindow(hDlg);
    SetActiveWindow(hDlg);
    SetFocus(ctx.hCancelBtn); // Safe default focus

    MSG msg{};
    while (IsWindow(hDlg) && GetMessageW(&msg, nullptr, 0, 0)) {
        if (msg.message == WM_KEYDOWN) {
            if (msg.wParam == VK_ESCAPE) {
                DestroyWindow(hDlg);
                break;
            } else if (msg.wParam == VK_RETURN) {
                HWND focused = GetFocus();
                if (focused == ctx.hPermanentBtn) {
                    SendMessageW(hDlg, WM_COMMAND, MAKEWPARAM(6001, BN_CLICKED), reinterpret_cast<LPARAM>(ctx.hPermanentBtn));
                } else if (focused == ctx.hRemoveBtn) {
                    SendMessageW(hDlg, WM_COMMAND, MAKEWPARAM(6004, BN_CLICKED), reinterpret_cast<LPARAM>(ctx.hRemoveBtn));
                } else {
                    // Default enter action: Safe option (Cancel)
                    DestroyWindow(hDlg);
                }
                if (!IsWindow(hDlg)) break;
            }
        }
        if (!IsDialogMessageW(hDlg, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    if (msg.message == WM_QUIT) {
        PostQuitMessage(static_cast<int>(msg.wParam));
    }
    if (IsWindow(hDlg)) {
        DestroyWindow(hDlg);
    }

    if (owner_hwnd && IsWindow(owner_hwnd)) {
        EnableWindow(owner_hwnd, TRUE);
        SetForegroundWindow(owner_hwnd);
        InvalidateRect(owner_hwnd, nullptr, TRUE);
    }
}


} // namespace radium::ui
#endif
