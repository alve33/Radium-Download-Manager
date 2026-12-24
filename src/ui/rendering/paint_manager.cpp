// SPDX-License-Identifier: Apache-2.0
#ifdef _WIN32
#include "ui/win32_main_window.hpp"
#include "ui/design/win32_theme_helpers.hpp"
#include "ui/localization.hpp"
#include "ui/render_cache.hpp"
#include "common/win32_raii.hpp"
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

#include "ui/rendering/paint_manager.hpp"
#include "ui/application/win32_window_context.hpp"
#include "ui/controls/custom_controls.hpp"
#include "ui/rendering/icon_renderer.hpp"

namespace radium::ui {

void PaintSettingsCenterOverlayWin32(HDC hdc, DesktopView& view, const RECT& client_rc, HFONT hFontBody, HFONT hFontBold) {
    const auto& pal = view.GetPalette();
    const auto& m = view.GetMetrics();
    auto sv = view.BuildSettingsCenterView();

    // 1. Entrance transition scrim fade
    float p = view.GetAnimationState().ComputeTransitionProgress(view.GetAnimationState().settings_open_start_ms, 150);
    uint8_t scrim_alpha = static_cast<uint8_t>(200 * p);
    DrawGlassPanelGdi(hdc, client_rc, 0, ColorRgba{0x08, 0x08, 0x0A, scrim_alpha}, ColorRgba{0, 0, 0, 0}, 0, false);

    // 2. Clean, dark, minimal settings container window matching reference screenshot
    int slide_offset_y = static_cast<int>((1.0f - p) * 10.0f);
    RECT modal_rc = ToWinRect(sv.modal_rect);
    modal_rc.top += slide_offset_y;
    modal_rc.bottom += slide_offset_y;

    // Palette tokens tuned to reference design
    ColorRgba window_bg = pal.surface_primary;
    ColorRgba window_border = pal.border_subtle;
    ColorRgba card_bg = pal.surface_elevated;
    ColorRgba card_border = pal.border_subtle;
    ColorRgba divider_col = pal.border_subtle;
    ColorRgba sel_tab_bg = pal.surface_selected;
    ColorRgba sel_tab_border = pal.border_subtle;
    ColorRgba coral_red = pal.accent_primary;

    // Draw main settings window
    DrawRoundedBoxGdi(hdc, modal_rc, DesignSystem::ScaleForDpi(12, m.dpi), window_bg, window_border, 1);

    int header_h = DesignSystem::ScaleForDpi(52, m.dpi);
    int footer_h = DesignSystem::ScaleForDpi(52, m.dpi);

    // Header Title (clean, no heavy gradient/glass box)
    RECT title_rc{modal_rc.left + DesignSystem::ScaleForDpi(20, m.dpi), modal_rc.top, modal_rc.right - DesignSystem::ScaleForDpi(20, m.dpi), modal_rc.top + header_h};
    SelectObject(hdc, hFontBold);
    SetTextColor(hdc, pal.text_primary.ToWin32ColorRef());
    DrawTextW(hdc, Utf8ToW(GetLocalizationManager().Translate("Radium Settings & Configuration Center")).c_str(), -1, &title_rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

    // Sidebar categories
    SelectObject(hdc, hFontBody);
    for (const auto& cat : sv.categories) {
        RECT crc = ToWinRect(cat.rect);
        if (cat.selected) {
            // Subtle dark highlighted background with rounded corners
            DrawRoundedBoxGdi(hdc, crc, DesignSystem::ScaleForDpi(8, m.dpi), sel_tab_bg, sel_tab_border, 1);

            // Slim coral red indicator on the left of the selected item
            int bar_w = DesignSystem::ScaleForDpi(3, m.dpi);
            int bar_pad = DesignSystem::ScaleForDpi(7, m.dpi);
            RECT ind_rc{crc.left + DesignSystem::ScaleForDpi(4, m.dpi), crc.top + bar_pad, crc.left + DesignSystem::ScaleForDpi(4, m.dpi) + bar_w, crc.bottom - bar_pad};
            DrawRoundedBoxGdi(hdc, ind_rc, bar_w / 2, coral_red, coral_red, 0);

            SetTextColor(hdc, pal.text_primary.ToWin32ColorRef());
        } else {
            SetTextColor(hdc, pal.text_secondary.ToWin32ColorRef());
        }

        std::string lbl = cat.label;
        if (cat.modified_count > 0) {
            lbl += " *";
        }
        std::wstring wlbl = Utf8ToW(lbl);
        RECT trc = crc;
        trc.left += DesignSystem::ScaleForDpi(18, m.dpi);
        DrawTextW(hdc, wlbl.c_str(), -1, &trc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    }

    // Group related settings inside clean, rounded container (clipped strictly to scroll viewport)
    RECT scroll_clip_rc = ToWinRect(sv.content_rect);
    scroll_clip_rc.top += slide_offset_y;
    scroll_clip_rc.bottom += slide_offset_y - 1;
    int saved_scroll_dc = SaveDC(hdc);
    IntersectClipRect(hdc, scroll_clip_rc.left, scroll_clip_rc.top, scroll_clip_rc.right, scroll_clip_rc.bottom);

    if (!sv.visible_items.empty()) {
        RECT group_card_rc{
            sv.visible_items.front().row_rect.left,
            sv.visible_items.front().row_rect.top + slide_offset_y,
            sv.visible_items.back().row_rect.right,
            sv.visible_items.back().row_rect.bottom + slide_offset_y
        };
        DrawRoundedBoxGdi(hdc, group_card_rc, DesignSystem::ScaleForDpi(10, m.dpi), card_bg, card_border, 1);

        // Render rows and controls
        for (size_t i = 0; i < sv.visible_items.size(); ++i) {
            const auto& item = sv.visible_items[i];
            RECT rrc = ToWinRect(item.row_rect);
            rrc.top += slide_offset_y;
            rrc.bottom += slide_offset_y;

            // Subtle divider line between rows (except last item)
            if (i + 1 < sv.visible_items.size()) {
                win32::UniqueHPen hDivPen(CreatePen(PS_SOLID, 1, divider_col.ToWin32ColorRef()));
                win32::UniqueSelectObject oldDivPen(hdc, hDivPen.get());
                MoveToEx(hdc, rrc.left + 1, rrc.bottom, nullptr);
                LineTo(hdc, rrc.right - 1, rrc.bottom);
            }

            // Setting label (prominent)
            RECT lbl_rc = rrc;
            lbl_rc.left += DesignSystem::ScaleForDpi(18, m.dpi);
            lbl_rc.top += DesignSystem::ScaleForDpi(10, m.dpi);
            lbl_rc.right = item.control_rect.left - DesignSystem::ScaleForDpi(16, m.dpi);
            lbl_rc.bottom = rrc.top + DesignSystem::ScaleForDpi(30, m.dpi);
            SelectObject(hdc, hFontBold);
            SetTextColor(hdc, pal.text_primary.ToWin32ColorRef());
            std::wstring wtitle = Utf8ToW(item.label + (item.is_modified ? "  [Modified]" : ""));
            DrawTextW(hdc, wtitle.c_str(), -1, &lbl_rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

            // Setting description (directly below setting name)
            RECT desc_rc = rrc;
            desc_rc.left += DesignSystem::ScaleForDpi(18, m.dpi);
            desc_rc.top = lbl_rc.bottom;
            desc_rc.right = item.control_rect.left - DesignSystem::ScaleForDpi(16, m.dpi);
            desc_rc.bottom = rrc.bottom - DesignSystem::ScaleForDpi(8, m.dpi);
            SelectObject(hdc, hFontBody);
            SetTextColor(hdc, pal.text_secondary.ToWin32ColorRef());
            std::wstring wdesc = Utf8ToW(item.description);
            DrawTextW(hdc, wdesc.c_str(), -1, &desc_rc, DT_LEFT | DT_TOP | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

            // Control element aligned consistently on the right
            RECT ctrl_rc = ToWinRect(item.control_rect);
            ctrl_rc.top += slide_offset_y;
            ctrl_rc.bottom += slide_offset_y;
            if (item.control_type == SettingControlType::kToggleSwitch) {
                // Redesigned modern switch matching reference screenshot
                int sw_w = DesignSystem::ScaleForDpi(42, m.dpi);
                int sw_h = DesignSystem::ScaleForDpi(22, m.dpi);
                int sw_x = ctrl_rc.right - sw_w;
                int sw_y = ctrl_rc.top + (ctrl_rc.bottom - ctrl_rc.top - sw_h) / 2;
                RECT sw_rc{sw_x, sw_y, sw_x + sw_w, sw_y + sw_h};

                ColorRgba track_bg = item.bool_value ? coral_red : ColorRgba{0x36, 0x38, 0x42, 255};
                ColorRgba track_border = item.bool_value ? coral_red : ColorRgba{0x44, 0x46, 0x50, 255};
                DrawRoundedBoxGdi(hdc, sw_rc, sw_h / 2, track_bg, track_border, 0);

                int thumb_sz = sw_h - 4;
                int thumb_x = item.bool_value ? (sw_rc.right - thumb_sz - 2) : (sw_rc.left + 2);
                int thumb_y = sw_y + 2;
                RECT thumb_rc{thumb_x, thumb_y, thumb_x + thumb_sz, thumb_y + thumb_sz};
                DrawRoundedBoxGdi(hdc, thumb_rc, thumb_sz / 2, ColorRgba{255, 255, 255, 255}, ColorRgba{255, 255, 255, 255}, 0);
            } else {
                // Modernized button / dropdown / text field
                bool is_action = (item.control_type == SettingControlType::kActionButton);
                bool is_checking_updates = (is_action && item.key == "check_for_updates" && item.value_text == "Checking...");
                ColorRgba ctrl_bg = is_action ? (is_checking_updates ? pal.surface_elevated : coral_red) : pal.surface_primary;
                ColorRgba ctrl_border = is_action ? (is_checking_updates ? pal.border_focus : coral_red) : pal.border_subtle;
                DrawRoundedBoxGdi(hdc, ctrl_rc, DesignSystem::ScaleForDpi(6, m.dpi), ctrl_bg, ctrl_border, 1);

                SelectObject(hdc, is_action ? hFontBold : hFontBody);
                SetTextColor(hdc, is_action ? (is_checking_updates ? pal.text_primary.ToWin32ColorRef() : RGB(255, 255, 255)) : pal.text_primary.ToWin32ColorRef());
                std::wstring wval = Utf8ToW(item.value_text);
                if (is_checking_updates) {
                    int spin_sz = DesignSystem::ScaleForDpi(12, m.dpi);
                    int spin_x = ctrl_rc.left + DesignSystem::ScaleForDpi(10, m.dpi);
                    int spin_y = ctrl_rc.top + (ctrl_rc.bottom - ctrl_rc.top - spin_sz) / 2;
                    float start_deg = static_cast<float>((GetTickCount64() / 3) % 360);
                    Gdiplus::Graphics g(hdc);
                    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
                    Gdiplus::Pen track_pen(Gdiplus::Color(70, 255, 255, 255), 2.0f);
                    g.DrawEllipse(&track_pen, spin_x, spin_y, spin_sz, spin_sz);
                    Gdiplus::Pen arc_pen(Gdiplus::Color(255, coral_red.r, coral_red.g, coral_red.b), 2.0f);
                    arc_pen.SetStartCap(Gdiplus::LineCapRound);
                    arc_pen.SetEndCap(Gdiplus::LineCapRound);
                    g.DrawArc(&arc_pen, spin_x, spin_y, spin_sz, spin_sz, start_deg, 250.0f);

                    RECT txt_rc = ctrl_rc;
                    txt_rc.left = spin_x + spin_sz + DesignSystem::ScaleForDpi(6, m.dpi);
                    txt_rc.right -= DesignSystem::ScaleForDpi(8, m.dpi);
                    DrawTextW(hdc, wval.c_str(), -1, &txt_rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
                } else if (item.control_type == SettingControlType::kDropdown) {
                    RECT txt_rc = ctrl_rc;
                    txt_rc.right -= DesignSystem::ScaleForDpi(18, m.dpi);
                    txt_rc.left += DesignSystem::ScaleForDpi(10, m.dpi);
                    DrawTextW(hdc, wval.c_str(), -1, &txt_rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
                    DrawCaretGlyphGdi(hdc, ctrl_rc.right - DesignSystem::ScaleForDpi(12, m.dpi), ctrl_rc.top + (ctrl_rc.bottom - ctrl_rc.top) / 2, ColorRgba{0x8E, 0x92, 0xA0, 255}, false);
                } else {
                    DrawTextW(hdc, wval.c_str(), -1, &ctrl_rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
                }
            }
        }
    }

    // Subtle slim scrollbar indicator when content overflows viewport
    if (sv.max_scroll > 0 && sv.content_total_height > 0) {
        int track_top = scroll_clip_rc.top + DesignSystem::ScaleForDpi(8, m.dpi);
        int track_bottom = scroll_clip_rc.bottom - DesignSystem::ScaleForDpi(8, m.dpi);
        int track_h = std::max(12, track_bottom - track_top);
        int vp_h = std::max(1, static_cast<int>(scroll_clip_rc.bottom - scroll_clip_rc.top));
        int thumb_h = std::max(DesignSystem::ScaleForDpi(24, m.dpi),
            static_cast<int>(static_cast<long long>(track_h) * vp_h / sv.content_total_height));
        int thumb_travel = std::max(0, track_h - thumb_h);
        int thumb_y = track_top + (sv.max_scroll > 0 ? static_cast<int>(static_cast<long long>(thumb_travel) * sv.scroll_offset / sv.max_scroll) : 0);
        int sb_w = DesignSystem::ScaleForDpi(4, m.dpi);
        RECT sb_rc{scroll_clip_rc.right - DesignSystem::ScaleForDpi(8, m.dpi), thumb_y,
                   scroll_clip_rc.right - DesignSystem::ScaleForDpi(8, m.dpi) + sb_w, thumb_y + thumb_h};
        DrawRoundedBoxGdi(hdc, sb_rc, sb_w / 2, pal.border_subtle, pal.border_subtle, 0);
    }

    RestoreDC(hdc, saved_scroll_dc);

    // Sticky footer bar attached to bottom of settings window (opaque fill + 1px top separator)
    RECT ftr_rc{modal_rc.left + 1, modal_rc.bottom - footer_h, modal_rc.right - 1, modal_rc.bottom - 1};
    RECT ftr_fill{ftr_rc.left, ftr_rc.top, ftr_rc.right, modal_rc.bottom - DesignSystem::ScaleForDpi(12, m.dpi)};
    if (ftr_fill.bottom > ftr_fill.top) {
        FillRectSolid(hdc, ftr_fill, window_bg);
    }
    win32::UniqueHPen hFtrPen(CreatePen(PS_SOLID, 1, divider_col.ToWin32ColorRef()));
    {
        win32::UniqueSelectObject oldFtrPen(hdc, hFtrPen.get());
        MoveToEx(hdc, ftr_rc.left, ftr_rc.top, nullptr);
        LineTo(hdc, ftr_rc.right, ftr_rc.top);
    }

    // Restore Defaults button
    RECT rst_rc = ToWinRect(sv.restore_defaults_rect);
    DrawRoundedBoxGdi(hdc, rst_rc, DesignSystem::ScaleForDpi(6, m.dpi), pal.surface_primary, pal.border_subtle, 1);
    SelectObject(hdc, hFontBody);
    SetTextColor(hdc, pal.text_primary.ToWin32ColorRef());
    const std::wstring restore_text = Utf8ToW(GetLocalizationManager().Translate("Restore defaults"));
    DrawTextW(hdc, restore_text.c_str(), -1, &rst_rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

    // Cancel button
    RECT can_rc = ToWinRect(sv.cancel_button_rect);
    DrawRoundedBoxGdi(hdc, can_rc, DesignSystem::ScaleForDpi(6, m.dpi), pal.surface_primary, pal.border_subtle, 1);
    const std::wstring cancel_text = Utf8ToW(GetLocalizationManager().Translate("Cancel"));
    DrawTextW(hdc, cancel_text.c_str(), -1, &can_rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

    // Primary Apply & Save button in coral red
    RECT app_rc = ToWinRect(sv.apply_button_rect);
    ColorRgba app_bg = sv.is_valid ? coral_red : pal.status_danger;
    DrawRoundedBoxGdi(hdc, app_rc, DesignSystem::ScaleForDpi(6, m.dpi), app_bg, app_bg, 0);
    SelectObject(hdc, hFontBold);
    SetTextColor(hdc, RGB(255, 255, 255));
    const std::wstring apply_text = Utf8ToW(GetLocalizationManager().Translate("Apply & Save"));
    DrawTextW(hdc, apply_text.c_str(), -1, &app_rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

    // Status message beside Restore Defaults
    RECT banner_rc{rst_rc.right + DesignSystem::ScaleForDpi(14, m.dpi), ftr_rc.top, can_rc.left - DesignSystem::ScaleForDpi(14, m.dpi), ftr_rc.bottom};
    SelectObject(hdc, hFontBody);
    SetTextColor(hdc, sv.is_valid ? RGB(0x9E, 0xA2, 0xAD) : pal.status_danger.ToWin32ColorRef());
    std::wstring wbanner = Utf8ToW(sv.status_banner);
    DrawTextW(hdc, wbanner.c_str(), -1, &banner_rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
}

void PaintGlobalBottomProgressBar(HDC hdc, Win32WindowContext* ctx, const RECT& client_rc, const ThemePalette& pal, const LayoutMetrics& m) {
    if (!ctx || !ctx->controller) return;

    auto active_list = ctx->controller->ListActiveTasks();
    // Automatically hide when no downloads are active or when all finish.
    if (active_list.empty()) return;

    std::vector<const TaskModel*> active_tasks;
    active_tasks.reserve(active_list.size());
    for (const auto& t : active_list) {
        active_tasks.push_back(&t);
    }

    const int bar_h = DesignSystem::ScaleForDpi(4, m.dpi);
    const int bar_y = client_rc.bottom - bar_h - DesignSystem::ScaleForDpi(2, m.dpi);
    const int bar_left = client_rc.left + DesignSystem::ScaleForDpi(14, m.dpi);
    const int bar_right = client_rc.right - DesignSystem::ScaleForDpi(14, m.dpi);
    const int bar_w = bar_right - bar_left;
    if (bar_w <= 0 || bar_y < client_rc.top) return;

    RECT track_rc{bar_left, bar_y, bar_left + bar_w, bar_y + bar_h};
    FillRectSolid(hdc, track_rc, pal.surface_elevated);

    auto draw_task_in_slot = [&](const TaskModel& t, int slot_left, int slot_w) {
        if (slot_w <= 0) return;
        // Multi-segment HTTP/HTTPS byte-range visualization
        if (t.total_bytes > 0 && t.segments.size() > 1) {
            for (const auto& seg : t.segments) {
                if (seg.end_offset < seg.start_offset) continue;
                const uint64_t seg_done = seg.completed
                    ? (seg.end_offset - seg.start_offset + 1)
                    : ((seg.current_offset > seg.start_offset) ? (seg.current_offset - seg.start_offset) : 0);
                const int x0 = slot_left + static_cast<int>((seg.start_offset * static_cast<uint64_t>(slot_w)) / t.total_bytes);
                const int x1 = slot_left + static_cast<int>(((seg.start_offset + seg_done) * static_cast<uint64_t>(slot_w)) / t.total_bytes);
                if (x1 > x0) {
                    RECT seg_rc{x0, bar_y, std::min<int>(slot_left + slot_w, x1), bar_y + bar_h};
                    FillRectSolid(hdc, seg_rc, pal.accent_primary);
                }
            }
            return;
        }
        // Single-segment HTTP/HTTPS, YouTube/video, torrent, FTP, Mega, and all other engines
        double frac = 0.0;
        if (t.total_bytes > 0) {
            frac = std::clamp(static_cast<double>(t.downloaded_bytes) / static_cast<double>(t.total_bytes), 0.0, 1.0);
        } else if (t.total_segments > 0) {
            frac = std::clamp(static_cast<double>(t.completed_segments) / static_cast<double>(t.total_segments), 0.0, 1.0);
        } else if (t.stream_percent > 0.0) {
            frac = std::clamp(t.stream_percent / 100.0, 0.0, 1.0);
        }
        if (frac > 0.0) {
            const int fill_w = std::max(1, static_cast<int>(static_cast<double>(slot_w) * frac));
            RECT fill_rc{slot_left, bar_y, std::min<int>(slot_left + slot_w, slot_left + fill_w), bar_y + bar_h};
            FillRectSolid(hdc, fill_rc, pal.accent_primary);
        }
    };

    // Show progress strictly for ONE download:
    // 1. Selected download (if currently active/in-progress).
    // 2. Otherwise, the most recent active/in-progress download.
    const TaskModel* target_task = nullptr;
    const std::string selected_id = ctx->view ? ctx->view->GetSelectedTaskId() : std::string();
    if (!selected_id.empty()) {
        for (const auto& t : active_list) {
            if (t.task_id == selected_id) {
                target_task = &t;
                break;
            }
        }
    }
    if (!target_task) {
        for (const auto& t : active_list) {
            if (!target_task || t.created_at_ms > target_task->created_at_ms) {
                target_task = &t;
            }
        }
    }
    if (target_task) {
        draw_task_in_slot(*target_task, bar_left, bar_w);
    }
}

void PaintDetailsPanelWin32(HDC hdc, DesktopView& view, const RectI& rect, HFONT hFontBody, HFONT hFontBold, HFONT hFontSmall) {
    (void)hFontBody;
    if (rect.height() <= 0) return;
    const auto& pal = view.GetPalette();
    const auto& m = view.GetMetrics();
    auto details = view.BuildSelectedTaskDetails();
    if (!details.has_selection) return;

    RECT det_rc = ToWinRect(rect);

    // Docked bottom inspector according to Design Vision Part 3.G / Part 4
    FillRectSolid(hdc, det_rc, pal.surface_primary);
    RECT top_div{det_rc.left, det_rc.top, det_rc.right, det_rc.top + 1};
    FillRectSolid(hdc, top_div, pal.border_subtle);

    RECT card_rc = det_rc;

    auto geometry = view.ComputeLayoutGeometry(view.GetScrollOffset());
    for (size_t i = 0; i < geometry.details_action_buttons.size(); ++i) {
        const auto& action = geometry.details_action_buttons[i];
        RECT button_rc = ToWinRect(action.rect);
        bool hovered = view.GetHoveredDetailsBtnIndex() == static_cast<int>(i);
        const bool is_primary = (action.action_id == DetailsActionId::kResume);
        const bool is_open_file = (action.action_id == DetailsActionId::kOpenFile);
        const bool is_remove = (action.action_id == DetailsActionId::kRemoveHistory);
        const bool is_light = (pal.mode == ThemeMode::kLight);

        ColorRgba bg = pal.surface_elevated;
        ColorRgba border = pal.border_subtle;
        ColorRgba txt_col = pal.text_secondary;
        if (is_primary) {
            bg = pal.accent_primary;
            border = pal.accent_primary;
            txt_col = ColorRgba{255, 255, 255, 255};
        } else if (is_open_file) {
            bg = is_light ? ColorRgba{0xFF, 0xFF, 0xFF, 255} : ColorRgba{0x32, 0x32, 0x38, 255};
            border = is_light ? ColorRgba{0x94, 0xA3, 0xB8, 255} : ColorRgba{0x4B, 0x4B, 0x56, 255};
            txt_col = is_light ? ColorRgba{0x0F, 0x17, 0x2A, 255} : ColorRgba{0xF5, 0xF5, 0xF7, 255};
            if (hovered) {
                bg = is_light ? ColorRgba{0xF8, 0xFA, 0xFC, 255} : ColorRgba{0x3C, 0x3C, 0x44, 255};
            }
        } else {
            bg = is_light ? ColorRgba{0xEA, 0xEC, 0xEF, 255} : ColorRgba{0x24, 0x24, 0x28, 255};
            border = is_light ? ColorRgba{0xD1, 0xD5, 0xDB, 255} : ColorRgba{0x34, 0x34, 0x38, 255};
            txt_col = is_light ? ColorRgba{0x47, 0x55, 0x69, 255} : ColorRgba{0xA1, 0xA1, 0xAA, 255};
            if (hovered) {
                bg = is_remove ? (is_light ? ColorRgba{0xDC, 0x26, 0x26, 255} : ColorRgba{0xFF, 0x47, 0x57, 255}) : pal.surface_hover;
                if (is_remove) border = bg;
                txt_col = is_remove ? ColorRgba{255, 255, 255, 255} : pal.text_primary;
            }
        }
        DrawRoundedBoxGdi(hdc, button_rc, DesignSystem::ScaleForDpi(6, m.dpi), bg, border, 1);
        const bool is_compact_icon = (button_rc.right - button_rc.left <= DesignSystem::ScaleForDpi(44, m.dpi));
        if (is_remove) {
            DrawTrashGlyphGdi(hdc, button_rc, txt_col);
        } else if (is_compact_icon && action.action_id == DetailsActionId::kOpenFolder) {
            DrawFolderGlyphGdi(hdc, button_rc, txt_col);
        } else if (is_compact_icon && action.action_id == DetailsActionId::kCancel) {
            DrawCloseGlyphGdi(hdc, button_rc, txt_col);
        } else {
            SelectObject(hdc, is_open_file ? hFontBold : hFontSmall);
            SetTextColor(hdc, txt_col.ToWin32ColorRef());
            std::wstring label = Utf8ToW(action.label);
            int text_inset = DesignSystem::ScaleForDpi(8, m.dpi);
            RECT label_rc{button_rc.left + text_inset, button_rc.top, button_rc.right - text_inset, button_rc.bottom};
            DrawTextW(hdc, label.c_str(), -1, &label_rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        }
    }

    int line_h = DesignSystem::ScaleForDpi(20, m.dpi);
    int top_y = card_rc.top + (card_rc.bottom - card_rc.top - line_h * 3) / 2;
    int text_stack_center_y = top_y + (line_h * 3) / 2;

    // Left Icon Box (42x42px, vertically centered against the 3-line text stack)
    int icon_box_w = DesignSystem::ScaleForDpi(42, m.dpi);
    int icon_box_h = DesignSystem::ScaleForDpi(42, m.dpi);
    int icon_box_x = card_rc.left + DesignSystem::ScaleForDpi(14, m.dpi);
    int icon_box_y = text_stack_center_y - icon_box_h / 2;
    RECT icon_box_rc{icon_box_x, icon_box_y, icon_box_x + icon_box_w, icon_box_y + icon_box_h};
    DrawRoundedBoxGdi(hdc, icon_box_rc, DesignSystem::ScaleForDpi(8, m.dpi), pal.surface_elevated, pal.border_subtle, 1);

    // Media / File Icon inside icon box
    FormattedTaskRow dummy_row{};
    dummy_row.display_filename = details.file_name;
    dummy_row.full_filename_tooltip = details.file_name;
    dummy_row.category = details.category;
    dummy_row.is_stream = (details.stream_format.find("HLS") != std::string::npos || details.stream_format.find("DASH") != std::string::npos);
    int icon_w = DesignSystem::ScaleForDpi(24, m.dpi);
    int icon_h = DesignSystem::ScaleForDpi(26, m.dpi);
    int icon_x = icon_box_rc.left + (icon_box_w - icon_w) / 2;
    int icon_y = icon_box_rc.top + (icon_box_h - icon_h) / 2;
    DrawFileTypeIconGdi(hdc, icon_x, icon_y, icon_w, icon_h, dummy_row, pal);

    // Text content bounds
    int text_left = icon_box_rc.right + DesignSystem::ScaleForDpi(14, m.dpi);
    int text_right = geometry.details_action_buttons.empty()
        ? (card_rc.right - DesignSystem::ScaleForDpi(16, m.dpi))
        : (geometry.details_action_buttons.front().rect.left - DesignSystem::ScaleForDpi(14, m.dpi));
    int total_avail_w = text_right - text_left;
    if (total_avail_w <= 50) return;

    if (total_avail_w >= DesignSystem::ScaleForDpi(300, m.dpi)) {
        // Two-column responsive layout (Always visible in >= 760px windows)
        int col1_w = (total_avail_w * 48) / 100 - DesignSystem::ScaleForDpi(8, m.dpi);
        int col2_x = text_left + col1_w + DesignSystem::ScaleForDpi(18, m.dpi);
        int col2_w = text_right - col2_x;
        RECT details_divider{col2_x - DesignSystem::ScaleForDpi(9, m.dpi),
            card_rc.top + DesignSystem::ScaleForDpi(18, m.dpi),
            col2_x - DesignSystem::ScaleForDpi(8, m.dpi),
            card_rc.bottom - DesignSystem::ScaleForDpi(18, m.dpi)};
        FillRectSolid(hdc, details_divider, pal.border_subtle);

        const int col1_text_right = col2_x - DesignSystem::ScaleForDpi(14, m.dpi);

        // Col 1, Row 1: Filename + Engine Badge
        RECT fn_rc{text_left, top_y, col1_text_right, top_y + line_h};
        SelectObject(hdc, hFontBold);
        SetTextColor(hdc, pal.text_primary.ToWin32ColorRef());
        std::wstring wname = Utf8ToW(details.file_name);
        DrawTextW(hdc, wname.c_str(), -1, &fn_rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

        // Col 1, Row 2: Size | Speed | Progress summary
        RECT stat_rc{text_left, top_y + line_h, col1_text_right, top_y + line_h * 2};
        SelectObject(hdc, hFontSmall);
        SetTextColor(hdc, pal.text_secondary.ToWin32ColorRef());
        std::wstring wstat = Utf8ToW(details.size_summary);
        if (!details.speed_summary.empty()) {
            wstat += L" \u2022 " + Utf8ToW(details.speed_summary);
        }
        if (!details.progress_summary.empty()) {
            wstat += L" \u2022 " + Utf8ToW(details.progress_summary);
        }
        DrawTextW(hdc, wstat.c_str(), -1, &stat_rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

        // Col 1, Row 3: Destination Folder
        RECT dest_rc{text_left, top_y + line_h * 2, col1_text_right, top_y + line_h * 3};
        SetTextColor(hdc, pal.text_muted.ToWin32ColorRef());
        std::wstring wdest = Utf8ToW(GetLocalizationManager().Translate("Location:")) + L" " + Utf8ToW(DestinationFolderForDisplay(details.destination_path));
        DrawTextW(hdc, wdest.c_str(), -1, &dest_rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

        // Col 2, Row 1: Source URL (redacted)
        RECT url_rc{col2_x, top_y, col2_x + col2_w, top_y + line_h};
        SelectObject(hdc, hFontSmall);
        SetTextColor(hdc, pal.text_secondary.ToWin32ColorRef());
        std::wstring wurl = Utf8ToW(GetLocalizationManager().Translate("Source:")) + L" " + Utf8ToW(details.redacted_source_url.empty() ? details.redacted_page_url : details.redacted_source_url);
        DrawTextW(hdc, wurl.c_str(), -1, &url_rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

        // Col 2, Row 2: Timestamps (collapse duplicate same-day date prefix)
        RECT time_rc{col2_x, top_y + line_h, col2_x + col2_w, top_y + line_h * 2};
        std::wstring wtime = Utf8ToW(GetLocalizationManager().Translate("Added:")) + L" " + Utf8ToW(details.created_time_str);
        if (!details.completed_time_str.empty() && details.completed_time_str != "\u2014") {
            std::string fin_disp = details.completed_time_str;
            auto c_comma = details.created_time_str.find(", ");
            auto f_comma = details.completed_time_str.find(", ");
            if (c_comma != std::string::npos && f_comma != std::string::npos &&
                details.created_time_str.substr(0, c_comma) == details.completed_time_str.substr(0, f_comma)) {
                fin_disp = details.completed_time_str.substr(f_comma + 2);
            }
            wtime += L" \u2022 " + Utf8ToW(GetLocalizationManager().Translate("Finished:")) + L" " + Utf8ToW(fin_disp);
        }
        SetTextColor(hdc, pal.text_secondary.ToWin32ColorRef());
        DrawTextW(hdc, wtime.c_str(), -1, &time_rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

        // Col 2, Row 3: Error explanation or stream details
        RECT err_rc{col2_x, top_y + line_h * 2, col2_x + col2_w, top_y + line_h * 3};
        if (!details.error_explanation.empty()) {
            SetTextColor(hdc, pal.text_secondary.ToWin32ColorRef());
            std::wstring werr = Utf8ToW(GetLocalizationManager().Translate("Status:")) + L" " + Utf8ToW(details.error_explanation);
            DrawTextW(hdc, werr.c_str(), -1, &err_rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        } else if (!details.stream_format.empty()) {
            SetTextColor(hdc, pal.text_secondary.ToWin32ColorRef());
            std::wstring wstream = Utf8ToW(GetLocalizationManager().Translate("Stream:")) + L" " + Utf8ToW(details.stream_format);
            if (!details.selected_tracks_summary.empty()) {
                wstream += L" (" + Utf8ToW(details.selected_tracks_summary) + L")";
            }
            DrawTextW(hdc, wstream.c_str(), -1, &err_rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        } else if (!details.speed_limit_summary.empty() && details.speed_limit_summary != "Unlimited") {
            SetTextColor(hdc, pal.text_secondary.ToWin32ColorRef());
            std::wstring wlimit = L"Priority: " + Utf8ToW(details.priority_summary.empty() ? "Normal" : details.priority_summary)
                                + L" \u2022 Speed Limit: " + Utf8ToW(details.speed_limit_summary);
            DrawTextW(hdc, wlimit.c_str(), -1, &err_rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        } else if (!details.priority_summary.empty()) {
            SetTextColor(hdc, pal.text_secondary.ToWin32ColorRef());
            std::wstring wprio = L"Priority: " + Utf8ToW(details.priority_summary);
            DrawTextW(hdc, wprio.c_str(), -1, &err_rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        }
    } else {
        // Compact single-column layout for narrower windows
        RECT fn_rc{text_left, top_y, text_right, top_y + line_h};
        SelectObject(hdc, hFontBold);
        SetTextColor(hdc, pal.text_primary.ToWin32ColorRef());
        std::wstring wname = Utf8ToW(details.file_name);
        DrawTextW(hdc, wname.c_str(), -1, &fn_rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

        RECT stat_rc{text_left, top_y + line_h, text_right, top_y + line_h * 2};
        SelectObject(hdc, hFontSmall);
        SetTextColor(hdc, pal.text_secondary.ToWin32ColorRef());
        std::wstring wstat = Utf8ToW(details.size_summary);
        if (!details.speed_summary.empty()) wstat += L" \u2022 " + Utf8ToW(details.speed_summary);
        if (!details.progress_summary.empty()) wstat += L" \u2022 " + Utf8ToW(details.progress_summary);
        DrawTextW(hdc, wstat.c_str(), -1, &stat_rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

        RECT dest_rc{text_left, top_y + line_h * 2, text_right, top_y + line_h * 3};
        SetTextColor(hdc, pal.text_muted.ToWin32ColorRef());
        std::wstring wdest = Utf8ToW(GetLocalizationManager().Translate("Location:")) + L" " + Utf8ToW(DestinationFolderForDisplay(details.destination_path));
        DrawTextW(hdc, wdest.c_str(), -1, &dest_rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_PATH_ELLIPSIS);
    }
}

namespace {

struct PaintFrameContext {
    HWND hwnd;
    HDC hdc;
    DesktopView& view;
    Win32WindowContext* ctx;
    const std::decay_t<decltype(std::declval<DesktopView&>().GetPalette())>& pal;
    const std::decay_t<decltype(std::declval<DesktopView&>().ComputeLayoutGeometry(0))>& geom;
    const std::decay_t<decltype(std::declval<DesktopView&>().GetMetrics())>& m;
    const std::decay_t<decltype(std::declval<DesktopView&>().GetFilteredAndSortedSummaries())>& all_tasks;
    const RECT& client_rc;
    const RECT& paint_rc;
    int w;
    int h;
    size_t visible_count;
    HFONT hFontTitle;
    HFONT hFontBody;
    HFONT hFontBold;
    HFONT hFontSmall;
    HFONT hFontSmallBold;
};

void PaintSidebarRegion(const PaintFrameContext& pf) {
    HDC hdc = pf.hdc; DesktopView& view = pf.view; const auto& pal = pf.pal;
    const auto& geom = pf.geom; const auto& m = pf.m; int h = pf.h;
    HFONT hFontBody = pf.hFontBody; HFONT hFontBold = pf.hFontBold; HFONT hFontSmallBold = pf.hFontSmallBold;
    (void)hFontBold;
    // Fixed left navigation rail with a flexible bottom anchored Settings item.
    RECT sidebar_rc = ToWinRect(geom.sidebar_rect);
    FillRectSolid(hdc, sidebar_rc, pal.surface_primary);
    RECT sidebar_divider{sidebar_rc.right - 1, 0, sidebar_rc.right, h};
    FillRectSolid(hdc, sidebar_divider, pal.border_subtle);

    // Modern macOS Sidebar: Clean muted section header
    RECT section_hdr_rc{sidebar_rc.left + DesignSystem::ScaleForDpi(16, m.dpi), DesignSystem::ScaleForDpi(18, m.dpi),
                        sidebar_rc.right - DesignSystem::ScaleForDpi(16, m.dpi), DesignSystem::ScaleForDpi(36, m.dpi)};
    SelectObject(hdc, hFontSmallBold);
    SetTextColor(hdc, pal.text_muted.ToWin32ColorRef());
    DrawTextW(hdc, Utf8ToW(GetLocalizationManager().Translate("LIBRARY")).c_str(), -1, &section_hdr_rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    const bool compact_sidebar_paint = geom.sidebar_rect.width() <= DesignSystem::ScaleForDpi(168, m.dpi);

    for (size_t i = 0; i < geom.sidebar_items.size(); ++i) {
        const auto& item = geom.sidebar_items[i];
        RECT item_rc = ToWinRect(item.rect);
        bool selected = item.selected;
        bool hovered = view.GetHoveredSidebarIndex() == static_cast<int>(i);
        const bool is_light = (pal.mode == ThemeMode::kLight);
        const int pill_r = DesignSystem::ScaleForDpi(8, m.dpi);

        if (selected) {
            ColorRgba active_bg = is_light ? ColorRgba{0xFF, 0xFF, 0xFF, 255} : ColorRgba{0x28, 0x28, 0x2E, 255};
            ColorRgba active_bd = is_light ? ColorRgba{0xCB, 0xD5, 0xE1, 255} : ColorRgba{0x36, 0x36, 0x3F, 255};
            DrawRoundedBoxGdi(hdc, item_rc, pill_r, active_bg, active_bd, 1);
        } else if (hovered) {
            ColorRgba hover_bg = is_light ? ColorRgba{0xEA, 0xEC, 0xEF, 255} : ColorRgba{0x22, 0x22, 0x26, 255};
            DrawRoundedBoxGdi(hdc, item_rc, pill_r, hover_bg, hover_bg, 0);
        }

        // Distinct 16x16px vector outline icons (NO outer circles)
        int pad_x = DesignSystem::ScaleForDpi(compact_sidebar_paint ? 8 : 10, m.dpi);
        int icon_s = DesignSystem::ScaleForDpi(compact_sidebar_paint ? 15 : 16, m.dpi);
        float ix = static_cast<float>(item_rc.left + pad_x);
        float iy = static_cast<float>(item_rc.top + (item_rc.bottom - item_rc.top - icon_s) / 2);
        float fis = static_cast<float>(icon_s);
        ColorRgba nav_icon_color = selected ? pal.accent_primary : (is_light ? ColorRgba{0x64, 0x74, 0x8B, 255} : ColorRgba{0x74, 0x74, 0x7E, 255});

        {
            Gdiplus::Graphics gNav(hdc);
            gNav.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            Gdiplus::Pen pNav(Gdiplus::Color(nav_icon_color.a, nav_icon_color.r, nav_icon_color.g, nav_icon_color.b), 1.6f);
            pNav.SetStartCap(Gdiplus::LineCapRound);
            pNav.SetEndCap(Gdiplus::LineCapRound);
            pNav.SetLineJoin(Gdiplus::LineJoinRound);

            if (i == 0) {
                // "All Downloads": Lucide 'layers' outline
                Gdiplus::PointF diamond[4] = {
                    {ix + fis * 0.5f, iy + 1.5f},
                    {ix + fis - 1.0f, iy + fis * 0.25f + 1.5f},
                    {ix + fis * 0.5f, iy + fis * 0.5f + 1.0f},
                    {ix + 1.0f, iy + fis * 0.25f + 1.5f}
                };
                gNav.DrawPolygon(&pNav, diamond, 4);
                Gdiplus::PointF mid_layer[3] = {
                    {ix + 1.0f, iy + fis * 0.5f + 2.5f},
                    {ix + fis * 0.5f, iy + fis * 0.75f + 1.0f},
                    {ix + fis - 1.0f, iy + fis * 0.5f + 2.5f}
                };
                gNav.DrawLines(&pNav, mid_layer, 3);
                Gdiplus::PointF bot_layer[3] = {
                    {ix + 1.0f, iy + fis * 0.75f + 2.0f},
                    {ix + fis * 0.5f, iy + fis - 0.5f},
                    {ix + fis - 1.0f, iy + fis * 0.75f + 2.0f}
                };
                gNav.DrawLines(&pNav, bot_layer, 3);
            } else if (i == 1) {
                // "In Progress": Lucide 'download' (arrow into tray, no circle)
                float cx = ix + fis * 0.5f;
                gNav.DrawLine(&pNav, cx, iy + 2.0f, cx, iy + fis * 0.68f);
                Gdiplus::PointF arrow[3] = {
                    {cx - fis * 0.24f, iy + fis * 0.45f},
                    {cx, iy + fis * 0.68f},
                    {cx + fis * 0.24f, iy + fis * 0.45f}
                };
                gNav.DrawLines(&pNav, arrow, 3);
                Gdiplus::PointF tray[4] = {
                    {ix + 2.0f, iy + fis * 0.68f},
                    {ix + 2.0f, iy + fis - 2.0f},
                    {ix + fis - 2.0f, iy + fis - 2.0f},
                    {ix + fis - 2.0f, iy + fis * 0.68f}
                };
                gNav.DrawLines(&pNav, tray, 4);
            } else if (i == 2) {
                // "Completed": Lucide 'check-check' (double checkmark, no circle)
                Gdiplus::PointF chk1[3] = {
                    {ix + 1.5f, iy + fis * 0.55f},
                    {ix + fis * 0.35f, iy + fis * 0.76f},
                    {ix + fis * 0.72f, iy + fis * 0.24f}
                };
                gNav.DrawLines(&pNav, chk1, 3);
                Gdiplus::PointF chk2[3] = {
                    {ix + fis * 0.48f, iy + fis * 0.68f},
                    {ix + fis * 0.56f, iy + fis * 0.76f},
                    {ix + fis - 1.5f, iy + fis * 0.24f}
                };
                gNav.DrawLines(&pNav, chk2, 3);
            } else if (i == 3) {
                // "Paused": standalone rounded pause bars (no circle)
                float bar_top = iy + 2.5f;
                float bar_bot = iy + fis - 2.5f;
                gNav.DrawLine(&pNav, ix + fis * 0.34f, bar_top, ix + fis * 0.34f, bar_bot);
                gNav.DrawLine(&pNav, ix + fis * 0.66f, bar_top, ix + fis * 0.66f, bar_bot);
            }
        }

        // Sculpted counter capsule badge on ALL 4 library items
        const std::wstring count_str = std::to_wstring(item.count);
        SelectObject(hdc, hFontSmallBold);
        SIZE cnt_sz{};
        GetTextExtentPoint32W(hdc, count_str.c_str(), static_cast<int>(count_str.size()), &cnt_sz);
        int badge_h = DesignSystem::ScaleForDpi(20, m.dpi);
        int badge_pad_x = DesignSystem::ScaleForDpi(compact_sidebar_paint ? 5 : 7, m.dpi);
        int badge_min_w = DesignSystem::ScaleForDpi(compact_sidebar_paint ? 22 : 26, m.dpi);
        int badge_w = std::max(badge_min_w, static_cast<int>(cnt_sz.cx) + badge_pad_x * 2);
        int badge_edge_pad = DesignSystem::ScaleForDpi(compact_sidebar_paint ? 6 : 8, m.dpi);
        int badge_top = item_rc.top + (item_rc.bottom - item_rc.top - badge_h) / 2;
        RECT badge_rc{item_rc.right - badge_edge_pad - badge_w, badge_top, item_rc.right - badge_edge_pad, badge_top + badge_h};

        ColorRgba badge_bg = selected
            ? (is_light ? ColorRgba{0xE0, 0xF2, 0xFE, 255} : ColorRgba{0x3F, 0x23, 0x27, 255})
            : (is_light ? ColorRgba{0xE2, 0xE8, 0xF0, 255} : ColorRgba{0x24, 0x24, 0x29, 255});
        ColorRgba badge_fg = selected
            ? (is_light ? ColorRgba{0x02, 0x84, 0xC7, 255} : ColorRgba{0xFF, 0x6B, 0x78, 255})
            : (is_light ? ColorRgba{0x64, 0x74, 0x8B, 255} : ColorRgba{0x74, 0x74, 0x7E, 255});
        DrawRoundedBoxGdi(hdc, badge_rc, DesignSystem::ScaleForDpi(6, m.dpi), badge_bg, badge_bg, 0);
        SetTextColor(hdc, badge_fg.ToWin32ColorRef());
        DrawTextW(hdc, count_str.c_str(), -1, &badge_rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

        int label_gap = DesignSystem::ScaleForDpi(compact_sidebar_paint ? 7 : 10, m.dpi);
        RECT label_rc{item_rc.left + pad_x + icon_s + label_gap, item_rc.top,
                      badge_rc.left - DesignSystem::ScaleForDpi(4, m.dpi), item_rc.bottom};
        SelectObject(hdc, selected ? hFontBold : hFontBody);
        ColorRgba nav_label_color = selected ? pal.text_primary : (is_light ? ColorRgba{0x47, 0x55, 0x69, 255} : ColorRgba{0xA1, 0xA1, 0xAA, 255});
        SetTextColor(hdc, nav_label_color.ToWin32ColorRef());
        std::wstring label = Utf8ToW(item.label);
        DrawTextW(hdc, label.c_str(), -1, &label_rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    }

    const bool is_light_footer = (pal.mode == ThemeMode::kLight);
    RECT sidebar_language_rc = ToWinRect(geom.sidebar_language_rect);
    RECT lang_div{sidebar_rc.left + DesignSystem::ScaleForDpi(10, m.dpi),
                  sidebar_language_rc.top - DesignSystem::ScaleForDpi(10, m.dpi),
                  sidebar_rc.right - DesignSystem::ScaleForDpi(10, m.dpi),
                  sidebar_language_rc.top - DesignSystem::ScaleForDpi(10, m.dpi) + 1};
    FillRectSolid(hdc, lang_div, pal.border_subtle);

    const bool language_hovered = view.GetHoveredDetailsBtnIndex() == -3;
    if (language_hovered) {
        DrawRoundedBoxGdi(hdc, sidebar_language_rc, DesignSystem::ScaleForDpi(8, m.dpi),
            is_light_footer ? ColorRgba{0xEA, 0xEC, 0xEF, 255} : ColorRgba{0x22, 0x22, 0x26, 255}, ColorRgba{0, 0, 0, 0}, 0);
    }
    int f_pad_x = DesignSystem::ScaleForDpi(compact_sidebar_paint ? 8 : 10, m.dpi);
    int f_gap_x = DesignSystem::ScaleForDpi(compact_sidebar_paint ? 7 : 10, m.dpi);
    int f_icon_s = DesignSystem::ScaleForDpi(compact_sidebar_paint ? 15 : 16, m.dpi);
    int f_icon_y_off = (sidebar_language_rc.bottom - sidebar_language_rc.top - f_icon_s) / 2;
    RECT language_icon_rc{sidebar_language_rc.left + f_pad_x, sidebar_language_rc.top + f_icon_y_off,
                          sidebar_language_rc.left + f_pad_x + f_icon_s, sidebar_language_rc.top + f_icon_y_off + f_icon_s};
    DrawGlobeGlyphGdi(hdc, language_icon_rc, language_hovered ? pal.accent_primary : (is_light_footer ? ColorRgba{0x64, 0x74, 0x8B, 255} : ColorRgba{0x74, 0x74, 0x7E, 255}));

    // Locale capsule badge (e.g. "EN", "AR")
    std::string lang_code = GetLocalizationManager().GetLocale();
    if (lang_code.size() > 2) lang_code.resize(2);
    for (char& ch : lang_code) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    if (lang_code.empty()) lang_code = "EN";
    std::wstring wlang_code = Utf8ToW(lang_code);
    int lang_badge_h = DesignSystem::ScaleForDpi(20, m.dpi);
    int lang_badge_w = DesignSystem::ScaleForDpi(28, m.dpi);
    int lang_badge_pad = DesignSystem::ScaleForDpi(8, m.dpi);
    int lang_badge_top = sidebar_language_rc.top + (sidebar_language_rc.bottom - sidebar_language_rc.top - lang_badge_h) / 2;
    RECT lang_badge_rc{sidebar_language_rc.right - lang_badge_pad - lang_badge_w, lang_badge_top,
                       sidebar_language_rc.right - lang_badge_pad, lang_badge_top + lang_badge_h};
    ColorRgba lang_badge_bg = is_light_footer ? ColorRgba{0xE2, 0xE8, 0xF0, 255} : ColorRgba{0x26, 0x26, 0x2B, 255};
    ColorRgba lang_badge_fg = is_light_footer ? ColorRgba{0x64, 0x74, 0x8B, 255} : ColorRgba{0xA1, 0xA1, 0xAA, 255};
    DrawRoundedBoxGdi(hdc, lang_badge_rc, DesignSystem::ScaleForDpi(6, m.dpi), lang_badge_bg, lang_badge_bg, 0);
    SelectObject(hdc, hFontSmallBold);
    SetTextColor(hdc, lang_badge_fg.ToWin32ColorRef());
    DrawTextW(hdc, wlang_code.c_str(), -1, &lang_badge_rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    RECT language_label_rc{language_icon_rc.right + f_gap_x, sidebar_language_rc.top,
                           lang_badge_rc.left - DesignSystem::ScaleForDpi(6, m.dpi), sidebar_language_rc.bottom};
    SelectObject(hdc, hFontBody);
    SetTextColor(hdc, language_hovered ? pal.text_primary.ToWin32ColorRef() : (is_light_footer ? ColorRgba{0x47, 0x55, 0x69, 255}.ToWin32ColorRef() : ColorRgba{0xA1, 0xA1, 0xAA, 255}.ToWin32ColorRef()));
    const std::wstring language_text = Utf8ToW(GetLocalizationManager().Translate("Language"));
    DrawTextW(hdc, language_text.c_str(), -1, &language_label_rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    RECT sidebar_settings_rc = ToWinRect(geom.sidebar_settings_rect);
    bool settings_hovered = view.GetHoveredDetailsBtnIndex() == -2;
    if (settings_hovered) {
        DrawRoundedBoxGdi(hdc, sidebar_settings_rc, DesignSystem::ScaleForDpi(8, m.dpi),
            is_light_footer ? ColorRgba{0xEA, 0xEC, 0xEF, 255} : ColorRgba{0x22, 0x22, 0x26, 255}, ColorRgba{0, 0, 0, 0}, 0);
    }
    int s_icon_y_off = (sidebar_settings_rc.bottom - sidebar_settings_rc.top - f_icon_s) / 2;
    RECT sidebar_gear_rc{sidebar_settings_rc.left + f_pad_x, sidebar_settings_rc.top + s_icon_y_off,
                         sidebar_settings_rc.left + f_pad_x + f_icon_s, sidebar_settings_rc.top + s_icon_y_off + f_icon_s};
    DrawGearGlyphGdi(hdc, sidebar_gear_rc, settings_hovered ? pal.accent_primary : (is_light_footer ? ColorRgba{0x64, 0x74, 0x8B, 255} : ColorRgba{0x74, 0x74, 0x7E, 255}));
    RECT settings_label_rc{sidebar_gear_rc.right + f_gap_x, sidebar_settings_rc.top,
                           sidebar_settings_rc.right - DesignSystem::ScaleForDpi(8, m.dpi), sidebar_settings_rc.bottom};
    SelectObject(hdc, hFontBody);
    SetTextColor(hdc, settings_hovered ? pal.text_primary.ToWin32ColorRef() : (is_light_footer ? ColorRgba{0x47, 0x55, 0x69, 255}.ToWin32ColorRef() : ColorRgba{0xA1, 0xA1, 0xAA, 255}.ToWin32ColorRef()));
    const std::wstring settings_text = Utf8ToW(GetLocalizationManager().Translate("Settings"));
    DrawTextW(hdc, settings_text.c_str(), -1, &settings_label_rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

}

void PaintToolbarControlsRegion(const PaintFrameContext& pf) {
    HDC hdc = pf.hdc; DesktopView& view = pf.view; const auto& pal = pf.pal;
    const auto& geom = pf.geom; const auto& m = pf.m;
    HWND hwnd = pf.hwnd; (void)hwnd;
    const bool compact_sidebar_paint = geom.sidebar_rect.width() <= DesignSystem::ScaleForDpi(168, m.dpi); (void)compact_sidebar_paint;
    HFONT hFontBody = pf.hFontBody; HFONT hFontBold = pf.hFontBold; HFONT hFontSmall = pf.hFontSmall; HFONT hFontSmallBold = pf.hFontSmallBold;
    (void)hFontBody; (void)hFontBold; (void)hFontSmall; (void)hFontSmallBold;
    // 1. Toolbar in the main content region.
    RECT tb_rc = ToWinRect(geom.toolbar_rect);
    FillRectSolid(hdc, tb_rc, (pal.mode == ThemeMode::kLight) ? ColorRgba{0xFF, 0xFF, 0xFF, 255} : pal.surface_primary);
    RECT tb_div{tb_rc.left, tb_rc.bottom - 1, tb_rc.right, tb_rc.bottom};
    FillRectSolid(hdc, tb_div, pal.border_subtle);

    // 1.1 + Add download Pill Button (smooth hover and press)
    RECT add_rc = ToWinRect(geom.add_download_button_rect);
    bool add_hovered = (view.GetHoveredToolbarIndex() == 0);
    bool add_pressed = (view.GetAnimationState().pressed_toolbar_idx == 0);
    float add_hp = add_hovered ? view.GetAnimationState().ComputeTransitionProgress(view.GetAnimationState().toolbar_hover_start_ms, 140) : 0.0f;
    ColorRgba add_bg = pal.accent_primary;
    if (add_pressed) {
        add_bg = pal.accent_primary.Interpolate(ColorRgba{0x00, 0x00, 0x00, 255}, 0.15f);
    } else if (add_hp > 0.0f) {
        add_bg = pal.accent_primary.Interpolate(pal.accent_hover, add_hp);
    }
    DrawRoundedBoxGdi(hdc, add_rc, DesignSystem::ScaleForDpi(6, m.dpi), add_bg, add_bg, 0);
    SelectObject(hdc, compact_sidebar_paint ? hFontSmallBold : hFontBold);
    SetTextColor(hdc, RGB(255, 255, 255));
    std::wstring add_download_text = L"+ " + Utf8ToW(GetLocalizationManager().Translate("Add Download"));
    DrawTextW(hdc, add_download_text.c_str(), -1, &add_rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    // 1.2 Sort Dropdown
    RECT sort_rc = ToWinRect(geom.sort_dropdown_rect);
    if (sort_rc.right > sort_rc.left) {
        DrawRoundedBoxGdi(hdc, sort_rc, DesignSystem::ScaleForDpi(6, m.dpi), pal.surface_elevated, pal.border_subtle, 1);
        const bool sort_compact = (sort_rc.right - sort_rc.left <= DesignSystem::ScaleForDpi(60, m.dpi));
        DrawHamburgerGlyphGdi(hdc, sort_rc.left + DesignSystem::ScaleForDpi(sort_compact ? 11 : 14, m.dpi),
            sort_rc.top + (sort_rc.bottom - sort_rc.top) / 2 - 5, 12, 10, pal.text_muted);
        if (!sort_compact) {
            RECT sort_txt_rc{sort_rc.left + 32, sort_rc.top, sort_rc.right - 18, sort_rc.bottom};
            SetTextColor(hdc, pal.text_primary.ToWin32ColorRef());
            std::wstring sort_label = Utf8ToW(GetLocalizationManager().Translate("Sort"));
            DrawTextW(hdc, sort_label.c_str(), -1, &sort_txt_rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        }
        DrawCaretGlyphGdi(hdc, sort_rc.right - DesignSystem::ScaleForDpi(12, m.dpi),
            sort_rc.top + (sort_rc.bottom - sort_rc.top) / 2, pal.text_muted, false);
    }

    // 1.3 Filter Dropdown
    RECT filter_rc = ToWinRect(geom.filter_dropdown_rect);
    if (filter_rc.right > filter_rc.left) {
        DrawRoundedBoxGdi(hdc, filter_rc, DesignSystem::ScaleForDpi(6, m.dpi), pal.surface_elevated, pal.border_subtle, 1);
        {
            Gdiplus::Graphics gFilt(hdc);
            gFilt.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            Gdiplus::Pen pFilt(Gdiplus::Color(pal.text_muted.a, pal.text_muted.r, pal.text_muted.g, pal.text_muted.b), 1.4f);
            pFilt.SetStartCap(Gdiplus::LineCapRound);
            pFilt.SetEndCap(Gdiplus::LineCapRound);
            pFilt.SetLineJoin(Gdiplus::LineJoinRound);
            float fx = static_cast<float>(filter_rc.left + DesignSystem::ScaleForDpi(10, m.dpi));
            float fs = static_cast<float>(DesignSystem::ScaleForDpi(12, m.dpi));
            float fy = static_cast<float>(filter_rc.top + (filter_rc.bottom - filter_rc.top - static_cast<int>(fs)) / 2);
            Gdiplus::PointF funnel[7] = {
                {fx, fy + 1.0f},
                {fx + fs, fy + 1.0f},
                {fx + fs * 0.62f, fy + fs * 0.52f},
                {fx + fs * 0.62f, fy + fs - 1.0f},
                {fx + fs * 0.38f, fy + fs - 2.5f},
                {fx + fs * 0.38f, fy + fs * 0.52f},
                {fx, fy + 1.0f}
            };
            gFilt.DrawLines(&pFilt, funnel, 7);
        }
        const bool filt_compact = (filter_rc.right - filter_rc.left <= DesignSystem::ScaleForDpi(92, m.dpi));
        RECT filter_txt_rc{filter_rc.left + DesignSystem::ScaleForDpi(28, m.dpi), filter_rc.top,
                           filter_rc.right - DesignSystem::ScaleForDpi(18, m.dpi), filter_rc.bottom};
        SetTextColor(hdc, pal.text_primary.ToWin32ColorRef());
        std::wstring wcat = (view.GetSelectedCategory() == SidebarCategory::kAllDownloads)
            ? (filt_compact ? Utf8ToW(GetLocalizationManager().Translate("All")) : Utf8ToW(GetLocalizationManager().Translate("All Files")))
            : Utf8ToW(view.CategoryToLabel(view.GetSelectedCategory()));
        DrawTextW(hdc, wcat.c_str(), -1, &filter_txt_rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        DrawCaretGlyphGdi(hdc, filter_rc.right - DesignSystem::ScaleForDpi(12, m.dpi),
            filter_rc.top + (filter_rc.bottom - filter_rc.top) / 2, pal.text_muted, false);
    }

    RECT theme_rc = ToWinRect(geom.theme_button_rect);
    POINT theme_cursor{};
    GetCursorPos(&theme_cursor);
    ScreenToClient(hwnd, &theme_cursor);
    const bool theme_hovered = geom.theme_button_rect.Contains(theme_cursor.x, theme_cursor.y);
    const bool theme_pressed = view.GetAnimationState().pressed_toolbar_idx == -2;
    const ColorRgba theme_button_bg = theme_pressed ? pal.surface_pressed :
        (theme_hovered ? pal.surface_hover : pal.surface_primary);
    DrawRoundedBoxGdi(hdc, theme_rc, DesignSystem::ScaleForDpi(8, m.dpi),
        theme_button_bg, pal.border_subtle, 1);
    ColorRgba theme_icon_col = theme_hovered ? pal.accent_primary : pal.text_secondary;
    DrawThemeGlyphGdi(hdc, theme_rc, theme_icon_col, theme_button_bg,
        pal.mode == ThemeMode::kLight);

    // 1.4 Tools & Global Menu Button
    RECT tools_rc = ToWinRect(geom.tools_button_rect);
    if (tools_rc.right > tools_rc.left) {
        const bool tools_hovered = geom.tools_button_rect.Contains(theme_cursor.x, theme_cursor.y);
        const bool tools_pressed = view.GetAnimationState().pressed_toolbar_idx == -3;
        const ColorRgba tools_bg = tools_pressed ? pal.surface_pressed :
            (tools_hovered ? pal.surface_hover : pal.surface_primary);
        DrawRoundedBoxGdi(hdc, tools_rc, DesignSystem::ScaleForDpi(8, m.dpi), tools_bg, pal.border_subtle, 1);
        ColorRgba tools_icon_col = tools_hovered ? pal.accent_primary : pal.text_secondary;
        const bool tools_compact = (tools_rc.right - tools_rc.left <= DesignSystem::ScaleForDpi(44, m.dpi));
        int glyph_x = tools_compact
            ? (tools_rc.left + (tools_rc.right - tools_rc.left - 12) / 2)
            : (tools_rc.left + DesignSystem::ScaleForDpi(10, m.dpi));
        DrawHamburgerGlyphGdi(hdc, glyph_x, tools_rc.top + (tools_rc.bottom - tools_rc.top) / 2 - 5, 12, 10, tools_icon_col);
        if (!tools_compact) {
            RECT tools_txt_rc{glyph_x + DesignSystem::ScaleForDpi(16, m.dpi), tools_rc.top,
                              tools_rc.right - DesignSystem::ScaleForDpi(6, m.dpi), tools_rc.bottom};
            SelectObject(hdc, hFontBody);
            SetTextColor(hdc, tools_hovered ? pal.text_primary.ToWin32ColorRef() : pal.text_secondary.ToWin32ColorRef());
            std::wstring tools_label = Utf8ToW(GetLocalizationManager().Translate("Tools"));
            DrawTextW(hdc, tools_label.c_str(), -1, &tools_txt_rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        }
    }

}

void PaintToolbarActionsAndSearchRegion(const PaintFrameContext& pf) {
    HDC hdc = pf.hdc; DesktopView& view = pf.view; const auto& pal = pf.pal;
    const auto& geom = pf.geom; const auto& m = pf.m;
    HFONT hFontBody = pf.hFontBody; HFONT hFontBold = pf.hFontBold; HFONT hFontSmall = pf.hFontSmall; HFONT hFontSmallBold = pf.hFontSmallBold;
    HWND hwnd = pf.hwnd; (void)hwnd;
    const bool compact_sidebar_paint = geom.sidebar_rect.width() <= DesignSystem::ScaleForDpi(168, m.dpi); (void)compact_sidebar_paint;
    Win32WindowContext* ctx = pf.ctx; (void)ctx;
    (void)hFontBody; (void)hFontBold; (void)hFontSmall; (void)hFontSmallBold;
    RECT tb_rc = ToWinRect(geom.toolbar_rect); (void)tb_rc;
    // 1.5 Dynamic Context Action Buttons (macOS segmented action cluster)
    int first_icon_idx = -1;
    int last_icon_idx = -1;
    for (size_t btn_idx = 1; btn_idx < geom.toolbar_buttons.size() - 1; ++btn_idx) {
        const auto& btn = geom.toolbar_buttons[btn_idx];
        if (btn.rect.width() <= 0 || btn.rect.height() <= 0) continue;
        const bool is_icon_action = btn.action_id == ToolbarActionId::kStart ||
            btn.action_id == ToolbarActionId::kPause || btn.action_id == ToolbarActionId::kRemove;
        if (is_icon_action) {
            if (first_icon_idx == -1) first_icon_idx = static_cast<int>(btn_idx);
            last_icon_idx = static_cast<int>(btn_idx);
        }
    }

    if (first_icon_idx != -1 && last_icon_idx != -1) {
        RECT first_rc = ToWinRect(geom.toolbar_buttons[first_icon_idx].rect);
        RECT last_rc = ToWinRect(geom.toolbar_buttons[last_icon_idx].rect);
        RECT group_rc{
            std::min(first_rc.left, last_rc.left),
            first_rc.top,
            std::max(first_rc.right, last_rc.right),
            first_rc.bottom
        };
        ColorRgba grp_bg = (pal.mode == ThemeMode::kLight) ? ColorRgba{0xF1, 0xF5, 0xF9, 255} : ColorRgba{0x26, 0x26, 0x2A, 255};
        ColorRgba grp_border = (pal.mode == ThemeMode::kLight) ? ColorRgba{0xE2, 0xE8, 0xF0, 255} : ColorRgba{0x34, 0x34, 0x38, 255};
        DrawRoundedBoxGdi(hdc, group_rc, DesignSystem::ScaleForDpi(6, m.dpi), grp_bg, grp_border, 1);

        for (int idx = first_icon_idx; idx < last_icon_idx; ++idx) {
            RECT btn_rc = ToWinRect(geom.toolbar_buttons[idx].rect);
            RECT div_rc{btn_rc.right - 1, group_rc.top + DesignSystem::ScaleForDpi(4, m.dpi), btn_rc.right, group_rc.bottom - DesignSystem::ScaleForDpi(4, m.dpi)};
            FillRectSolid(hdc, div_rc, grp_border);
        }
    }

    for (size_t btn_idx = 1; btn_idx < geom.toolbar_buttons.size() - 1; ++btn_idx) {
        const auto& btn = geom.toolbar_buttons[btn_idx];
        if (btn.rect.width() <= 0 || btn.rect.height() <= 0) continue;
        RECT brc = ToWinRect(btn.rect);
        bool hovered = (view.GetHoveredToolbarIndex() == static_cast<int>(btn_idx));
        bool pressed = (view.GetAnimationState().pressed_toolbar_idx == static_cast<int>(btn_idx));

        const bool is_start_all = btn.action_id == ToolbarActionId::kStartAll;
        const bool is_pause_all = btn.action_id == ToolbarActionId::kPauseAll;
        const bool is_clear_history = btn.action_id == ToolbarActionId::kClearHistory;
        const bool is_icon_action = btn.action_id == ToolbarActionId::kStart ||
            btn.action_id == ToolbarActionId::kPause || btn.action_id == ToolbarActionId::kRemove;

        bool has_selection = !view.GetSelectedTaskId().empty();

        if (is_icon_action) {
            if ((hovered || pressed) && has_selection) {
                ColorRgba btn_bg = hovered ? pal.surface_hover : pal.surface_pressed;
                DrawRoundedBoxGdi(hdc, brc, DesignSystem::ScaleForDpi(4, m.dpi), btn_bg, ColorRgba{0, 0, 0, 0}, 0);
            }
        } else {
            // Secondary button pill styling
            ColorRgba pill_bg = hovered ? pal.surface_hover : (pressed ? pal.surface_pressed : pal.surface_elevated);
            ColorRgba pill_border = (pal.mode == ThemeMode::kLight) ? ColorRgba{0xE2, 0xE8, 0xF0, 255} : ColorRgba{0x2E, 0x2E, 0x34, 255};
            DrawRoundedBoxGdi(hdc, brc, DesignSystem::ScaleForDpi(6, m.dpi), pill_bg, pill_border, 1);
        }

        SelectObject(hdc, hFontSmallBold);
        ColorRgba txt_col = hovered ? pal.text_primary : pal.text_secondary;
        if (is_icon_action && !has_selection) {
            txt_col.a = 90;
        }

        if (is_icon_action) {
            RECT glyph_rc{brc.left + DesignSystem::ScaleForDpi(9, m.dpi), brc.top + DesignSystem::ScaleForDpi(9, m.dpi),
                brc.right - DesignSystem::ScaleForDpi(9, m.dpi), brc.bottom - DesignSystem::ScaleForDpi(9, m.dpi)};
            if (btn.action_id == ToolbarActionId::kStart) {
                DrawPlayGlyphGdi(hdc, glyph_rc, txt_col);
            } else if (btn.action_id == ToolbarActionId::kPause) {
                DrawPauseGlyphGdi(hdc, glyph_rc, txt_col);
            } else {
                DrawTrashGlyphGdi(hdc, glyph_rc, txt_col);
            }
            continue;
        }

        SetTextColor(hdc, txt_col.ToWin32ColorRef());
        std::wstring wlbl = Utf8ToW(btn.label);
        RECT label_rc = brc;
        const bool is_compact_batch = (brc.right - brc.left <= DesignSystem::ScaleForDpi(72, m.dpi));
        if (is_compact_batch && (is_start_all || is_pause_all || is_clear_history)) {
            int g_pad_l = DesignSystem::ScaleForDpi(8, m.dpi);
            int g_sz = DesignSystem::ScaleForDpi(10, m.dpi);
            int g_top = brc.top + (brc.bottom - brc.top - g_sz) / 2;
            RECT glyph_rc{brc.left + g_pad_l, g_top, brc.left + g_pad_l + g_sz, g_top + g_sz};
            if (is_start_all) {
                DrawPlayGlyphGdi(hdc, glyph_rc, txt_col);
                wlbl = L"All";
            } else if (is_pause_all) {
                DrawPauseGlyphGdi(hdc, glyph_rc, txt_col);
                wlbl = L"All";
            } else {
                RECT trash_rc{brc.left + DesignSystem::ScaleForDpi(7, m.dpi), brc.top + (brc.bottom - brc.top - DesignSystem::ScaleForDpi(12, m.dpi)) / 2,
                              brc.left + DesignSystem::ScaleForDpi(19, m.dpi), brc.top + (brc.bottom - brc.top + DesignSystem::ScaleForDpi(12, m.dpi)) / 2};
                DrawTrashGlyphGdi(hdc, trash_rc, txt_col);
                wlbl = L"Clear";
            }
            label_rc.left = glyph_rc.right + DesignSystem::ScaleForDpi(5, m.dpi);
            label_rc.right = brc.right - DesignSystem::ScaleForDpi(5, m.dpi);
            DrawTextW(hdc, wlbl.c_str(), -1, &label_rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            continue;
        }
        if (is_start_all) {
            DrawPlayGlyphGdi(hdc, {brc.left + DesignSystem::ScaleForDpi(10, m.dpi), brc.top + DesignSystem::ScaleForDpi(11, m.dpi),
                brc.left + DesignSystem::ScaleForDpi(22, m.dpi), brc.bottom - DesignSystem::ScaleForDpi(11, m.dpi)}, txt_col);
            label_rc.left = brc.left + DesignSystem::ScaleForDpi(28, m.dpi);
            label_rc.right = brc.right - DesignSystem::ScaleForDpi(6, m.dpi);
        } else if (is_pause_all) {
            DrawPauseGlyphGdi(hdc, {brc.left + DesignSystem::ScaleForDpi(10, m.dpi), brc.top + DesignSystem::ScaleForDpi(11, m.dpi),
                brc.left + DesignSystem::ScaleForDpi(22, m.dpi), brc.bottom - DesignSystem::ScaleForDpi(11, m.dpi)}, txt_col);
            label_rc.left = brc.left + DesignSystem::ScaleForDpi(28, m.dpi);
            label_rc.right = brc.right - DesignSystem::ScaleForDpi(6, m.dpi);
        } else if (is_clear_history) {
            RECT broom_rc{brc.left + DesignSystem::ScaleForDpi(10, m.dpi), brc.top + DesignSystem::ScaleForDpi(10, m.dpi),
                          brc.left + DesignSystem::ScaleForDpi(22, m.dpi), brc.bottom - DesignSystem::ScaleForDpi(10, m.dpi)};
            DrawTrashGlyphGdi(hdc, broom_rc, txt_col);
            label_rc.left = brc.left + DesignSystem::ScaleForDpi(28, m.dpi);
            label_rc.right = brc.right - DesignSystem::ScaleForDpi(6, m.dpi);
        }
        DrawTextW(hdc, wlbl.c_str(), -1, &label_rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    }

    // 1.6 Search Capsule (macOS Search Bar with 8px radius)
    RECT search_rc = ToWinRect(geom.search_box_rect);
    DrawRoundedBoxGdi(hdc, search_rc, DesignSystem::ScaleForDpi(8, m.dpi), pal.surface_elevated, pal.border_subtle, 1);
    DrawSearchGlassGdi(hdc, search_rc.left + 14, search_rc.top + (search_rc.bottom - search_rc.top) / 2 - 6, 13, pal.text_muted);
    const bool modal_overlay_active = view.IsSettingsCenterOpen() || (ctx && !ctx->conflict_dialog_task_id.empty());
    if (!ctx || !ctx->hSearchEdit || modal_overlay_active) {
        RECT search_txt_rc{search_rc.left + 36, search_rc.top, search_rc.right - 14, search_rc.bottom};
        SelectObject(hdc, hFontSmall);
        const std::string& q = view.GetSearchQuery();
        SetTextColor(hdc, (q.empty() ? pal.text_muted : pal.text_primary).ToWin32ColorRef());
        std::wstring search_disp = q.empty() ? L"Search downloads..." : Utf8ToW(q);
        DrawTextW(hdc, search_disp.c_str(), -1, &search_txt_rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    }

}

void PaintTableHeaderRegion(const PaintFrameContext& pf) {
    HDC hdc = pf.hdc; DesktopView& view = pf.view; const auto& pal = pf.pal;
    const auto& geom = pf.geom; const auto& m = pf.m;
    HFONT hFontSmallBold = pf.hFontSmallBold;
    PAINTSTRUCT ps{}; ps.rcPaint = pf.paint_rc;
    // 2. Table Column Headers (Apple muted uppercase subheadings)
    RECT header_rc = ToWinRect(geom.table_header_rect);
    DrawCheckboxGdi(hdc, ToWinRect(geom.select_all_checkbox_rect), view.IsSelectAllChecked(), pal);
    SelectObject(hdc, hFontSmallBold);
    SetTextColor(hdc, pal.text_muted.ToWin32ColorRef());
    RECT clip_hdr_rc{};
    bool needs_header = (IntersectRect(&clip_hdr_rc, &ps.rcPaint, &header_rc) != 0);
    if (needs_header) {
    for (size_t col_idx = 0; col_idx < geom.table_columns.size(); ++col_idx) {
        const auto& col = geom.table_columns[col_idx];
        if (col.rect.width() <= 0) continue;
        RECT crc = ToWinRect(col.rect);
        std::wstring wt = Utf8ToW(col.title);
        UINT align_flags = (col.sort_column == SortColumn::kSize || col.sort_column == SortColumn::kSpeed ||
                            col.sort_column == SortColumn::kDownloadType || col.sort_column == SortColumn::kCreatedAt)
            ? (DT_RIGHT | DT_VCENTER | DT_SINGLELINE)
            : (DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        if (align_flags & DT_RIGHT) {
            const bool is_rightmost_col = (crc.right >= header_rc.right - 2);
            crc.right -= DesignSystem::ScaleForDpi(is_rightmost_col ? 16 : 8, m.dpi);
        } else if (col.sort_column == SortColumn::kStatus) {
            crc.left += DesignSystem::ScaleForDpi(16, m.dpi);
        } else if (col.sort_column == SortColumn::kFileName) {
            crc.left += DesignSystem::ScaleForDpi(52, m.dpi);
        }
        DrawTextW(hdc, wt.c_str(), -1, &crc, align_flags);
    }
    RECT hdr_div{header_rc.left, header_rc.bottom - 1, header_rc.right, header_rc.bottom};
    FillRectSolid(hdc, hdr_div, pal.border_subtle);
    }

}

void PaintEmptyTaskListState(const PaintFrameContext& pf) {
    HDC hdc = pf.hdc; DesktopView& view = pf.view; const auto& pal = pf.pal;
    const auto& geom = pf.geom; const auto& m = pf.m;
    HFONT hFontTitle = pf.hFontTitle; HFONT hFontBody = pf.hFontBody; HFONT hFontBold = pf.hFontBold; HFONT hFontSmall = pf.hFontSmall; HFONT hFontSmallBold = pf.hFontSmallBold;
    (void)hFontTitle; (void)hFontBody; (void)hFontBold; (void)hFontSmall; (void)hFontSmallBold;
        RECT empty_rc = ToWinRect(geom.table_body_rect);
        int empty_h = empty_rc.bottom - empty_rc.top;
        int empty_w = empty_rc.right - empty_rc.left;
        int center_y = empty_rc.top + empty_h / 2;
        int box_w = std::min(DesignSystem::ScaleForDpi(480, m.dpi), std::max(DesignSystem::ScaleForDpi(280, m.dpi), empty_w - 60));
        int box_left = empty_rc.left + (empty_w - box_w) / 2;

        // Card container for empty state
        RECT card_rc{box_left, center_y - DesignSystem::ScaleForDpi(80, m.dpi),
                     box_left + box_w, center_y + DesignSystem::ScaleForDpi(75, m.dpi)};
        DrawRoundedBoxGdi(hdc, card_rc, DesignSystem::ScaleForDpi(12, m.dpi),
                          pal.surface_primary, pal.border_subtle, 1);

        // Heading title
        RECT title_rc{card_rc.left + 16, card_rc.top + DesignSystem::ScaleForDpi(16, m.dpi),
                      card_rc.right - 16, card_rc.top + DesignSystem::ScaleForDpi(42, m.dpi)};
        SelectObject(hdc, hFontBold);
        SetTextColor(hdc, pal.text_primary.ToWin32ColorRef());
        std::wstring title_str = (view.GetSelectedCategory() == SidebarCategory::kAllDownloads) ? L"No Downloads in Queue" : L"No Items in this Category";
        DrawTextW(hdc, title_str.c_str(), -1, &title_rc, DT_CENTER | DT_TOP | DT_SINGLELINE);

        // Subtitle guidance message
        RECT msg_rc{card_rc.left + 20, card_rc.top + DesignSystem::ScaleForDpi(44, m.dpi),
                    card_rc.right - 20, card_rc.top + DesignSystem::ScaleForDpi(96, m.dpi)};
        SelectObject(hdc, hFontBody);
        SetTextColor(hdc, pal.text_secondary.ToWin32ColorRef());
        std::wstring emsg = Utf8ToW(view.GetEmptyStateMessage());
        DrawTextW(hdc, emsg.c_str(), -1, &msg_rc, DT_CENTER | DT_TOP | DT_WORDBREAK);

        // Action hint pill / shortcut
        RECT hint_rc{card_rc.left + (box_w - DesignSystem::ScaleForDpi(200, m.dpi)) / 2,
                     card_rc.bottom - DesignSystem::ScaleForDpi(38, m.dpi),
                     card_rc.left + (box_w + DesignSystem::ScaleForDpi(200, m.dpi)) / 2,
                     card_rc.bottom - DesignSystem::ScaleForDpi(12, m.dpi)};
        DrawRoundedBoxGdi(hdc, hint_rc, DesignSystem::ScaleForDpi(6, m.dpi),
                          pal.surface_hover, pal.border_subtle, 1);
        SelectObject(hdc, hFontSmallBold);
        SetTextColor(hdc, pal.accent_primary.ToWin32ColorRef());
        DrawTextW(hdc, L"Press Ctrl+N to Add URL", -1, &hint_rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
}

std::vector<FormattedTaskRow> PaintTaskRowsRegion(const PaintFrameContext& pf) {
    HDC hdc = pf.hdc; DesktopView& view = pf.view; const auto& pal = pf.pal;
    const auto& geom = pf.geom; const auto& m = pf.m;
    Win32WindowContext* ctx = pf.ctx; (void)ctx;
    HFONT hFontTitle = pf.hFontTitle; HFONT hFontBody = pf.hFontBody; HFONT hFontBold = pf.hFontBold; HFONT hFontSmall = pf.hFontSmall; HFONT hFontSmallBold = pf.hFontSmallBold;
    (void)hFontTitle; (void)hFontBody; (void)hFontBold; (void)hFontSmall; (void)hFontSmallBold;
    PAINTSTRUCT ps{}; ps.rcPaint = pf.paint_rc;
    // 3. Task Rows
    RECT table_body_winrc = ToWinRect(geom.table_body_rect);
    RECT clip_check_rc{};
    bool needs_rows = (IntersectRect(&clip_check_rc, &ps.rcPaint, &table_body_winrc) != 0);
    auto rows = needs_rows ? view.BuildVisibleTaskRows(view.GetScrollOffset(), geom.task_rows.size()) : std::vector<FormattedTaskRow>{};
    if (needs_rows && rows.empty()) { PaintEmptyTaskListState(pf); }
    else if (needs_rows) {
        Gdiplus::Graphics gStat(hdc);
        gStat.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        for (size_t i = 0; i < rows.size() && i < geom.task_rows.size(); ++i) {
            const auto& rl = geom.task_rows[i];
            RECT rrc = ToWinRect(rl.row_rect);
            RECT row_clip{};
            if (!IntersectRect(&row_clip, &ps.rcPaint, &rrc)) continue;
            const auto& r = rows[i];

            // Selection keeps its short animation, but pointer hover changes
            // immediately when WM_MOUSEMOVE invalidates the old and new rows.
            {
                bool is_selected = r.selected;
                bool is_hovered = (view.GetHoveredRowIndex() == static_cast<int>(i));
                const auto& anim = view.GetAnimationState();
                if (is_selected) {
                    float sel_p = anim.ComputeTransitionProgress(anim.row_select_start_ms, 120);
                    ColorRgba row_col = ColorRgba{0x00, 0x00, 0x00, 0}.Interpolate(pal.surface_selected, sel_p);
                    FillRectSolid(hdc, rrc, row_col);
                    // Crisp 3px vertical accent bar flush against the left edge
                    RECT sel_bar{rrc.left, rrc.top, rrc.left + DesignSystem::ScaleForDpi(3, m.dpi), rrc.bottom};
                    FillRectSolid(hdc, sel_bar, pal.accent_primary);
                } else if (is_hovered) {
                    FillRectSolid(hdc, rrc, pal.surface_hover);
                }
            }

            // Subtle separator line with left inset (48px)
            RECT row_div{rrc.left + DesignSystem::ScaleForDpi(48, m.dpi), rrc.bottom - 1, rrc.right - DesignSystem::ScaleForDpi(16, m.dpi), rrc.bottom};
            FillRectSolid(hdc, row_div, pal.border_subtle);

            RECT chk_rc = ToWinRect(rl.checkbox_rect);
            DrawCheckboxGdi(hdc, chk_rc, r.checked, pal);

            // Icon placed directly after checkbox
            int icon_w = DesignSystem::ScaleForDpi(26, m.dpi);
            int icon_h = DesignSystem::ScaleForDpi(26, m.dpi);
            int icon_x = chk_rc.right + DesignSystem::ScaleForDpi(10, m.dpi);
            int icon_y = rrc.top + (rrc.bottom - rrc.top - icon_h) / 2;
            DrawFileTypeIconGdi(hdc, icon_x, icon_y, icon_w, icon_h, r, pal);

            SelectObject(hdc, hFontBold);
            const ColorRgba row_primary_text = pal.text_primary;
            SetTextColor(hdc, row_primary_text.ToWin32ColorRef());
            int name_right = std::min(rl.filename_rect.right, geom.table_columns[0].rect.right);
            
            // Clean row presentation according to Design Vision Part 3.E
            // Show inline progress bar ONLY when 0% < progress < 100%
            const bool show_progress_bar = (r.state != TaskState::kCompleted && r.progress_fraction > 0.001 && r.progress_fraction < 0.999);
            if (!show_progress_bar) {
                // Single-line centered vertically with high-contrast text, NO empty/finished progress bar
                int cy = rrc.top + (rrc.bottom - rrc.top) / 2;
                RECT fn_rc{icon_x + icon_w + DesignSystem::ScaleForDpi(12, m.dpi), cy - DesignSystem::ScaleForDpi(12, m.dpi),
                           std::max(icon_x + icon_w + DesignSystem::ScaleForDpi(12, m.dpi), name_right - DesignSystem::ScaleForDpi(10, m.dpi)),
                           cy + DesignSystem::ScaleForDpi(13, m.dpi)};
                std::wstring wfn = Utf8ToW(r.display_filename);
                if (fn_rc.right > fn_rc.left) {
                    std::wstring trunc_fn = MiddleTruncateFilename(hdc, wfn, fn_rc.right - fn_rc.left);
                    DrawTextW(hdc, trunc_fn.c_str(), -1, &fn_rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
                }
            } else {
                // In-Progress / Paused (>0%): Filename on top, sleek progress bar beneath with clean 6px+ gap
                RECT fn_rc{icon_x + icon_w + DesignSystem::ScaleForDpi(12, m.dpi), rrc.top + DesignSystem::ScaleForDpi(3, m.dpi),
                           std::max(icon_x + icon_w + DesignSystem::ScaleForDpi(12, m.dpi), name_right - DesignSystem::ScaleForDpi(10, m.dpi)),
                           rrc.top + DesignSystem::ScaleForDpi(22, m.dpi)};
                std::wstring wfn = Utf8ToW(r.display_filename);
                if (fn_rc.right > fn_rc.left) {
                    std::wstring trunc_fn = MiddleTruncateFilename(hdc, wfn, fn_rc.right - fn_rc.left);
                    DrawTextW(hdc, trunc_fn.c_str(), -1, &fn_rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
                }

                int bar_x = fn_rc.left;
                int bar_y = rrc.top + DesignSystem::ScaleForDpi(33, m.dpi);
                int bar_max_w = std::min(DesignSystem::ScaleForDpi(220, m.dpi), std::max(0, static_cast<int>(fn_rc.right - fn_rc.left)));
                int bar_h = DesignSystem::ScaleForDpi(3, m.dpi);
                if (bar_max_w > 0) {
                    RECT track_rc{bar_x, bar_y, bar_x + bar_max_w, bar_y + bar_h};
                    DrawRoundedBoxGdi(hdc, track_rc, 2, pal.progress_track, pal.progress_track, 0);

                    auto& interp_map = view.GetAnimationState().progress_interpolated;
                    float actual_frac = static_cast<float>(std::clamp(r.progress_fraction, 0.0, 1.0));
                    float disp_frac = actual_frac;
                    if (view.GetAnimationState().IsActive()) {
                        auto it = interp_map.find(r.task_id);
                        if (it == interp_map.end()) {
                            interp_map[r.task_id] = actual_frac;
                            disp_frac = actual_frac;
                        } else {
                            float prev = it->second;
                            float next = prev + (actual_frac - prev) * 0.15f;
                            it->second = next;
                            disp_frac = next;
                        }
                    }
                    int fill_w = static_cast<int>(static_cast<double>(bar_max_w) * disp_frac);
                    if (fill_w > 0) {
                        ColorRgba fill_col = (r.state == TaskState::kDownloading)
                            ? pal.accent_primary
                            : ((pal.mode == ThemeMode::kLight) ? ColorRgba{0x64, 0x74, 0x8B, 255} : ColorRgba{0xA1, 0xA1, 0xAA, 255});
                        RECT fill_rc{bar_x, bar_y, bar_x + fill_w, bar_y + bar_h};
                        DrawRoundedBoxGdi(hdc, fill_rc, 2, fill_col, fill_col, 0);
                    }
                }
            }

            // Column 1: Size
            if (geom.table_columns.size() > 1 && geom.table_columns[1].rect.width() > 0) {
                RECT sz_rc = ToWinRect(geom.table_columns[1].rect);
                sz_rc.top = rrc.top;
                sz_rc.bottom = rrc.bottom;
                sz_rc.right -= DesignSystem::ScaleForDpi(8, m.dpi);
                SelectObject(hdc, hFontBody);
                const bool is_unknown = (r.size_text.find("Unknown") != std::string::npos || r.size_text == "—");
                SetTextColor(hdc, is_unknown ? pal.text_muted.ToWin32ColorRef() : row_primary_text.ToWin32ColorRef());
                std::wstring wsz = is_unknown ? L"—" : Utf8ToW(r.size_text);
                DrawTextW(hdc, wsz.c_str(), -1, &sz_rc, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
            }

            // Column 2: Status
            if (geom.table_columns.size() > 2 && geom.table_columns[2].rect.width() > 0) {
                RECT st_rc = ToWinRect(geom.table_columns[2].rect);
                st_rc.top = rrc.top;
                st_rc.bottom = rrc.bottom;

                int icon_sz = DesignSystem::ScaleForDpi(16, m.dpi);
                int icon_cy = (st_rc.top + st_rc.bottom) / 2;
                int icon_top = icon_cy - icon_sz / 2;
                int status_left = st_rc.left + DesignSystem::ScaleForDpi(16, m.dpi);
                RECT status_icon_rc{status_left, icon_top, status_left + icon_sz, icon_top + icon_sz};

                {
                    Gdiplus::Pen pStat(Gdiplus::Color(r.status_indicator_color.a, r.status_indicator_color.r,
                                                      r.status_indicator_color.g, r.status_indicator_color.b), 1.8f);
                    pStat.SetStartCap(Gdiplus::LineCapRound);
                    pStat.SetEndCap(Gdiplus::LineCapRound);

                    float isz = static_cast<float>(icon_sz);
                    float ifx = static_cast<float>(status_icon_rc.left);
                    float ify = static_cast<float>(icon_top);
                    float icy = static_cast<float>(icon_cy);

                    if (r.state == TaskState::kCompleted) {
                        ColorRgba chkCol = (pal.mode == ThemeMode::kLight) ? ColorRgba{0x64, 0x74, 0x8B, 255} : ColorRgba{0x71, 0x71, 0x7A, 255};
                        Gdiplus::Pen pChk(Gdiplus::Color(chkCol.a, chkCol.r, chkCol.g, chkCol.b), 1.8f);
                        pChk.SetStartCap(Gdiplus::LineCapRound);
                        pChk.SetEndCap(Gdiplus::LineCapRound);
                        Gdiplus::PointF chk_pts[3] = {
                            {ifx + 2.0f, icy + 0.5f},
                            {ifx + 5.5f, ify + isz - 3.5f},
                            {ifx + isz - 2.0f, ify + 3.0f}
                        };
                        gStat.DrawLines(&pChk, chk_pts, 3);
                    } else if (r.state == TaskState::kPaused) {
                        gStat.DrawEllipse(&pStat, ifx, ify, isz, isz);
                        gStat.DrawLine(&pStat, ifx + isz * 0.5f - 2.5f, ify + 4.0f, ifx + isz * 0.5f - 2.5f, ify + isz - 4.0f);
                        gStat.DrawLine(&pStat, ifx + isz * 0.5f + 2.5f, ify + 4.0f, ifx + isz * 0.5f + 2.5f, ify + isz - 4.0f);
                    } else {
                        float dot_r = static_cast<float>(DesignSystem::ScaleForDpi(4, m.dpi));
                        Gdiplus::SolidBrush bDot(Gdiplus::Color(r.status_indicator_color.a, r.status_indicator_color.r,
                                                               r.status_indicator_color.g, r.status_indicator_color.b));
                        gStat.FillEllipse(&bDot, ifx, icy - dot_r, dot_r * 2.0f, dot_r * 2.0f);
                    }
                }

                RECT st_txt_rc{status_left + icon_sz + 8, st_rc.top, st_rc.right - 4, st_rc.bottom};
                SelectObject(hdc, hFontBody);
                ColorRgba status_txt_col = (r.state == TaskState::kCompleted)
                    ? ((pal.mode == ThemeMode::kLight) ? ColorRgba{0x64, 0x74, 0x8B, 255} : ColorRgba{0x8E, 0x8E, 0x96, 255})
                    : r.status_indicator_color;
                SetTextColor(hdc, status_txt_col.ToWin32ColorRef());
                std::wstring wst = Utf8ToW(r.status_text);
                DrawTextW(hdc, wst.c_str(), -1, &st_txt_rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
            }

            // Column 3: Download rate
            if (geom.table_columns.size() > 3 && geom.table_columns[3].rect.width() > 0) {
                RECT dl_rc = ToWinRect(geom.table_columns[3].rect);
                dl_rc.top = rrc.top;
                dl_rc.bottom = rrc.bottom;
                dl_rc.right -= DesignSystem::ScaleForDpi(8, m.dpi);

                SelectObject(hdc, hFontBody);
                if (r.state == TaskState::kDownloading || r.state == TaskState::kProbing) {
                    SetTextColor(hdc, pal.accent_primary.ToWin32ColorRef());
                    std::wstring wspd = Utf8ToW(r.speed_text);
                    DrawTextW(hdc, wspd.c_str(), -1, &dl_rc, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
                } else {
                    SetTextColor(hdc, pal.text_muted.ToWin32ColorRef());
                    DrawTextW(hdc, L"—", -1, &dl_rc, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
                }
            }

            // Column 4: Upload rate
            if (geom.table_columns.size() > 4 && geom.table_columns[4].rect.width() > 0) {
                RECT ul_rc = ToWinRect(geom.table_columns[4].rect);
                ul_rc.top = rrc.top;
                ul_rc.bottom = rrc.bottom;
                const bool ul_is_outer = (geom.table_columns.size() <= 5 || geom.table_columns[5].rect.width() <= 0);
                ul_rc.right -= DesignSystem::ScaleForDpi(ul_is_outer ? 16 : 8, m.dpi);
                SelectObject(hdc, hFontBody);
                if (!r.upload_speed_text.empty() && r.upload_speed_text != "0 B/s") {
                    SetTextColor(hdc, pal.text_secondary.ToWin32ColorRef());
                    std::wstring wul = Utf8ToW(r.upload_speed_text);
                    DrawTextW(hdc, wul.c_str(), -1, &ul_rc, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
                } else {
                    SetTextColor(hdc, pal.text_muted.ToWin32ColorRef());
                    DrawTextW(hdc, L"—", -1, &ul_rc, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
                }
            }

            // Column 5: Added Timestamp
            if (geom.table_columns.size() > 5 && geom.table_columns[5].rect.width() > 0) {
                RECT add_time_rc = ToWinRect(geom.table_columns[5].rect);
                add_time_rc.top = rrc.top;
                add_time_rc.bottom = rrc.bottom;
                add_time_rc.right -= DesignSystem::ScaleForDpi(16, m.dpi);
                SelectObject(hdc, hFontBody);
                SetTextColor(hdc, pal.text_secondary.ToWin32ColorRef());
                std::wstring wadd = Utf8ToW(r.added_time_text);
                DrawTextW(hdc, wadd.c_str(), -1, &add_time_rc, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
            }
        }
    }

    return rows;
}

void PaintScrollbarAndFooterRegion(const PaintFrameContext& pf, const std::vector<FormattedTaskRow>& rows) {
    HDC hdc = pf.hdc; DesktopView& view = pf.view; const auto& pal = pf.pal;
    const auto& geom = pf.geom; const auto& m = pf.m; Win32WindowContext* ctx = pf.ctx;
    const auto& all_tasks = pf.all_tasks; size_t visible_count = pf.visible_count; int w = pf.w;
    HFONT hFontBody = pf.hFontBody; HFONT hFontBold = pf.hFontBold; HFONT hFontSmall = pf.hFontSmall; HFONT hFontSmallBold = pf.hFontSmallBold;
    (void)hFontBody; (void)hFontBold; (void)hFontSmall; (void)hFontSmallBold; (void)rows;
    // 3.4 Custom Slim Fluent Scrollbar
    if (all_tasks.size() > visible_count) {
        int track_top = geom.table_body_rect.top + 4;
        int track_bottom = geom.table_body_rect.bottom - 4;
        int track_h = std::max(10, track_bottom - track_top);
        size_t max_offset = all_tasks.size() - visible_count;
        int thumb_h = std::max(24, static_cast<int>(track_h * visible_count / all_tasks.size()));
        int thumb_travel = track_h - thumb_h;
        int thumb_y = track_top + (thumb_travel > 0 ? static_cast<int>(thumb_travel * std::min(view.GetScrollOffset(), max_offset) / max_offset) : 0);

        RECT thumb_rc{geom.table_body_rect.right - 11, thumb_y, geom.table_body_rect.right - 5, thumb_y + thumb_h};
        bool active = (ctx && (ctx->is_dragging_vscroll || ctx->is_vscroll_hovered));
        ColorRgba thumb_col = active ? ColorRgba{255, 255, 255, 80} : ColorRgba{255, 255, 255, 38};
        DrawRoundedBoxGdi(hdc, thumb_rc, 3, thumb_col, thumb_col, 0);
    }

    // 3.5 Selected Download Details Inspector
    if (geom.details_panel_rect.height() > 0) {
        PaintDetailsPanelWin32(hdc, view, geom.details_panel_rect, hFontBody, hFontBold, hFontSmall);
    }

    // 4. Status Bar / Footer Glass Surface (Permanently removed)
    if (geom.status_bar_rect.height() > 0) {
    RECT status_rc = ToWinRect(geom.status_bar_rect);
    DrawGlassPanelGdi(hdc, status_rc, 0, pal.glass_surface, pal.glass_border, 1, false);

    RECT off_rc = ToWinRect(geom.status_toggle_off_rect);
    bool limiter = view.IsSpeedLimiterActive();
    ColorRgba off_bg = limiter ? pal.accent_primary : pal.surface_primary;
    DrawRoundedBoxGdi(hdc, off_rc, 10, off_bg, pal.border_subtle, 1);
    SelectObject(hdc, hFontSmallBold);
    SetTextColor(hdc, limiter ? RGB(255, 255, 255) : pal.text_secondary.ToWin32ColorRef());
    DrawTextW(hdc, limiter ? L"ON" : L"OFF", -1, &off_rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    int timer_r = DesignSystem::ScaleForDpi(8, m.dpi);
    int timer_cx = off_rc.right + DesignSystem::ScaleForDpi(20, m.dpi);
    int timer_cy = (status_rc.top + status_rc.bottom) / 2;
    DrawTimerClockGdi(hdc, timer_cx, timer_cy, timer_r, pal.text_secondary);

    auto sb = view.BuildStatusBar();

    // 4a. Download Speed
    SelectObject(hdc, hFontBody);
    RECT dl_stat_rc{timer_cx + timer_r * 2 + 8, status_rc.top, timer_cx + timer_r * 2 + DesignSystem::ScaleForDpi(110, m.dpi), status_rc.bottom};
    SetTextColor(hdc, pal.text_primary.ToWin32ColorRef());
    std::wstring wstat_dl = std::wstring(L"\x2913 ") + Utf8ToW(sb.formatted_total_speed);
    DrawTextW(hdc, wstat_dl.c_str(), -1, &dl_stat_rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    // 4b. Upload Speed
    RECT ul_stat_rc{dl_stat_rc.right + 10, status_rc.top, dl_stat_rc.right + DesignSystem::ScaleForDpi(100, m.dpi), status_rc.bottom};
    SetTextColor(hdc, pal.text_secondary.ToWin32ColorRef());
    std::wstring wstat_ul = std::wstring(L"\x2912 ") + Utf8ToW(sb.formatted_total_upload_speed);
    DrawTextW(hdc, wstat_ul.c_str(), -1, &ul_stat_rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    // 4c. Active & Queued Counts
    RECT counts_rc{ul_stat_rc.right + 12, status_rc.top, ul_stat_rc.right + DesignSystem::ScaleForDpi(145, m.dpi), status_rc.bottom};
    SetTextColor(hdc, pal.text_secondary.ToWin32ColorRef());
    std::wstring wcounts = L"Active: " + std::to_wstring(sb.active_downloads) + L" | Queued: " + std::to_wstring(sb.remaining_queued);
    DrawTextW(hdc, wcounts.c_str(), -1, &counts_rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    int stat_r = DesignSystem::ScaleForDpi(4, m.dpi);

    auto draw_status_dot = [&](int left_x, ColorRgba col) {
        win32::UniqueHPen pen(CreatePen(PS_SOLID, 1, col.ToWin32ColorRef()));
        win32::UniqueHBrush brush(CreateSolidBrush(col.ToWin32ColorRef()));
        win32::UniqueSelectObject op(hdc, pen.get());
        win32::UniqueSelectObject ob(hdc, brush.get());
        Ellipse(hdc, left_x, timer_cy - stat_r, left_x + stat_r * 2, timer_cy + stat_r);
    };

    // 4d. Browser Status Indicator & Label
    RECT brw_rc{counts_rc.right + 12, status_rc.top, counts_rc.right + DesignSystem::ScaleForDpi(125, m.dpi), status_rc.bottom};
    bool browser_active = sb.browser_ipc_listening && sb.browser_capture_enabled;
    ColorRgba brw_dot_color = browser_active ? ColorRgba(0x22, 0xC5, 0x5E) : (sb.browser_ipc_listening ? ColorRgba(0x3B, 0x82, 0xF6) : pal.text_muted);
    draw_status_dot(brw_rc.left, brw_dot_color);

    RECT brw_txt_rc{brw_rc.left + stat_r * 2 + 6, status_rc.top, brw_rc.right, status_rc.bottom};
    SelectObject(hdc, hFontSmallBold);
    SetTextColor(hdc, browser_active ? pal.text_primary.ToWin32ColorRef() : pal.text_secondary.ToWin32ColorRef());
    std::wstring wbrw = browser_active ? L"Browser: Active" : (sb.browser_ipc_listening ? L"Browser: Connected" : L"Browser: Standby");
    DrawTextW(hdc, wbrw.c_str(), -1, &brw_txt_rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    // 4e. Stream Workers Status Indicator & Label
    RECT wrk_rc{brw_rc.right + 12, status_rc.top, brw_rc.right + DesignSystem::ScaleForDpi(110, m.dpi), status_rc.bottom};
    ColorRgba wrk_dot_color = sb.workers_ready ? ColorRgba(0x22, 0xC5, 0x5E) : pal.accent_primary;
    draw_status_dot(wrk_rc.left, wrk_dot_color);

    RECT wrk_txt_rc{wrk_rc.left + stat_r * 2 + 6, status_rc.top, wrk_rc.right, status_rc.bottom};
    SelectObject(hdc, hFontSmallBold);
    SetTextColor(hdc, sb.workers_ready ? pal.text_primary.ToWin32ColorRef() : pal.accent_primary.ToWin32ColorRef());
    std::wstring wwrk = sb.workers_ready ? L"Workers: Ready" : L"Workers: Missing";
    DrawTextW(hdc, wwrk.c_str(), -1, &wrk_txt_rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    // 4f. Priority / Limiter State Indicator & Label
    RECT pri_rc{wrk_rc.right + 12, status_rc.top, wrk_rc.right + DesignSystem::ScaleForDpi(90, m.dpi), status_rc.bottom};
    ColorRgba dot_color = limiter ? pal.accent_primary : pal.surface_elevated;
    draw_status_dot(pri_rc.left, dot_color);

    RECT pri_txt_rc{pri_rc.left + stat_r * 2 + 6, status_rc.top, pri_rc.right, status_rc.bottom};
    SelectObject(hdc, hFontSmallBold);
    SetTextColor(hdc, limiter ? pal.text_primary.ToWin32ColorRef() : pal.text_secondary.ToWin32ColorRef());
    std::wstring wlimit = limiter ? L"LIMIT ON" : L"NORMAL";
    DrawTextW(hdc, wlimit.c_str(), -1, &pri_txt_rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    // 4g. Active or Selected Filename (Right-aligned)
    if (!rows.empty()) {
        std::string right_fn;
        std::string sel_id = view.GetSelectedTaskId();
        if (!sel_id.empty()) {
            for (const auto& r : rows) {
                if (r.task_id == sel_id) {
                    right_fn = r.full_filename_tooltip;
                    break;
                }
            }
        }
        if (right_fn.empty()) {
            for (const auto& r : rows) {
                if (r.state == TaskState::kDownloading) {
                    right_fn = r.full_filename_tooltip;
                    break;
                }
            }
        }
        if (right_fn.empty()) {
            right_fn = rows[0].full_filename_tooltip;
        }

        int min_margin = DesignSystem::ScaleForDpi(24, m.dpi);
        int right_end = w - DesignSystem::ScaleForDpi(16, m.dpi);
        int left_start = pri_rc.right + min_margin;
        int avail_fn_w = right_end - left_start;
        if (avail_fn_w >= DesignSystem::ScaleForDpi(140, m.dpi)) {
            RECT rfn_rc{left_start, status_rc.top, right_end, status_rc.bottom};
            SelectObject(hdc, hFontBody);
            SetTextColor(hdc, pal.text_muted.ToWin32ColorRef());
            std::wstring wrfn = Utf8ToW(right_fn);
            DrawTextW(hdc, wrfn.c_str(), -1, &rfn_rc, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        }
    }
    }

    // Global bottom segmented progress bar across all active downloads (all engines),
    // restricted strictly to the right of the left sidebar.
    RECT bottom_bar_bounds = pf.client_rc;
    bottom_bar_bounds.left = std::max<int>(bottom_bar_bounds.left, pf.geom.sidebar_rect.right);
    PaintGlobalBottomProgressBar(hdc, ctx, bottom_bar_bounds, pal, m);

}

void PaintModalOverlaysRegion(const PaintFrameContext& pf) {
    HDC hdc = pf.hdc; DesktopView& view = pf.view; const auto& pal = pf.pal;
    const auto& m = pf.m; Win32WindowContext* ctx = pf.ctx; const RECT& client_rc = pf.client_rc; int w = pf.w; int h = pf.h;
    HFONT hFontTitle = pf.hFontTitle; HFONT hFontBody = pf.hFontBody; HFONT hFontBold = pf.hFontBold; HFONT hFontSmall = pf.hFontSmall; HFONT hFontSmallBold = pf.hFontSmallBold;
    (void)hFontTitle; (void)hFontBody; (void)hFontBold; (void)hFontSmall; (void)hFontSmallBold;
    // 5. Settings Center Overlay (when active)
    if (view.IsSettingsCenterOpen()) {
        PaintSettingsCenterOverlayWin32(hdc, view, client_rc, hFontBody, hFontBold);
    }

    if (ctx && !ctx->conflict_dialog_task_id.empty()) {
        const ColorRgba scrim = (pal.mode == ThemeMode::kLight)
            ? ColorRgba{0x65, 0x6B, 0x73, 96} : ColorRgba{6, 6, 8, 210};
        FillRectSolid(hdc, client_rc, scrim);
        auto l = ComputeConflictDialogLayout(w, h, m.dpi);
        const ColorRgba modal_bg = pal.surface_primary;
        const ColorRgba modal_border = pal.border_subtle;
        const ColorRgba accent = pal.accent_primary;
        DrawRoundedBoxGdi(hdc, l.card, DesignSystem::ScaleForDpi(12, m.dpi), modal_bg, modal_border, 1);
        SelectObject(hdc, hFontBold);
        SetTextColor(hdc, pal.text_primary.ToWin32ColorRef());
        RECT title{l.card.left + DesignSystem::ScaleForDpi(18, m.dpi), l.card.top + DesignSystem::ScaleForDpi(12, m.dpi),
                   l.close.left - DesignSystem::ScaleForDpi(6, m.dpi), l.card.top + DesignSystem::ScaleForDpi(34, m.dpi)};
        DrawTextW(hdc, L"Warning: file exists already", -1, &title, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SetTextColor(hdc, pal.text_secondary.ToWin32ColorRef());
        DrawTextW(hdc, L"×", 1, &l.close, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(hdc, hFontSmall);
        SetTextColor(hdc, pal.text_primary.ToWin32ColorRef());
        DrawTextW(hdc, ctx->conflict_dialog_path.c_str(), static_cast<int>(ctx->conflict_dialog_path.size()), &l.path,
                  DT_LEFT | DT_TOP | DT_WORDBREAK | DT_NOPREFIX);
        const int cb_sz = DesignSystem::ScaleForDpi(16, m.dpi);
        const int cb_top = l.checkbox.top + ((l.checkbox.bottom - l.checkbox.top - cb_sz) / 2);
        RECT check_box{l.checkbox.left, cb_top, l.checkbox.left + cb_sz, cb_top + cb_sz};
        DrawRoundedBoxGdi(hdc, check_box, DesignSystem::ScaleForDpi(4, m.dpi), modal_bg, modal_border, 1);
        if (ctx->conflict_dialog_remember) {
            win32::UniqueHPen pen(CreatePen(PS_SOLID, DesignSystem::ScaleForDpi(2, m.dpi), accent.ToWin32ColorRef()));
            win32::UniqueSelectObject old_pen(hdc, pen.get());
            MoveToEx(hdc, check_box.left + DesignSystem::ScaleForDpi(3, m.dpi), check_box.top + DesignSystem::ScaleForDpi(8, m.dpi), nullptr);
            LineTo(hdc, check_box.left + DesignSystem::ScaleForDpi(6, m.dpi), check_box.top + DesignSystem::ScaleForDpi(11, m.dpi));
            LineTo(hdc, check_box.left + DesignSystem::ScaleForDpi(13, m.dpi), check_box.top + DesignSystem::ScaleForDpi(4, m.dpi));
        }
        RECT check_label{check_box.right + DesignSystem::ScaleForDpi(8, m.dpi), l.checkbox.top,
                         l.checkbox.right, l.checkbox.bottom};
        SetTextColor(hdc, pal.text_secondary.ToWin32ColorRef());
        DrawTextW(hdc, L"Remember my choice for all downloads", -1, &check_label,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        auto draw_button = [&](const RECT& rc, const wchar_t* label, ColorRgba bg, ColorRgba border, COLORREF text) {
            DrawRoundedBoxGdi(hdc, rc, DesignSystem::ScaleForDpi(6, m.dpi), bg, border, 1);
            SetTextColor(hdc, text);
            DrawTextW(hdc, label, -1, const_cast<RECT*>(&rc), DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        };
        SelectObject(hdc, hFontSmallBold);
        std::wstring rename = (ctx->conflict_dialog_processing && ctx->conflict_dialog_processing_choice == ConflictPolicy::kAutoRename)
            ? L"Applying..." : L"Rename";
        draw_button(l.rename, rename.c_str(), accent, accent, pal.text_primary.ToWin32ColorRef());
        const bool ovw_allowed = ctx->pending_conflicts.empty() || ctx->pending_conflicts.front().report.overwrite_allowed;
        std::wstring overwrite_lbl = (ctx->conflict_dialog_processing && ctx->conflict_dialog_processing_choice == ConflictPolicy::kOverwrite)
            ? L"Applying..." : L"Overwrite";
        draw_button(l.overwrite, overwrite_lbl.c_str(),
                    ovw_allowed ? pal.surface_elevated : pal.surface_primary,
                    modal_border,
                    ovw_allowed ? pal.text_primary.ToWin32ColorRef() : pal.text_muted.ToWin32ColorRef());
        draw_button(l.abort, L"Abort", pal.surface_elevated, modal_border, pal.text_primary.ToWin32ColorRef());
        if (!ctx->conflict_validation_error.empty()) {
            SelectObject(hdc, hFontSmall);
            SetTextColor(hdc, RGB(239, 68, 68));
            RECT err_rc{l.card.left + DesignSystem::ScaleForDpi(18, m.dpi), l.rename_edit.top - DesignSystem::ScaleForDpi(32, m.dpi),
                        l.card.right - DesignSystem::ScaleForDpi(18, m.dpi), l.rename_edit.top - DesignSystem::ScaleForDpi(4, m.dpi)};
            std::wstring werr = Utf8ToW(ctx->conflict_validation_error);
            DrawTextW(hdc, werr.c_str(), static_cast<int>(werr.size()), &err_rc, DT_LEFT | DT_BOTTOM | DT_WORDBREAK | DT_NOPREFIX);
        }
        if (ctx->hConflictRenameEdit && IsWindow(ctx->hConflictRenameEdit)) {
            MoveWindow(ctx->hConflictRenameEdit, l.rename_edit.left, l.rename_edit.top,
                       l.rename_edit.right - l.rename_edit.left, l.rename_edit.bottom - l.rename_edit.top, FALSE);
            ShowWindow(ctx->hConflictRenameEdit, SW_SHOW);
        }
    }

    if (ctx && ctx->marquee_active) {
        RECT mr{
            std::min(ctx->marquee_start.x, ctx->marquee_current.x),
            std::min(ctx->marquee_start.y, ctx->marquee_current.y),
            std::max(ctx->marquee_start.x, ctx->marquee_current.x),
            std::max(ctx->marquee_start.y, ctx->marquee_current.y)
        };
        if (mr.right > mr.left && mr.bottom > mr.top) {
            ColorRgba fill_col = pal.accent_primary;
            ColorRgba border_col = pal.accent_primary;
            // Real alpha-blended translucent fill using GDI AlphaBlend (FillRectSolid ignores alpha).
            HDC mem_dc = CreateCompatibleDC(hdc);
            if (mem_dc) {
                HBITMAP bmp = CreateCompatibleBitmap(hdc, 1, 1);
                if (bmp) {
                    HGDIOBJ old_bmp = SelectObject(mem_dc, bmp);
                    SetPixel(mem_dc, 0, 0, fill_col.ToWin32ColorRef());
                    BLENDFUNCTION bf{};
                    bf.BlendOp = AC_SRC_OVER;
                    bf.SourceConstantAlpha = 42;
                    AlphaBlend(hdc, mr.left, mr.top, mr.right - mr.left, mr.bottom - mr.top,
                               mem_dc, 0, 0, 1, 1, bf);
                    SelectObject(mem_dc, old_bmp);
                    DeleteObject(bmp);
                }
                DeleteDC(mem_dc);
            }
            win32::UniqueHPen pen(CreatePen(PS_SOLID, 1, border_col.ToWin32ColorRef()));
            win32::UniqueSelectObject op(hdc, pen.get());
            win32::UniqueSelectObject ob(hdc, GetStockObject(NULL_BRUSH));
            Rectangle(hdc, mr.left, mr.top, mr.right, mr.bottom);
        }
    }

    if (view.IsDragOverlayActive()) {
        const int ov_w = DesignSystem::ScaleForDpi(420, m.dpi);
        const int ov_h = DesignSystem::ScaleForDpi(150, m.dpi);
        const int ov_x = (w - ov_w) / 2;
        const int ov_y = (h - ov_h) / 2;
        RECT ov_rc{ov_x, ov_y, ov_x + ov_w, ov_y + ov_h};
        DrawRoundedBoxGdi(hdc, ov_rc, DesignSystem::ScaleForDpi(14, m.dpi),
                          pal.surface_elevated, pal.accent_primary, 2);
        SelectObject(hdc, hFontTitle);
        SetTextColor(hdc, pal.accent_primary.ToWin32ColorRef());
        RECT ov_title{ov_rc.left + 16, ov_rc.top + DesignSystem::ScaleForDpi(34, m.dpi),
                      ov_rc.right - 16, ov_rc.top + DesignSystem::ScaleForDpi(74, m.dpi)};
        DrawTextW(hdc, L"Drop to Download with Radium", -1, &ov_title, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        SelectObject(hdc, hFontBody);
        SetTextColor(hdc, pal.text_secondary.ToWin32ColorRef());
        RECT ov_sub{ov_rc.left + 16, ov_rc.top + DesignSystem::ScaleForDpi(78, m.dpi),
                    ov_rc.right - 16, ov_rc.top + DesignSystem::ScaleForDpi(118, m.dpi)};
        DrawTextW(hdc, L"Supports HTTP/HTTPS URLs, Magnet Links, and .torrent files", -1, &ov_sub, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }

}

} // namespace

void PaintMainWindow(HWND hwnd, DesktopView& view) {
    PAINTSTRUCT ps{};
    HDC hdc_screen = BeginPaint(hwnd, &ps);

    RECT client_rc{};
    GetClientRect(hwnd, &client_rc);
    int w = client_rc.right - client_rc.left;
    int h = client_rc.bottom - client_rc.top;

    auto* ctx = reinterpret_cast<Win32WindowContext*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    const auto& pal = view.GetPalette();
    auto geom = view.ComputeLayoutGeometry(view.GetScrollOffset());
    const auto& m = view.GetMetrics();
    const auto& all_tasks = view.GetFilteredAndSortedSummaries();
    int row_h_calc = std::max(1, geom.task_row_height);
    size_t visible_count = static_cast<size_t>(std::max(1, geom.table_body_rect.height() / row_h_calc));
    ShowScrollBar(hwnd, SB_VERT, FALSE);

    HDC hdc = nullptr;
    win32::UniqueHDc owned_hdc;
    win32::UniqueHBitmap owned_hbm;
    win32::UniqueSelectObject owned_bm_sel(nullptr, nullptr);
    bool using_cached_backbuffer = false;
    if (ctx) {
        hdc = ctx->render_cache.EnsureBackbuffer(hdc_screen, w, h);
        using_cached_backbuffer = (hdc != nullptr);
    }
    if (!hdc) {
        owned_hdc.reset(CreateCompatibleDC(hdc_screen));
        owned_hbm.reset(CreateCompatibleBitmap(hdc_screen, std::max(1, w), std::max(1, h)));
        hdc = owned_hdc.get();
        owned_bm_sel = win32::UniqueSelectObject(hdc, owned_hbm.get());
    }
    SetLayout(hdc_screen, 0);
    SetLayout(hdc, 0);

    // Clip offscreen drawing and base fill strictly to invalidated rectangle (ps.rcPaint)
    RECT paint_rc = ps.rcPaint;
    if (paint_rc.right <= paint_rc.left || paint_rc.bottom <= paint_rc.top) {
        paint_rc = client_rc;
    }
    FillRectSolid(hdc, paint_rc, pal.app_background);
    SetBkMode(hdc, TRANSPARENT);

    HFONT hFontTitle = nullptr;
    HFONT hFontBody = nullptr;
    HFONT hFontBold = nullptr;
    HFONT hFontSmall = nullptr;
    HFONT hFontSmallBold = nullptr;
    win32::UniqueHFont owned_title_font, owned_body_font, owned_bold_font, owned_small_font, owned_small_bold_font;
    if (ctx) {
        ctx->render_cache.EnsureFonts(m);
        hFontTitle = ctx->render_cache.hFontTitle.get();
        hFontBody = ctx->render_cache.hFontBody.get();
        hFontBold = ctx->render_cache.hFontBold.get();
        hFontSmall = ctx->render_cache.hFontSmall.get();
        hFontSmallBold = ctx->render_cache.hFontSmallBold.get();
    }
    if (!hFontTitle) {
        owned_title_font.reset(CreateFontW(
            -m.font_title_px, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
            DEFAULT_PITCH | FF_SWISS, L"Segoe UI"));
        owned_body_font.reset(CreateFontW(
            -m.font_body_px, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
            DEFAULT_PITCH | FF_SWISS, L"Segoe UI"));
        owned_bold_font.reset(CreateFontW(
            -m.font_body_strong_px, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
            DEFAULT_PITCH | FF_SWISS, L"Segoe UI"));
        owned_small_font.reset(CreateFontW(
            -m.font_caption_px, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
            DEFAULT_PITCH | FF_SWISS, L"Segoe UI"));
        owned_small_bold_font.reset(CreateFontW(
            -m.font_caption_px, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
            DEFAULT_PITCH | FF_SWISS, L"Segoe UI"));
        hFontTitle = owned_title_font.get();
        hFontBody = owned_body_font.get();
        hFontBold = owned_bold_font.get();
        hFontSmall = owned_small_font.get();
        hFontSmallBold = owned_small_bold_font.get();
    }
    win32::UniqueSelectObject old_font_guard(hdc, hFontBody);

    PaintFrameContext pf{hwnd, hdc, view, ctx, pal, geom, m, all_tasks, client_rc, paint_rc, w, h, visible_count,
                         hFontTitle, hFontBody, hFontBold, hFontSmall, hFontSmallBold};
    PaintSidebarRegion(pf);
    PaintToolbarControlsRegion(pf);
    PaintToolbarActionsAndSearchRegion(pf);
    PaintTableHeaderRegion(pf);
    auto rows = PaintTaskRowsRegion(pf);
    PaintScrollbarAndFooterRegion(pf, rows);
    PaintModalOverlaysRegion(pf);

    old_font_guard.reset();

    SetLayout(hdc, 0);
    const int bx = std::clamp<int>(paint_rc.left, 0, std::max(0, w));
    const int by = std::clamp<int>(paint_rc.top, 0, std::max(0, h));
    const int bw = std::clamp<int>(paint_rc.right, bx, std::max(bx, w)) - bx;
    const int bh = std::clamp<int>(paint_rc.bottom, by, std::max(by, h)) - by;
    if (bw > 0 && bh > 0) {
        BitBlt(hdc_screen, bx, by, bw, bh, hdc, bx, by, SRCCOPY);
    }
    owned_bm_sel.reset();
    (void)using_cached_backbuffer;
    EndPaint(hwnd, &ps);
}

} // namespace radium::ui
#endif
