// SPDX-License-Identifier: Apache-2.0
#include "ui/design/win32_theme_helpers.hpp"
#include "ui/localization.hpp"
#include "common/path_sanitizer.hpp"

#include <cctype>
#include <ctime>
#include <iomanip>
#include <iterator>
#include <sstream>

#ifdef _WIN32
#include <dwmapi.h>
#endif

namespace radium::ui {

#ifdef _WIN32
std::wstring Utf8ToW(std::string_view sv) {
    if (sv.empty()) return {};
    int len = MultiByteToWideChar(CP_UTF8, 0, sv.data(), static_cast<int>(sv.size()), nullptr, 0);
    if (len <= 0) return {};
    std::wstring out(static_cast<size_t>(len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, sv.data(), static_cast<int>(sv.size()), out.data(), len);
    return out;
}

std::string WToUtf8(std::wstring_view wv) {
    if (wv.empty()) return {};
    int len = WideCharToMultiByte(CP_UTF8, 0, wv.data(), static_cast<int>(wv.size()), nullptr, 0, nullptr, nullptr);
    if (len <= 0) return {};
    std::string out(static_cast<size_t>(len), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wv.data(), static_cast<int>(wv.size()), out.data(), len, nullptr, nullptr);
    return out;
}

std::string DestinationFolderForDisplay(std::string_view file_path) {
    const auto path = PathSanitizer::Utf8ToPath(file_path);
    const auto folder = path.parent_path();
    return folder.empty() ? std::string(file_path) : PathSanitizer::PathToUtf8(folder);
}

bool IsWindowsAppThemeLight() {
    HKEY key = nullptr;
    DWORD value = 0;
    DWORD size = sizeof(value);
    DWORD type = 0;
    const LONG opened = RegOpenKeyExW(HKEY_CURRENT_USER,
        L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", 0, KEY_QUERY_VALUE, &key);
    if (opened != ERROR_SUCCESS) return false;
    const LONG queried = RegQueryValueExW(key, L"AppsUseLightTheme", nullptr, &type,
        reinterpret_cast<BYTE*>(&value), &size);
    RegCloseKey(key);
    return queried == ERROR_SUCCESS && type == REG_DWORD && value != 0;
}

HMODULE GetUxThemeModule() {
    static HMODULE module = LoadLibraryW(L"uxtheme.dll");
    return module;
}

using SetPreferredAppModeFn = int(WINAPI*)(int mode);
using AllowDarkModeForWindowFn = BOOL(WINAPI*)(HWND hwnd, BOOL allow);

SetPreferredAppModeFn GetSetPreferredAppModeFn() {
    static auto fn = reinterpret_cast<SetPreferredAppModeFn>(
        GetProcAddress(GetUxThemeModule(), MAKEINTRESOURCEA(135)));
    return fn;
}

AllowDarkModeForWindowFn GetAllowDarkModeForWindowFn() {
    static auto fn = reinterpret_cast<AllowDarkModeForWindowFn>(
        GetProcAddress(GetUxThemeModule(), MAKEINTRESOURCEA(133)));
    return fn;
}

void ApplyNativeEditTheme(HWND hwnd, bool use_dark) {
    (void)use_dark;
    using SetWindowThemeFn = HRESULT(WINAPI*)(HWND, LPCWSTR, LPCWSTR);
    static auto set_window_theme = reinterpret_cast<SetWindowThemeFn>(
        GetProcAddress(GetUxThemeModule(), "SetWindowTheme"));
    if (set_window_theme) {
        set_window_theme(hwnd, L"", L"");
    }
    InvalidateRect(hwnd, nullptr, TRUE);
    UpdateWindow(hwnd);
}

void SetWindowRightToLeft(HWND hwnd, bool /*right_to_left*/) {
    SetProcessDefaultLayout(0);
    if (!hwnd || !IsWindow(hwnd)) return;
    LONG_PTR ex_style = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    const LONG_PTR rtl_flags = static_cast<LONG_PTR>(WS_EX_LAYOUTRTL) |
                               static_cast<LONG_PTR>(WS_EX_RTLREADING) |
                               static_cast<LONG_PTR>(WS_EX_RIGHT);
    if (ex_style & rtl_flags) {
        SetWindowLongPtrW(hwnd, GWL_EXSTYLE, ex_style & ~rtl_flags);
        SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
            SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    }
}

BOOL CALLBACK ApplyChildRightToLeft(HWND child, LPARAM rtl_param) {
    SetWindowRightToLeft(child, rtl_param != FALSE);
    return TRUE;
}

void ApplyWin32DarkModePreference(HWND hwnd, bool use_dark) {
    if (auto set_app_mode = GetSetPreferredAppModeFn()) {
        // PreferredAppMode: ForceDark = 2, ForceLight = 3. Radium paints its
        // own surfaces, while this keeps native child controls in that mode.
        set_app_mode(use_dark ? 2 : 3);
    }
    if (auto allow_window_dark = GetAllowDarkModeForWindowFn()) {
        allow_window_dark(hwnd, use_dark ? TRUE : FALSE);
    }
}

BOOL CALLBACK ApplyChildDarkModePreference(HWND child, LPARAM use_dark_param) {
    const bool use_dark = use_dark_param != FALSE;
    if (auto allow_window_dark = GetAllowDarkModeForWindowFn()) {
        allow_window_dark(child, use_dark ? TRUE : FALSE);
    }
    wchar_t class_name[32]{};
    if (GetClassNameW(child, class_name, static_cast<int>(std::size(class_name))) > 0 &&
        _wcsicmp(class_name, L"Edit") == 0) {
        ApplyNativeEditTheme(child, use_dark);
    }
    return TRUE;
}

void ApplyNativeWindowTheme(HWND hwnd, const ThemePalette& palette) {
    BOOL use_dark = palette.mode != ThemeMode::kLight;
    const bool right_to_left = GetLocalizationManager().IsRightToLeft();
    SetWindowRightToLeft(hwnd, right_to_left);
    EnumChildWindows(hwnd, ApplyChildRightToLeft, right_to_left ? TRUE : FALSE);
    ApplyWin32DarkModePreference(hwnd, use_dark != FALSE);
    EnumChildWindows(hwnd, ApplyChildDarkModePreference, static_cast<LPARAM>(use_dark));
    DwmSetWindowAttribute(hwnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &use_dark, sizeof(use_dark));
    COLORREF caption = palette.app_background.ToWin32ColorRef();
    DwmSetWindowAttribute(hwnd, 35 /* DWMWA_CAPTION_COLOR */, &caption, sizeof(caption));
    COLORREF text = palette.text_primary.ToWin32ColorRef();
    DwmSetWindowAttribute(hwnd, 36 /* DWMWA_TEXT_COLOR */, &text, sizeof(text));
    RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
}

#else
bool IsWindowsAppThemeLight() { return false; }
#endif

std::string ToLower(std::string_view sv) {
    std::string s(sv);
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string FormatTimestampUtc(int64_t epoch_ms) {
    if (epoch_ms <= 0) return "—";
    std::time_t tt = static_cast<std::time_t>(epoch_ms / 1000);
    std::tm tm_buf{};
#ifdef _WIN32
    localtime_s(&tm_buf, &tt);
#else
    localtime_r(&tt, &tm_buf);
#endif
    std::ostringstream oss;
    oss << std::put_time(&tm_buf, "%b %d, %I:%M %p");
    std::string out = oss.str();
    // Strip leading zero on hour ("Nov 14, 01:52 PM" -> "Nov 14, 1:52 PM")
    auto comma_pos = out.find(", 0");
    if (comma_pos != std::string::npos) {
        out.erase(comma_pos + 2, 1);
    }
    return out;
}

std::string StripLeadingOrphanCombiningMarks(std::string_view utf8) {
#ifdef _WIN32
    if (utf8.empty()) return std::string(utf8);
    int wlen = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (wlen <= 0) return std::string(utf8);
    std::wstring w(static_cast<size_t>(wlen), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), w.data(), wlen);
    size_t pos = 0;
    while (pos < w.size()) {
        wchar_t ch = w[pos];
        if (ch == 0xFEFF || (ch >= 0x200B && ch <= 0x200F) ||
            (ch >= 0x202A && ch <= 0x202E) || (ch >= 0x2066 && ch <= 0x2069)) {
            ++pos;
            continue;
        }
        WORD c3 = 0;
        if (GetStringTypeW(CT_CTYPE3, &ch, 1, &c3) &&
            (c3 & (C3_NONSPACING | C3_DIACRITIC | C3_VOWELMARK)) != 0) {
            ++pos;
            continue;
        }
        break;
    }
    if (pos == 0) return std::string(utf8);
    std::wstring trimmed = w.substr(pos);
    if (trimmed.empty()) return std::string(utf8);
    int ulen = WideCharToMultiByte(CP_UTF8, 0, trimmed.data(), static_cast<int>(trimmed.size()), nullptr, 0, nullptr, nullptr);
    if (ulen <= 0) return std::string(utf8);
    std::string res(static_cast<size_t>(ulen), '\0');
    WideCharToMultiByte(CP_UTF8, 0, trimmed.data(), static_cast<int>(trimmed.size()), res.data(), ulen, nullptr, nullptr);
    return res;
#else
    return std::string(utf8);
#endif
}

std::string FormatConflictPolicyLabel(ConflictPolicy p) {
    switch (p) {
        case ConflictPolicy::kPrompt:      return "Ask When File Exists";
        case ConflictPolicy::kAutoRename:   return "Auto-Rename (file (1).ext)";
        case ConflictPolicy::kOverwrite:    return "Overwrite Existing File";
        case ConflictPolicy::kFailIfExists: return "Skip / Fail if File Exists";
    }
    return "Auto-Rename (file (1).ext)";
}

} // namespace radium::ui
