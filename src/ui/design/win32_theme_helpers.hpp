// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

#include "common/types.hpp"
#include "ui/design/theme_presets.hpp"
#include "ui/design_system.hpp"

#ifdef _WIN32
#include <windows.h>
#endif

namespace radium::ui {

#ifdef _WIN32
std::wstring Utf8ToW(std::string_view sv);
std::string WToUtf8(std::wstring_view wv);
std::string DestinationFolderForDisplay(std::string_view file_path);
bool IsWindowsAppThemeLight();
DWORD GetWindowsBuildNumber();
bool IsWindows11OrGreater();
void ApplyWin32AppDarkModePreference(bool use_dark);
bool ApplyDwmDarkModeAttribute(HWND hwnd, bool use_dark);
void ApplyNativeEditTheme(HWND hwnd, bool use_dark);
void ApplyNativeWindowTheme(HWND hwnd, const ThemePalette& palette);
void ApplyThemePresetById(HWND hwnd, std::string_view preset_id);
ThemePalette BuildPaletteFromThemePreset(std::string_view preset_id);
Result<ThemePalette> LoadThemePaletteFromJson(const std::filesystem::path& json_path);
#else
bool IsWindowsAppThemeLight();
#endif

std::string ToLower(std::string_view sv);
inline std::string ToLowerStr(std::string_view sv) { return ToLower(sv); }
std::string FormatTimestampUtc(int64_t epoch_ms);
std::string StripLeadingOrphanCombiningMarks(std::string_view utf8);
std::string FormatConflictPolicyLabel(ConflictPolicy p);

} // namespace radium::ui
