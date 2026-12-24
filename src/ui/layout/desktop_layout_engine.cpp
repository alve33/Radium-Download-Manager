// SPDX-License-Identifier: Apache-2.0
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
#include <fstream>
#include <iomanip>
#include <regex>
#include <sstream>
#include <thread>

#ifdef _WIN32
#include <windows.h>
#endif

namespace radium::ui {

DesktopView::DesktopView(DownloadController& controller, ipc::IpcServer* ipc_server)
    : m_controller(controller),
      m_ipc_server(ipc_server),
      m_metrics(DesignSystem::ComputeMetrics(96)),
      m_palette(DesignSystem::GetRedesignPalette()) {
    auto settings = m_controller.GetSettings();
    GetLocalizationManager().SetLocale(settings.language);
    m_draft_settings = settings;
    m_anim.reduced_motion = settings.reduced_motion;
    m_anim.window_visible = !settings.start_minimized;
    m_anim.window_minimized = settings.start_minimized;
    SetTheme(settings.theme, IsWindowsAppThemeLight());
    LoadColumnWidthsFromSettings();
}

void DesktopView::SetWindowDimensions(int width, int height, uint32_t dpi) {
    ClearHoverState();
    m_metrics = DesignSystem::ComputeMetrics(dpi);
    m_window_width = std::max(width, 100);
    m_window_height = std::max(height, 100);
}

void DesktopView::SetWindowVisibility(bool visible, bool minimized) {
    m_anim.window_visible = visible;
    m_anim.window_minimized = minimized;
}

void DesktopView::TriggerActionPulse(const std::string& task_id, const std::string& action) {
    if (!m_anim.IsActive()) return;
    m_anim.icon_pulses[task_id] = {GetTickCount64(), action};
}

TaskbarProgressInfo DesktopView::ComputeTaskbarProgress() const {
    TaskbarProgressInfo info;
    RefreshSummaryCacheLocked();
    if (m_cached_summaries.empty()) {
        info.state = TaskbarProgressState::kNoProgress;
        return info;
    }

    size_t active_count = 0;
    size_t paused_count = 0;
    size_t failed_count = 0;
    uint64_t active_completed = 0;
    uint64_t active_total = 0;
    size_t active_with_total = 0;

    uint64_t paused_completed = 0;
    uint64_t paused_total = 0;

    for (const auto& t : m_cached_summaries) {
        if (t.state == TaskState::kDownloading || t.state == TaskState::kProbing || 
            t.state == TaskState::kMuxing || t.state == TaskState::kVerifying || 
            t.state == TaskState::kFinalizing) {
            active_count++;
            if (t.total_bytes > 0) {
                active_completed += t.downloaded_bytes;
                active_total += t.total_bytes;
                active_with_total++;
            }
        } else if (t.state == TaskState::kPaused) {
            paused_count++;
            if (t.total_bytes > 0) {
                paused_completed += t.downloaded_bytes;
                paused_total += t.total_bytes;
            }
        } else if (t.state == TaskState::kFailed) {
            failed_count++;
        }
    }

    if (active_count > 0) {
        if (active_with_total == 0 || active_total == 0) {
            info.state = TaskbarProgressState::kIndeterminate;
        } else {
            info.state = TaskbarProgressState::kNormal;
            info.completed_bytes = active_completed;
            info.total_bytes = active_total;
            info.progress_fraction = static_cast<double>(active_completed) / static_cast<double>(active_total);
        }
    } else {
        // When there are no active downloads (kDownloading, kProbing, kMuxing, kVerifying, kFinalizing),
        // clear taskbar progress completely using TBPF_NOPROGRESS.
        // Historical completed, failed, canceled, and paused downloads in the task list must NEVER keep
        // a stale progress indicator on the Windows taskbar.
        info.state = TaskbarProgressState::kNoProgress;
    }

    return info;
}

std::vector<std::string> DesktopView::GetVisibleColumns() const {
    if (IsCompactColumnsMode()) {
        return {"Filename", "Status", "Progress", "Size", "Speed", "Actions"};
    }
    return {"Filename", "Type", "Status", "Progress", "Size", "Speed", "ETA", "Actions"};
}

WindowLayoutGeometry DesktopView::ComputeLayoutGeometry(size_t scroll_offset) const {
    const uint64_t meta_gen = m_controller.MetadataGeneration();
    const uint64_t prog_gen = m_controller.ProgressGeneration();
    const bool sort_depends_on_progress =
        (m_sort_column == SortColumn::kProgress ||
         m_sort_column == SortColumn::kSpeed ||
         m_sort_column == SortColumn::kEta);
    const uint64_t effective_prog = sort_depends_on_progress ? prog_gen : 0;
    const int lang_rev = static_cast<int>(std::hash<std::string>{}(GetLocalizationManager().GetLocale()));

    if (m_cached_layout_valid &&
        m_cached_layout_w == m_window_width &&
        m_cached_layout_h == m_window_height &&
        m_cached_layout_dpi == m_metrics.dpi &&
        m_cached_layout_scroll == scroll_offset &&
        m_cached_layout_sel_id == m_selected_task_id &&
        m_cached_layout_cat == m_selected_category &&
        m_cached_layout_sort_col == m_sort_column &&
        m_cached_layout_sort_asc == m_sort_ascending &&
        m_cached_layout_search == m_search_query &&
        m_cached_layout_col_widths == m_column_widths &&
        m_cached_layout_meta_gen == meta_gen &&
        m_cached_layout_prog_gen == effective_prog &&
        m_cached_layout_resizing_col == m_resizing_col_index &&
        m_cached_layout_lang_rev == lang_rev) {
        return m_cached_layout;
    }

    WindowLayoutGeometry g;
    const auto& m = m_metrics;
    int w = m_window_width;
    int h = m_window_height;

    const bool compact_sidebar = w < DesignSystem::ScaleForDpi(1050, m.dpi);
    const bool compact_toolbar = w < DesignSystem::ScaleForDpi(1050, m.dpi);
    const bool hide_added = w < DesignSystem::ScaleForDpi(1080, m.dpi);
    int sidebar_w = compact_sidebar
        ? DesignSystem::ScaleForDpi(152, m.dpi)
        : m.sidebar_width;
    int content_x = sidebar_w;
    int bar_h = m.toolbar_height;
    g.toolbar_rect = {content_x, 0, w, bar_h};
    g.sidebar_rect = {0, 0, sidebar_w, h};

    int add_btn_w = DesignSystem::ScaleForDpi(compact_toolbar ? 134 : 136, m.dpi);
    int add_btn_x = content_x + DesignSystem::ScaleForDpi(compact_toolbar ? 10 : 16, m.dpi);
    g.add_download_button_rect = {add_btn_x, (bar_h - m.button_height) / 2, add_btn_x + add_btn_w,
        (bar_h + m.button_height) / 2};

    int sort_w = DesignSystem::ScaleForDpi(compact_toolbar ? 46 : 76, m.dpi);
    int sort_h = m.button_height;
    int sort_y = (bar_h - sort_h) / 2;
    int sort_x = g.add_download_button_rect.right + DesignSystem::ScaleForDpi(compact_toolbar ? 6 : 12, m.dpi);
    g.sort_dropdown_rect = {sort_x, sort_y, sort_x + sort_w, sort_y + sort_h};

    int filt_w = DesignSystem::ScaleForDpi(compact_toolbar ? 70 : 122, m.dpi);
    int filt_x = g.sort_dropdown_rect.right + DesignSystem::ScaleForDpi(compact_toolbar ? 5 : 8, m.dpi);
    g.filter_dropdown_rect = {filt_x, sort_y, filt_x + filt_w, sort_y + sort_h};

    int btn_h = m.button_height;
    int by = (bar_h - btn_h) / 2;

    const int kSegBtnW = compact_toolbar ? 28 : 32;
    const int kStartAllButtonWidth = compact_toolbar ? 54 : 94;
    const int kPauseAllButtonWidth = compact_toolbar ? 54 : 98;
    const int kClearHistoryButtonWidth = compact_toolbar ? 62 : 114;
    const int kToolbarActionGap = compact_toolbar ? 5 : 8;
    const int kSegmentedClusterWidth = kSegBtnW * 3 + (compact_toolbar ? 8 : 16);

    int theme_button_w = DesignSystem::ScaleForDpi(34, m.dpi);
    g.theme_button_rect = {w - theme_button_w - DesignSystem::ScaleForDpi(compact_toolbar ? 10 : 16, m.dpi), by,
        w - DesignSystem::ScaleForDpi(compact_toolbar ? 10 : 16, m.dpi), by + btn_h};

    int tools_button_w = DesignSystem::ScaleForDpi(compact_toolbar ? 34 : 68, m.dpi);
    int tools_gap = DesignSystem::ScaleForDpi(compact_toolbar ? 6 : 8, m.dpi);
    g.tools_button_rect = {g.theme_button_rect.left - tools_gap - tools_button_w, by,
        g.theme_button_rect.left - tools_gap, by + btn_h};

    int settings_btn_x = g.tools_button_rect.left;
    g.settings_button_rect = {0, 0, 0, 0};
    g.search_sliders_rect = {0, 0, 0, 0};

    int search_max_w = DesignSystem::ScaleForDpi(220, m.dpi);
    int search_min_w = DesignSystem::ScaleForDpi(compact_toolbar ? 90 : 120, m.dpi);
    int essential_actions_left = g.filter_dropdown_rect.right + DesignSystem::ScaleForDpi(compact_toolbar ? 6 : 12, m.dpi);
    int essential_actions_w = DesignSystem::ScaleForDpi(
        kSegmentedClusterWidth +
        kStartAllButtonWidth + kToolbarActionGap +
        kPauseAllButtonWidth + kToolbarActionGap + kClearHistoryButtonWidth + 12, m.dpi);
    int avail_for_search = settings_btn_x - DesignSystem::ScaleForDpi(12, m.dpi) - essential_actions_left - essential_actions_w;
    int search_w = std::clamp(avail_for_search, search_min_w, search_max_w);
    int search_x = settings_btn_x - search_w - DesignSystem::ScaleForDpi(compact_toolbar ? 6 : 10, m.dpi);
    g.search_box_rect = {search_x, by, search_x + search_w, by + btn_h};

    auto tb = ComputeToolbarState();
    struct BtnDef { ToolbarActionId id; const char* label; bool enabled; bool primary; int base_w; };
    const BtnDef defs[] = {
        {ToolbarActionId::kAddUrl,       "+ Add Download", tb.can_add_url,       true,  add_btn_w},
        {ToolbarActionId::kStart,        "Start",          true,                 false, kSegBtnW},
        {ToolbarActionId::kPause,        "Pause",          true,                 false, kSegBtnW},
        {ToolbarActionId::kRemove,       "Remove",         true,                 false, kSegBtnW},
        {ToolbarActionId::kStartAll,     "Start All",      tb.can_start_all,     false, kStartAllButtonWidth},
        {ToolbarActionId::kPauseAll,     "Pause All",      tb.can_pause_all,     false, kPauseAllButtonWidth},
        {ToolbarActionId::kClearHistory, "Clear History",  tb.can_clear_history, false, kClearHistoryButtonWidth},
        {ToolbarActionId::kResume,       "Resume",         tb.can_resume,        false, 0},
        {ToolbarActionId::kRetry,        "Retry",          tb.can_retry,         false, 0},
        {ToolbarActionId::kSettings,     "Settings",       tb.can_open_settings, false, 32}
    };
    int act_x = essential_actions_left;
    int max_act_x = search_x - DesignSystem::ScaleForDpi(compact_toolbar ? 6 : 12, m.dpi);
    for (size_t i = 0; i < std::size(defs); ++i) {
        const auto& d = defs[i];
        RectI brc{0, 0, 0, 0};
        if (i == 0) {
            brc = g.add_download_button_rect;
        } else if (i + 1 == std::size(defs) || d.base_w <= 0) {
            brc = {0, 0, 0, 0};
        } else if (d.enabled) {
            int bw = DesignSystem::ScaleForDpi(d.base_w, m.dpi);
            if (act_x + bw <= max_act_x) {
                brc = {act_x, by, act_x + bw, by + btn_h};
                if (d.id == ToolbarActionId::kStart || d.id == ToolbarActionId::kPause) {
                    act_x += bw; // No gap inside segmented control
                } else if (d.id == ToolbarActionId::kRemove) {
                    act_x += bw + DesignSystem::ScaleForDpi(compact_toolbar ? 8 : 16, m.dpi); // Gap after segmented group
                } else {
                    act_x += bw + DesignSystem::ScaleForDpi(kToolbarActionGap, m.dpi);
                }
            }
        }
        g.toolbar_buttons.push_back({d.id, GetLocalizationManager().Translate(d.label), d.enabled, d.primary, brc});
    }

    auto counts = ComputeCategoryCounts();
    const std::pair<SidebarCategory, size_t> cats[] = {
        {SidebarCategory::kAllDownloads, counts.all_downloads},
        {SidebarCategory::kInProgress, counts.in_progress},
        {SidebarCategory::kCompleted, counts.completed},
        {SidebarCategory::kPaused, counts.paused}
    };
    int nav_top = DesignSystem::ScaleForDpi(44, m.dpi);
    int nav_h = DesignSystem::ScaleForDpi(compact_sidebar ? 32 : 34, m.dpi);
    int nav_gap = DesignSystem::ScaleForDpi(4, m.dpi);
    int nav_margin = DesignSystem::ScaleForDpi(compact_sidebar ? 6 : 10, m.dpi);
    for (size_t i = 0; i < 4; ++i) {
        const auto& [cat, cnt] = cats[i];
        int item_y = nav_top + static_cast<int>(i) * (nav_h + nav_gap);
        RectI crc{nav_margin, item_y, sidebar_w - nav_margin, item_y + nav_h};
        std::string item_lbl = (compact_sidebar && cat == SidebarCategory::kAllDownloads)
            ? GetLocalizationManager().Translate("All Items")
            : CategoryToLabel(cat);
        g.sidebar_items.push_back({cat, item_lbl, cnt, cat == m_selected_category, crc});
    }
    const int sidebar_action_gap = DesignSystem::ScaleForDpi(4, m.dpi);
    const int sidebar_action_height = DesignSystem::ScaleForDpi(compact_sidebar ? 32 : 34, m.dpi);
    const int footer_bottom = h - DesignSystem::ScaleForDpi(12, m.dpi);
    g.sidebar_settings_rect = {nav_margin, footer_bottom - sidebar_action_height, sidebar_w - nav_margin, footer_bottom};
    g.sidebar_language_rect = {
        nav_margin,
        g.sidebar_settings_rect.top - sidebar_action_gap - sidebar_action_height,
        sidebar_w - nav_margin,
        g.sidebar_settings_rect.top - sidebar_action_gap
    };

    int hdr_h = m.table_header_height;
    int det_h = m_selected_task_id.empty() ? 0 : std::min(m.details_panel_height, std::max(DesignSystem::ScaleForDpi(104, m.dpi), h / 4));
    const int panel_inset = DesignSystem::ScaleForDpi(16, m.dpi);
    const int table_top = bar_h;
    const int table_bottom = h - det_h;
    const int table_left = content_x;
    const int table_right = w - panel_inset;
    g.table_header_rect = {content_x, bar_h, w, bar_h + hdr_h};
    g.table_body_rect = {content_x, bar_h + hdr_h, w, table_bottom};
    const int master_chk_size = DesignSystem::ScaleForDpi(16, m.dpi);
    g.select_all_checkbox_rect = {table_left + DesignSystem::ScaleForDpi(10, m.dpi),
        table_top + (hdr_h - master_chk_size) / 2,
        table_left + DesignSystem::ScaleForDpi(10, m.dpi) + master_chk_size,
        table_top + (hdr_h + master_chk_size) / 2};

    g.details_panel_rect = {content_x, h - det_h, w, h};
    g.status_bar_rect = {0, h, w, h};
    g.status_toggle_off_rect = {0, 0, 0, 0};

    int col_chk_w = DesignSystem::ScaleForDpi(36, m.dpi);
    int def_name_w = DesignSystem::ScaleForDpi(320, m.dpi);
    int def_size_w = DesignSystem::ScaleForDpi(compact_toolbar ? 96 : 150, m.dpi);
    int def_stat_w = DesignSystem::ScaleForDpi(compact_toolbar ? 122 : 150, m.dpi);
    int def_dl_w = DesignSystem::ScaleForDpi(compact_toolbar ? 72 : 90, m.dpi);
    int def_ul_w = DesignSystem::ScaleForDpi(compact_toolbar ? 64 : 80, m.dpi);
    int def_added_w = DesignSystem::ScaleForDpi(145, m.dpi);

    if (m_column_widths.size() < 6) {
        m_column_widths = {def_name_w, def_size_w, def_stat_w, def_dl_w, def_ul_w, def_added_w};
    } else {
        if (m_column_widths[0] < 120 || m_column_widths[0] > 2000) m_column_widths[0] = def_name_w;
        if (m_column_widths[1] < 140 || m_column_widths[1] > 2000) m_column_widths[1] = def_size_w;
        if (m_column_widths[2] < 140 || m_column_widths[2] > 2000) m_column_widths[2] = def_stat_w;
        if (m_column_widths[3] < 40 || m_column_widths[3] > 2000) m_column_widths[3] = def_dl_w;
        if (m_column_widths[4] < 40 || m_column_widths[4] > 2000) m_column_widths[4] = def_ul_w;
        if (m_column_widths[5] < 135 || m_column_widths[5] > 2000) m_column_widths[5] = def_added_w;
    }

    int col_size_w = (m_column_widths.size() > 1 && m_column_widths[1] >= def_size_w)
        ? m_column_widths[1]
        : def_size_w;
    int col_stat_w = (m_column_widths.size() > 2 && m_column_widths[2] >= def_stat_w)
        ? m_column_widths[2]
        : def_stat_w;
    int col_dl_w   = (m_column_widths.size() > 3 && m_column_widths[3] > 40 && m_column_widths[3] != def_dl_w)
        ? m_column_widths[3]
        : def_dl_w;
    int col_ul_w   = (m_column_widths.size() > 4 && m_column_widths[4] > 40 && m_column_widths[4] != def_ul_w)
        ? m_column_widths[4]
        : def_ul_w;
    int col_added_w= (m_column_widths.size() > 5 && m_column_widths[5] >= def_added_w)
        ? m_column_widths[5]
        : def_added_w;

    int total_avail = std::max(1, table_right - table_left);

    // Responsive column display (Design Vision Part 2.1):
    // Hide Added first (< 1080px), keep Download and Upload speeds visible in compact windows.
    if (hide_added) {
        col_added_w = 0;
    }

    int min_name_w = DesignSystem::ScaleForDpi(260, m.dpi);
    int fixed_non_name_w = col_size_w + col_stat_w + col_dl_w + col_ul_w + col_added_w;

    // If metadata columns exceed the budget needed to keep Name at least min_name_w,
    // proportionally shrink columns down to their safe minimums while keeping Download visible
    int overflow = fixed_non_name_w + min_name_w - total_avail;
    if (overflow > 0) {
        auto shrink = [&overflow](int& width, int min_w) {
            int reduce = std::min(overflow, std::max(0, width - min_w));
            width -= reduce;
            overflow -= reduce;
        };
        shrink(col_added_w, 0);
        shrink(col_ul_w, 0);
        shrink(col_dl_w, DesignSystem::ScaleForDpi(86, m.dpi));
        shrink(col_size_w, DesignSystem::ScaleForDpi(120, m.dpi));
        shrink(col_stat_w, DesignSystem::ScaleForDpi(135, m.dpi));
        fixed_non_name_w = col_size_w + col_stat_w + col_dl_w + col_ul_w + col_added_w;
    }

    int col_name_total_w = std::max(min_name_w, total_avail - fixed_non_name_w);
    if (m_resizing_col_index == 0 && m_column_widths.size() > 0 && m_column_widths[0] >= min_name_w) {
        col_name_total_w = m_column_widths[0];
    } else if (m_column_widths.size() > 0 && m_column_widths[0] != def_name_w && m_column_widths[0] >= min_name_w) {
        col_name_total_w = m_column_widths[0];
    }

    int cx = table_left;
    g.table_columns.push_back({SortColumn::kFileName, GetLocalizationManager().Translate("Name"), {cx, table_top, cx + col_name_total_w, table_top + hdr_h}});
    cx += col_name_total_w;

    g.table_columns.push_back({SortColumn::kSize, GetLocalizationManager().Translate("Size"), {cx, table_top, cx + col_size_w, table_top + hdr_h}});
    cx += col_size_w;

    g.table_columns.push_back({SortColumn::kStatus, GetLocalizationManager().Translate("Status"), {cx, table_top, cx + col_stat_w, table_top + hdr_h}});
    cx += col_stat_w;

    int dl_right = (col_ul_w == 0 && col_added_w == 0) ? table_right : (cx + col_dl_w);
    g.table_columns.push_back({SortColumn::kSpeed, GetLocalizationManager().Translate("Download"), {cx, table_top, dl_right, table_top + hdr_h}});
    cx = dl_right;

    int ul_right = (col_added_w == 0) ? table_right : (cx + col_ul_w);
    g.table_columns.push_back({SortColumn::kDownloadType, GetLocalizationManager().Translate("Upload"), {cx, table_top, ul_right, table_top + hdr_h}});
    cx = ul_right;

    int added_right = (col_added_w == 0) ? cx : table_right;
    g.table_columns.push_back({SortColumn::kCreatedAt, GetLocalizationManager().Translate("Added"), {cx, table_top, added_right, table_top + hdr_h}});
    cx = added_right;

    g.table_columns.push_back({SortColumn::kProgress, GetLocalizationManager().Translate("Progress"), {cx, table_top, cx, table_top + hdr_h}});
    g.table_columns.push_back({SortColumn::kEta, GetLocalizationManager().Translate("ETA"), {cx, table_top, cx, table_top + hdr_h}});

    const int body_h = std::max(1, g.table_body_rect.height());
    int row_h = m.table_row_height;
    const int base_row_count = body_h / row_h;
    const int next_row_height = body_h / (base_row_count + 1);
    // Keep rows compact and balanced while using a comfortable 42px minimum to reveal more items.
    if (base_row_count > 0 && next_row_height >= DesignSystem::ScaleForDpi(42, m.dpi)) {
        row_h = next_row_height;
    }
    g.task_row_height = row_h;
    size_t max_rows = static_cast<size_t>(std::max(1, (body_h + row_h - 1) / row_h));
    const auto& visible_rows = GetFilteredAndSortedSummariesCached();
    size_t start_idx = std::min(scroll_offset, visible_rows.size());
    size_t end_idx = std::min(visible_rows.size(), start_idx + max_rows);
    int ry = g.table_body_rect.top;
    int dl_col_left = (g.table_columns[3].rect.width() > 0) ? g.table_columns[3].rect.left : g.table_columns[2].rect.right;

    for (size_t i = start_idx; i < end_idx; ++i) {
        const auto& r = visible_rows[i];
        if (ry >= g.table_body_rect.bottom) break;
        RectI row_rc{table_left, ry, table_right, ry + row_h};
        RectI fn_rc{table_left + col_chk_w, ry, table_left + 12 + col_name_total_w, ry + row_h};
        RectI prog_rc{table_left + col_chk_w + 4, ry + row_h - 14, table_left + col_chk_w + std::min(160, std::max(50, col_name_total_w - col_chk_w - 70)), ry + row_h - 11};
        RectI act_rc{dl_col_left, ry + (row_h - 22) / 2, dl_col_left + 22, ry + (row_h + 22) / 2};
        int chk_sz = DesignSystem::ScaleForDpi(16, m.dpi);
        RectI chk_rc{table_left + DesignSystem::ScaleForDpi(10, m.dpi), ry + (row_h - chk_sz) / 2, table_left + DesignSystem::ScaleForDpi(10, m.dpi) + chk_sz, ry + (row_h + chk_sz) / 2};
        g.task_rows.push_back({r.task_id, row_rc, fn_rc, prog_rc, act_rc, chk_rc, act_rc});
        ry += row_h;
    }

    if (det_h > 0) {
        const auto state = ComputeToolbarState();
        std::vector<std::pair<DetailsActionId, std::pair<std::string, bool>>> actions;
        if (state.can_open_folder) actions.push_back({DetailsActionId::kOpenFolder, {GetLocalizationManager().Translate("Open Folder"), false}});
        if (state.can_open_file) actions.push_back({DetailsActionId::kOpenFile, {GetLocalizationManager().Translate("Open File"), false}});
        if (state.can_pause) actions.push_back({DetailsActionId::kPause, {GetLocalizationManager().Translate("Pause"), true}});
        if (state.can_resume) actions.push_back({DetailsActionId::kResume, {GetLocalizationManager().Translate("Resume"), true}});
        if (state.can_cancel) actions.push_back({DetailsActionId::kCancel, {GetLocalizationManager().Translate("Cancel"), false}});
        if (!state.can_pause && !state.can_resume && !state.can_cancel && (state.can_open_file || state.can_open_folder))
            actions.push_back({DetailsActionId::kRemoveHistory, {GetLocalizationManager().Translate("Remove from History"), false}});
        int action_h = DesignSystem::ScaleForDpi(32, m.dpi);
        int gap = DesignSystem::ScaleForDpi(8, m.dpi);
        int x = w - DesignSystem::ScaleForDpi(16, m.dpi);
        int y = g.details_panel_rect.top + (det_h - action_h) / 2;
        const bool compact_inspector = w < DesignSystem::ScaleForDpi(1050, m.dpi);
        for (auto it = actions.rbegin(); it != actions.rend(); ++it) {
            int btn_dp = 112;
            if (it->first == DetailsActionId::kRemoveHistory) {
                btn_dp = 32;
            } else if (compact_inspector) {
                if (it->first == DetailsActionId::kOpenFolder || it->first == DetailsActionId::kCancel) {
                    btn_dp = 32;
                } else if (it->first == DetailsActionId::kOpenFile) {
                    btn_dp = 86;
                } else {
                    btn_dp = 76;
                }
            }
            const int button_w = DesignSystem::ScaleForDpi(btn_dp, m.dpi);
            x -= button_w;
            g.details_action_buttons.push_back({it->first, it->second.first, it->second.second,
                {x, y, x + button_w, y + action_h}});
            x -= gap;
        }
        std::reverse(g.details_action_buttons.begin(), g.details_action_buttons.end());
    }

    m_cached_layout = g;
    m_cached_layout_valid = true;
    m_cached_layout_w = m_window_width;
    m_cached_layout_h = m_window_height;
    m_cached_layout_dpi = m_metrics.dpi;
    m_cached_layout_scroll = scroll_offset;
    m_cached_layout_sel_id = m_selected_task_id;
    m_cached_layout_cat = m_selected_category;
    m_cached_layout_sort_col = m_sort_column;
    m_cached_layout_sort_asc = m_sort_ascending;
    m_cached_layout_search = m_search_query;
    m_cached_layout_col_widths = m_column_widths;
    m_cached_layout_meta_gen = meta_gen;
    m_cached_layout_prog_gen = effective_prog;
    m_cached_layout_resizing_col = m_resizing_col_index;
    m_cached_layout_lang_rev = lang_rev;
    return m_cached_layout;
}

HitTestResult DesktopView::HitTestPoint(int x, int y, size_t scroll_offset) const {
    if (m_settings_center_open) {
        auto sv = BuildSettingsCenterView();
        if (sv.apply_button_rect.Contains(x, y)) {
            return {HitTargetType::kSettingsApplyButton, 0, "", "Apply and save modified settings"};
        }
        if (sv.cancel_button_rect.Contains(x, y)) {
            return {HitTargetType::kSettingsCancelButton, 0, "", "Discard unsaved changes and close Settings (Esc)"};
        }
        if (sv.restore_defaults_rect.Contains(x, y)) {
            return {HitTargetType::kSettingsRestoreDefaultsButton, 0, "", "Restore all settings to factory defaults"};
        }
        for (size_t i = 0; i < sv.categories.size(); ++i) {
            if (sv.categories[i].rect.Contains(x, y)) {
                return {HitTargetType::kSettingsCategoryTab, static_cast<int>(i), "", sv.categories[i].label};
            }
        }
        if (sv.content_rect.Contains(x, y)) {
            for (size_t i = 0; i < sv.visible_items.size(); ++i) {
                const auto& item = sv.visible_items[i];
                const bool hit_control = item.control_rect.Contains(x, y) ||
                    (item.control_type == SettingControlType::kToggleSwitch && item.row_rect.Contains(x, y));
                if (hit_control) {
                    return {HitTargetType::kSettingsItemControl, static_cast<int>(i), item.key, item.description};
                }
            }
        }
        if (sv.modal_rect.Contains(x, y)) {
            return {HitTargetType::kSettingsModalBackground, 0, "", ""};
        }
        return {HitTargetType::kSettingsBackdrop, 0, "", "Click outside to close settings"};
    }

    auto geom = ComputeLayoutGeometry(scroll_offset);
    if (geom.theme_button_rect.Contains(x, y)) return {HitTargetType::kThemeToggleButton, 0, "", "Toggle light and dark appearance"};
    if (geom.tools_button_rect.Contains(x, y)) return {HitTargetType::kToolsMenuButton, 0, "", "Tools & Global Actions"};
    if (geom.sidebar_language_rect.Contains(x, y)) {
        return {HitTargetType::kSidebarLanguageButton, 0, "", "Language"};
    }
    if (geom.sidebar_settings_rect.Contains(x, y)) {
        return {HitTargetType::kSidebarSettingsButton, 0, "", "Settings"};
    }
    for (size_t i = 0; i < geom.details_action_buttons.size(); ++i) {
        if (geom.details_action_buttons[i].rect.Contains(x, y))
            return {HitTargetType::kDetailsActionButton, static_cast<int>(i), "", geom.details_action_buttons[i].label};
    }
    if (geom.search_sliders_rect.Contains(x, y)) {
        return {HitTargetType::kSearchSlidersButton, 0, "", "Settings Center (Ctrl+,)"};
    }
    if (geom.search_box_rect.Contains(x, y)) {
        return {HitTargetType::kSearchBox, 0, "", "Search downloads (Ctrl+K)"};
    }
    if (geom.add_download_button_rect.Contains(x, y)) {
        return {HitTargetType::kToolbarButton, 0, "", "+ Add Download (Ctrl+N)"};
    }
    if (geom.select_all_checkbox_rect.Contains(x, y)) {
        return {HitTargetType::kSelectAllCheckbox, 0, "", "Select all / Deselect all"};
    }
    if (geom.sort_dropdown_rect.Contains(x, y)) {
        return {HitTargetType::kSortDropdown, 0, "", "Sort downloads"};
    }
    for (size_t i = 0; i < geom.sidebar_items.size(); ++i) {
        if (geom.sidebar_items[i].rect.width() > 0 && geom.sidebar_items[i].rect.height() > 0 && geom.sidebar_items[i].rect.Contains(x, y)) {
            return {HitTargetType::kSidebarCategory, static_cast<int>(i), "", geom.sidebar_items[i].label};
        }
    }
    if (geom.filter_dropdown_rect.Contains(x, y)) {
        return {HitTargetType::kFilterDropdown, 0, "", "Filter by category"};
    }
    if (geom.status_toggle_off_rect.Contains(x, y)) {
        return {HitTargetType::kStatusToggleOff, 0, "", "Speed limiter toggle"};
    }
    for (size_t i = 0; i < geom.toolbar_buttons.size(); ++i) {
        if (geom.toolbar_buttons[i].rect.Contains(x, y)) {
            const auto& btn = geom.toolbar_buttons[i];
            std::string tip = btn.label;
            if (btn.action_id == ToolbarActionId::kStart) {
                tip = GetLocalizationManager().Translate("Start selected");
            } else if (btn.action_id == ToolbarActionId::kPause) {
                tip = GetLocalizationManager().Translate("Pause selected");
            } else if (btn.action_id == ToolbarActionId::kRemove) {
                tip = GetLocalizationManager().Translate("Remove selected");
            }
            return {HitTargetType::kToolbarButton, static_cast<int>(i), "", tip};
        }
    }
    if (geom.toolbar_rect.Contains(x, y)) {
        return {HitTargetType::kNone, 0, "", ""};
    }
    if (geom.table_header_rect.Contains(x, y)) {
        for (size_t i = 0; i < geom.table_columns.size(); ++i) {
            if (geom.table_columns[i].rect.width() > 0 && geom.table_columns[i].rect.Contains(x, y)) {
                return {HitTargetType::kTableHeaderColumn, static_cast<int>(i), "", geom.table_columns[i].title};
            }
        }
        return {HitTargetType::kNone, 0, "", ""};
    }
    if (geom.status_bar_rect.Contains(x, y)) {
        return {HitTargetType::kNone, 0, "", ""};
    }
    if (geom.details_panel_rect.height() > 0 && geom.details_panel_rect.Contains(x, y)) {
        return {HitTargetType::kNone, 0, "", ""};
    }
    std::vector<FormattedTaskRow> rows;
    bool rows_built = false;
    for (size_t i = 0; i < geom.task_rows.size(); ++i) {
        if (geom.task_rows[i].checkbox_rect.Contains(x, y)) {
            return {HitTargetType::kRowCheckbox, static_cast<int>(i), geom.task_rows[i].task_id, "Select download"};
        }
        if (geom.task_rows[i].action_button_rect.Contains(x, y) || geom.task_rows[i].action_icon_rect.Contains(x, y)) {
            if (!rows_built) {
                rows = BuildVisibleTaskRows(scroll_offset, geom.task_rows.size());
                rows_built = true;
            }
            std::string act_lbl = (i < rows.size()) ? rows[i].primary_action_label : "Action";
 return {HitTargetType::kTaskRowActionButton, static_cast<int>(i), geom.task_rows[i].task_id, act_lbl};
 }
 if (geom.task_rows[i].row_rect.Contains(x, y)) {
 if (!rows_built) {
 rows = BuildVisibleTaskRows(scroll_offset, geom.task_rows.size());
 rows_built = true;
 }
 std::string tip;
 if (i < rows.size()) {
 if (geom.task_rows[i].filename_rect.Contains(x, y)) {
 tip = rows[i].full_filename_tooltip;
 } else if (!rows[i].full_status_tooltip.empty()) {
 tip = rows[i].full_status_tooltip;
 } else {
 tip = rows[i].full_filename_tooltip;
 }
 }
 return {HitTargetType::kTaskRow, static_cast<int>(i), geom.task_rows[i].task_id, tip};
 }
 }
 return {};
}

bool DesktopView::HandleMouseClick(int x, int y, bool double_click, size_t scroll_offset) {
    auto hit = HitTestPoint(x, y, scroll_offset);

    if (m_settings_center_open) {
        auto sv = BuildSettingsCenterView();
        switch (hit.type) {
            case HitTargetType::kSettingsCategoryTab: {
                if (hit.index >= 0 && static_cast<size_t>(hit.index) < sv.categories.size()) {
                    SelectSettingsCategory(sv.categories[static_cast<size_t>(hit.index)].category);
                    return true;
                }
                return false;
            }
            case HitTargetType::kSettingsItemControl: {
                if (!hit.task_id.empty()) {
                    CycleOrToggleDraftSetting(hit.task_id);
                    return true;
                }
                return false;
            }
            case HitTargetType::kSettingsApplyButton: {
                auto r = ApplySettingsChanges();
                if (r.ok()) {
                    CloseSettingsCenter(false);
#ifdef _WIN32
                    if (m_hwnd) ApplyNativeWindowTheme(m_hwnd, m_palette);
#endif
                }
                return r.ok();
            }
            case HitTargetType::kSettingsCancelButton: {
                if (HasUnsavedSettingsChanges()) {
#ifdef _WIN32
                    if (m_hwnd) {
                        int res = MessageBoxW(m_hwnd, L"You have unsaved changes. Discard changes and close settings?", L"Discard Changes", MB_YESNO | MB_ICONQUESTION);
                        if (res != IDYES) return true;
                    }
#endif
                }
                CloseSettingsCenter(true);
                return true;
            }
            case HitTargetType::kSettingsRestoreDefaultsButton: {
                auto restored = ActionRestoreDefaultSettings();
#ifdef _WIN32
                if (restored.ok() && m_hwnd) ApplyNativeWindowTheme(m_hwnd, m_palette);
#endif
                return true;
            }
            case HitTargetType::kSettingsBackdrop: {
                if (HasUnsavedSettingsChanges()) {
#ifdef _WIN32
                    if (m_hwnd) {
                        int res = MessageBoxW(m_hwnd, L"You have unsaved changes. Discard changes and close settings?", L"Discard Changes", MB_YESNO | MB_ICONQUESTION);
                        if (res != IDYES) return true;
                    }
#endif
                }
                CloseSettingsCenter(true);
                return true;
            }
            case HitTargetType::kSettingsModalBackground: {
                return true;
            }
            default:
                return true;
        }
    }

    auto geom = ComputeLayoutGeometry(scroll_offset);
    switch (hit.type) {
        case HitTargetType::kSidebarSettingsButton:
            OpenSettingsCenter(SettingsCategory::kGeneral);
            return true;
        case HitTargetType::kDetailsActionButton: {
            if (hit.index < 0 || static_cast<size_t>(hit.index) >= geom.details_action_buttons.size()) return false;
            switch (geom.details_action_buttons[static_cast<size_t>(hit.index)].action_id) {
                case DetailsActionId::kOpenFolder: return ActionOpenDestinationFolder(false).ok();
                case DetailsActionId::kOpenFile: return ActionOpenCompletedFile(false).ok();
                case DetailsActionId::kPause: return ActionPauseSelected().ok();
                case DetailsActionId::kResume: return ActionResumeSelected().ok();
                case DetailsActionId::kCancel: return ActionCancelSelected().ok();
                case DetailsActionId::kRemoveHistory: return ActionRemoveSelectedFromList().ok();
            }
            return false;
        }
        case HitTargetType::kSelectAllCheckbox: {
            ToggleSelectAll();
            return true;
        }
        case HitTargetType::kSortDropdown: {
            CycleSortDropdown();
            return true;
        }
        case HitTargetType::kFilterDropdown: {
            CycleFilterDropdown();
            return true;
        }
        case HitTargetType::kSearchSlidersButton: {
            OpenSettingsCenter(SettingsCategory::kGeneral);
            return true;
        }
        case HitTargetType::kStatusToggleOff: {
            ToggleSpeedLimiter();
            return true;
        }
        case HitTargetType::kRowCheckbox: {
            ToggleTaskChecked(hit.task_id);
            SelectTask(hit.task_id);
            return true;
        }
        case HitTargetType::kToolbarButton: {
            if (hit.index >= 0 && static_cast<size_t>(hit.index) < geom.toolbar_buttons.size()) {
                const auto& btn = geom.toolbar_buttons[static_cast<size_t>(hit.index)];
                if (!btn.enabled) return false;
                TriggerToolbarAction(btn.action_id);
                return true;
            }
            return false;
        }
        case HitTargetType::kSidebarCategory: {
            if (hit.index >= 0 && static_cast<size_t>(hit.index) < geom.sidebar_items.size()) {
                SelectCategory(geom.sidebar_items[static_cast<size_t>(hit.index)].category);
                return true;
            }
            return false;
        }
        case HitTargetType::kTableHeaderColumn: {
            if (hit.index >= 0 && static_cast<size_t>(hit.index) < geom.table_columns.size()) {
                ToggleSortColumn(geom.table_columns[static_cast<size_t>(hit.index)].sort_column);
                return true;
            }
            return false;
        }
        case HitTargetType::kTaskRowActionButton: {
            SelectTask(hit.task_id);
            TriggerRowPrimaryAction(hit.task_id);
            return true;
        }
        case HitTargetType::kTaskRow: {
            SelectTask(hit.task_id);
            if (double_click) {
                ActionOpenCompletedFile(false);
            }
            return true;
        }
        default:
            return false;
    }
}

HitTestResult DesktopView::HandleMouseMove(int x, int y, size_t scroll_offset) {
    auto hit = HitTestPoint(x, y, scroll_offset);

    int new_toolbar_idx = (hit.type == HitTargetType::kToolbarButton) ? hit.index : -1;
    if (new_toolbar_idx != m_hovered_toolbar_index) {
        m_hovered_toolbar_index = new_toolbar_idx;
        if (new_toolbar_idx >= 0) {
            m_anim.hovered_toolbar_idx = new_toolbar_idx;
            m_anim.toolbar_hover_start_ms = GetTickCount64();
        } else {
            m_anim.hovered_toolbar_idx = -1;
            m_anim.toolbar_hover_start_ms = 0;
        }
    }

    int new_row_idx = (hit.type == HitTargetType::kTaskRow || hit.type == HitTargetType::kTaskRowActionButton) ? hit.index : -1;
    if (new_row_idx != m_hovered_row_index) {
        m_hovered_row_index = new_row_idx;
        if (new_row_idx >= 0) {
            m_anim.hovered_row_idx = new_row_idx;
            m_anim.row_hover_start_ms = GetTickCount64();
        } else {
            m_anim.hovered_row_idx = -1;
            m_anim.row_hover_start_ms = 0;
        }
    }

    m_hovered_sidebar_index = (hit.type == HitTargetType::kSidebarCategory) ? hit.index : -1;
    m_hovered_details_btn_index = (hit.type == HitTargetType::kSidebarSettingsButton) ? -2 :
        (hit.type == HitTargetType::kSidebarLanguageButton ? -3 :
        (hit.type == HitTargetType::kDetailsActionButton ? hit.index : -1));
    m_active_tooltip = hit.tooltip_text;
    return hit;
}

void DesktopView::ClearHoverState() {
    m_hovered_toolbar_index = -1;
    m_hovered_sidebar_index = -1;
    m_hovered_details_btn_index = -1;
    m_hovered_row_index = -1;
    m_anim.hovered_toolbar_idx = -1;
    m_anim.toolbar_hover_start_ms = 0;
    m_anim.hovered_row_idx = -1;
    m_anim.row_hover_start_ms = 0;
    m_active_tooltip.clear();
}

RectI DesktopView::GetRowRect(size_t row_index) const {
    const auto geometry = ComputeLayoutGeometry(m_scroll_offset);
    int row_h = geometry.task_row_height;
    int content_x = geometry.sidebar_rect.right;
    int bar_h = geometry.table_header_rect.top;
    int hdr_h = geometry.table_header_rect.height();
    int ry = bar_h + hdr_h + static_cast<int>(row_index) * row_h;
    return RectI{content_x, ry, m_window_width, ry + row_h};
}

void DesktopView::SetTheme(std::string_view theme_name, bool os_prefers_light) {
    if (theme_name == "classic" || theme_name == "high_contrast" || theme_name == "metro" ||
        theme_name == "fluent_slate" || theme_name == "emerald" || theme_name == "aero" ||
        theme_name == "nord" || theme_name == "solarized" || theme_name == "nord_dark") {
        const std::string_view mapped = (theme_name == "nord_dark") ? "nord" : theme_name;
        m_theme_name = std::string(mapped);
        m_palette = BuildPaletteFromThemePreset(mapped);
        return;
    }
    if (theme_name == "light" || theme_name == "system" || theme_name == "dark" || theme_name == "coral" || theme_name == "coral_dark" || theme_name == "redesign" || theme_name == "classic_blue") {
        m_theme_name = std::string(theme_name);
    } else {
        m_theme_name = "coral_dark";
    }
    m_palette = DesignSystem::ResolvePalette(m_theme_name, os_prefers_light);
}

std::string DesktopView::FormatBytes(uint64_t bytes) {
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(1);
    if (bytes >= 1073741824ULL) {
        oss << (static_cast<double>(bytes) / 1073741824.0) << " GiB";
    } else if (bytes >= 1048576ULL) {
        oss << (static_cast<double>(bytes) / 1048576.0) << " MiB";
    } else if (bytes >= 1024ULL) {
        oss << (static_cast<double>(bytes) / 1024.0) << " KiB";
    } else {
        oss << bytes << " B";
    }
    return oss.str();
}

std::string DesktopView::FormatSpeed(uint64_t bps) {
    if (bps == 0) return "0 B/s";
    return FormatBytes(bps) + "/s";
}

std::string DesktopView::FormatBandwidthLimit(uint64_t bps) {
    if (bps == 0) return "Unlimited";
    return FormatBytes(bps) + "/s";
}

std::string DesktopView::FormatEta(uint64_t remaining_bytes, uint64_t speed_bps) {
    if (speed_bps == 0 || remaining_bytes == 0) return "—";
    uint64_t secs = remaining_bytes / speed_bps;
    if (secs > 359999ULL) return ">99h";
    uint64_t hrs = secs / 3600;
    uint64_t mins = (secs % 3600) / 60;
    uint64_t rem_s = secs % 60;
    char buf[32];
    if (hrs > 0) {
        std::snprintf(buf, sizeof(buf), "%02llu:%02llu:%02llu",
                      static_cast<unsigned long long>(hrs),
                      static_cast<unsigned long long>(mins),
                      static_cast<unsigned long long>(rem_s));
    } else {
        std::snprintf(buf, sizeof(buf), "%02llu:%02llu",
                      static_cast<unsigned long long>(mins),
                      static_cast<unsigned long long>(rem_s));
    }
    return std::string(buf);
}

std::string DesktopView::TruncateFilenameGracefully(std::string_view filename, size_t max_chars) {
#ifdef _WIN32
    std::wstring wstr = Utf8ToW(filename);
    if (wstr.size() <= max_chars || max_chars < 12) {
        return std::string(filename);
    }
    size_t tail_len = std::min<size_t>(10, (max_chars - 3) / 3);
    size_t head_len = max_chars - 3 - tail_len;
    std::wstring truncated = wstr.substr(0, head_len) + L"..." + wstr.substr(wstr.size() - tail_len);
    return WToUtf8(truncated);
#else
    if (filename.size() <= max_chars || max_chars < 12) {
        return std::string(filename);
    }
    size_t tail_len = std::min<size_t>(10, (max_chars - 3) / 3);
    size_t head_len = max_chars - 3 - tail_len;
    return std::string(filename.substr(0, head_len)) + "..." +
           std::string(filename.substr(filename.size() - tail_len));
#endif
}

std::string DesktopView::FormatFriendlyTime(int64_t epoch_ms) {
    if (epoch_ms <= 0) return "—";
    std::time_t item_t = static_cast<std::time_t>(epoch_ms / 1000);
    std::time_t now_t = std::time(nullptr);
    std::tm item_tm{};
    std::tm now_tm{};
#ifdef _WIN32
    localtime_s(&item_tm, &item_t);
    localtime_s(&now_tm, &now_t);
#else
    localtime_r(&item_t, &item_tm);
    localtime_r(&now_t, &now_tm);
#endif
    int hour12 = item_tm.tm_hour % 12;
    if (hour12 == 0) hour12 = 12;
    const char* ampm = (item_tm.tm_hour >= 12) ? "PM" : "AM";
    char time_str[32];
    std::snprintf(time_str, sizeof(time_str), "%d:%02d %s", hour12, item_tm.tm_min, ampm);

    if (item_tm.tm_year == now_tm.tm_year && item_tm.tm_yday == now_tm.tm_yday) {
        return "Today " + std::string(time_str);
    }
    if (item_tm.tm_year == now_tm.tm_year && item_tm.tm_yday == now_tm.tm_yday - 1) {
        return "Yesterday " + std::string(time_str);
    }
    const char* months[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    int m_idx = std::clamp(item_tm.tm_mon, 0, 11);
    char date_str[32];
    if (item_tm.tm_year == now_tm.tm_year) {
        std::snprintf(date_str, sizeof(date_str), "%s %d", months[m_idx], item_tm.tm_mday);
    } else {
        std::snprintf(date_str, sizeof(date_str), "%s %d, %d", months[m_idx], item_tm.tm_mday, 1900 + item_tm.tm_year);
    }
    return std::string(date_str);
}

std::string DesktopView::FormatSizePretty(uint64_t bytes) {
    if (bytes == 0) return "0 B";
    char buf[32];
    double b = static_cast<double>(bytes);
    if (bytes >= 1073741824ULL) {
        double gib = b / 1073741824.0;
        std::snprintf(buf, sizeof(buf), "%.1f GB", gib);
    } else if (bytes >= 1048576ULL) {
        double mib = b / 1048576.0;
        if (mib >= 10.0) {
            std::snprintf(buf, sizeof(buf), (mib == static_cast<int>(mib)) ? "%.0f MB" : "%.1f MB", mib);
        } else {
            std::snprintf(buf, sizeof(buf), "%.2f MB", mib);
        }
    } else if (bytes >= 1024ULL) {
        double kib = b / 1024.0;
        std::snprintf(buf, sizeof(buf), (kib >= 100.0) ? "%.0f KB" : "%.1f KB", kib);
    } else {
        std::snprintf(buf, sizeof(buf), "%llu B", static_cast<unsigned long long>(bytes));
    }
    return std::string(buf);
}

std::string DesktopView::FormatSpeedKbps(uint64_t bps) {
    return FormatSpeed(bps);
}

void DesktopView::ToggleSelectAll() {
    const auto& visible = GetFilteredAndSortedSummariesCached();
    if (visible.empty()) {
        m_checked_task_ids.clear();
        m_select_all_checked = false;
        return;
    }
    bool all_checked = true;
    for (const auto& t : visible) {
        if (m_checked_task_ids.find(t.task_id) == m_checked_task_ids.end()) {
            all_checked = false;
            break;
        }
    }
    if (all_checked) {
        m_checked_task_ids.clear();
        m_select_all_checked = false;
    } else {
        for (const auto& t : visible) {
            m_checked_task_ids.insert(t.task_id);
        }
        m_select_all_checked = true;
    }
}

void DesktopView::ToggleTaskChecked(const std::string& task_id) {
    if (m_checked_task_ids.count(task_id)) {
        m_checked_task_ids.erase(task_id);
    } else {
        m_checked_task_ids.insert(task_id);
    }
    const auto& visible = GetFilteredAndSortedSummariesCached();
    m_select_all_checked = (!visible.empty() && m_checked_task_ids.size() >= visible.size());
}

void DesktopView::SetTaskChecked(const std::string& task_id, bool checked) {
    if (checked) {
        m_checked_task_ids.insert(task_id);
    } else {
        m_checked_task_ids.erase(task_id);
    }
    const auto& visible = GetFilteredAndSortedSummariesCached();
    m_select_all_checked = (!visible.empty() && m_checked_task_ids.size() >= visible.size());
}

void DesktopView::CycleSortDropdown() {
    switch (m_sort_column) {
        case SortColumn::kCreatedAt:
            SetSort(SortColumn::kSize, false);
            break;
        case SortColumn::kSize:
            SetSort(SortColumn::kStatus, true);
            break;
        case SortColumn::kStatus:
            SetSort(SortColumn::kSpeed, false);
            break;
        case SortColumn::kSpeed:
            SetSort(SortColumn::kFileName, true);
            break;
        case SortColumn::kFileName:
        default:
            SetSort(SortColumn::kCreatedAt, false);
            break;
    }
}

void DesktopView::CycleFilterDropdown() {
    switch (m_selected_category) {
        case SidebarCategory::kAllDownloads:
            SelectCategory(SidebarCategory::kInProgress);
            break;
        case SidebarCategory::kInProgress:
            SelectCategory(SidebarCategory::kQueued);
            break;
        case SidebarCategory::kQueued:
            SelectCategory(SidebarCategory::kCompleted);
            break;
        case SidebarCategory::kCompleted:
            SelectCategory(SidebarCategory::kFailed);
            break;
        case SidebarCategory::kFailed:
            SelectCategory(SidebarCategory::kVideoDownloads);
            break;
        case SidebarCategory::kVideoDownloads:
            SelectCategory(SidebarCategory::kScheduled);
            break;
        case SidebarCategory::kScheduled:
            SelectCategory(SidebarCategory::kPaused);
            break;
        case SidebarCategory::kPaused:
        default:
            SelectCategory(SidebarCategory::kAllDownloads);
            break;
    }
}

void DesktopView::SelectCategory(SidebarCategory category) {
    ClearHoverState();
    if (m_selected_category != category) {
        m_anim.prev_category_idx = static_cast<int>(m_selected_category);
        m_anim.current_category_idx = static_cast<int>(category);
        m_anim.category_transition_start_ms = GetTickCount64();
    }
    m_selected_category = category;
    auto visible = GetFilteredAndSortedTasks();
    bool still_visible = false;
    for (const auto& t : visible) {
        if (t.task_id == m_selected_task_id) {
            still_visible = true;
            break;
        }
    }
    if (!still_visible) {
        m_selected_task_id = visible.empty() ? "" : visible.front().task_id;
    }
    m_last_feedback_message = "Filtered category: " + CategoryToLabel(category);
}

void DesktopView::SetSidebarVisible(bool visible) {
    if (m_sidebar_visible != visible) {
        m_sidebar_visible = visible;
        ClearHoverState();
    }
}

void DesktopView::ToggleSidebarVisible() {
    SetSidebarVisible(!m_sidebar_visible);
}

std::string DesktopView::CategoryToLabel(SidebarCategory category) {
    switch (category) {
        case SidebarCategory::kAllDownloads:   return GetLocalizationManager().Translate("All Downloads");
        case SidebarCategory::kInProgress:     return GetLocalizationManager().Translate("In Progress");
        case SidebarCategory::kQueued:         return GetLocalizationManager().Translate("Queued");
        case SidebarCategory::kCompleted:      return GetLocalizationManager().Translate("Completed");
        case SidebarCategory::kFailed:         return GetLocalizationManager().Translate("Failed");
        case SidebarCategory::kVideoDownloads: return GetLocalizationManager().Translate("Video Downloads");
        case SidebarCategory::kScheduled:      return GetLocalizationManager().Translate("Scheduled");
        case SidebarCategory::kPaused:         return GetLocalizationManager().Translate("Paused");
    }
    return GetLocalizationManager().Translate("All Downloads");
}

bool DesktopView::MatchesCategory(const TaskModel& t, SidebarCategory cat) const {
    switch (cat) {
        case SidebarCategory::kAllDownloads:
            return true;
        case SidebarCategory::kInProgress:
            return t.state == TaskState::kProbing || t.state == TaskState::kDownloading ||
                   t.state == TaskState::kMuxing || t.state == TaskState::kVerifying ||
                   t.state == TaskState::kFinalizing;
        case SidebarCategory::kQueued:
            return t.state == TaskState::kQueued || (t.state == TaskState::kPaused && !t.scheduled);
        case SidebarCategory::kPaused:
            return t.state == TaskState::kPaused && !t.scheduled;
        case SidebarCategory::kCompleted:
            return t.state == TaskState::kCompleted;
        case SidebarCategory::kFailed:
            return t.state == TaskState::kFailed || t.state == TaskState::kCanceled;
        case SidebarCategory::kVideoDownloads:
            return t.task_type == TaskType::kStreamHls || t.task_type == TaskType::kStreamDash ||
                   t.task_type == TaskType::kStreamMss || t.category == "Video";
        case SidebarCategory::kScheduled:
            return t.scheduled;
    }
    return true;
}

bool DesktopView::MatchesSearch(const TaskModel& t) const {
    if (m_search_query.empty()) return true;
    std::string q = ToLower(m_search_query);
    return ToLower(t.file_name).find(q) != std::string::npos ||
           ToLower(t.url).find(q) != std::string::npos ||
           ToLower(t.page_url).find(q) != std::string::npos ||
           ToLower(t.category).find(q) != std::string::npos;
}

bool DesktopView::MatchesCategorySummary(const TaskSummary& t, SidebarCategory cat) {
    switch (cat) {
        case SidebarCategory::kAllDownloads:
            return true;
        case SidebarCategory::kInProgress:
            return t.state == TaskState::kProbing || t.state == TaskState::kDownloading ||
                   t.state == TaskState::kMuxing || t.state == TaskState::kVerifying ||
                   t.state == TaskState::kFinalizing;
        case SidebarCategory::kQueued:
            return t.state == TaskState::kQueued || (t.state == TaskState::kPaused && !t.scheduled);
        case SidebarCategory::kPaused:
            return t.state == TaskState::kPaused && !t.scheduled;
        case SidebarCategory::kCompleted:
            return t.state == TaskState::kCompleted;
        case SidebarCategory::kFailed:
            return t.state == TaskState::kFailed || t.state == TaskState::kCanceled;
        case SidebarCategory::kVideoDownloads:
            return t.task_type == TaskType::kStreamHls || t.task_type == TaskType::kStreamDash ||
                   t.task_type == TaskType::kStreamMss || t.category == "Video";
        case SidebarCategory::kScheduled:
            return t.scheduled;
    }
    return true;
}

bool DesktopView::MatchesSearchSummary(const TaskSummary& t) const {
    if (m_search_query.empty()) return true;
    std::string q = ToLower(m_search_query);
    return ToLower(t.file_name).find(q) != std::string::npos ||
           ToLower(t.url).find(q) != std::string::npos ||
           ToLower(t.page_url).find(q) != std::string::npos ||
           ToLower(t.category).find(q) != std::string::npos;
}

void DesktopView::RefreshSummaryCacheLocked() const {
    const uint64_t meta_gen = m_controller.MetadataGeneration();
    const uint64_t prog_gen = m_controller.ProgressGeneration();
    if (m_cache_meta_gen == meta_gen && m_cache_prog_gen == prog_gen) {
        return;
    }
    const bool meta_changed = (m_cache_meta_gen != meta_gen);
    m_cached_summaries = m_controller.ListTaskSummaries();
    m_cache_meta_gen = meta_gen;
    m_cache_prog_gen = prog_gen;
    if (meta_changed || m_cached_counts.all_downloads != m_cached_summaries.size()) {
        CategoryCounts counts{};
        bool has_clearable = false;
        for (const auto& t : m_cached_summaries) {
            ++counts.all_downloads;
            if (MatchesCategorySummary(t, SidebarCategory::kInProgress)) ++counts.in_progress;
            if (MatchesCategorySummary(t, SidebarCategory::kQueued)) ++counts.queued;
            if (MatchesCategorySummary(t, SidebarCategory::kPaused)) ++counts.paused;
            if (MatchesCategorySummary(t, SidebarCategory::kCompleted)) {
                ++counts.completed;
                has_clearable = true;
            }
            if (t.state == TaskState::kCanceled) {
                has_clearable = true;
            }
            if (MatchesCategorySummary(t, SidebarCategory::kFailed)) ++counts.failed;
            if (MatchesCategorySummary(t, SidebarCategory::kVideoDownloads)) ++counts.video_downloads;
            if (MatchesCategorySummary(t, SidebarCategory::kScheduled)) ++counts.scheduled;
        }
        m_cached_counts = counts;
        m_cached_has_clearable = has_clearable;
    }
}

const std::vector<TaskSummary>& DesktopView::GetFilteredAndSortedSummariesCached() const {
    RefreshSummaryCacheLocked();
    const uint64_t meta_gen = m_cache_meta_gen;
    const uint64_t prog_gen = m_cache_prog_gen;
    const bool filter_key_match =
        m_cached_filter_valid &&
        m_cached_filter_meta_gen == meta_gen &&
        m_cached_filter_cat == m_selected_category &&
        m_cached_sort_col == m_sort_column &&
        m_cached_sort_asc == m_sort_ascending &&
        m_cached_filter_search == m_search_query;

    const bool sort_depends_on_progress =
        (m_sort_column == SortColumn::kProgress ||
         m_sort_column == SortColumn::kSpeed ||
         m_sort_column == SortColumn::kEta);

    if (filter_key_match) {
        if (m_cached_filter_prog_gen == prog_gen) {
            return m_cached_filtered_summaries;
        }
        if (!sort_depends_on_progress) {
            // In-place O(N) progress refresh without re-filtering or re-sorting!
            std::unordered_map<std::string, size_t> idx_map;
            idx_map.reserve(m_cached_summaries.size());
            for (size_t i = 0; i < m_cached_summaries.size(); ++i) {
                idx_map.emplace(m_cached_summaries[i].task_id, i);
            }
            for (auto& dst : m_cached_filtered_summaries) {
                auto it = idx_map.find(dst.task_id);
                if (it != idx_map.end()) {
                    dst = m_cached_summaries[it->second];
                }
            }
            m_cached_filter_prog_gen = prog_gen;
            return m_cached_filtered_summaries;
        }
    }

    m_cached_filtered_summaries.clear();
    m_cached_filtered_summaries.reserve(m_cached_summaries.size());
    for (const auto& t : m_cached_summaries) {
        if (MatchesCategorySummary(t, m_selected_category) && MatchesSearchSummary(t)) {
            m_cached_filtered_summaries.push_back(t);
        }
    }

    auto compute_pct = [](const TaskSummary& t) -> double {
        if (t.state == TaskState::kCompleted) return 100.0;
        double pct = (t.total_bytes > 0)
            ? (static_cast<double>(t.downloaded_bytes) * 100.0) / static_cast<double>(t.total_bytes)
            : t.stream_percent;
        if (t.state == TaskState::kFinalizing) return std::clamp(pct, 0.0, 99.9);
        if (t.state == TaskState::kVerifying) return std::clamp(pct, 0.0, 99.5);
        if (t.state == TaskState::kMuxing) return std::clamp(pct, 0.0, 99.0);
        return std::clamp(pct, 0.0, 99.0);
    };

    std::sort(m_cached_filtered_summaries.begin(), m_cached_filtered_summaries.end(),
        [&](const TaskSummary& a, const TaskSummary& b) {
            int cmp = 0;
            switch (m_sort_column) {
                case SortColumn::kFileName:
                    cmp = ToLower(a.file_name).compare(ToLower(b.file_name));
                    break;
                case SortColumn::kDownloadType:
                    cmp = TaskTypeToString(a.task_type).compare(TaskTypeToString(b.task_type));
                    break;
                case SortColumn::kStatus:
                    cmp = TaskStateToString(a.state).compare(TaskStateToString(b.state));
                    break;
                case SortColumn::kProgress: {
                    double pa = compute_pct(a);
                    double pb = compute_pct(b);
                    cmp = (pa < pb) ? -1 : (pa > pb ? 1 : 0);
                    break;
                }
                case SortColumn::kSize:
                    cmp = (a.total_bytes < b.total_bytes) ? -1 : (a.total_bytes > b.total_bytes ? 1 : 0);
                    break;
                case SortColumn::kSpeed:
                    cmp = (a.speed_bps < b.speed_bps) ? -1 : (a.speed_bps > b.speed_bps ? 1 : 0);
                    break;
                case SortColumn::kEta: {
                    uint64_t ra = (a.total_bytes > a.downloaded_bytes) ? (a.total_bytes - a.downloaded_bytes) : 0;
                    uint64_t rb = (b.total_bytes > b.downloaded_bytes) ? (b.total_bytes - b.downloaded_bytes) : 0;
                    uint64_t ea = (a.speed_bps > 0) ? (ra / a.speed_bps) : UINT64_MAX;
                    uint64_t eb = (b.speed_bps > 0) ? (rb / b.speed_bps) : UINT64_MAX;
                    cmp = (ea < eb) ? -1 : (ea > eb ? 1 : 0);
                    break;
                }
                case SortColumn::kCreatedAt:
                default:
                    cmp = (a.created_at_ms < b.created_at_ms) ? -1 : (a.created_at_ms > b.created_at_ms ? 1 : 0);
                    break;
            }
            return m_sort_ascending ? (cmp < 0) : (cmp > 0);
        });

    m_cached_filter_meta_gen = meta_gen;
    m_cached_filter_prog_gen = prog_gen;
    m_cached_filter_cat = m_selected_category;
    m_cached_sort_col = m_sort_column;
    m_cached_sort_asc = m_sort_ascending;
    m_cached_filter_search = m_search_query;
    m_cached_filter_valid = true;
    return m_cached_filtered_summaries;
}

CategoryCounts DesktopView::ComputeCategoryCounts() const {
    RefreshSummaryCacheLocked();
    return m_cached_counts;
}

void DesktopView::SetSearchQuery(std::string query) {
    ClearHoverState();
    m_search_query = std::move(query);
}

void DesktopView::SetSort(SortColumn column, bool ascending) {
    ClearHoverState();
    m_sort_column = column;
    m_sort_ascending = ascending;
}

void DesktopView::ToggleSortColumn(SortColumn column) {
    if (m_sort_column == column) {
        m_sort_ascending = !m_sort_ascending;
    } else {
        m_sort_column = column;
        m_sort_ascending = true;
    }
}

void DesktopView::SelectTask(const std::string& task_id) {
    m_selected_task_id = task_id;
}

void DesktopView::SelectNextRow() {
    const auto& list = GetFilteredAndSortedSummariesCached();
    if (list.empty()) {
        m_selected_task_id.clear();
        return;
    }
    for (size_t i = 0; i < list.size(); ++i) {
        if (list[i].task_id == m_selected_task_id) {
            size_t next = std::min(i + 1, list.size() - 1);
            m_selected_task_id = list[next].task_id;
            return;
        }
    }
    m_selected_task_id = list.front().task_id;
}

void DesktopView::SelectPrevRow() {
    const auto& list = GetFilteredAndSortedSummariesCached();
    if (list.empty()) {
        m_selected_task_id.clear();
        return;
    }
    for (size_t i = 0; i < list.size(); ++i) {
        if (list[i].task_id == m_selected_task_id) {
            size_t prev = (i > 0) ? (i - 1) : 0;
            m_selected_task_id = list[prev].task_id;
            return;
        }
    }
    m_selected_task_id = list.front().task_id;
}

void DesktopView::SelectFirstRow() {
    const auto& list = GetFilteredAndSortedSummariesCached();
    m_selected_task_id = list.empty() ? "" : list.front().task_id;
}

void DesktopView::SelectLastRow() {
    const auto& list = GetFilteredAndSortedSummariesCached();
    m_selected_task_id = list.empty() ? "" : list.back().task_id;
}

void DesktopView::ScrollBy(int delta_rows) {
    ClearHoverState();
    const auto& filtered = GetFilteredAndSortedSummariesCached();
    const auto geometry = ComputeLayoutGeometry(0);
    size_t visible_count = static_cast<size_t>(std::max(1,
        geometry.table_body_rect.height() / std::max(1, geometry.task_row_height)));

    if (filtered.size() <= visible_count) {
        m_scroll_offset = 0;
        return;
    }
    size_t max_scroll = filtered.size() - visible_count;
    int cur = static_cast<int>(m_scroll_offset) + delta_rows;
    if (cur < 0) cur = 0;
    if (cur > static_cast<int>(max_scroll)) cur = static_cast<int>(max_scroll);
    m_scroll_offset = static_cast<size_t>(cur);
}

bool DesktopView::ScrollTaskIntoView(const std::string& task_id, bool select_row) {
    if (task_id.empty()) return false;
    const auto* filtered_ptr = &GetFilteredAndSortedSummariesCached();
    if (filtered_ptr->empty()) return false;

    int found_idx = -1;
    for (size_t i = 0; i < filtered_ptr->size(); ++i) {
        if ((*filtered_ptr)[i].task_id == task_id) {
            found_idx = static_cast<int>(i);
            break;
        }
    }

    if (found_idx < 0) {
        auto task_opt = m_controller.GetTask(task_id);
        if (!task_opt.has_value()) return false;
        m_selected_category = SidebarCategory::kAllDownloads;
        m_search_query.clear();
        filtered_ptr = &GetFilteredAndSortedSummariesCached();
        for (size_t i = 0; i < filtered_ptr->size(); ++i) {
            if ((*filtered_ptr)[i].task_id == task_id) {
                found_idx = static_cast<int>(i);
                break;
            }
        }
        if (found_idx < 0) return false;
    }

    if (select_row) {
        m_selected_task_id = task_id;
    }

    const auto geometry = ComputeLayoutGeometry(0);
    size_t visible_count = static_cast<size_t>(std::max(1,
        geometry.table_body_rect.height() / std::max(1, geometry.task_row_height)));

    if (filtered_ptr->size() <= visible_count) {
        m_scroll_offset = 0;
    } else {
        size_t max_scroll = filtered_ptr->size() - visible_count;
        size_t target_idx = static_cast<size_t>(found_idx);
        if (target_idx < m_scroll_offset) {
            m_scroll_offset = target_idx;
        } else if (target_idx >= m_scroll_offset + visible_count) {
            m_scroll_offset = target_idx - visible_count + 1;
        }
        if (m_scroll_offset > max_scroll) {
            m_scroll_offset = max_scroll;
        }
    }
    return true;
}

bool DesktopView::CheckAndAutoScrollNewOrStartedDownloads() {
    const uint64_t meta_gen = m_controller.MetadataGeneration();
    if (m_known_tasks_initialized && m_autoscroll_meta_gen == meta_gen) {
        return false;
    }
    RefreshSummaryCacheLocked();
    m_autoscroll_meta_gen = meta_gen;

    if (!m_known_tasks_initialized) {
        m_known_tasks_initialized = true;
        for (const auto& t : m_cached_summaries) {
            m_known_task_states[t.task_id] = t.state;
        }
        return false;
    }

    std::string task_to_focus;
    for (const auto& t : m_cached_summaries) {
        auto it = m_known_task_states.find(t.task_id);
        if (it == m_known_task_states.end()) {
            task_to_focus = t.task_id;
            break;
        }
    }

    m_known_task_states.clear();
    for (const auto& t : m_cached_summaries) {
        m_known_task_states[t.task_id] = t.state;
    }

    if (!task_to_focus.empty()) {
        return ScrollTaskIntoView(task_to_focus, true);
    }

    return false;
}

int DesktopView::GetColumnWidth(size_t col_idx) const {
    if (col_idx < m_column_widths.size()) {
        return m_column_widths[col_idx];
    }
    return 100;
}

void DesktopView::SetColumnWidth(size_t col_idx, int width) {
    if (col_idx < m_column_widths.size()) {
        m_column_widths[col_idx] = std::max(50, width);
    }
}

void DesktopView::StartColumnResize(int col_idx, int mouse_x) {
    if (col_idx >= 0 && col_idx < static_cast<int>(m_column_widths.size())) {
        auto geom = ComputeLayoutGeometry(0);
        m_resizing_col_index = col_idx;
        m_resize_start_x = mouse_x;
        if (col_idx < static_cast<int>(geom.table_columns.size())) {
            m_resize_orig_width = geom.table_columns[static_cast<size_t>(col_idx)].rect.width();
        } else {
            m_resize_orig_width = m_column_widths[static_cast<size_t>(col_idx)];
        }
    }
}

void DesktopView::UpdateColumnResize(int mouse_x) {
    if (m_resizing_col_index >= 0 && m_resizing_col_index < static_cast<int>(m_column_widths.size())) {
        int delta = mouse_x - m_resize_start_x;
        int min_w = 60;
        int max_w = 1200;
        if (m_resizing_col_index == 0) { // Name
            min_w = 140;
            max_w = 1600;
        } else if (m_resizing_col_index == 1) { // Size
            min_w = 60;
            max_w = 350;
        } else if (m_resizing_col_index == 2) { // Status
            min_w = 90;
            max_w = 450;
        } else if (m_resizing_col_index == 3) { // Download
            min_w = 75;
            max_w = 350;
        } else if (m_resizing_col_index == 4) { // Upload
            min_w = 65;
            max_w = 300;
        } else if (m_resizing_col_index == 5) { // Added
            min_w = 80;
            max_w = 350;
        }
        int new_w = std::clamp(m_resize_orig_width + delta, min_w, max_w);
        m_column_widths[static_cast<size_t>(m_resizing_col_index)] = new_w;
    }
}

void DesktopView::EndColumnResize() {
    m_resizing_col_index = -1;
    SaveColumnWidthsToSettings();
}

int DesktopView::HitTestColumnDivider(int x, int y, size_t scroll_offset) const {
    auto geom = ComputeLayoutGeometry(scroll_offset);
    const int hit_slop = DesignSystem::ScaleForDpi(6, m_metrics.dpi);
    if (y < geom.table_header_rect.top || y >= geom.table_header_rect.bottom) {
        return -1;
    }
    for (size_t i = 0; i < geom.table_columns.size() && i <= 5; ++i) {
        int edge_x = geom.table_columns[i].rect.right;
        if (geom.table_columns[i].rect.width() > 0 && std::abs(x - edge_x) <= hit_slop) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

void DesktopView::SaveColumnWidthsToSettings() {
    if (m_column_widths.size() >= 6) {
        std::string val = std::to_string(m_column_widths[0]) + "," +
                          std::to_string(m_column_widths[1]) + "," +
                          std::to_string(m_column_widths[2]) + "," +
                          std::to_string(m_column_widths[3]) + "," +
                          std::to_string(m_column_widths[4]) + "," +
                          std::to_string(m_column_widths[5]);
        auto s = m_controller.GetSettings();
        if (s.table_column_widths != val) {
            s.table_column_widths = val;
            m_controller.UpdateSettings(s);
        }
    }
}

void DesktopView::LoadColumnWidthsFromSettings() {
    auto s = m_controller.GetSettings();
    if (!s.table_column_widths.empty()) {
        std::vector<int> widths;
        std::stringstream ss(s.table_column_widths);
        std::string token;
        while (std::getline(ss, token, ',')) {
            try {
                widths.push_back(std::stoi(token));
            } catch (const std::exception&) {}
        }
        if (widths.size() >= 6) {
            widths[1] = std::max(widths[1], 150);
            widths[2] = std::max(widths[2], 150);
            widths[5] = std::max(widths[5], 145);
            m_column_widths = std::move(widths);
        }
    }
}

std::vector<TaskModel> DesktopView::GetFilteredAndSortedTasks() const {
    auto all = m_controller.ListTasks();
    std::vector<TaskModel> filtered;
    filtered.reserve(all.size());
    for (const auto& t : all) {
        if (MatchesCategory(t, m_selected_category) && MatchesSearch(t)) {
            filtered.push_back(t);
        }
    }

    auto compute_pct = [](const TaskModel& t) -> double {
        if (t.state == TaskState::kCompleted) return 100.0;
        double pct = (t.total_bytes > 0)
            ? (static_cast<double>(t.downloaded_bytes) * 100.0) / static_cast<double>(t.total_bytes)
            : t.stream_percent;
        if (t.state == TaskState::kFinalizing) return std::clamp(pct, 0.0, 99.9);
        if (t.state == TaskState::kVerifying) return std::clamp(pct, 0.0, 99.5);
        if (t.state == TaskState::kMuxing) return std::clamp(pct, 0.0, 99.0);
        return std::clamp(pct, 0.0, 99.0);
    };

    std::sort(filtered.begin(), filtered.end(), [&](const TaskModel& a, const TaskModel& b) {
        int cmp = 0;
        switch (m_sort_column) {
            case SortColumn::kFileName:
                cmp = ToLower(a.file_name).compare(ToLower(b.file_name));
                break;
            case SortColumn::kDownloadType:
                cmp = TaskTypeToString(a.task_type).compare(TaskTypeToString(b.task_type));
                break;
            case SortColumn::kStatus:
                cmp = TaskStateToString(a.state).compare(TaskStateToString(b.state));
                break;
            case SortColumn::kProgress: {
                double pa = compute_pct(a);
                double pb = compute_pct(b);
                cmp = (pa < pb) ? -1 : (pa > pb ? 1 : 0);
                break;
            }
            case SortColumn::kSize:
                cmp = (a.total_bytes < b.total_bytes) ? -1 : (a.total_bytes > b.total_bytes ? 1 : 0);
                break;
            case SortColumn::kSpeed:
                cmp = (a.speed_bps < b.speed_bps) ? -1 : (a.speed_bps > b.speed_bps ? 1 : 0);
                break;
            case SortColumn::kEta: {
                uint64_t ra = (a.total_bytes > a.downloaded_bytes) ? (a.total_bytes - a.downloaded_bytes) : 0;
                uint64_t rb = (b.total_bytes > b.downloaded_bytes) ? (b.total_bytes - b.downloaded_bytes) : 0;
                uint64_t ea = (a.speed_bps > 0) ? (ra / a.speed_bps) : UINT64_MAX;
                uint64_t eb = (b.speed_bps > 0) ? (rb / b.speed_bps) : UINT64_MAX;
                cmp = (ea < eb) ? -1 : (ea > eb ? 1 : 0);
                break;
            }
            case SortColumn::kCreatedAt:
            default:
                cmp = (a.created_at_ms < b.created_at_ms) ? -1 : (a.created_at_ms > b.created_at_ms ? 1 : 0);
                break;
        }
        return m_sort_ascending ? (cmp < 0) : (cmp > 0);
    });

    return filtered;
}

std::vector<FormattedTaskRow> DesktopView::BuildVisibleTaskRows(size_t scroll_offset, size_t max_visible_rows) const {
    const auto& list = GetFilteredAndSortedSummariesCached();
    std::vector<FormattedTaskRow> rows;
    if (scroll_offset >= list.size()) return rows;

    size_t end_idx = std::min(list.size(), scroll_offset + max_visible_rows);
    rows.reserve(end_idx - scroll_offset);

    for (size_t i = scroll_offset; i < end_idx; ++i) {
        const auto& t = list[i];
        FormattedTaskRow row;
        row.task_id = t.task_id;
        row.state = t.state;
        row.category = t.category;
        row.full_filename_tooltip = t.file_name;
        row.display_filename = StripLeadingOrphanCombiningMarks(t.file_name);
        row.is_filename_truncated = false;
        row.is_stream = (t.task_type != TaskType::kHttpFile);

        if (t.task_type == TaskType::kStreamHls) row.file_type_badge = "HLS STREAM";
        else if (t.task_type == TaskType::kStreamDash) row.file_type_badge = "DASH STREAM";
        else row.file_type_badge = t.range_supported ? "HTTP MULTI" : "HTTP FILE";

        if (!t.status_detail.empty()) {
            row.status_text = t.status_detail;
        } else {
            switch (t.state) {
                case TaskState::kQueued:      row.status_text = "Queued"; break;
                case TaskState::kProbing:     row.status_text = row.is_stream ? "Probing manifest..." : "Probing server..."; break;
                case TaskState::kDownloading: row.status_text = row.is_stream ? "Downloading video segments..." : "Downloading..."; break;
                case TaskState::kMuxing:      row.status_text = "Merging tracks (FFmpeg)..."; break;
                case TaskState::kVerifying:   row.status_text = "Verifying output..."; break;
                case TaskState::kFinalizing:  row.status_text = "Finalizing output..."; break;
                case TaskState::kPaused:      row.status_text = t.scheduled ? ("Scheduled (" + t.schedule_time_local + ")") : "Paused"; break;
                case TaskState::kCompleted:   row.status_text = "Completed"; break;
                case TaskState::kFailed:      row.status_text = "Failed (" + (t.error_code.empty() ? "Error" : t.error_code) + ")"; break;
                case TaskState::kCanceled:    row.status_text = "Canceled"; break;
            }
        }

        // Semantic status indicator & progress fill colors
        // Restrained monochromatic + single accent rule from Design Vision Part 3.F
        switch (t.state) {
            case TaskState::kCompleted:
                row.status_indicator_color = m_palette.status_success; // #74747E Dark / #64748B Light
                row.progress_fill_color = (m_palette.mode == ThemeMode::kLight) ? m_palette.accent_primary : m_palette.status_success;
                break;
            case TaskState::kFailed:
            case TaskState::kCanceled:
                row.status_indicator_color = m_palette.status_danger; // #FF4757 Dark / #DC2626 Light
                row.progress_fill_color = m_palette.status_danger;
                break;
            case TaskState::kPaused:
                row.status_indicator_color = m_palette.text_secondary; // #A1A1AA Dark / #64748B Light
                row.progress_fill_color = m_palette.text_secondary;
                break;
            case TaskState::kProbing:
            case TaskState::kMuxing:
            case TaskState::kVerifying:
            case TaskState::kFinalizing:
                row.status_indicator_color = m_palette.text_secondary;
                row.progress_fill_color = m_palette.text_secondary;
                break;
            case TaskState::kDownloading:
                row.status_indicator_color = m_palette.accent_primary; // Coral Dark / Sky Blue Light
                row.progress_fill_color = m_palette.accent_primary;
                break;
            case TaskState::kQueued:
            default:
                row.status_indicator_color = m_palette.text_muted;
                row.progress_fill_color = m_palette.text_muted;
                break;
        }

        std::ostringstream prog_ss;
        if (t.state == TaskState::kCompleted) {
            row.progress_fraction = 1.0;
            row.progress_text = "100.0%";
        } else if (t.total_bytes > 0) {
            double pct = (static_cast<double>(t.downloaded_bytes) * 100.0) / static_cast<double>(t.total_bytes);
            if (t.state == TaskState::kFinalizing) {
                pct = std::clamp(pct, 0.0, 99.9);
            } else if (t.state == TaskState::kVerifying) {
                pct = std::clamp(pct, 0.0, 99.5);
            } else if (t.state == TaskState::kMuxing) {
                pct = std::clamp(pct, 0.0, 99.0);
            } else {
                pct = std::clamp(pct, 0.0, 99.0);
            }
            row.progress_fraction = pct / 100.0;
            prog_ss << std::fixed << std::setprecision(1) << pct << "%";
            row.progress_text = prog_ss.str();
        } else if (row.is_stream && t.total_segments > 0) {
            double pct = (static_cast<double>(t.completed_segments) * 100.0) / static_cast<double>(t.total_segments);
            if (t.state == TaskState::kFinalizing) {
                pct = std::clamp(pct, 0.0, 99.9);
            } else if (t.state == TaskState::kVerifying) {
                pct = std::clamp(pct, 0.0, 99.5);
            } else if (t.state == TaskState::kMuxing) {
                pct = std::clamp(pct, 0.0, 99.0);
            } else {
                pct = std::clamp(pct, 0.0, 99.0);
            }
            row.progress_fraction = pct / 100.0;
            prog_ss << std::fixed << std::setprecision(1) << pct << "% (" << t.completed_segments << "/" << t.total_segments << " segs)";
            row.progress_text = prog_ss.str();
        } else if (t.stream_percent > 0.0) {
            double pct = std::clamp(t.stream_percent, 0.0, 99.0);
            row.progress_fraction = pct / 100.0;
            prog_ss << std::fixed << std::setprecision(1) << pct << "%";
            row.progress_text = prog_ss.str();
        } else {
            row.progress_fraction = 0.0;
            row.progress_indeterminate = (t.state == TaskState::kDownloading || t.state == TaskState::kProbing ||
                                          t.state == TaskState::kMuxing || t.state == TaskState::kVerifying ||
                                          t.state == TaskState::kFinalizing);
            row.progress_text = FormatBytes(t.downloaded_bytes) + " (Size Unknown)";
        }

        if (t.state == TaskState::kCompleted) {
            row.size_text = (t.total_bytes > 0) ? FormatSizePretty(t.total_bytes) : (t.downloaded_bytes > 0 ? FormatSizePretty(t.downloaded_bytes) : "—");
        } else if (t.total_bytes > 0) {
            if (t.downloaded_bytes > 0) {
                row.size_text = FormatSizePretty(t.downloaded_bytes) + " / " + FormatSizePretty(t.total_bytes);
            } else {
                row.size_text = FormatSizePretty(t.total_bytes);
            }
        } else {
            if (t.downloaded_bytes > 0) {
                row.size_text = FormatSizePretty(t.downloaded_bytes) + " / —";
            } else {
                row.size_text = "—";
            }
        }
        row.added_time_text = FormatFriendlyTime(t.created_at_ms);
        const bool is_seeding = t.task_type == TaskType::kTorrent &&
            t.status_detail.find("Seeding to BitTorrent swarm") != std::string::npos;
        row.upload_speed_text = (t.upload_speed_bps > 0) ? FormatSpeed(t.upload_speed_bps) :
            ((t.state == TaskState::kCompleted && !is_seeding) ? "" : "0 B/s");
        row.checked = (m_checked_task_ids.count(t.task_id) > 0);

        if (t.state == TaskState::kDownloading) {
            double pct = (t.total_bytes > 0)
                ? std::clamp((static_cast<double>(t.downloaded_bytes) * 100.0) / static_cast<double>(t.total_bytes), 0.0, 99.0)
                : (row.is_stream && t.total_segments > 0
                    ? std::clamp((static_cast<double>(t.completed_segments) * 100.0) / static_cast<double>(t.total_segments), 0.0, 99.0)
                    : (t.stream_percent > 0.0 ? std::clamp(t.stream_percent, 0.0, 99.0) : 0.0));
            int ipct = static_cast<int>(pct);
            if (t.total_bytes > 0 || (row.is_stream && t.total_segments > 0) || t.stream_percent > 0.0) {
                row.status_text = (m_window_width < DesignSystem::ScaleForDpi(1050, m_metrics.dpi))
                    ? (std::to_string(ipct) + "% · Downloading")
                    : ("Downloading · " + std::to_string(ipct) + "%");
            } else {
                row.status_text = "Downloading";
            }
            row.status_indicator_color = m_palette.accent_primary;
        } else if (t.state == TaskState::kProbing) {
            row.status_text = (!t.status_detail.empty()) ? t.status_detail : "Connecting...";
            row.status_indicator_color = m_palette.text_secondary;
        } else if (t.state == TaskState::kMuxing) {
            row.status_text = "Merging (FFmpeg)...";
            row.status_indicator_color = m_palette.text_secondary;
        } else if (t.state == TaskState::kVerifying) {
            row.status_text = "Verifying...";
            row.status_indicator_color = m_palette.text_secondary;
        } else if (t.state == TaskState::kPaused) {
            if (t.scheduled) {
                row.status_text = "Scheduled (" + t.schedule_time_local + ")";
            } else if (t.total_bytes > 0 && t.downloaded_bytes > 0) {
                double pct = (static_cast<double>(t.downloaded_bytes) * 100.0) / static_cast<double>(t.total_bytes);
                row.status_text = "Paused · " + std::to_string(static_cast<int>(pct)) + "%";
            } else {
                row.status_text = "Paused";
            }
            row.status_indicator_color = m_palette.text_secondary;
        } else if (t.state == TaskState::kQueued) {
            row.status_text = "Queued";
            row.status_indicator_color = m_palette.text_muted;
        } else if (t.state == TaskState::kCompleted) {
            row.status_text = "Completed";
            row.status_indicator_color = m_palette.status_success;
        } else if (t.state == TaskState::kFailed) {
            row.status_text = t.error_code.empty() ? "Failed" : ("Failed (" + t.error_code + ")");
            row.status_indicator_color = m_palette.status_danger;
        } else if (t.state == TaskState::kCanceled) {
            row.status_text = "Canceled";
            row.status_indicator_color = m_palette.status_danger;
        }

        if (!t.error_code.empty()) {
            row.full_status_tooltip = t.error_code + (!t.error_message.empty() ? (": " + t.error_message) : "");
        } else if (!t.status_detail.empty()) {
            row.full_status_tooltip = t.status_detail;
        } else {
            row.full_status_tooltip = row.status_text;
        }

        row.speed_text = (t.state == TaskState::kDownloading) ? FormatSpeedKbps(t.speed_bps) :
            (t.state == TaskState::kCompleted ? "" : "0 B/s");
        uint64_t rem_bytes = (t.total_bytes > t.downloaded_bytes) ? (t.total_bytes - t.downloaded_bytes) : 0;
        row.eta_text = (t.state == TaskState::kDownloading) ? FormatEta(rem_bytes, t.speed_bps) : "—";

        switch (t.state) {
            case TaskState::kDownloading:
            case TaskState::kProbing:
                row.primary_action_label = "Pause";
                break;
            case TaskState::kPaused:
                row.primary_action_label = "Resume";
                break;
            case TaskState::kQueued:
                row.primary_action_label = "Pause";
                break;
            case TaskState::kFailed:
            case TaskState::kCanceled:
                row.primary_action_label = "Retry";
                break;
            case TaskState::kCompleted:
                row.primary_action_label = "Open";
                break;
            default:
                row.primary_action_label = "Wait";
                break;
        }
        row.selected = (t.task_id == m_selected_task_id);
        rows.push_back(std::move(row));
    }
    return rows;
}

ToolbarState DesktopView::ComputeToolbarState() const {
    ToolbarState st;
    st.can_start_all = true;
    st.can_pause_all = true;
    RefreshSummaryCacheLocked();
    st.can_clear_history = m_cached_has_clearable;

    if (m_selected_task_id.empty()) return st;
    const TaskSummary* sel = nullptr;
    for (const auto& s : m_cached_summaries) {
        if (s.task_id == m_selected_task_id) {
            sel = &s;
            break;
        }
    }
    if (!sel) return st;

    const auto& t = *sel;
    st.can_remove = true;
    st.can_open_folder = !t.save_dir.empty();

    switch (t.state) {
        case TaskState::kQueued:
            st.can_pause = true;
            st.can_cancel = true;
            break;
        case TaskState::kProbing:
        case TaskState::kDownloading:
        case TaskState::kMuxing:
            st.can_pause = true;
            st.can_cancel = true;
            break;
        case TaskState::kPaused:
            st.can_start = true;
            st.can_resume = true;
            st.can_cancel = true;
            st.can_delete_file = true;
            break;
        case TaskState::kFailed:
        case TaskState::kCanceled:
            st.can_start = true;
            st.can_retry = true;
            break;
        case TaskState::kCompleted:
            st.can_open_file = true;
            st.can_delete_file = true;
            break;
        default:
            break;
    }
    return st;
}

TaskDetailsViewModel DesktopView::BuildSelectedTaskDetails() const {
    TaskDetailsViewModel vm;
    if (m_selected_task_id.empty()) return vm;
    auto sel = m_controller.GetTask(m_selected_task_id);
    if (!sel.has_value()) return vm;

    const auto& t = *sel;
    vm.has_selection = true;
    vm.task_id = t.task_id;
    vm.segments = t.segments;
    vm.total_bytes = t.total_bytes;
    vm.file_name = StripLeadingOrphanCombiningMarks(t.file_name);
    vm.category = t.category;
    vm.redacted_source_url = Logger::RedactSensitiveData(t.url);
    vm.redacted_page_url = t.page_url.empty() ? "—" : Logger::RedactSensitiveData(t.page_url);
    vm.destination_path = PathSanitizer::PathToUtf8(PathSanitizer::Utf8ToPath(t.save_dir) / PathSanitizer::Utf8ToPath(t.file_name));
    if (t.state == TaskState::kCompleted && t.total_bytes > 0) {
        vm.size_summary = FormatSizePretty(t.total_bytes);
    } else if (t.total_bytes > 0) {
        vm.size_summary = FormatSizePretty(t.downloaded_bytes) + " of " + FormatSizePretty(t.total_bytes);
        if (t.state == TaskState::kDownloading) {
            int ipct = static_cast<int>(std::clamp((static_cast<double>(t.downloaded_bytes) * 100.0) / static_cast<double>(t.total_bytes), 0.0, 99.0));
            vm.size_summary += " (" + std::to_string(ipct) + "%)";
        }
    } else {
        vm.size_summary = FormatSizePretty(t.downloaded_bytes) + " (Total size unknown)";
    }
    vm.progress_summary = t.status_detail.empty() ? TaskStateToString(t.state) : t.status_detail;
    if (vm.progress_summary == "COMPLETED") vm.progress_summary = "Completed";
    if (vm.progress_summary == "PAUSED") vm.progress_summary = "Paused";
    if (vm.progress_summary == "DOWNLOADING") vm.progress_summary = "Downloading";
    if (t.state == TaskState::kCompleted || t.state == TaskState::kPaused) {
        vm.speed_summary.clear();
    } else {
        vm.speed_summary = FormatSpeed(t.speed_bps);
    }
    vm.created_time_str = FormatTimestampUtc(t.created_at_ms);
    vm.updated_time_str = FormatTimestampUtc(t.updated_at_ms);
    vm.completed_time_str = FormatTimestampUtc(t.completed_at_ms);
    vm.retry_count = t.retry_count;

    if (t.task_type == TaskType::kHttpFile) {
        vm.engine_name = "Brisk Segmented HTTP/1.1 Engine (" + std::to_string(t.max_connections) + " max connections)";
        vm.stream_format = t.range_supported ? "HTTP/1.1 Byte-Range (206 Partial Content)" : "HTTP/1.1 Single-Stream (200 OK)";
        vm.selected_tracks_summary = "N/A (Direct File Transfer — " + std::to_string(t.segments.size()) + " segments)";
    } else {
        vm.engine_name = "N_m3u8DL-RE + FFmpeg Managed Stream Pipeline";
        vm.stream_format = (t.task_type == TaskType::kStreamDash) ? "MPEG-DASH (.mpd)" : "Apple HLS (.m3u8)";
        vm.selected_tracks_summary = "Video: " + t.stream_options.video_filter +
                                     " | Audio: " + t.stream_options.audio_filter +
                                     " | Subtitles: " + t.stream_options.subtitle_filter +
                                     " | Container: ." + t.stream_options.output_format;
    }

    std::ostringstream hdr_ss;
    for (const auto& [k, v] : t.headers) {
        hdr_ss << k << ": " << Logger::RedactSensitiveData(v) << "; ";
    }
    if (!t.auth_headers.empty()) {
        hdr_ss << "Auth/Cookies: [" << t.auth_headers.size() << " protected credential header(s) — REDACTED]";
    }
    vm.redacted_headers_summary = hdr_ss.str().empty() ? "Default headers" : hdr_ss.str();

    vm.error_code = t.error_code;
    if (t.error_code.empty()) {
        vm.error_explanation = "No errors.";
    } else if (t.error_code == "ERR_HTTP_403_EXPIRED_OR_AUTH") {
        vm.error_explanation = t.error_message + " — The server rejected the link or the signed token expired. Use 'Refresh URL' or re-capture from your browser.";
    } else if (t.error_code == "ERR_STREAM_DRM_PROTECTED") {
        vm.error_explanation = t.error_message + " — Encrypted with commercial DRM (Widevine/PlayReady/FairPlay), which Radium does not circumvent.";
    } else if (t.error_code == "ERR_DISK_FULL") {
        vm.error_explanation = t.error_message + " — Free up disk space in the destination folder and click Resume or Retry.";
    } else {
        vm.error_explanation = t.error_message;
    }

    vm.speed_limit_summary = (t.speed_limit_bps > 0) ? FormatSpeed(t.speed_limit_bps) : "Unlimited (Global Cap)";
    vm.priority_summary = TaskPriorityDisplayName(t.priority);
    if (!t.alternate_urls.empty()) {
        vm.alternate_urls_summary = std::to_string(t.alternate_urls.size()) + " mirror URL(s) configured";
    } else {
        vm.alternate_urls_summary = "None (Primary only)";
    }
    if (t.scheduled) {
        vm.schedule_summary = "Starts at " + t.schedule_time_local;
        if (!t.schedule_stop_time_local.empty()) {
            vm.schedule_summary += " | Stops at " + t.schedule_stop_time_local;
        }
    } else if (!t.schedule_stop_time_local.empty()) {
        vm.schedule_summary = "Scheduled stop at " + t.schedule_stop_time_local;
    } else {
        vm.schedule_summary = "Manual queue order";
    }

    return vm;
}

StatusBarViewModel DesktopView::BuildStatusBar() const {
    StatusBarViewModel sb;
    RefreshSummaryCacheLocked();
    for (const auto& t : m_cached_summaries) {
        if (t.state == TaskState::kProbing || t.state == TaskState::kDownloading ||
            t.state == TaskState::kMuxing || t.state == TaskState::kVerifying) {
            ++sb.active_downloads;
            sb.total_speed_bps += t.speed_bps;
        } else if (t.state == TaskState::kQueued) {
            ++sb.remaining_queued;
        }
        sb.total_upload_speed_bps += t.upload_speed_bps;
    }
    sb.formatted_total_speed = FormatSpeed(sb.total_speed_bps);
    sb.formatted_total_upload_speed = FormatSpeed(sb.total_upload_speed_bps);
    sb.speed_limit_state = IsSpeedLimiterActive() ? "ON" : "OFF";
    sb.browser_ipc_listening = (m_ipc_server != nullptr);
    sb.browser_capture_enabled = m_controller.GetSettings().browser_capture_enabled;
    sb.workers_ready = m_controller.AreWorkersAvailable();

    std::ostringstream msg;
    msg << "Active: " << sb.active_downloads
        << " | Speed: " << sb.formatted_total_speed
        << " | Upload: " << sb.formatted_total_upload_speed
        << " | Queued: " << sb.remaining_queued
        << " | Browser Capture: " << (sb.browser_capture_enabled ? "Enabled" : "Paused")
        << " | Stream Workers: " << (sb.workers_ready ? "Ready" : "Missing");
    sb.status_message = msg.str();
    return sb;
}

std::string DesktopView::GetEmptyStateMessage() const {
    RefreshSummaryCacheLocked();
    if (m_cached_summaries.empty()) {
        return "No downloads yet. Click '+ Add URL' (Ctrl+N) or use the Radium Browser Extension to capture files and video streams.";
    }
    if (!m_search_query.empty()) {
        return "No downloads match the search filter \"" + m_search_query + "\". Clear the search box to view all tasks.";
    }
    switch (m_selected_category) {
        case SidebarCategory::kInProgress:
            return "No active transfers right now. Select a paused task and click Resume, or add a new URL.";
        case SidebarCategory::kQueued:
            return "No queued downloads waiting to start.";
        case SidebarCategory::kPaused:
            return "No paused downloads.";
        case SidebarCategory::kCompleted:
            return "No completed downloads in history yet.";
        case SidebarCategory::kFailed:
            return "No failed downloads. All transfers are healthy.";
        case SidebarCategory::kVideoDownloads:
            return "No video or HLS/DASH stream downloads yet. Open a video page with the Radium Browser Extension enabled.";
        case SidebarCategory::kScheduled:
            return "No scheduled tasks configured.";
        default:
            return "No tasks in this view.";
    }
}

} // namespace radium::ui
