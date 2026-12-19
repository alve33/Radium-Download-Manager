// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — 10 Curated Theme Presets & WCAG Contrast Helper (Windows-only C++20)
// Matches MDM's 10+ theme richness (Classic, High Contrast, Metro, Fluent Slate, Emerald, Aero, Nord, Solarized, Light, Dark).
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string_view>

namespace radium::ui::themes {

struct Rgb {
    uint8_t r{0}, g{0}, b{0};
    constexpr uint32_t ToColorRef() const noexcept {
        return static_cast<uint32_t>(r) |
               (static_cast<uint32_t>(g) << 8) |
               (static_cast<uint32_t>(b) << 16);
    }
};

struct ThemePreset {
    const char* id;
    const char* display_name;
    bool is_dark;
    Rgb window_bg;
    Rgb surface_bg;
    Rgb border;
    Rgb text_primary;
    Rgb text_muted;
    Rgb accent;
    Rgb success;
    Rgb warning;
    Rgb danger;
};

inline constexpr std::array<ThemePreset, 10> kThemePresets{{
    {"dark",          "Radium Dark",   true,  {18, 20, 26},   {26, 29, 38},   {46, 52, 66},   {236, 240, 248}, {150, 160, 178}, {88, 166, 255},  {63, 185, 80},  {210, 153, 34}, {248, 81, 73}},
    {"light",         "Radium Light",  false, {245, 247, 250},{255, 255, 255},{214, 220, 230},{24, 28, 36},    {98, 108, 124},  {9, 105, 218},   {26, 127, 55},  {154, 103, 0},  {207, 34, 46}},
    {"classic",       "Classic Win32", false, {240, 240, 240},{255, 255, 255},{160, 160, 160},{0, 0, 0},       {80, 80, 80},    {0, 102, 204},   {0, 128, 0},    {184, 134, 11}, {192, 0, 0}},
    {"high_contrast", "High Contrast", true,  {0, 0, 0},      {12, 12, 12},   {255, 255, 255},{255, 255, 255}, {255, 255, 0},   {0, 255, 255},   {0, 255, 0},    {255, 255, 0},  {255, 80, 80}},
    {"metro",         "Metro Blue",    false, {243, 243, 243},{255, 255, 255},{204, 204, 204},{17, 17, 17},    {102, 102, 102}, {0, 120, 215},   {16, 124, 16},  {202, 80, 16},  {232, 17, 35}},
    {"fluent_slate",  "Fluent Slate",  true,  {22, 25, 31},   {32, 36, 44},   {58, 65, 79},   {232, 237, 245}, {154, 165, 184}, {96, 205, 255},  {108, 203, 95}, {252, 225, 0},  {255, 153, 164}},
    {"emerald",       "Emerald",       true,  {13, 24, 21},   {20, 36, 31},   {42, 74, 64},   {226, 245, 239}, {138, 178, 165}, {16, 185, 129},  {52, 211, 153}, {251, 191, 36}, {248, 113, 113}},
    {"aero",          "Aero Glass",    false, {230, 239, 249},{248, 252, 255},{169, 196, 226},{18, 34, 54},    {74, 102, 134},  {41, 121, 209},  {34, 139, 87},  {205, 127, 0},  {200, 40, 40}},
    {"nord",          "Nord",          true,  {46, 52, 64},   {59, 66, 82},   {76, 86, 106},  {236, 239, 244}, {180, 190, 206}, {136, 192, 208}, {163, 190, 140},{235, 203, 139},{191, 97, 106}},
    {"solarized",     "Solarized Dark",true,  {0, 43, 54},    {7, 54, 66},    {88, 110, 117}, {238, 232, 213}, {147, 161, 161}, {38, 139, 210},  {133, 153, 0},  {181, 137, 0},  {220, 50, 47}},
}};

inline const ThemePreset& FindThemeById(std::string_view id) noexcept {
    for (const auto& t : kThemePresets) {
        if (id == t.id) return t;
    }
    return kThemePresets[0];
}

inline double RelativeLuminance(Rgb c) noexcept {
    auto ch = [](uint8_t v) {
        const double s = static_cast<double>(v) / 255.0;
        return (s <= 0.03928) ? (s / 12.92) : std::pow((s + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * ch(c.r) + 0.7152 * ch(c.g) + 0.0722 * ch(c.b);
}

inline double ContrastRatio(Rgb a, Rgb b) noexcept {
    const double la = RelativeLuminance(a);
    const double lb = RelativeLuminance(b);
    const double hi = std::max(la, lb);
    const double lo = std::min(la, lb);
    return (hi + 0.05) / (lo + 0.05);
}

} // namespace radium::ui::themes
