// SPDX-License-Identifier: Apache-2.0
#include "ui/design/win32_theme_helpers.hpp"
#include "ui/design/theme_presets.hpp"
#include "ui/localization.hpp"
#include "common/json_mini.hpp"
#include "common/path_sanitizer.hpp"

#include <cctype>
#include <ctime>
#include <fstream>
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

DWORD GetWindowsBuildNumber() {
    static const DWORD build = []() -> DWORD {
        using RtlGetVersionFn = LONG(WINAPI*)(OSVERSIONINFOW*);
        HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
        if (ntdll) {
            auto rtl_get_version = reinterpret_cast<RtlGetVersionFn>(
                GetProcAddress(ntdll, "RtlGetVersion"));
            if (rtl_get_version) {
                OSVERSIONINFOW ovi{};
                ovi.dwOSVersionInfoSize = sizeof(ovi);
                if (rtl_get_version(&ovi) == 0) {
                    return ovi.dwBuildNumber;
                }
            }
        }
        return 0;
    }();
    return build;
}

bool IsWindows11OrGreater() {
    return GetWindowsBuildNumber() >= 22000;
}

using SetPreferredAppModeFn = int(WINAPI*)(int mode);
using AllowDarkModeForWindowFn = BOOL(WINAPI*)(HWND hwnd, BOOL allow);
using FlushMenuThemesFn = void(WINAPI*)();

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

void FlushWin32MenuThemes() {
    static auto fn = reinterpret_cast<FlushMenuThemesFn>(
        GetProcAddress(GetUxThemeModule(), MAKEINTRESOURCEA(136)));
    if (fn) {
        fn();
    }
}

void ApplyWin32AppDarkModePreference(bool use_dark) {
    const DWORD build = GetWindowsBuildNumber();
    if (build != 0 && build < 17763) {
        return;
    }
    if (auto set_app_mode = GetSetPreferredAppModeFn()) {
        if (build >= 18362 || build == 0) {
            // Windows 10 1903+ (Build 18362+): SetPreferredAppMode(ForceDark = 2, ForceLight = 3).
            set_app_mode(use_dark ? 2 : 3);
        } else {
            // Windows 10 1809 (Build 17763): ordinal 135 is AllowDarkModeForApp(BOOL).
            set_app_mode(use_dark ? 1 : 0);
        }
    }
}

bool ApplyDwmDarkModeAttribute(HWND hwnd, bool use_dark) {
    if (!hwnd || !IsWindow(hwnd)) return false;
    BOOL dark = use_dark ? TRUE : FALSE;
    // DWMWA_USE_IMMERSIVE_DARK_MODE is 20 on Windows 10 20H1 (Build 18985+) and Windows 11,
    // and was 19 on Windows 10 1809-1909 (Builds 17763-18363).
    HRESULT hr = DwmSetWindowAttribute(hwnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof(dark));
    if (FAILED(hr)) {
        hr = DwmSetWindowAttribute(hwnd, 19 /* DWMWA_USE_IMMERSIVE_DARK_MODE (pre-20H1) */, &dark, sizeof(dark));
    }
    return SUCCEEDED(hr);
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

void SetWindowRightToLeft(HWND hwnd, bool right_to_left) {
    SetProcessDefaultLayout(right_to_left ? LAYOUT_RTL : 0);
    if (!hwnd || !IsWindow(hwnd)) return;
    LONG_PTR ex_style = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    const LONG_PTR rtl_flags = static_cast<LONG_PTR>(WS_EX_LAYOUTRTL) |
                               static_cast<LONG_PTR>(WS_EX_RTLREADING) |
                               static_cast<LONG_PTR>(WS_EX_RIGHT);
    const LONG_PTR new_style = right_to_left ? (ex_style | rtl_flags) : (ex_style & ~rtl_flags);
    if (new_style != ex_style) {
        SetWindowLongPtrW(hwnd, GWL_EXSTYLE, new_style);
        SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
            SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    }
}

BOOL CALLBACK ApplyChildRightToLeft(HWND child, LPARAM rtl_param) {
    SetWindowRightToLeft(child, rtl_param != FALSE);
    return TRUE;
}

void ApplyWin32DarkModePreference(HWND hwnd, bool use_dark) {
    ApplyWin32AppDarkModePreference(use_dark);
    if (auto allow_window_dark = GetAllowDarkModeForWindowFn()) {
        allow_window_dark(hwnd, use_dark ? TRUE : FALSE);
    }
    FlushWin32MenuThemes();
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

void ForceWin10TitleBarRedraw(HWND hwnd) {
    // Windows 10 DWM does not always repaint the non-client caption bar immediately
    // after DWMWA_USE_IMMERSIVE_DARK_MODE changes on an existing window.
    SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
        SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    if (IsWindowVisible(hwnd)) {
        const bool is_active = (GetForegroundWindow() == hwnd);
        SendMessageW(hwnd, WM_NCACTIVATE, is_active ? FALSE : TRUE, 0);
        SendMessageW(hwnd, WM_NCACTIVATE, is_active ? TRUE : FALSE, 0);
    }
}

void ApplyNativeWindowTheme(HWND hwnd, const ThemePalette& palette) {
    if (!hwnd || !IsWindow(hwnd)) return;
    const bool use_dark = palette.mode != ThemeMode::kLight;
    const bool right_to_left = GetLocalizationManager().IsRightToLeft();
    SetWindowRightToLeft(hwnd, right_to_left);
    EnumChildWindows(hwnd, ApplyChildRightToLeft, right_to_left ? TRUE : FALSE);
    ApplyWin32DarkModePreference(hwnd, use_dark);
    EnumChildWindows(hwnd, ApplyChildDarkModePreference, static_cast<LPARAM>(use_dark ? TRUE : FALSE));
    ApplyDwmDarkModeAttribute(hwnd, use_dark);
    if (IsWindows11OrGreater()) {
        DWORD corner_pref = 2; // DWMWCP_ROUND
        DwmSetWindowAttribute(hwnd, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &corner_pref, sizeof(corner_pref));
        DWORD backdrop = 2; // DWMSBT_MAINWINDOW (Mica)
        if (FAILED(DwmSetWindowAttribute(hwnd, 38 /* DWMWA_SYSTEMBACKDROP_TYPE */, &backdrop, sizeof(backdrop)))) {
            BOOL mica_legacy = TRUE;
            DwmSetWindowAttribute(hwnd, 1029 /* DWMWA_MICA_EFFECT */, &mica_legacy, sizeof(mica_legacy));
        }
        COLORREF caption = palette.app_background.ToWin32ColorRef();
        DwmSetWindowAttribute(hwnd, 35 /* DWMWA_CAPTION_COLOR */, &caption, sizeof(caption));
        COLORREF text = palette.text_primary.ToWin32ColorRef();
        DwmSetWindowAttribute(hwnd, 36 /* DWMWA_TEXT_COLOR */, &text, sizeof(text));
    }
    RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_FRAME);
    if (!IsWindows11OrGreater()) {
        ForceWin10TitleBarRedraw(hwnd);
    }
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

ThemePalette BuildPaletteFromThemePreset(std::string_view preset_id) {
    const auto& p = themes::FindThemeById(preset_id);
    ThemePalette pal = p.is_dark ? DesignSystem::GetRedesignPalette() : DesignSystem::GetLightPalette();
    pal.mode = p.is_dark ? ThemeMode::kDark : ThemeMode::kLight;
    auto to_c = [](themes::Rgb c, uint8_t a = 255) -> ColorRgba {
        return ColorRgba{c.r, c.g, c.b, a};
    };
    pal.app_background   = to_c(p.window_bg);
    pal.surface_primary  = to_c(p.surface_bg);
    pal.surface_elevated = to_c(p.surface_bg);
    pal.surface_hover    = ColorRgba{
        static_cast<uint8_t>(std::min(255, int(p.surface_bg.r) + (p.is_dark ? 14 : -10) < 0 ? 0 : std::min(255, int(p.surface_bg.r) + (p.is_dark ? 14 : -10)))),
        static_cast<uint8_t>(std::min(255, int(p.surface_bg.g) + (p.is_dark ? 14 : -10) < 0 ? 0 : std::min(255, int(p.surface_bg.g) + (p.is_dark ? 14 : -10)))),
        static_cast<uint8_t>(std::min(255, int(p.surface_bg.b) + (p.is_dark ? 14 : -10) < 0 ? 0 : std::min(255, int(p.surface_bg.b) + (p.is_dark ? 14 : -10)))),
        255};
    pal.surface_selected = ColorRgba{p.accent.r, p.accent.g, p.accent.b, static_cast<uint8_t>(p.is_dark ? 52 : 36)};
    pal.border_subtle    = to_c(p.border);
    pal.border_focus     = to_c(p.accent);
    pal.text_primary     = to_c(p.text_primary);
    pal.text_muted       = to_c(p.text_muted);
    pal.text_secondary   = (themes::ContrastRatio(p.text_muted, p.surface_bg) >= 4.5)
                               ? to_c(p.text_muted)
                               : to_c(p.text_primary);
    pal.accent_primary   = to_c(p.accent);
    pal.accent_hover     = ColorRgba{
        static_cast<uint8_t>(std::min(255, int(p.accent.r) + 18)),
        static_cast<uint8_t>(std::min(255, int(p.accent.g) + 18)),
        static_cast<uint8_t>(std::min(255, int(p.accent.b) + 18)),
        255};
    pal.status_success   = to_c(p.success);
    pal.status_warning   = to_c(p.warning);
    pal.status_danger    = to_c(p.danger);
    pal.progress_track   = to_c(p.border);
    return pal;
}

#ifdef _WIN32
void ApplyThemePresetById(HWND hwnd, std::string_view preset_id) {
    const auto& preset = themes::FindThemeById(preset_id);
    ApplyWin32AppDarkModePreference(preset.is_dark);
    if (hwnd) {
        ApplyDwmDarkModeAttribute(hwnd, preset.is_dark);
        if (IsWindows11OrGreater()) {
            COLORREF caption = static_cast<COLORREF>(preset.window_bg.ToColorRef());
            DwmSetWindowAttribute(hwnd, 35 /* DWMWA_CAPTION_COLOR */, &caption, sizeof(caption));
            COLORREF text = static_cast<COLORREF>(preset.text_primary.ToColorRef());
            DwmSetWindowAttribute(hwnd, 36 /* DWMWA_TEXT_COLOR */, &text, sizeof(text));
        }
        InvalidateRect(hwnd, nullptr, TRUE);
    }
}

namespace {
bool ParseHexColorRgba(std::string_view raw, ColorRgba& out) {
    if (raw.size() == 7 && raw[0] == '#') raw.remove_prefix(1);
    if (raw.size() != 6) return false;
    auto hex_val = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
        if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
        return -1;
    };
    int v[6];
    for (int i = 0; i < 6; ++i) {
        v[i] = hex_val(raw[i]);
        if (v[i] < 0) return false;
    }
    out = ColorRgba{
        static_cast<uint8_t>((v[0] << 4) | v[1]),
        static_cast<uint8_t>((v[2] << 4) | v[3]),
        static_cast<uint8_t>((v[4] << 4) | v[5]),
        255};
    return true;
}
} // namespace

Result<ThemePalette> LoadThemePaletteFromJson(const std::filesystem::path& json_path) {
    std::ifstream ifs(json_path);
    if (!ifs) {
        return Result<ThemePalette>::Err("ERR_THEME_OPEN", "Could not open theme JSON file.");
    }
    std::ostringstream oss;
    oss << ifs.rdbuf();
    json::Value val;
    try {
        val = json::Parse(oss.str());
    } catch (const std::exception& e) {
        return Result<ThemePalette>::Err("ERR_THEME_PARSE", std::string("Invalid theme JSON: ") + e.what());
    }
    if (!val.is_object()) {
        return Result<ThemePalette>::Err("ERR_THEME_PARSE", "Theme JSON root must be an object.");
    }
    const bool is_dark = val["isDark"].as_bool(true);
    ThemePalette pal = BuildPaletteFromThemePreset(is_dark ? "dark" : "light");
    auto apply_hex = [&](const char* key, ColorRgba& dst) {
        if (val.contains(key) && val[key].is_string()) {
            ColorRgba parsed{};
            if (ParseHexColorRgba(val[key].as_string(), parsed)) dst = parsed;
        }
    };
    apply_hex("windowBg", pal.app_background);
    apply_hex("surfaceBg", pal.surface_primary);
    apply_hex("surfaceBg", pal.surface_elevated);
    apply_hex("border", pal.border_subtle);
    apply_hex("textPrimary", pal.text_primary);
    apply_hex("textMuted", pal.text_muted);
    apply_hex("accent", pal.accent_primary);
    apply_hex("accent", pal.border_focus);
    return Result<ThemePalette>::Ok(std::move(pal));
}
#endif

} // namespace radium::ui
