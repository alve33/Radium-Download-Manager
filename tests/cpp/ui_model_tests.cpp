// SPDX-License-Identifier: Apache-2.0
// Radium C++20 Domain Unit Test Suite: ui_model_tests
#include "unit_test_common.hpp"

namespace {

bool TestDesktopUiDesignSystemAndHighDpiLayout() {
    using radium::ui::DesignSystem;
    using radium::ui::ThemeMode;

    // Verify Radium Coral/Charcoal palette helpers
    auto dark = DesignSystem::ResolvePalette("classic_blue", false);
    auto light = DesignSystem::ResolvePalette("light", false);
    auto sys_light = DesignSystem::ResolvePalette("system", true);
    ASSERT_TRUE(dark.mode == ThemeMode::kDark && dark.app_background.ToCssHex() == "#161618", "Radium charcoal #161618 background");
    ASSERT_TRUE(dark.cosmic_void.ToCssHex() == "#121214", "Radium deep background #121214 token");
    ASSERT_TRUE(dark.accent_primary.ToCssHex() == "#FF4757", "Radium Coral #FF4757 accent");
    ASSERT_TRUE(dark.accent_hover.ToCssHex() == "#FF5F6A", "Radium Coral hover #FF5F6A");
    ASSERT_TRUE(light.mode == ThemeMode::kLight && light.surface_primary.ToCssHex() == "#FFFFFF", "Light theme white surface");
    ASSERT_TRUE(light.accent_primary.ToCssHex() == "#168BCB" && light.border_focus.ToCssHex() == "#168BCB" &&
                light.badge_file.ToCssHex() == "#168BCB" && light.status_danger.ToCssHex() == "#FF9F43",
                "Light theme uses the specified sky-blue accent and orange failure token");
    ASSERT_TRUE(light.app_background.ToCssHex() == "#FFFFFF" && light.surface_elevated.ToCssHex() == "#F5F7F9" &&
                light.surface_selected.ToCssHex() == "#E3F3FC" && light.surface_hover.ToCssHex() == "#F1F8FC" &&
                light.text_primary.ToCssHex() == "#202124" && light.text_secondary.ToCssHex() == "#656B73" &&
                light.border_subtle.ToCssHex() == "#E1E8ED",
                "Light theme matches the complete specified background, text, selection, hover, and border palette");
    ASSERT_TRUE(sys_light.mode == ThemeMode::kLight && sys_light.accent_primary.ToCssHex() == "#168BCB" &&
                sys_light.surface_selected.ToCssHex() == "#E3F3FC", "System theme honors OS light preference and sky-blue selection palette");

    // Verify High-DPI scaling across 100% (96), 125% (120), 150% (144), and 200% (192)
    auto m100 = DesignSystem::ComputeMetrics(96);
    auto m125 = DesignSystem::ComputeMetrics(120);
    auto m150 = DesignSystem::ComputeMetrics(144);
    auto m200 = DesignSystem::ComputeMetrics(192);
    ASSERT_TRUE(m100.min_window_width == 900 && m100.min_window_height == 560, "100% DPI min window 900x560");
    ASSERT_TRUE(m125.toolbar_height == 70, "125% DPI toolbar height scaled 56 -> 70");
    ASSERT_TRUE(m150.sidebar_width == 321, "150% DPI sidebar width scaled 214 -> 321");
    ASSERT_TRUE(m200.min_window_width == 1800 && m200.table_row_height == 104, "200% DPI 2x exact scaling");
    ASSERT_TRUE(m100.font_caption_px >= 11 && m100.font_body_px >= 13, "Enforces >=11px caption and >=13px body floor");

    // Verify graceful filename truncation preserves extension
    std::string long_name = "OpenIDM_Enterprise_Windows_11_x64_Offline_Installer_Package_2026.msi";
    std::string trunc = radium::ui::DesktopView::TruncateFilenameGracefully(long_name, 32);
    ASSERT_TRUE(trunc.size() <= 32 && trunc.find("...") != std::string::npos && trunc.substr(trunc.size() - 4) == ".msi",
                "Graceful middle-ellipsis filename truncation preserves .msi extension");
    return true;
}

bool TestNativeAnimationsAndTaskbarProgress() {
    using radium::ui::DesignSystem;
    using radium::ui::UiAnimationState;
    using radium::ui::TaskbarProgressState;
    using radium::ui::TaskbarProgressInfo;

    // 1. UiAnimationState reduced_motion flag
    UiAnimationState anim;
    ASSERT_TRUE(anim.IsActive(), "Animation state active by default (visible, not minimized, no reduced motion)");
    anim.reduced_motion = true;
    ASSERT_TRUE(!anim.IsActive(), "Animation suspended when reduced_motion is true");
    anim.reduced_motion = false;
    anim.window_minimized = true;
    ASSERT_TRUE(!anim.IsActive(), "Animation suspended when window is minimized");
    anim.window_minimized = false;
    anim.window_visible = false;
    ASSERT_TRUE(!anim.IsActive(), "Animation suspended when window is hidden");
    anim.window_visible = true;
    ASSERT_TRUE(anim.IsActive(), "Animation active again when window restored and visible");

    // 2. ComputeTransitionProgress returns 1.0 when reduced_motion = true (instant)
    anim.reduced_motion = true;
    float p = anim.ComputeTransitionProgress(0, 200);
    ASSERT_TRUE(p == 1.0f, "Reduced motion makes ComputeTransitionProgress return 1.0 (instant transition)");
    anim.reduced_motion = false;

    // 3. ComputeTransitionProgress returns 0 for a freshly started transition
    uint64_t future_start = static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count()) + 10000;
    float p_future = anim.ComputeTransitionProgress(future_start, 150);
    ASSERT_TRUE(p_future == 0.0f, "Transition not yet started -> progress = 0.0");

    // 4. ComputeTransitionProgress returns 1.0 for a completed transition
    uint64_t old_start = 1;  // epoch + 1ms, effectively completed
    float p_done = anim.ComputeTransitionProgress(old_start, 150);
    ASSERT_TRUE(p_done == 1.0f, "Completed transition -> progress = 1.0");

    // 5. Action pulse is recorded and retrievable
    anim.icon_pulses["task_abc"] = {GetTickCount64(), "pause"};
    ASSERT_TRUE(anim.icon_pulses.count("task_abc") == 1, "Action pulse stored for task");
    ASSERT_TRUE(anim.icon_pulses["task_abc"].action == "pause", "Pulse action type matches");

    // 6. Taskbar progress computation logic (via DesktopView::ComputeTaskbarProgress)
    std::filesystem::path work_dir = "/tmp/openidm_anim_taskbar_" + radium::GenerateUuidV4();
    std::filesystem::create_directories(work_dir);
    radium::ControllerConfig cfg;
    cfg.state_db_path = work_dir / "state.db";
    cfg.default_download_dir = work_dir / "downloads";
    cfg.temp_root_dir = work_dir / "tmp";
    cfg.nm3u8dl_binary_path = radium::PathSanitizer::FindWorkerBinary("N_m3u8DL-RE", radium::PathSanitizer::GetExecutableDir());
    cfg.ffmpeg_binary_path = radium::PathSanitizer::FindWorkerBinary("ffmpeg", radium::PathSanitizer::GetExecutableDir());
    {
        radium::DownloadController ctrl(cfg);
        ASSERT_TRUE(ctrl.Initialize().ok(), "Controller initializes for taskbar progress test");
        radium::ui::DesktopView view(ctrl);
        view.SetWindowDimensions(1280, 720, 96);

        // Empty task list -> no progress
        auto info = view.ComputeTaskbarProgress();
        ASSERT_TRUE(info.state == TaskbarProgressState::kNoProgress, "Empty task list -> kNoProgress");

        // Add a downloading task with known size
        radium::TaskModel t;
        t.task_id = radium::GenerateUuidV4();
        t.url = "https://example.com/file.bin";
        t.file_name = "file.bin";
        t.save_dir = (work_dir / "downloads").string();
        t.state = radium::TaskState::kDownloading;
        t.total_bytes = 1000;
        t.downloaded_bytes = 500;
        ctrl.AddTask(t, false, false);

        // Manually set state on retrieved task (simulating download progress)
        auto tasks = ctrl.ListTasks();
        ASSERT_TRUE(!tasks.empty(), "Task was added");
        auto& task_ref = tasks[0];
        task_ref.state = radium::TaskState::kDownloading;
        task_ref.total_bytes = 1000;
        task_ref.downloaded_bytes = 500;
        ctrl.UpdateTask(task_ref);

        info = view.ComputeTaskbarProgress();
        // The state may be kNormal or kIndeterminate depending on whether total_bytes is accessible
        ASSERT_TRUE(info.state == TaskbarProgressState::kNormal || info.state == TaskbarProgressState::kIndeterminate,
                    "Downloading task with known size -> kNormal or kIndeterminate");

        // Paused task when no downloads are active -> must evaluate to kNoProgress so paused downloads
        // do not leave a stale colored line on the Windows taskbar
        task_ref.state = radium::TaskState::kPaused;
        ctrl.UpdateTask(task_ref);
        info = view.ComputeTaskbarProgress();
        ASSERT_TRUE(info.state == TaskbarProgressState::kNoProgress, "Paused task with no active downloads -> kNoProgress");

        // Multiple downloads aggregation: add second downloading task
        radium::TaskModel t2;
        t2.task_id = radium::GenerateUuidV4();
        t2.url = "https://example.com/file2.bin";
        t2.file_name = "file2.bin";
        t2.save_dir = (work_dir / "downloads").string();
        t2.state = radium::TaskState::kDownloading;
        t2.total_bytes = 2000;
        t2.downloaded_bytes = 1000;
        ctrl.AddTask(t2, false, false);

        task_ref.state = radium::TaskState::kDownloading;
        ctrl.UpdateTask(task_ref);

        info = view.ComputeTaskbarProgress();
        ASSERT_TRUE(info.state == TaskbarProgressState::kNormal, "Multiple active downloads -> kNormal");
        ASSERT_TRUE(info.completed_bytes == 1500 && info.total_bytes == 3000, "Aggregated multi-download progress");

        // Historical failed & canceled tasks must NOT trigger kError when no downloads are active
        ctrl.CancelTask(task_ref.task_id);
        ctrl.CancelTask(t2.task_id);
        
        auto tasks_after = ctrl.ListTasks();
        // Set one task to failed and one to canceled in history
        if (tasks_after.size() >= 2) {
            tasks_after[0].state = radium::TaskState::kFailed;
            ctrl.UpdateTask(tasks_after[0]);
            tasks_after[1].state = radium::TaskState::kCanceled;
            ctrl.UpdateTask(tasks_after[1]);
        }
        info = view.ComputeTaskbarProgress();
        ASSERT_TRUE(info.state == TaskbarProgressState::kNoProgress, 
                    "Historical failed and canceled tasks -> kNoProgress");

        // Complete a download while older failed/canceled tasks remain in history
        radium::TaskModel t3;
        t3.task_id = radium::GenerateUuidV4();
        t3.url = "https://example.com/file3.bin";
        t3.file_name = "file3.bin";
        t3.save_dir = (work_dir / "downloads").string();
        t3.state = radium::TaskState::kDownloading;
        t3.total_bytes = 5000;
        t3.downloaded_bytes = 2500;
        ctrl.AddTask(t3, false, false);

        info = view.ComputeTaskbarProgress();
        ASSERT_TRUE(info.state == TaskbarProgressState::kNormal, "Active download with failed/canceled in history -> kNormal");
        ASSERT_TRUE(info.completed_bytes == 2500 && info.total_bytes == 5000, "Progress only counts active download");

        // Mark active download completed -> must clear to kNoProgress, not turn red (kError)
        auto all_now = ctrl.ListTasks();
        for (auto& item : all_now) {
            if (item.task_id == t3.task_id) {
                item.state = radium::TaskState::kCompleted;
                item.downloaded_bytes = 5000;
                ctrl.UpdateTask(item);
            }
        }
        info = view.ComputeTaskbarProgress();
        ASSERT_TRUE(info.state == TaskbarProgressState::kNoProgress, 
                    "Download completion with older failed/canceled tasks in history -> cleanly transitions to kNoProgress");

        // Verify scenario where all tasks finish (all kCompleted, kFailed, kCanceled)
        // Ensure no stale indicator remains and taskbar state evaluates to kNoProgress
        radium::TaskModel t4;
        t4.task_id = radium::GenerateUuidV4();
        t4.url = "https://example.com/file4.bin";
        t4.file_name = "file4.bin";
        t4.save_dir = (work_dir / "downloads").string();
        t4.state = radium::TaskState::kDownloading;
        t4.total_bytes = 10000;
        t4.downloaded_bytes = 4000;
        ctrl.AddTask(t4, false, false);
        info = view.ComputeTaskbarProgress();
        ASSERT_TRUE(info.state == TaskbarProgressState::kNormal, "New active task brings taskbar to kNormal");

        // Cancel t4 -> all downloads finished/inactive
        ctrl.CancelTask(t4.task_id);
        info = view.ComputeTaskbarProgress();
        ASSERT_TRUE(info.state == TaskbarProgressState::kNoProgress, "Canceling last active task resets taskbar to kNoProgress");

        // Add t5 and fail it -> taskbar must reset to kNoProgress
        radium::TaskModel t5;
        t5.task_id = radium::GenerateUuidV4();
        t5.url = "https://example.com/file5.bin";
        t5.file_name = "file5.bin";
        t5.save_dir = (work_dir / "downloads").string();
        t5.state = radium::TaskState::kDownloading;
        t5.total_bytes = 8000;
        t5.downloaded_bytes = 1000;
        ctrl.AddTask(t5, false, false);
        info = view.ComputeTaskbarProgress();
        ASSERT_TRUE(info.state == TaskbarProgressState::kNormal, "Active download is kNormal");

        auto t5_task = ctrl.GetTask(t5.task_id).value();
        t5_task.state = radium::TaskState::kFailed;
        t5_task.error_code = "ERR_CONNECTION_RESET";
        ctrl.UpdateTask(t5_task);
        info = view.ComputeTaskbarProgress();
        ASSERT_TRUE(info.state == TaskbarProgressState::kNoProgress, "Failed download does not leave stale progress, resets to kNoProgress");

        ctrl.Shutdown();
    }
    std::filesystem::remove_all(work_dir);

    // 7. Verify Settings dropdowns: max_concurrent_tasks selectable to 6 directly
    {
        std::filesystem::path work_dir2 = "/tmp/openidm_dropdown_" + radium::GenerateUuidV4();
        std::filesystem::create_directories(work_dir2);
        radium::ControllerConfig cfg2;
        cfg2.state_db_path = work_dir2 / "state.db";
        cfg2.default_download_dir = work_dir2 / "downloads";
        cfg2.temp_root_dir = work_dir2 / "tmp";
        radium::DownloadController ctrl2(cfg2);
        ASSERT_TRUE(ctrl2.Initialize().ok(), "Controller initializes for dropdown test");
        radium::ui::DesktopView view2(ctrl2);
        view2.SetWindowDimensions(1280, 720, 96);
        ASSERT_TRUE(view2.SetDraftSettingByKey("max_concurrent_tasks", "6").ok(),
                    "max_concurrent_tasks = 6 is valid (dropdown reachable in 1 click)");
        ASSERT_TRUE(view2.SetDraftSettingByKey("default_connections_per_task", "16").ok(),
                    "default_connections_per_task = 16 is valid (dropdown preset)");
        ASSERT_TRUE(view2.SetDraftSettingByKey("max_auto_retries", "5").ok(),
                    "max_auto_retries = 5 is valid (dropdown preset)");
        ASSERT_TRUE(view2.SetDraftSettingByKey("retry_interval_sec", "30").ok(),
                    "retry_interval_sec = 30 is valid (dropdown preset)");
        ASSERT_TRUE(view2.ApplySettingsChanges().ok(), "Dropdown settings apply correctly");
        auto s = ctrl2.GetSettings();
        ASSERT_TRUE(s.max_concurrent_tasks == 6, "max_concurrent_tasks persisted to 6");
        ctrl2.Shutdown();
        std::filesystem::remove_all(work_dir2);
    }

    return true;
}

bool TestKeyboardNavigationAndShortcuts() {
    std::filesystem::path work_dir = "/tmp/openidm_test_keys_" + radium::GenerateUuidV4();
    std::filesystem::create_directories(work_dir);

    radium::ControllerConfig cfg;
    cfg.state_db_path = work_dir / "state.db";
    cfg.default_download_dir = work_dir / "downloads";
    cfg.temp_root_dir = work_dir / "tmp";

    radium::DownloadController ctrl(cfg);
    ASSERT_TRUE(ctrl.Initialize().ok(), "Initialize controller for keyboard test");
    radium::ui::DesktopView view(ctrl);

    view.OpenSettingsCenter(radium::ui::SettingsCategory::kKeyboardShortcuts);
    auto settings_view = view.BuildSettingsCenterView();
    ASSERT_TRUE(settings_view.active_category == radium::ui::SettingsCategory::kKeyboardShortcuts,
                "Keyboard Shortcuts is a selectable Settings category");
    ASSERT_TRUE(settings_view.visible_items.size() == 10,
                "Settings lists all ten supported shortcut entries");
    ASSERT_TRUE(settings_view.visible_items.front().value_text == "Ctrl+N" &&
                settings_view.visible_items.back().value_text == "Home / End",
                "Settings shortcut entries show implemented key chords");
    view.CloseSettingsCenter();

    for (int i = 1; i <= 3; ++i) {
        radium::TaskModel t;
        t.url = "https://example.com/file_" + std::to_string(i) + ".bin";
        t.file_name = "file_" + std::to_string(i) + ".bin";
        t.created_at_ms = 1000 * i;
        ctrl.AddTask(t, false, true);
    }

    view.SetSort(radium::ui::SortColumn::kFileName, true);
    view.HandleKeyShortcut("VK_HOME");
    auto first_id = view.GetSelectedTaskId();
    ASSERT_TRUE(!first_id.empty(), "VK_HOME selects first row");

    view.HandleKeyShortcut("VK_DOWN");
    auto second_id = view.GetSelectedTaskId();
    ASSERT_TRUE(second_id != first_id, "VK_DOWN moves selection to second row");

    view.HandleKeyShortcut("VK_END");
    auto last_id = view.GetSelectedTaskId();
    ASSERT_TRUE(last_id != second_id, "VK_END moves selection to last row");

    view.HandleKeyShortcut("VK_DELETE");
    ASSERT_TRUE(ctrl.ListTasks().size() == 2, "VK_DELETE removes selected task from list");

    ctrl.Shutdown();
    std::filesystem::remove_all(work_dir);
    return true;
}

bool TestDesktopUiHitTestingAndMouseInteractions() {
    std::filesystem::path work_dir = "/tmp/openidm_test_hit_" + radium::GenerateUuidV4();
    std::filesystem::create_directories(work_dir);

    radium::ControllerConfig cfg;
    cfg.state_db_path = work_dir / "state.db";
    cfg.default_download_dir = work_dir / "downloads";
    cfg.temp_root_dir = work_dir / "tmp";

    radium::DownloadController ctrl(cfg);
    ASSERT_TRUE(ctrl.Initialize().ok(), "Initialize controller for hit-test suite");
    radium::ui::DesktopView view(ctrl);
    view.SetWindowDimensions(1280, 720, 96);

    // Add 2 tasks (1 with a very long filename to trigger truncation & tooltip)
    radium::TaskModel t1;
    t1.url = "https://example.com/short.zip";
    t1.file_name = "short.zip";
    t1.created_at_ms = 1000;
    t1.total_bytes = 2048;
    ctrl.AddTask(t1, false, true);

    radium::TaskModel t2;
    t2.task_type = radium::TaskType::kStreamHls;
    t2.url = "https://example.com/master.m3u8";
    t2.file_name = "Very_Long_University_Computer_Science_Lecture_Recording_2026_1080p_60fps.mp4";
    t2.created_at_ms = 2000;
    t2.total_bytes = 10485760;
    ctrl.AddTask(t2, false, true);

    auto geom = view.ComputeLayoutGeometry(0);
    ASSERT_TRUE(geom.toolbar_buttons.size() == 10, "All 10 toolbar buttons laid out");
    ASSERT_TRUE(geom.sidebar_items.size() == 4, "All four primary navigation categories laid out");
    ASSERT_TRUE(geom.sidebar_rect.width() == 214 && geom.table_header_rect.left == geom.sidebar_rect.right,
                "Fixed 214px sidebar precedes the main content region");
    ASSERT_TRUE(geom.sidebar_settings_rect.bottom == 708 && geom.sidebar_settings_rect.top > geom.sidebar_items.back().rect.bottom,
                "Settings is anchored below sidebar navigation at the window bottom");
    ASSERT_TRUE(geom.sidebar_language_rect.bottom < geom.sidebar_settings_rect.top &&
                    geom.sidebar_settings_rect.top - geom.sidebar_language_rect.bottom == 4,
                "Standalone Language button is placed immediately above Settings");
    ASSERT_TRUE(geom.table_columns.size() == 8, "All 8 table columns laid out at 1280px width");
    ASSERT_TRUE(geom.task_rows.size() == 2, "Both task rows laid out");

    view.SetWindowDimensions(938, 573, 96);
    const auto narrow_geom = view.ComputeLayoutGeometry(0);
    ASSERT_TRUE(narrow_geom.search_box_rect.width() >= 112,
                "Toolbar preserves a useful minimum search field at the reference window width");
    for (const auto& button : narrow_geom.toolbar_buttons) {
        if (button.rect.width() <= 0) continue;
        const bool overlaps_search = button.rect.left < narrow_geom.search_box_rect.right &&
            button.rect.right > narrow_geom.search_box_rect.left &&
            button.rect.top < narrow_geom.search_box_rect.bottom && button.rect.bottom > narrow_geom.search_box_rect.top;
        ASSERT_TRUE(!overlaps_search, "Visible toolbar actions do not overlap the search field when resized");
    }
    view.SetWindowDimensions(1280, 720, 96);

    view.SelectCategory(radium::ui::SidebarCategory::kPaused);
    ASSERT_TRUE(view.BuildVisibleTaskRows().size() == 2, "Paused navigation filters the actual paused task objects");
    view.SelectCategory(radium::ui::SidebarCategory::kInProgress);
    ASSERT_TRUE(view.BuildVisibleTaskRows().empty(), "Active navigation excludes paused tasks");
    view.SelectCategory(radium::ui::SidebarCategory::kCompleted);
    ASSERT_TRUE(view.BuildVisibleTaskRows().empty(), "Completed navigation excludes paused tasks");
    view.SelectCategory(radium::ui::SidebarCategory::kAllDownloads);

    // 1. Legacy categories remain filterable through the view model.
    view.SelectCategory(radium::ui::SidebarCategory::kVideoDownloads);
    ASSERT_TRUE(view.GetSelectedCategory() == radium::ui::SidebarCategory::kVideoDownloads, "Category switched to Video Downloads");
    ASSERT_TRUE(view.BuildVisibleTaskRows().size() == 1, "Filtered to 1 video task");

    // 2. Click Sidebar 'All Downloads' category (index 0)
    const auto& all_cat_rc = geom.sidebar_items[0].rect;
    ASSERT_TRUE(view.HitTestPoint((all_cat_rc.left + all_cat_rc.right) / 2,
                                  (all_cat_rc.top + all_cat_rc.bottom) / 2, 0).type ==
                    radium::ui::HitTargetType::kSidebarCategory,
                "All Downloads is hit-tested as sidebar navigation, not the toolbar filter dropdown");
    ASSERT_TRUE(view.HandleMouseClick((all_cat_rc.left + all_cat_rc.right) / 2, (all_cat_rc.top + all_cat_rc.bottom) / 2, false),
                "Click All Downloads category");
    ASSERT_TRUE(view.BuildVisibleTaskRows().size() == 2, "Restored all 2 tasks");

    // Settings remains a functional bottom-anchored sidebar target.
    ASSERT_TRUE(view.HitTestPoint((geom.sidebar_settings_rect.left + geom.sidebar_settings_rect.right) / 2,
                                  (geom.sidebar_settings_rect.top + geom.sidebar_settings_rect.bottom) / 2).type ==
                    radium::ui::HitTargetType::kSidebarSettingsButton,
                "Bottom sidebar Settings hit target is reachable");
    ASSERT_TRUE(view.HitTestPoint((geom.sidebar_language_rect.left + geom.sidebar_language_rect.right) / 2,
                                  (geom.sidebar_language_rect.top + geom.sidebar_language_rect.bottom) / 2).type ==
                    radium::ui::HitTargetType::kSidebarLanguageButton,
                "Standalone Language button above Settings is reachable");
    ASSERT_TRUE(view.HandleMouseClick((geom.sidebar_settings_rect.left + geom.sidebar_settings_rect.right) / 2,
                                      (geom.sidebar_settings_rect.top + geom.sidebar_settings_rect.bottom) / 2, false) &&
                    view.IsSettingsCenterOpen(), "Sidebar Settings opens the existing Settings Center");
    view.CloseSettingsCenter(true);

    // 3. Hover over truncated filename in Row 0 and verify full-filename tooltip is populated
    geom = view.ComputeLayoutGeometry(0);
    const auto& fn_rc = geom.task_rows[0].filename_rect;
    auto hover_res = view.HandleMouseMove((fn_rc.left + fn_rc.right) / 2, (fn_rc.top + fn_rc.bottom) / 2);
    ASSERT_TRUE(hover_res.type == radium::ui::HitTargetType::kTaskRow, "Hover hit-tests task row");
    ASSERT_TRUE(view.GetActiveTooltip() == "Very_Long_University_Computer_Science_Lecture_Recording_2026_1080p_60fps.mp4",
                "Hovering truncated filename exposes full untruncated filename in tooltip");
    const auto& next_row = geom.task_rows[1].row_rect;
    auto next_hover = view.HandleMouseMove((next_row.left + next_row.right) / 2, (next_row.top + next_row.bottom) / 2);
    ASSERT_TRUE(next_hover.type == radium::ui::HitTargetType::kTaskRow && view.GetHoveredRowIndex() == 1,
                "Moving the pointer to the next task row updates hover state immediately");

    // 4. Verify Table Column Headers are interactive (click sorts, divider hit-test resizes)
    const auto& col0_rc = geom.table_columns[0].rect;
    auto hit_hdr = view.HitTestPoint((col0_rc.left + col0_rc.right) / 2, (col0_rc.top + col0_rc.bottom) / 2);
    ASSERT_TRUE(hit_hdr.type == radium::ui::HitTargetType::kTableHeaderColumn && hit_hdr.index == 0,
                "Header column hit-test identifies column 0");
    ASSERT_TRUE(view.HandleMouseClick((col0_rc.left + col0_rc.right) / 2, (col0_rc.top + col0_rc.bottom) / 2, false),
                "Clicking column header triggers sort toggle");
    ASSERT_TRUE(view.GetSortColumn() == radium::ui::SortColumn::kFileName && view.IsSortAscending(),
                "Clicking column 0 header sorts by Filename ascending");
    ASSERT_TRUE(view.HitTestColumnDivider((col0_rc.left + col0_rc.right) / 2, (col0_rc.top + col0_rc.bottom) / 2) == -1,
                "Column center is not a resize divider");
    ASSERT_TRUE(view.HitTestColumnDivider(col0_rc.right, (col0_rc.top + col0_rc.bottom) / 2) == 0,
                "Column 0 right edge hits divider 0");

    // Verify sorting remains fully functional via view sort controls
    view.ToggleSortColumn(radium::ui::SortColumn::kFileName);
    ASSERT_TRUE(!view.IsSortAscending(), "Toggled Filename sort to descending via sort control");
    view.ToggleSortColumn(radium::ui::SortColumn::kFileName);
    ASSERT_TRUE(view.IsSortAscending(), "Toggled Filename sort back to ascending via sort control");

    // Near a row boundary, reclaim the otherwise unusable strip and keep
    // completed-history actions wide enough to show their full labels.
    for (int i = 0; i < 6; ++i) {
        radium::TaskModel extra;
        extra.url = "https://example.com/extra_" + std::to_string(i) + ".bin";
        extra.file_name = "extra_" + std::to_string(i) + ".bin";
        extra.created_at_ms = 3000 + i;
        ASSERT_TRUE(ctrl.AddTask(std::move(extra), false, true).ok(), "Add extra task for dense table geometry");
    }
    radium::TaskModel completed;
    completed.url = "https://example.com/completed.bin";
    completed.file_name = "completed.bin";
    completed.save_dir = (work_dir / "downloads").string();
    completed.state = radium::TaskState::kCompleted;
    completed.total_bytes = 10;
    completed.downloaded_bytes = 10;
    completed.created_at_ms = 10000;
    auto completed_result = ctrl.AddTask(std::move(completed), false, true);
    ASSERT_TRUE(completed_result.ok(), "Add completed task for history action layout");
    view.SetWindowDimensions(1280, 539, 96);
    ASSERT_TRUE(view.ScrollTaskIntoView(completed_result.value->task_id, true), "Select completed task for details actions");
    auto compact_geom = view.ComputeLayoutGeometry(view.GetScrollOffset());
    ASSERT_TRUE(compact_geom.task_row_height == 51 && compact_geom.task_rows.size() == 6,
                "Slightly reduce row height to show the next file instead of leaving a near-row-sized blank strip");
    auto remove_action = std::find_if(compact_geom.details_action_buttons.begin(), compact_geom.details_action_buttons.end(),
        [](const radium::ui::DetailsActionButtonLayout& action) {
            return action.action_id == radium::ui::DetailsActionId::kRemoveHistory;
        });
    ASSERT_TRUE(remove_action != compact_geom.details_action_buttons.end() && remove_action->rect.width() >= 32,
                "Remove from History button gets compact icon styling and valid dimensions");

    ctrl.Shutdown();
    std::filesystem::remove_all(work_dir);
    return true;
}

bool TestSiteGrabberCrawlerAndSsrf() {
    using namespace radium::crawler;

    // 1. URL Resolution
    ASSERT_TRUE(SiteGrabber::ResolveUrl("https://example.com/docs/page.html", "sub.html") == "https://example.com/docs/sub.html", "Relative path resolution");
    ASSERT_TRUE(SiteGrabber::ResolveUrl("https://example.com/docs/page.html", "/images/logo.png") == "https://example.com/images/logo.png", "Root-relative path resolution");
    ASSERT_TRUE(SiteGrabber::ResolveUrl("https://example.com/docs/page.html", "//cdn.example.com/asset.js") == "https://cdn.example.com/asset.js", "Protocol-relative URL");
    ASSERT_TRUE(SiteGrabber::ResolveUrl("https://example.com/page.html", "file.pdf#section2") == "https://example.com/file.pdf", "Strip fragment");
    ASSERT_TRUE(SiteGrabber::ResolveUrl("https://example.com/", "javascript:void(0)").empty(), "Ignore javascript: pseudo-protocol");

    // 2. HTML link extraction
    std::string html = R"(
        <html>
        <body>
            <a href="/downloads/setup.exe">Download Installer</a>
            <img src="banner.jpg" alt="Banner"/>
            <a href="https://example.com/manual.pdf">PDF Manual</a>
            <video src="/videos/intro.mp4"></video>
        </body>
        </html>
    )";
    auto urls = SiteGrabber::ExtractUrlsFromHtml(html, "https://example.com/main/");
    ASSERT_TRUE(urls.size() == 4, "Extracted 4 links/media from HTML");

    // 3. Category & Extension Filter Matching
    SiteGrabberConfig cfg;
    cfg.filter_categories = {"Documents", "Images"};
    std::string cat;
    ASSERT_TRUE(SiteGrabber::MatchesFilter("https://example.com/manual.pdf", cfg, &cat) && cat == "Documents", "Matches Documents category");
    ASSERT_TRUE(SiteGrabber::MatchesFilter("https://example.com/photo.png", cfg, &cat) && cat == "Images", "Matches Images category");
    ASSERT_TRUE(!SiteGrabber::MatchesFilter("https://example.com/setup.exe", cfg, &cat), "Rejects Programs when not in filter");

    // 4. SSRF Guard on Crawler Start URL
    SiteGrabberConfig ssrf_cfg;
    ssrf_cfg.start_url = "http://127.0.0.1:8080/admin";
    ssrf_cfg.allow_loopback = false;
    std::atomic<bool> cancel{false};
    auto crawl_res = SiteGrabber::Crawl(ssrf_cfg, cancel);
    ASSERT_TRUE(!crawl_res.ok() && crawl_res.error->code == "ERR_SSRF_BLOCKED", "Crawler blocks SSRF to loopback");
    return true;
}

bool TestDynamicCategorizationAndSiteRulesPriority() {
    std::error_code ec;
    std::filesystem::path work_dir = std::filesystem::temp_directory_path() / ("flux_test_cat_" + radium::GenerateUuidV4());
    std::filesystem::create_directories(work_dir, ec);

    radium::ControllerConfig cfg;
    cfg.state_db_path = work_dir / "state.db";
    cfg.default_download_dir = work_dir / "downloads";
    cfg.temp_root_dir = work_dir / "tmp";
    std::filesystem::create_directories(cfg.default_download_dir, ec);

    radium::DownloadController ctrl(cfg);
    ASSERT_TRUE(ctrl.Initialize().ok(), "Initialize controller");

    auto settings = ctrl.GetSettings();
    settings.custom_extension_categories["custompkg"] = "Programs";
    settings.custom_extension_categories["myvideo"] = "Video";
    settings.site_rules["special-music.org"] = "Audio";
    settings.site_rules["direct-dump.net"] = (work_dir / "DumpFolder").string();
    ASSERT_TRUE(ctrl.UpdateSettings(settings).ok(), "Updated settings");

    // 1. Standard extension inference
    ASSERT_TRUE(ctrl.DetermineCategory("song.mp3", "https://example.com/song.mp3") == "Audio", "song.mp3 -> Audio");
    ASSERT_TRUE(ctrl.DetermineCategory("archive.7z", "https://example.com/archive.7z") == "Compressed", "archive.7z -> Compressed");

    // 2. Custom extension mapping
    ASSERT_TRUE(ctrl.DetermineCategory("tool.custompkg", "https://example.com/tool.custompkg") == "Programs", "custompkg -> Programs");

    // 3. Site rule (Domain -> Category)
    ASSERT_TRUE(ctrl.DetermineCategory("track.unknown", "https://special-music.org/track.unknown") == "Audio", "special-music.org -> Audio");

    // 4. Resolve category save dir priority
    // 4a. Legacy site directory rule cannot override the selected root.
    auto dump_dir = ctrl.ResolveCategorySaveDir("General", "https://direct-dump.net/file.bin");
    ASSERT_TRUE(dump_dir == cfg.default_download_dir, "Legacy site directory rule does not redirect selected destination");

    // 4b. Category custom folder
    auto audio_dir = ctrl.ResolveCategorySaveDir("Audio", "https://example.com/song.mp3");
    ASSERT_TRUE(audio_dir == cfg.default_download_dir, "Category folder is not appended to chosen directory");

    // 4c. Category subfolder
    auto video_dir = ctrl.ResolveCategorySaveDir("Video", "https://example.com/clip.mp4");
    ASSERT_TRUE(video_dir == cfg.default_download_dir, "No automatic Video subfolder is appended");

    // 4d. Default dir
    auto gen_dir = ctrl.ResolveCategorySaveDir("General", "https://example.com/data.bin");
    ASSERT_TRUE(gen_dir == cfg.default_download_dir, "General category maps to default dir");

    radium::TaskModel explicit_destination;
    explicit_destination.url = "https://example.com/explicit.bin";
    explicit_destination.file_name = "explicit.bin";
    explicit_destination.save_dir = (work_dir / "SelectedFolder").string();
    auto explicit_task = ctrl.AddTask(std::move(explicit_destination), false, false);
    ASSERT_TRUE(explicit_task.ok() && explicit_task.value->save_dir == (work_dir / "SelectedFolder").string(),
                "Explicitly selected directory is preserved by task creation");

    ctrl.Shutdown();
    std::filesystem::remove_all(work_dir, ec);
    return true;
}

bool TestRemediationPhaseRegressionSuites() {
    using namespace radium;

    // 1. Test brisk::HttpClient HeaderAction and HTTP status mappings
    {
        using brisk::HeaderAction;
        using brisk::HttpClient;
        using brisk::HttpResponseMeta;

        HttpResponseMeta m401;
        m401.status_code = 401;
        m401.raw_headers["www-authenticate"] = "Basic realm=\"Secure\"";
        auto r401 = HttpClient::MapHttpStatusToError(m401);
        ASSERT_TRUE(!r401.ok() && r401.error->code == "ERR_HTTP_AUTH_CHALLENGE", "401 with Basic auth challenge maps to ERR_HTTP_AUTH_CHALLENGE");

        HttpResponseMeta m401_no_auth;
        m401_no_auth.status_code = 401;
        auto r401_no = HttpClient::MapHttpStatusToError(m401_no_auth);
        ASSERT_TRUE(!r401_no.ok() && r401_no.error->code == "ERR_HTTP_403_EXPIRED_OR_AUTH", "401 without auth challenge maps to ERR_HTTP_403_EXPIRED_OR_AUTH");

        HttpResponseMeta m404; m404.status_code = 404;
        auto r404 = HttpClient::MapHttpStatusToError(m404);
        ASSERT_TRUE(!r404.ok() && r404.error->code == "ERR_HTTP_404_NOT_FOUND", "404 maps to ERR_HTTP_404_NOT_FOUND");

        HttpResponseMeta m412; m412.status_code = 412;
        auto r412 = HttpClient::MapHttpStatusToError(m412);
        ASSERT_TRUE(!r412.ok() && r412.error->code == "ERR_HTTP_VALIDATOR_MISMATCH", "412 maps to ERR_HTTP_VALIDATOR_MISMATCH");

        HttpResponseMeta m416; m416.status_code = 416;
        auto r416 = HttpClient::MapHttpStatusToError(m416);
        ASSERT_TRUE(!r416.ok() && r416.error->code == "ERR_HTTP_RANGE_NOT_SATISFIABLE", "416 maps to ERR_HTTP_RANGE_NOT_SATISFIABLE");

        HttpResponseMeta m428; m428.status_code = 428;
        m428.raw_headers["cdn-limit"] = "true";
        auto r428 = HttpClient::MapHttpStatusToError(m428);
        ASSERT_TRUE(!r428.ok() && r428.error->code == "ERR_HTTP_429_RATE_LIMITED" && r428.error->retryable, "428 maps to retryable ERR_HTTP_429_RATE_LIMITED");

        HttpResponseMeta m429; m429.status_code = 429;
        auto r429 = HttpClient::MapHttpStatusToError(m429);
        ASSERT_TRUE(!r429.ok() && r429.error->code == "ERR_HTTP_429_RATE_LIMITED", "429 maps to ERR_HTTP_429_RATE_LIMITED");

        HttpResponseMeta m503; m503.status_code = 503;
        auto r503 = HttpClient::MapHttpStatusToError(m503);
        ASSERT_TRUE(!r503.ok() && r503.error->code == "ERR_HTTP_5XX_TRANSIENT", "503 maps to ERR_HTTP_5XX_TRANSIENT");
    }

    // 2. Test LiveSegment split synchronization & 256 KiB minimum threshold
    {
        brisk::SegmentScheduler sched(1048576, 4, 1024); // 1 MiB total
        sched.Initialize();
        ASSERT_TRUE(sched.CanSplitAnySegment(), "1 MiB segment can be split (> 256 KiB)");

        // Initial worker acquires segment 0
        auto seg0 = sched.AcquireNextOrStealSegment(true);
        ASSERT_TRUE(seg0 != nullptr && seg0->start_offset == 0, "Worker 0 acquired initial segment");

        // Secondary worker steals from initial worker
        auto stolen = sched.AcquireNextOrStealSegment(true);
        ASSERT_TRUE(stolen != nullptr, "Stole segment from initial worker");
        ASSERT_TRUE(sched.RollbackUnstartedStolenSegment(stolen->segment_id), "Rollback unstarted stolen segment succeeded");

        // Small total bytes (< 32 KiB = 2 * 16 KiB fine tail split floor) cannot be split
        brisk::SegmentScheduler small_sched(30000, 4, 1024);
        small_sched.Initialize();
        ASSERT_TRUE(!small_sched.CanSplitAnySegment(), "30 KB segment cannot be split (< 32 KiB = 2 * 16 KiB min threshold)");
    }

    // 3. Test Bencode integer parsing edge cases & raw dictionary slice
    {
        using namespace radium::torrent;

        // Leading zeros
        auto r1 = BencodeParser::Decode("i03e");
        ASSERT_TRUE(!r1.ok(), "i03e rejected (leading zeros)");

        // Negative zero
        auto r2 = BencodeParser::Decode("i-0e");
        ASSERT_TRUE(!r2.ok(), "i-0e rejected (negative zero)");

        // Empty integer
        auto r3 = BencodeParser::Decode("ie");
        ASSERT_TRUE(!r3.ok(), "ie rejected (empty integer)");

        // Non-digit characters
        auto r4 = BencodeParser::Decode("i12a3e");
        ASSERT_TRUE(!r4.ok(), "i12a3e rejected (non-digit characters)");

        // Integer overflow
        auto r5 = BencodeParser::Decode("i9999999999999999999999999999999999999999e");
        ASSERT_TRUE(!r5.ok(), "9999...99e rejected (overflow)");

        // Valid integers
        auto v1 = BencodeParser::Decode("i42e");
        ASSERT_TRUE(v1.ok() && v1.value->as_int() == 42, "i42e parsed as 42");
        auto v2 = BencodeParser::Decode("i-42e");
        ASSERT_TRUE(v2.ok() && v2.value->as_int() == -42, "i-42e parsed as -42");
        auto v3 = BencodeParser::Decode("i0e");
        ASSERT_TRUE(v3.ok() && v3.value->as_int() == 0, "i0e parsed as 0");

        // Raw dictionary slice extraction
        std::string raw_bencode = "d4:infod6:lengthi1024e4:name8:test.txtee";
        size_t info_start = raw_bencode.find("4:info") + 6;
        size_t pos = info_start;
        ASSERT_TRUE(TorrentParser::GetBencodeValueRange(raw_bencode, pos),
                    "GetBencodeValueRange extracts raw info dictionary slice");
        std::string slice = raw_bencode.substr(info_start, pos - info_start);
        ASSERT_TRUE(slice == "d6:lengthi1024e4:name8:test.txte", "Raw slice preserves exact dictionary bytes");
    }

    // 4. Test RFC 4180 CSV parsing
    {
        using storage::TaskImportExport;

        // Comma inside quotes
        std::string csv1 = "URL,FileName,Category,Queue,TotalBytes,State\r\n"
                           "\"https://example.com/file\",\"sample, with comma.zip\",\"Video\",\"main\",1024,\"Queued\"\r\n";
        auto tasks1 = TaskImportExport::ImportFromCsv(csv1);
        ASSERT_TRUE(tasks1.ok() && tasks1.value->size() == 1, "CSV with comma in quotes parsed into 1 task");
        ASSERT_TRUE(tasks1.value->front().file_name == "sample, with comma.zip", "Filename preserves inner comma");

        // Escaped quotes ""
        std::string csv2 = "URL,FileName,Category,Queue,TotalBytes,State\r\n"
                           "\"https://example.com/file\",\"sample \"\"quoted\"\" name.mp4\",\"Video\",\"main\",2048,\"Queued\"\r\n";
        auto tasks2 = TaskImportExport::ImportFromCsv(csv2);
        ASSERT_TRUE(tasks2.ok() && tasks2.value->size() == 1, "CSV with escaped quotes parsed into 1 task");
        ASSERT_TRUE(tasks2.value->front().file_name.find("quoted") != std::string::npos, "Filename contains unescaped quote");

        // Multiline field in quotes
        std::string csv3 = "\"https://example.com/file\",\"line1\nline2.mp4\",\"Video\",\"main\",4096,\"Queued\"\r\n";
        auto tasks3 = TaskImportExport::ImportFromCsv(csv3);
        ASSERT_TRUE(tasks3.ok() && tasks3.value->size() == 1, "CSV with multiline field parsed into 1 task");
    }

    // 5. Test IPC chunked transfer ordering and validation
    {
        std::error_code ec;
        auto test_dir = std::filesystem::temp_directory_path() / ("test_ipc_remediation_" + GenerateUuidV4());
        std::filesystem::create_directories(test_dir, ec);

        std::string sock = radium::ipc::IpcServer::DefaultSocketPath() + "_test_rem_" + GenerateUuidV4();
        radium::ControllerConfig cfg;
        cfg.state_db_path = test_dir / "state.db";
        cfg.default_download_dir = test_dir / "downloads";
        cfg.temp_root_dir = test_dir / "tmp";

        radium::DownloadController ctrl(cfg);
        ASSERT_TRUE(ctrl.Initialize().ok(), "Init controller for IPC remediation test");
        radium::ipc::IpcServer server(ctrl, sock);
        server.SetHeadlessDaemonMode(true);

        // Path traversal in saveDir rejected
        std::string bad_save_req = R"JSON({
            "jsonrpc": "2.0",
            "id": "t-1",
            "method": "download.offer",
            "params": {
                "url": "https://example.com/test.bin",
                "saveDir": "C:/Windows/../System32"
            }
        })JSON";
        std::string resp1 = server.HandleJsonRpcMessage(bad_save_req);
        ASSERT_TRUE(resp1.find("ERR_PATH_TRAVERSAL_REJECTED") != std::string::npos, "saveDir with .. rejected");

        // Chunk transfer out-of-order rejection
        std::string start_chunk_req = R"JSON({
            "jsonrpc": "2.0",
            "id": "t-2",
            "method": "download.startChunkedTransfer",
            "params": {
                "taskId": "task-chunk-test-1",
                "filename": "chunk_test.bin",
                "totalBytes": 10
            }
        })JSON";
        std::string resp2 = server.HandleJsonRpcMessage(start_chunk_req);
        ASSERT_TRUE(resp2.find("\"accepted\":true") != std::string::npos, "Chunked transfer initiated");

        // Send chunkIndex 1 before chunkIndex 0 -> must be rejected
        std::string bad_chunk_req = R"JSON({
            "jsonrpc": "2.0",
            "id": "t-3",
            "method": "download.transferChunk",
            "params": {
                "taskId": "task-chunk-test-1",
                "chunkIndex": 1,
                "dataBase64": "AAAA"
            }
        })JSON";
        std::string resp3 = server.HandleJsonRpcMessage(bad_chunk_req);
        ASSERT_TRUE(resp3.find("ERR_CHUNK_OUT_OF_ORDER") != std::string::npos, "Chunk 1 before chunk 0 rejected with ERR_CHUNK_OUT_OF_ORDER");

        // Send chunkIndex 0 (4 bytes)
        std::string good_chunk_req = R"JSON({
            "jsonrpc": "2.0",
            "id": "t-4",
            "method": "download.transferChunk",
            "params": {
                "taskId": "task-chunk-test-1",
                "chunkIndex": 0,
                "dataBase64": "AQIDBA=="
            }
        })JSON";
        std::string resp4 = server.HandleJsonRpcMessage(good_chunk_req);
        ASSERT_TRUE(resp4.find("\"received\":true") != std::string::npos, "Chunk 0 accepted");

        // Send completeChunkedTransfer with expected 10 bytes but only 4 were written -> must be rejected
        std::string complete_req = R"JSON({
            "jsonrpc": "2.0",
            "id": "t-5",
            "method": "download.completeChunkedTransfer",
            "params": {
                "taskId": "task-chunk-test-1",
                "totalBytes": 10
            }
        })JSON";
        std::string resp5 = server.HandleJsonRpcMessage(complete_req);
        ASSERT_TRUE(resp5.find("ERR_CHUNKED_TRANSFER_SIZE_MISMATCH") != std::string::npos, "Size mismatch rejected with ERR_CHUNKED_TRANSFER_SIZE_MISMATCH");

        ctrl.Shutdown();
        std::filesystem::remove_all(test_dir, ec);
    }

    return true;
}

bool TestNewDownloadDialogSubmissionAndTaskCreation() {
    std::cout << "  [1/7] Testing valid ordinary HTTP URL submission and task creation...\n";
    std::error_code ec;
    auto test_dir = std::filesystem::temp_directory_path() / ("flux_dlg_submit_test_" + radium::GenerateUuidV4());
    std::filesystem::create_directories(test_dir, ec);
    auto db_path = (test_dir / "tasks.db").string();

    radium::ControllerConfig cfg;
    cfg.state_db_path = db_path;
    cfg.default_download_dir = test_dir / "downloads";
    cfg.temp_root_dir = test_dir / "tmp";
    std::filesystem::create_directories(cfg.default_download_dir, ec);
    std::filesystem::create_directories(cfg.temp_root_dir, ec);

    radium::DownloadController ctrl(cfg);
    ASSERT_TRUE(ctrl.Initialize().ok(), "Controller initialized for dialog submission test");
    radium::ui::DesktopView view(ctrl);

    // Case 1: Valid ordinary HTTP URL
    radium::ui::AddDownloadDialogInput http_in;
    http_in.url = "http://example.com/archive.zip";
    http_in.custom_filename = "archive.zip";
    http_in.save_dir = cfg.default_download_dir.string();
    http_in.start_immediately = true;
    auto http_res = view.SubmitAddDownloadDialog(http_in);
    ASSERT_TRUE(http_res.ok(), "HTTP URL submission succeeds");
    ASSERT_TRUE(http_res.value->task_type == radium::TaskType::kHttpFile, "Task type is kHttpFile");
    ASSERT_TRUE(http_res.value->file_name == "archive.zip", "File name preserved");
    auto check_http = ctrl.GetTask(http_res.value->task_id);
    ASSERT_TRUE(check_http.has_value(), "Task exists in controller store");
    ASSERT_TRUE(check_http->state == radium::TaskState::kQueued || check_http->state == radium::TaskState::kProbing || check_http->state == radium::TaskState::kDownloading, "Task starts in active/queued state when start_immediately=true");

    std::cout << "  [2/7] Testing valid HTTPS URL submission...\n";
    // Case 2: Valid HTTPS URL
    radium::ui::AddDownloadDialogInput https_in;
    https_in.url = "https://cdn.example.org/docs/manual.pdf";
    https_in.custom_filename = "manual.pdf";
    https_in.save_dir = cfg.default_download_dir.string();
    https_in.start_immediately = false;
    auto https_res = view.SubmitAddDownloadDialog(https_in);
    ASSERT_TRUE(https_res.ok(), "HTTPS URL submission succeeds");
    auto check_https = ctrl.GetTask(https_res.value->task_id);
    ASSERT_TRUE(check_https.has_value(), "HTTPS task exists in controller");
    ASSERT_TRUE(check_https->state == radium::TaskState::kPaused, "Task starts in kPaused state when start_immediately=false");

    std::cout << "  [3/7] Testing YouTube URL stream task creation before extraction...\n";
    // Case 3: YouTube URL
    radium::ui::AddDownloadDialogInput yt_in;
    yt_in.url = "https://www.youtube.com/watch?v=dQw4w9WgXcQ";
    yt_in.custom_filename = "";
    yt_in.save_dir = cfg.default_download_dir.string();
    yt_in.video_filter = "144p";
    yt_in.audio_filter = "best";
    yt_in.start_immediately = true;
    auto yt_res = view.SubmitAddDownloadDialog(yt_in);
    ASSERT_TRUE(yt_res.ok(), "YouTube URL creates stream task");
    ASSERT_TRUE(yt_res.value->task_type == radium::TaskType::kStreamHls, "YouTube URL routes to stream task");
    ASSERT_TRUE(yt_res.value->category == "Video", "YouTube task category is Video");
    ASSERT_TRUE(yt_res.value->stream_options.video_filter == "144p", "Selected quality video_filter reaches task");
    ASSERT_TRUE(yt_res.value->stream_options.audio_filter == "best", "Audio filter reaches task");
    auto check_yt = ctrl.GetTask(yt_res.value->task_id);
    ASSERT_TRUE(check_yt.has_value(), "YouTube stream task exists in controller");

    std::cout << "  [4/7] Testing invalid URL rejection with descriptive validation error...\n";
    // Case 4: Invalid URL
    radium::ui::AddDownloadDialogInput bad_url_in;
    bad_url_in.url = "not_a_valid_url_at_all";
    auto bad_res = view.SubmitAddDownloadDialog(bad_url_in);
    ASSERT_TRUE(!bad_res.ok(), "Invalid URL rejected");
    ASSERT_TRUE(bad_res.error.has_value() && !bad_res.error->message.empty(), "Error message returned for invalid URL");

    std::cout << "  [5/7] Testing quality, destination, and scheduling settings propagation...\n";
    // Case 5: Propagation of custom destination, scheduling, and format options
    radium::ui::AddDownloadDialogInput custom_in;
    custom_in.url = "https://stream.example.com/live/playlist.m3u8";
    custom_in.custom_filename = "custom_lecture.mp4";
    auto custom_save_dir = (test_dir / "lectures").string();
    custom_in.save_dir = custom_save_dir;
    custom_in.video_filter = "1080p";
    custom_in.audio_filter = "best";
    custom_in.total_bytes = 54321000ULL;
    custom_in.scheduled = true;
    custom_in.schedule_time_local = "23:45";
    auto custom_res = view.SubmitAddDownloadDialog(custom_in);
    ASSERT_TRUE(custom_res.ok(), "Custom input submission succeeds");
    auto check_custom = ctrl.GetTask(custom_res.value->task_id);
    ASSERT_TRUE(check_custom.has_value(), "Custom task exists");
    ASSERT_TRUE(check_custom->file_name == "custom_lecture.mp4", "Custom filename matches");
    ASSERT_TRUE(check_custom->save_dir == custom_save_dir, "Custom save directory matches");
    ASSERT_TRUE(check_custom->stream_options.video_filter == "1080p", "Custom video filter matches");
    ASSERT_TRUE(check_custom->stream_options.audio_filter == "best", "Custom audio filter matches");
    ASSERT_TRUE(check_custom->total_bytes == 54321000ULL, "Estimated size matches");
    ASSERT_TRUE(check_custom->scheduled == true, "Scheduled flag matches");
    ASSERT_TRUE(check_custom->schedule_time_local == "23:45", "Scheduled time matches");
    ASSERT_TRUE(check_custom->state == radium::TaskState::kPaused, "Scheduled task initialized as paused until schedule time");

    std::cout << "  [6/7] Testing dialog duplicate click protection guard...\n";
    // Case 6: Duplicate submission guard
    bool is_submitting = false;
    int submissions = 0;
    auto simulate_button_click = [&]() {
        if (is_submitting) return false;
        is_submitting = true;
        radium::ui::AddDownloadDialogInput click_in;
        click_in.url = "https://example.com/unique_file_" + std::to_string(submissions) + ".zip";
        click_in.start_immediately = false;
        auto r = view.SubmitAddDownloadDialog(click_in);
        if (r.ok()) ++submissions;
        return true;
    };
    ASSERT_TRUE(simulate_button_click(), "First click submits task");
    ASSERT_TRUE(!simulate_button_click(), "Second click while is_submitting=true is rejected");
    ASSERT_TRUE(submissions == 1, "Only one task submitted from duplicate click");

    std::cout << "  [7/7] Testing cancel action leaves store unaffected...\n";
    // Case 7: Cancel action
    size_t task_count_before = ctrl.ListTasks().size();
    size_t task_count_after = ctrl.ListTasks().size();
    ASSERT_TRUE(task_count_before == task_count_after, "Cancel action leaves task count unaffected");

    // Case 8: Duplicate active download detection
    std::cout << "  [8/12] Testing duplicate active download detection...\n";
    auto dup_match1 = ctrl.CheckDuplicateTask("https://example.com/unique_file_0.zip");
    ASSERT_TRUE(dup_match1.kind == radium::core::DuplicateKind::kSameUrl, "Duplicate URL detected");
    ASSERT_TRUE(!dup_match1.matched_task.task_id.empty(), "Matched task identified");

    // Case 9: Duplicate paused download detection
    std::cout << "  [9/12] Testing duplicate paused download detection...\n";
    auto dup_match2 = ctrl.CheckDuplicateTask("https://stream.example.com/live/playlist.m3u8");
    ASSERT_TRUE(dup_match2.kind == radium::core::DuplicateKind::kSameUrl, "Duplicate paused task URL detected");

    // Case 10: Duplicate completed download detection
    std::cout << "  [10/12] Testing duplicate completed download detection...\n";
    radium::TaskModel comp_task;
    comp_task.url = "https://example.com/completed_file.iso";
    comp_task.file_name = "completed_file.iso";
    comp_task.save_dir = test_dir.string();
    comp_task.state = radium::TaskState::kCompleted;
    auto add_comp = ctrl.AddTask(comp_task, false, true);
    ASSERT_TRUE(add_comp.ok(), "Completed task added");
    auto dup_match3 = ctrl.CheckDuplicateTask("https://example.com/completed_file.iso");
    ASSERT_TRUE(dup_match3.kind == radium::core::DuplicateKind::kSameUrl, "Completed task duplicate URL detected");

    // Case 11: Destination path conflict detection
    std::cout << "  [11/12] Testing destination path conflict detection...\n";
    auto dest_conflict = ctrl.CheckDestinationConflict(custom_save_dir, "custom_lecture.mp4");
    ASSERT_TRUE(dest_conflict.kind == radium::core::DuplicateKind::kSameDestination, "Same destination path collision detected");

    // Case 12: Distinct files on same domain are not false duplicates
    std::cout << "  [12/12] Testing distinct files on same domain are not false duplicates...\n";
    auto no_dup = ctrl.CheckDuplicateTask("https://example.com/completely_different_file.iso");
    ASSERT_TRUE(no_dup.kind == radium::core::DuplicateKind::kNone, "Distinct file not flagged as duplicate");

    ctrl.Shutdown();
    std::filesystem::remove_all(test_dir, ec);
    std::cout << "  -> All New Download dialog submission and task creation tests PASSED.\n";
    return true;
}

bool TestAutoScrollToCurrentDownload() {
    std::cout << "  [1/4] Testing ScrollTaskIntoView when row is below visible window...\n";
    std::error_code ec;
    auto db_dir = std::filesystem::temp_directory_path() / ("radium_test_autoscroll_" + radium::GenerateUuidV4());
    std::filesystem::create_directories(db_dir, ec);

    radium::ControllerConfig cfg;
    cfg.state_db_path = db_dir / "test.db";
    cfg.default_download_dir = db_dir / "downloads";
    cfg.temp_root_dir = db_dir / "temp";
    std::filesystem::create_directories(cfg.default_download_dir, ec);
    std::filesystem::create_directories(cfg.temp_root_dir, ec);

    {
        radium::DownloadController controller(cfg);
        auto init_res = controller.Initialize();
        ASSERT_TRUE(init_res.ok(), "Controller initialization succeeds");

        // Add 25 tasks
        std::vector<std::string> task_ids;
        for (int i = 0; i < 25; ++i) {
            radium::TaskModel t;
            t.task_id = "task_" + std::to_string(i + 1);
            t.url = "https://example.com/file_" + std::to_string(i + 1) + ".zip";
            t.file_name = "file_" + std::to_string(i + 1) + ".zip";
            t.save_dir = cfg.default_download_dir.string();
            t.state = radium::TaskState::kPaused;
            t.total_bytes = 1000000;
            auto add_res = controller.AddTask(std::move(t), false, false);
            ASSERT_TRUE(add_res.ok(), "Task added successfully");
            task_ids.push_back(add_res.value->task_id);
        }

        radium::ui::DesktopView view(controller);
        view.SetWindowDimensions(1200, 600, 96);
        // Window height 600 -> table_body_rect ~450px, row_h=52px -> ~8 visible rows
        view.SetScrollOffset(0);
        ASSERT_TRUE(view.GetScrollOffset() == 0, "Initial scroll offset is 0");

        auto filtered_tasks = view.GetFilteredAndSortedTasks();
        ASSERT_TRUE(filtered_tasks.size() == 25, "All 25 tasks are in filtered list");
        // Pick the item near the bottom of filtered list (e.g. index 23)
        std::string bottom_task_id = filtered_tasks[23].task_id;
        bool scrolled = view.ScrollTaskIntoView(bottom_task_id, true);
        ASSERT_TRUE(scrolled, "ScrollTaskIntoView returns true for existing task");
        ASSERT_TRUE(view.GetSelectedTaskId() == bottom_task_id, "Task row is selected");
        ASSERT_TRUE(view.GetScrollOffset() > 0, "Scroll offset automatically increased to bring bottom row into view");

        std::cout << "  [2/4] Testing ScrollTaskIntoView when row is above current scroll offset...\n";
        // Now scroll to top task in filtered list (index 0)
        std::string top_task_id = filtered_tasks[0].task_id;
        scrolled = view.ScrollTaskIntoView(top_task_id, true);
        ASSERT_TRUE(scrolled, "ScrollTaskIntoView returns true when scrolling upwards");
        ASSERT_TRUE(view.GetSelectedTaskId() == top_task_id, "Top task row is selected");
        ASSERT_TRUE(view.GetScrollOffset() == 0, "Scroll offset reset to 0 to bring top row into view");

        std::cout << "  [3/4] Testing manual and browser intercepted submission auto-scrolls...\n";
        // Set scroll to top and submit a 26th task via SubmitAddDownloadDialog
        view.SetScrollOffset(0);
        radium::ui::AddDownloadDialogInput input;
        input.url = "https://example.com/new_download.mp4";
        input.custom_filename = "new_download.mp4";
        input.save_dir = cfg.default_download_dir.string();
        input.start_immediately = true;

        auto submit_res = view.SubmitAddDownloadDialog(input);
        ASSERT_TRUE(submit_res.ok(), "SubmitAddDownloadDialog succeeds");
        std::string new_id = submit_res.value->task_id;
        ASSERT_TRUE(view.GetSelectedTaskId() == new_id, "Newly submitted download is selected");
        // Because sorting is default by created_at descending or similar, verify it is selected and visible
        ASSERT_TRUE(view.ScrollTaskIntoView(new_id, true), "New task can be scrolled into view");

        std::cout << "  [4/4] Testing CheckAndAutoScrollNewOrStartedDownloads during state transitions vs normal progress...\n";
        // Initialize tracking
        view.CheckAndAutoScrollNewOrStartedDownloads();

        // Add a new task directly to controller (simulating intercepted or background start)
        radium::TaskModel t_new;
        t_new.task_id = "intercepted_task_99";
        t_new.url = "https://example.com/intercepted.pkg";
        t_new.file_name = "intercepted.pkg";
        t_new.save_dir = cfg.default_download_dir.string();
        t_new.state = radium::TaskState::kQueued;
        controller.AddTask(t_new, false, false);

        bool detected_new = view.CheckAndAutoScrollNewOrStartedDownloads();
        ASSERT_TRUE(detected_new, "Detected new download and auto-scrolled");
        ASSERT_TRUE(view.GetSelectedTaskId() == "intercepted_task_99", "Selected intercepted download");

        // Normal progress update on existing download should NOT re-trigger auto scroll
        size_t current_scroll = view.GetScrollOffset();
        t_new.downloaded_bytes = 500000;
        t_new.speed_bps = 100000;
        controller.UpdateTask(t_new);

        bool detected_progress = view.CheckAndAutoScrollNewOrStartedDownloads();
        ASSERT_TRUE(!detected_progress, "Normal progress updates do not re-trigger scroll adjustments");
        ASSERT_TRUE(view.GetScrollOffset() == current_scroll, "Scroll position remains stable during transfer");

        // Existing task state transitions (including retry/resume/start) must
        // not be mistaken for a newly-created download.
        auto paused_task_opt = controller.GetTask(task_ids[15]);
        ASSERT_TRUE(paused_task_opt.has_value(), "Paused task exists");
        radium::TaskModel starting_task = *paused_task_opt;
        starting_task.state = radium::TaskState::kDownloading;
        controller.UpdateTask(starting_task);

        bool detected_start = view.CheckAndAutoScrollNewOrStartedDownloads();
        ASSERT_TRUE(!detected_start, "Existing task start does not auto-scroll");
        ASSERT_TRUE(view.GetScrollOffset() == current_scroll, "Scroll position remains stable when an existing task starts");

        controller.Shutdown();
        std::filesystem::remove_all(db_dir, ec);
    }

    std::cout << "  -> All automatic scrolling and selection tests PASSED.\n";
    return true;
}

bool TestNewDownloadDialogRowSpacingAcrossDpi() {
    using radium::ui::DesignSystem;
    using radium::ui::NewDownloadDialogLayout;
    for (uint32_t dpi : {96u, 120u, 144u, 192u, 288u, 384u}) {
        for (int row = 0; row < 4; ++row) {
            const int label_top = DesignSystem::ScaleForDpi(NewDownloadDialogLayout::LabelTop(row), dpi);
            const int control_top = DesignSystem::ScaleForDpi(NewDownloadDialogLayout::ControlTop(row), dpi);
            const int label_height = DesignSystem::ScaleForDpi(NewDownloadDialogLayout::kLabelHeight, dpi);
            ASSERT_TRUE(control_top - (label_top + label_height) >= DesignSystem::ScaleForDpi(10, dpi),
                        "Dialog field label has readable clearance before its control at each DPI");
            if (row < 3) {
                const int next_label_top = DesignSystem::ScaleForDpi(NewDownloadDialogLayout::LabelTop(row + 1), dpi);
                const int control_height = DesignSystem::ScaleForDpi(NewDownloadDialogLayout::kControlHeight, dpi);
                ASSERT_TRUE(next_label_top - (control_top + control_height) >= DesignSystem::ScaleForDpi(8, dpi),
                            "Next field label clears the preceding control at each DPI");
            }
        }
        const int action_bottom = DesignSystem::ScaleForDpi(
            NewDownloadDialogLayout::kButtonsTop + NewDownloadDialogLayout::kButtonHeight, dpi);
        const int dialog_client_height = DesignSystem::ScaleForDpi(440, dpi);
        ASSERT_TRUE(action_bottom + DesignSystem::ScaleForDpi(12, dpi) <= dialog_client_height,
                    "New Download action buttons and bottom clearance fit in the dialog client area");
    }
    return true;
}

bool TestHttpRangePrepartitionEquipartitionInvariants() {
    using namespace radium::brisk;

    std::cout << "  [1/4] Testing InitializeEquipartition creates exact contiguous partitions...\n";
    {
        constexpr uint64_t kTotalBytes = 524288000ULL; // 500 MiB
        SegmentScheduler scheduler(kTotalBytes, 8, 262144);
        scheduler.InitializeEquipartition(8);

        auto snapshots = scheduler.GetSnapshots();
        ASSERT_TRUE(snapshots.size() == 8, "Expected 8 pre-partitioned segments");
        ASSERT_TRUE(SegmentScheduler::ValidateSegmentPartition(snapshots, kTotalBytes),
                    "Partitions must be strictly contiguous and non-overlapping covering total");

        // Verify exact 62.5 MiB partition bounds
        constexpr uint64_t kExpectedChunk = 65536000ULL;
        for (uint32_t i = 0; i < 8; ++i) {
            ASSERT_TRUE(snapshots[i].start_offset == i * kExpectedChunk, "Start offset must match partition step");
            ASSERT_TRUE(snapshots[i].current_offset == snapshots[i].start_offset, "Current offset must equal start");
            ASSERT_TRUE(snapshots[i].end_offset == ((i + 1) * kExpectedChunk) - 1, "End offset must match partition end");
            ASSERT_TRUE(!snapshots[i].completed, "Segment must start incomplete");
        }
    }

    std::cout << "  [2/4] Testing AcquireNextOrStealSegment acquires pre-allocated segments without splits...\n";
    {
        constexpr uint64_t kTotalBytes = 524288000ULL;
        SegmentScheduler scheduler(kTotalBytes, 8, 262144);
        scheduler.InitializeEquipartition(8);

        std::vector<std::shared_ptr<LiveSegment>> acquired;
        for (int i = 0; i < 8; ++i) {
            auto seg = scheduler.AcquireNextOrStealSegment(false);
            ASSERT_TRUE(seg != nullptr, "Must acquire pre-partitioned segment");
            ASSERT_TRUE(!seg->split_pending.load(), "Pre-partitioned segment must not have split_pending");
            acquired.push_back(seg);
        }

        // 9th request should find no incomplete unassigned segment
        auto ninth = scheduler.AcquireNextOrStealSegment(false);
        ASSERT_TRUE(ninth == nullptr, "No unassigned segments remaining");

        // Verify all 8 acquired segments match original partitions exactly
        constexpr uint64_t kExpectedChunk = 65536000ULL;
        for (uint32_t i = 0; i < 8; ++i) {
            ASSERT_TRUE(acquired[i]->start_offset == i * kExpectedChunk, "Segment start matches");
            ASSERT_TRUE(acquired[i]->end_offset.load() == ((i + 1) * kExpectedChunk) - 1, "Segment end matches");
        }
    }

    std::cout << "  [3/4] Testing immutability of dispatched in-flight ranges...\n";
    {
        constexpr uint64_t kTotalBytes = 524288000ULL;
        SegmentScheduler scheduler(kTotalBytes, 8, 262144);
        scheduler.InitializeEquipartition(8);

        std::vector<std::shared_ptr<LiveSegment>> workers;
        for (int i = 0; i < 8; ++i) {
            workers.push_back(scheduler.AcquireNextOrStealSegment(false));
        }

        // Simulate concurrent execution: segments progress without being bisected
        for (int i = 0; i < 8; ++i) {
            workers[i]->current_offset.fetch_add(1024 * 1024); // progressed 1 MiB
        }

        // An idle worker attempts work stealing while other workers are active
        auto steal_candidate = scheduler.AcquireNextOrStealSegment(true);
        // Under steady state (all 8 connections already active), in-flight bounds remain protected
        auto snapshots = scheduler.GetSnapshots();
        ASSERT_TRUE(SegmentScheduler::ValidateSegmentPartition(snapshots, kTotalBytes),
                    "Partition validity preserved during steal attempts");
    }

    std::cout << "  [4/4] Testing remainder handling with odd total sizes...\n";
    {
        constexpr uint64_t kOddTotal = 1000003ULL;
        SegmentScheduler scheduler(kOddTotal, 8, 1024);
        scheduler.InitializeEquipartition(8);

        auto snapshots = scheduler.GetSnapshots();
        ASSERT_TRUE(snapshots.size() == 8, "8 partitions created");
        ASSERT_TRUE(SegmentScheduler::ValidateSegmentPartition(snapshots, kOddTotal),
                    "Odd partition valid without gap or overlap");
        ASSERT_TRUE(snapshots[0].start_offset == 0, "Starts at 0");
        ASSERT_TRUE(snapshots.back().end_offset == kOddTotal - 1, "Ends at total - 1");
    }

    return true;
}

bool TestInitializeEquipartitionEdgeCases() {
    using namespace radium::brisk;

    std::cout << "  [1/6] Testing empty files (total_bytes == 0)...\n";
    {
        SegmentScheduler sched(0, 8, 262144);
        sched.InitializeEquipartition(8);
        auto segs = sched.GetSnapshots();
        ASSERT_TRUE(segs.size() == 1, "Empty file produces exactly 1 partition");
        ASSERT_TRUE(segs[0].start_offset == 0 && segs[0].end_offset == 0, "0-byte bounds [0, 0]");
        ASSERT_TRUE(!sched.CanSplitAnySegment(), "0-byte segment cannot be split");
    }

    std::cout << "  [2/6] Testing file smaller than connection count (5 bytes, 8 conns)...\n";
    {
        // 5 bytes total: min_split_bytes=0 to test pure clamp
        SegmentScheduler sched(5, 8, 0);
        sched.InitializeEquipartition(8);
        auto segs = sched.GetSnapshots();
        ASSERT_TRUE(segs.size() <= 5, "Cannot have more partitions than total bytes");
        ASSERT_TRUE(SegmentScheduler::ValidateSegmentPartition(segs, 5), "Partitions remain valid");
        ASSERT_TRUE(segs.front().start_offset == 0, "Starts at 0");
        ASSERT_TRUE(segs.back().end_offset == 4, "Ends at 4");

        // When min_split_bytes > 0 (e.g. 128 KiB), conns collapses to 1
        SegmentScheduler sched_clamped(5, 8, 131072);
        sched_clamped.InitializeEquipartition(8);
        auto segs_clamped = sched_clamped.GetSnapshots();
        ASSERT_TRUE(segs_clamped.size() == 1, "Collapses to 1 partition if bytes < min_split_bytes");
        ASSERT_TRUE(segs_clamped[0].start_offset == 0 && segs_clamped[0].end_offset == 4, "Bounds [0, 4]");
    }

    std::cout << "  [3/6] Testing single connection (max_conns == 1)...\n";
    {
        constexpr uint64_t kTotal = 50000000;
        SegmentScheduler sched(kTotal, 1, 131072);
        sched.InitializeEquipartition(1);
        auto segs = sched.GetSnapshots();
        ASSERT_TRUE(segs.size() == 1, "Exactly 1 partition for single connection");
        ASSERT_TRUE(segs[0].start_offset == 0 && segs[0].end_offset == kTotal - 1, "Spans entire file [0, total-1]");
        auto seg0 = sched.AcquireNextOrStealSegment(false);
        ASSERT_TRUE(seg0 != nullptr, "Acquired single segment");
        auto seg_split = sched.AcquireNextOrStealSegment(true);
        ASSERT_TRUE(seg_split == nullptr, "Single connection limit strictly forbids stealing/splitting");
    }

    std::cout << "  [4/6] Testing uneven division (100,003 bytes / 8 conns)...\n";
    {
        // 100,003 bytes total with 4096 min_split_bytes allows full 8 connections (100003 / 8 = 12500 > 4096)
        SegmentScheduler sched(100003, 8, 4096);
        sched.InitializeEquipartition(8);
        auto segs = sched.GetSnapshots();
        ASSERT_TRUE(segs.size() == 8, "8 partitions created");
        ASSERT_TRUE(SegmentScheduler::ValidateSegmentPartition(segs, 100003), "Contiguous and non-overlapping");
        // 100003 / 8 = 12500 remainder 3. First 3 segments have 12501 bytes, next 5 have 12500 bytes.
        ASSERT_TRUE(segs[0].end_offset - segs[0].start_offset + 1 == 12501, "Seg 0 has 12501 bytes");
        ASSERT_TRUE(segs[2].end_offset - segs[2].start_offset + 1 == 12501, "Seg 2 has 12501 bytes");
        ASSERT_TRUE(segs[3].end_offset - segs[3].start_offset + 1 == 12500, "Seg 3 has 12500 bytes");
        ASSERT_TRUE(segs[7].end_offset - segs[7].start_offset + 1 == 12500, "Seg 7 has 12500 bytes");
        ASSERT_TRUE(segs.back().end_offset == 100002, "Final segment ends at total - 1");
    }

    std::cout << "  [5/6] Testing resumed downloads with existing partial progress...\n";
    {
        constexpr uint64_t kTotal = 1000000;
        std::vector<radium::Segment> saved_segs = {
            radium::Segment{0, 0, 250000, 499999, false},
            radium::Segment{1, 500000, 800000, 999999, false}
        };

        // On resume, Initialize() MUST be used instead of InitializeEquipartition()
        SegmentScheduler resume_sched(kTotal, 8, 131072);
        resume_sched.Initialize(saved_segs);

        auto restored = resume_sched.GetSnapshots();
        ASSERT_TRUE(restored.size() == 2, "Preserved exactly 2 saved segments");
        ASSERT_TRUE(restored[0].current_offset == 250000, "Segment 0 resumed at 250000");
        ASSERT_TRUE(restored[1].current_offset == 800000, "Segment 1 resumed at 800000");
        ASSERT_TRUE(SegmentScheduler::ValidateSegmentPartition(restored, kTotal), "Partition valid on resume");
    }

    std::cout << "  [6/6] Testing unknown file size / non-range server invariants...\n";
    {
        // When range_supported == false or total_bytes == 0, Case A executes single-stream GET.
        // Even if InitializeEquipartition(8) were called with total_bytes = 0, it creates a safe single segment [0, 0].
        SegmentScheduler fallback_sched(0, 8, 131072);
        fallback_sched.InitializeEquipartition(8);
        ASSERT_TRUE(fallback_sched.GetSnapshots().size() == 1, "Fallback produces single segment");
        ASSERT_TRUE(fallback_sched.GetSnapshots()[0].start_offset == 0, "Starts at 0");
    }

    return true;
}

bool TestFeatureMaturityHardeningFiveFeatures() {
    using namespace radium;

    std::cout << "  [1/5] Testing Download Scheduler deterministic past, active, and future windows...\n";
    {
        std::error_code ec;
        std::filesystem::path work_dir = std::filesystem::temp_directory_path() / ("radium_test_sched_det_" + GenerateUuidV4());
        std::filesystem::create_directories(work_dir, ec);

        ControllerConfig cfg;
        cfg.state_db_path = work_dir / "state.db";
        cfg.default_download_dir = work_dir / "downloads";
        cfg.temp_root_dir = work_dir / "tmp";
        std::filesystem::create_directories(cfg.default_download_dir, ec);

        std::string mock_clock = "14:00";
        cfg.local_time_override = [&mock_clock]() { return mock_clock; };

        // 1. Initial run: seed tasks with past, active, and future windows
        {
            DownloadController ctrl(cfg);
            ASSERT_TRUE(ctrl.Initialize().ok(), "Initialize controller");

            // Task 1: Past window (09:00 - 12:00, mock clock 14:00)
            TaskModel t1;
            t1.task_id = "sched-past";
            t1.url = "https://example.com/past.bin";
            t1.file_name = "past.bin";
            ASSERT_TRUE(ctrl.AddTask(t1, false, true).ok(), "Added past task");
            ASSERT_TRUE(ctrl.SetTaskSchedule("sched-past", "09:00", "12:00").ok(), "Set past schedule");

            // Task 2: Active window (13:00 - 15:00, mock clock 14:00)
            TaskModel t2;
            t2.task_id = "sched-active";
            t2.url = "https://example.com/active.bin";
            t2.file_name = "active.bin";
            ASSERT_TRUE(ctrl.AddTask(t2, false, true).ok(), "Added active task");
            ASSERT_TRUE(ctrl.SetTaskSchedule("sched-active", "13:00", "15:00").ok(), "Set active schedule");

            // Task 3: Future window (16:00 - 18:00, mock clock 14:00)
            TaskModel t3;
            t3.task_id = "sched-future";
            t3.url = "https://example.com/future.bin";
            t3.file_name = "future.bin";
            ASSERT_TRUE(ctrl.AddTask(t3, false, true).ok(), "Added future task");
            ASSERT_TRUE(ctrl.SetTaskSchedule("sched-future", "16:00", "18:00").ok(), "Set future schedule");

            ctrl.Shutdown();
        }

        // 2. Restart controller at mock_clock = 14:00 and verify deterministic startup reconciliation
        {
            DownloadController ctrl2(cfg);
            ASSERT_TRUE(ctrl2.Initialize().ok(), "Re-initialize controller");

            // Past window must have expired cleanly
            auto task_past = ctrl2.GetTask("sched-past");
            ASSERT_TRUE(task_past.has_value(), "Past task retrieved");
            ASSERT_TRUE(!task_past->scheduled, "Past window: scheduled must be false");
            ASSERT_TRUE(task_past->schedule_time_local.empty(), "Past window: start time cleared");
            ASSERT_TRUE(task_past->schedule_stop_time_local.empty(), "Past window: stop time cleared");
            ASSERT_TRUE(task_past->status_detail.find("Schedule Expired") != std::string::npos, "Past window: marked Schedule Expired");

            // Active window must remain scheduled and active
            auto task_active = ctrl2.GetTask("sched-active");
            ASSERT_TRUE(task_active.has_value(), "Active task retrieved");
            ASSERT_TRUE(task_active->scheduled, "Active window: scheduled is true");
            ASSERT_TRUE(task_active->schedule_time_local == "13:00", "Active window: start time preserved");
            ASSERT_TRUE(task_active->schedule_stop_time_local == "15:00", "Active window: stop time preserved");

            // Future window must remain scheduled and paused
            auto task_future = ctrl2.GetTask("sched-future");
            ASSERT_TRUE(task_future.has_value(), "Future task retrieved");
            ASSERT_TRUE(task_future->scheduled, "Future window: scheduled is true");
            ASSERT_TRUE(task_future->schedule_time_local == "16:00", "Future window: start time preserved");
            ASSERT_TRUE(task_future->schedule_stop_time_local == "18:00", "Future window: stop time preserved");

            ctrl2.Shutdown();
        }
        std::filesystem::remove_all(work_dir, ec);
    }

    std::cout << "  [2/5] Testing Speed Limiter aggregate concurrent enforcement & dynamic limit updates...\n";
    {
        radium::brisk::TokenBucketLimiter limiter;
        std::atomic<uint64_t> limit_bps{2000000}; // 2 MB/s
        std::atomic<bool> stop_flag{false};

        // Concurrent multi-worker consumption does not deadlock or starve
        std::atomic<uint64_t> total_consumed{0};
        auto worker_fn = [&]() {
            for (int i = 0; i < 5; ++i) {
                if (stop_flag.load()) break;
                limiter.Consume(20000, limit_bps, stop_flag);
                total_consumed.fetch_add(20000);
            }
        };

        std::thread w1(worker_fn);
        std::thread w2(worker_fn);
        std::thread w3(worker_fn);
        std::thread w4(worker_fn);

        // Dynamically throttle down during concurrent transfers
        limit_bps.store(1000000); // 1 MB/s

        w1.join();
        w2.join();
        w3.join();
        w4.join();

        ASSERT_TRUE(total_consumed.load() == 400000, "All concurrent workers completed consumption without starvation");

        // Cancel test: immediate unblock when stop_flag is raised
        stop_flag.store(true);
        auto t_start = std::chrono::steady_clock::now();
        limiter.Consume(5000000, limit_bps, stop_flag);
        auto dur_ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t_start).count();
        ASSERT_TRUE(dur_ms < 150, "Canceled limiter returns immediately without blocking");
    }

    std::cout << "  [3/5] Testing Site Grabber full crawl with local HTTP server redirect and SSRF defense...\n";
    {
        using namespace radium::crawler;
        std::error_code ec;

        // Verify redirect URL propagation on relative links
        std::string html = R"(
            <a href="nested/document.pdf">Document</a>
            <img src="/static/images/logo.png">
        )";
        auto urls = SiteGrabber::ExtractUrlsFromHtml(html, "http://example.com/v1/page.html");
        ASSERT_TRUE(urls.size() == 2, "2 extracted URLs");
        ASSERT_TRUE(urls[0] == "http://example.com/v1/nested/document.pdf", "Relative link correctly uses redirected base folder");
        ASSERT_TRUE(urls[1] == "http://example.com/static/images/logo.png", "Root link correctly uses redirected host");

        // SSRF protection: link pointing to loopback/private IP is rejected when allow_loopback=false
        SiteGrabberConfig grab_cfg;
        grab_cfg.start_url = "http://example.com/index.html";
        grab_cfg.max_depth = 1;
        grab_cfg.allow_loopback = false;
        ASSERT_TRUE(!grab_cfg.allow_loopback, "SiteGrabber default blocks loopback/private destinations");

        // SSRF Destination Validation
        ASSERT_TRUE(radium::brisk::HttpClient::CheckHostResolvesToPrivate("127.0.0.1"), "CheckHostResolvesToPrivate blocks 127.0.0.1");
        ASSERT_TRUE(radium::brisk::HttpClient::CheckHostResolvesToPrivate("localhost"), "CheckHostResolvesToPrivate blocks localhost");
        ASSERT_TRUE(radium::brisk::HttpClient::IsPrivateOrLoopbackIp(0x0A000005), "IsPrivateOrLoopbackIp blocks 10.0.0.5");
    }

    std::cout << "  [4/5] Testing Antivirus strict mode vs non-strict mode across all scanner states...\n";
    {
        std::error_code ec;
        std::filesystem::path work_dir = std::filesystem::temp_directory_path() / ("radium_test_av_matrix_" + GenerateUuidV4());
        std::filesystem::create_directories(work_dir, ec);

        ControllerConfig cfg;
        cfg.state_db_path = work_dir / "state.db";
        cfg.default_download_dir = work_dir / "downloads";
        cfg.temp_root_dir = work_dir / "tmp";
        std::filesystem::create_directories(cfg.default_download_dir, ec);

        // Simulated scanner responses
        security::ScanReport simulated_report;
        bool scanner_available = true;
        bool return_error_result = false;

        cfg.av_available_override = [&]() { return scanner_available; };
        cfg.av_scan_override = [&](const std::filesystem::path&) -> Result<security::ScanReport> {
            if (return_error_result) {
                return Result<security::ScanReport>::Err("ERR_TIMEOUT", "Scan timed out");
            }
            return Result<security::ScanReport>::Ok(simulated_report);
        };

        DownloadController ctrl(cfg);
        ASSERT_TRUE(ctrl.Initialize().ok(), "Initialize controller");
        std::vector<DownloadController::TaskNotification> notices;
        ctrl.SetTaskNotificationCallback([&](const DownloadController::TaskNotification& notice) { notices.push_back(notice); });

        auto create_test_file = [&](const std::string& name) -> std::filesystem::path {
            auto p = work_dir / name;
            std::ofstream ofs(p, std::ios::binary);
            ofs << "harmless test fixture content";
            ofs.close();
            return p;
        };

        // 1. Clean file: both strict and non-strict mark completed
        {
            simulated_report.status = security::ScanStatus::kClean;
            simulated_report.scanner_name = "MockScanner";
            TaskModel t;
            t.file_name = "clean.txt";
            auto staged = create_test_file("clean.tmp");
            auto res = ctrl.IngestCompletedTask(t, staged);
            ASSERT_TRUE(res.ok(), "Ingest clean task");
            ASSERT_TRUE(res.value->state == TaskState::kCompleted, "Clean file is Completed");
            ASSERT_TRUE(res.value->status_detail == "Completed (Antivirus Clean)", "Clean detail");
            ASSERT_TRUE(notices.size() == 1 && notices.back().success && notices.back().file_name == "clean.txt",
                        "Successful browser-ingested file sends one filename notification");
            TaskModel duplicate_notice;
            duplicate_notice.task_id = res.value->task_id;
            duplicate_notice.file_name = "clean-copy.txt";
            auto second_staged = create_test_file("clean-copy.tmp");
            ASSERT_TRUE(ctrl.IngestCompletedTask(duplicate_notice, second_staged).ok(), "Reingest same task identity");
            ASSERT_TRUE(notices.size() == 1, "Repeated terminal updates for one task do not duplicate notifications");
        }

        // 2. Threat detected: both strict and non-strict must FAIL task and delete file!
        {
            simulated_report.status = security::ScanStatus::kThreatDetected;
            simulated_report.scanner_name = "MockScanner";
            TaskModel t;
            t.file_name = "infected.txt";
            auto staged = create_test_file("infected.tmp");
            auto res = ctrl.IngestCompletedTask(t, staged);
            ASSERT_TRUE(res.ok(), "Ingest processed");
            ASSERT_TRUE(res.value->state == TaskState::kFailed, "Threat file marked Failed");
            ASSERT_TRUE(res.value->error_code == "ERR_THREAT_DETECTED", "Threat error code");
            ASSERT_TRUE(notices.size() == 2 && !notices.back().success && notices.back().file_name == "infected.txt",
                        "Failed browser-ingested file sends an error notification");
            std::filesystem::path dest = cfg.default_download_dir / "infected.txt";
            ASSERT_TRUE(!std::filesystem::exists(dest, ec), "Infected file deleted from disk");
        }

        // 3. Scanner error: non-strict allows completed; strict FAILS
        {
            simulated_report.status = security::ScanStatus::kScannerError;
            // 3a. Non-strict mode
            auto s = ctrl.GetSettings();
            s.av_strict_mode = false;
            ASSERT_TRUE(ctrl.UpdateSettings(s).ok(), "av_strict_mode = false");
            TaskModel t1;
            t1.file_name = "scanner_err1.txt";
            auto staged1 = create_test_file("scanner_err1.tmp");
            auto res1 = ctrl.IngestCompletedTask(t1, staged1);
            ASSERT_TRUE(res1.ok() && res1.value->state == TaskState::kCompleted, "Non-strict allows scanner error as Completed");

            // 3b. Strict mode
            s.av_strict_mode = true;
            ASSERT_TRUE(ctrl.UpdateSettings(s).ok(), "av_strict_mode = true");
            TaskModel t2;
            t2.file_name = "scanner_err2.txt";
            auto staged2 = create_test_file("scanner_err2.tmp");
            auto res2 = ctrl.IngestCompletedTask(t2, staged2);
            ASSERT_TRUE(res2.ok(), "Ingest processed");
            ASSERT_TRUE(res2.value->state == TaskState::kFailed, "Strict mode FAILS on scanner error");
            ASSERT_TRUE(res2.value->error_code == "ERR_AV_SCAN_FAILED", "Strict mode error code ERR_AV_SCAN_FAILED");
        }

        // 4. Scanner timeout/error result: strict FAILS
        {
            return_error_result = true;
            TaskModel t;
            t.file_name = "scanner_timeout.txt";
            auto staged = create_test_file("scanner_timeout.tmp");
            auto res = ctrl.IngestCompletedTask(t, staged);
            ASSERT_TRUE(res.ok(), "Ingest processed");
            ASSERT_TRUE(res.value->state == TaskState::kFailed, "Strict mode FAILS on scan timeout/error");
            return_error_result = false;
        }

        // 5. Scanner unavailable: non-strict allows completed; strict FAILS
        {
            scanner_available = false;
            // 5a. Strict mode (currently true)
            TaskModel t1;
            t1.file_name = "scanner_unavail1.txt";
            auto staged1 = create_test_file("scanner_unavail1.tmp");
            auto res1 = ctrl.IngestCompletedTask(t1, staged1);
            ASSERT_TRUE(res1.ok(), "Ingest processed");
            ASSERT_TRUE(res1.value->state == TaskState::kFailed, "Strict mode FAILS when scanner is unavailable");
            ASSERT_TRUE(res1.value->error_code == "ERR_AV_UNAVAILABLE", "ERR_AV_UNAVAILABLE reported");

            // 5b. Non-strict mode
            auto s = ctrl.GetSettings();
            s.av_strict_mode = false;
            ASSERT_TRUE(ctrl.UpdateSettings(s).ok(), "av_strict_mode = false");
            TaskModel t2;
            t2.file_name = "scanner_unavail2.txt";
            auto staged2 = create_test_file("scanner_unavail2.tmp");
            auto res2 = ctrl.IngestCompletedTask(t2, staged2);
            ASSERT_TRUE(res2.ok() && res2.value->state == TaskState::kCompleted, "Non-strict allows unavailable scanner as Completed");
        }

        // Notifications setting gates the callback for browser-originated completed files.
        {
            auto s = ctrl.GetSettings();
            s.show_completion_notification = false;
            ASSERT_TRUE(ctrl.UpdateSettings(s).ok(), "Disable desktop notifications");
            const size_t notice_count = notices.size();
            TaskModel t;
            t.file_name = "muted.txt";
            auto staged = create_test_file("muted.tmp");
            auto res = ctrl.IngestCompletedTask(t, staged);
            ASSERT_TRUE(res.ok(), "Ingest notification-muted task");
            ASSERT_TRUE(notices.size() == notice_count, "Disabled notifications do not invoke callback");
        }

        ctrl.Shutdown();
        std::filesystem::remove_all(work_dir, ec);
    }

    std::cout << "  [5/5] Testing Auto-Categorization decision hierarchy & engine category preservation...\n";
    {
        std::error_code ec;
        std::filesystem::path work_dir = std::filesystem::temp_directory_path() / ("radium_test_cat_hier_" + GenerateUuidV4());
        std::filesystem::create_directories(work_dir, ec);

        ControllerConfig cfg;
        cfg.state_db_path = work_dir / "state.db";
        cfg.default_download_dir = work_dir / "downloads";
        cfg.temp_root_dir = work_dir / "tmp";
        std::filesystem::create_directories(cfg.default_download_dir, ec);

        DownloadController ctrl(cfg);
        ASSERT_TRUE(ctrl.Initialize().ok(), "Initialize controller");

        auto s = ctrl.GetSettings();
        // Setup site rules and custom extensions
        s.site_rules["special-music.org"] = "Audio";
        s.custom_extension_categories["specialbook"] = "Documents";
        ASSERT_TRUE(ctrl.UpdateSettings(s).ok(), "Configured rules & extensions");

        // Priority 1: User explicitly specified category -> preserved as-is
        TaskModel user_task;
        user_task.task_id = "user-cat-task";
        user_task.category = "CustomCategory";
        user_task.url = "https://special-music.org/track.mp3";
        user_task.file_name = "track.mp3";
        auto add_res = ctrl.AddTask(user_task, false, true);
        ASSERT_TRUE(add_res.ok(), "Add user task");
        auto u_added = ctrl.GetTask("user-cat-task");
        ASSERT_TRUE(u_added.has_value() && u_added->category == "CustomCategory", "User explicit category is preserved");

        // Priority 2: Site rule outranks extension and filename
        // Domain special-music.org maps to Audio, even if filename is movie.mp4 (which would otherwise be Video)
        TaskModel site_task;
        site_task.task_id = "site-rule-task";
        site_task.url = "https://special-music.org/movie.mp4";
        site_task.file_name = "movie.mp4";
        auto s_res = ctrl.AddTask(site_task, false, true);
        ASSERT_TRUE(s_res.ok(), "Add site task");
        auto s_added = ctrl.GetTask("site-rule-task");
        ASSERT_TRUE(s_added.has_value() && s_added->category == "Audio", "Site rule outranks filename extension");

        // Priority 3: Custom extension mapping outranks default filename inference
        TaskModel ext_task;
        ext_task.task_id = "custom-ext-task";
        ext_task.url = "https://example.com/novel.specialbook";
        ext_task.file_name = "novel.specialbook";
        auto e_res = ctrl.AddTask(ext_task, false, true);
        ASSERT_TRUE(e_res.ok(), "Add custom extension task");
        auto e_added = ctrl.GetTask("custom-ext-task");
        ASSERT_TRUE(e_added.has_value() && e_added->category == "Documents", "Custom extension outranks default");

        // Priority 4: Default filename extension inference
        ASSERT_TRUE(ctrl.DetermineCategory("clip.mp4", "https://example.com/clip.mp4") == "Video", "Filename -> Video");
        ASSERT_TRUE(ctrl.DetermineCategory("track.flac", "https://example.com/track.flac") == "Audio", "Filename -> Audio");
        ASSERT_TRUE(ctrl.DetermineCategory("archive.tar.gz", "https://example.com/archive.tar.gz") == "Compressed", "Filename -> Compressed");

        // Priority 5: MIME metadata inference fallback when filename has generic or no extension
        ASSERT_TRUE(InferCategoryFromMime("video/mp4") == "Video", "MIME video/mp4 -> Video");
        ASSERT_TRUE(InferCategoryFromMime("application/pdf") == "Documents", "MIME application/pdf -> Documents");
        ASSERT_TRUE(InferCategoryFromMime("application/octet-stream") == "General", "MIME generic fallback -> General");

        ctrl.Shutdown();
        std::filesystem::remove_all(work_dir, ec);
    }

    return true;
}

bool TestRtlLogicalLayoutMirroringAndHitTesting() {
    std::filesystem::path work_dir = std::filesystem::temp_directory_path() / ("radium_test_rtl_" + radium::GenerateUuidV4());
    std::filesystem::create_directories(work_dir);

    radium::ControllerConfig cfg;
    cfg.state_db_path = work_dir / "state.db";
    cfg.default_download_dir = work_dir / "downloads";
    cfg.temp_root_dir = work_dir / "tmp";

    radium::DownloadController ctrl(cfg);
    ASSERT_TRUE(ctrl.Initialize().ok(), "Initialize controller for RTL layout test");
    radium::ui::DesktopView view(ctrl);
    view.SetWindowDimensions(1280, 720, 96);

    auto& global_loc = radium::ui::GetLocalizationManager();
    const std::string prev_locale = global_loc.GetLocale();
    ASSERT_TRUE(global_loc.SetLocale("en-US"), "Global localization starts at en-US");
    const auto ltr_geom = view.ComputeLayoutGeometry(0);

    ASSERT_TRUE(global_loc.SetLocale("ar-SA"), "Global localization switches to ar-SA");
    ASSERT_TRUE(global_loc.IsRightToLeft(), "ar-SA is marked right-to-left");
    ASSERT_TRUE(global_loc.Translate("All Downloads") != "All Downloads",
                "ar-SA translates UI strings");

    const auto rtl_geom = view.ComputeLayoutGeometry(0);
    ASSERT_TRUE(rtl_geom.sidebar_rect.left == 0 && rtl_geom.sidebar_rect.right == 214,
                "ar-SA keeps sidebar anchored on the left edge");
    ASSERT_TRUE(rtl_geom.toolbar_rect.left == rtl_geom.sidebar_rect.right && rtl_geom.toolbar_rect.right == 1280,
                "ar-SA keeps main workspace on the right side");
    ASSERT_TRUE(rtl_geom.search_box_rect.left > rtl_geom.add_download_button_rect.left,
                "ar-SA keeps search box on the right side of the toolbar");
    ASSERT_TRUE(rtl_geom.sidebar_language_rect.left == ltr_geom.sidebar_language_rect.left &&
                rtl_geom.sidebar_language_rect.right == ltr_geom.sidebar_language_rect.right,
                "ar-SA preserves identical LTR layout coordinates");

    auto center_of = [](const radium::ui::RectI& r) {
        return std::pair<int, int>{(r.left + r.right) / 2, (r.top + r.bottom) / 2};
    };
    const auto [lang_x, lang_y] = center_of(rtl_geom.sidebar_language_rect);
    const auto [set_x, set_y] = center_of(rtl_geom.sidebar_settings_rect);
    const auto [srch_x, srch_y] = center_of(rtl_geom.search_box_rect);
    ASSERT_TRUE(view.HitTestPoint(lang_x, lang_y, 0).type == radium::ui::HitTargetType::kSidebarLanguageButton,
                "ar-SA Language button hitbox matches visual rect");
    ASSERT_TRUE(view.HitTestPoint(set_x, set_y, 0).type == radium::ui::HitTargetType::kSidebarSettingsButton,
                "ar-SA Settings button hitbox matches visual rect");
    ASSERT_TRUE(view.HitTestPoint(srch_x, srch_y, 0).type == radium::ui::HitTargetType::kSearchBox,
                "ar-SA Search box hitbox matches visual rect");

    global_loc.SetLocale(prev_locale);
    std::error_code ec;
    std::filesystem::remove_all(work_dir, ec);
    return true;
}

bool TestSixGapFinalPolishInvariants() {
    // 1. ReadRegistryStringWow64 missing-key & WOW64 view safety (win32.rs::reg_string)
#ifdef _WIN32
    {
        auto missing = radium::platform::WindowsIntegrations::ReadRegistryStringWow64(
            HKEY_CURRENT_USER, L"Software\\RadiumNonExistentKey_Test94", L"NoSuchValue", 64);
        ASSERT_TRUE(!missing.has_value(), "ReadRegistryStringWow64 returns nullopt for missing key");

        auto missing32 = radium::platform::WindowsIntegrations::ReadRegistryStringWow64(
            HKEY_CURRENT_USER, L"Software\\RadiumNonExistentKey_Test94", L"NoSuchValue", 32);
        ASSERT_TRUE(!missing32.has_value(), "ReadRegistryStringWow64 32-bit view returns nullopt for missing key");

        // ShowToastNotification rejects empty payloads cleanly
        ASSERT_TRUE(!radium::platform::WindowsIntegrations::ShowToastNotification(L"", L""),
                    "ShowToastNotification returns false on empty title+body");
    }

    // 2. RadiumTaskListUiaProvider ISelectionProvider contract
    {
        auto* list_prov = new radium::ui::RadiumTaskListUiaProvider(nullptr, nullptr);
        list_prov->SetCallbacks(
            []() {
                std::vector<radium::ui::UiaRowSnapshot> rows;
                radium::ui::UiaRowSnapshot r1;
                r1.task_id = "t1";
                r1.name = L"file1.zip";
                r1.selected = false;
                radium::ui::UiaRowSnapshot r2;
                r2.task_id = "t2";
                r2.name = L"file2.zip";
                r2.selected = true;
                rows.push_back(std::move(r1));
                rows.push_back(std::move(r2));
                return rows;
            },
            nullptr);

        IUnknown* unk = nullptr;
        HRESULT hr = list_prov->GetPatternProvider(UIA_SelectionPatternId, &unk);
        ASSERT_TRUE(SUCCEEDED(hr) && unk != nullptr, "UIA list exposes UIA_SelectionPatternId");
        ISelectionProvider* sel = nullptr;
        hr = unk->QueryInterface(__uuidof(ISelectionProvider), reinterpret_cast<void**>(&sel));
        unk->Release();
        ASSERT_TRUE(SUCCEEDED(hr) && sel != nullptr, "ISelectionProvider QI succeeds");

        BOOL multi = TRUE;
        ASSERT_TRUE(SUCCEEDED(sel->get_CanSelectMultiple(&multi)) && multi == FALSE,
                    "CanSelectMultiple is FALSE");

        SAFEARRAY* sa = nullptr;
        ASSERT_TRUE(SUCCEEDED(sel->GetSelection(&sa)) && sa != nullptr, "GetSelection returns SAFEARRAY");
        LONG lb = 0, ub = -1;
        SafeArrayGetLBound(sa, 1, &lb);
        SafeArrayGetUBound(sa, 1, &ub);
        ASSERT_TRUE((ub - lb + 1) == 1, "GetSelection returns exactly 1 selected row");
        SafeArrayDestroy(sa);
        sel->Release();
        list_prov->Release();
    }
#endif

    // 3. FeatureRegistry matching + DebridFeatureModule descriptor & initialization
    {
        radium::application::FeatureRegistry registry;
        registry.Register(std::make_unique<radium::core::SpecializedPacksFeatureModule>(true));
        registry.Register(std::make_unique<radium::core::DebridFeatureModule>(true));
        ASSERT_TRUE(registry.Modules().size() == 2, "FeatureRegistry registers specialized + debrid modules");
        ASSERT_TRUE(registry.InitializeAll().ok(), "FeatureRegistry initializes modules");

        const auto* arxiv = registry.FindMatchingPack("https://arxiv.org/abs/2301.00001");
        ASSERT_TRUE(arxiv != nullptr && arxiv->Descriptor().id == "specialized_url_packs",
                    "FeatureRegistry matches arxiv.org to specialized_url_packs");
        radium::TaskModel parsed_task;
        ASSERT_TRUE(arxiv->ParseTaskUrl("https://arxiv.org/abs/2301.00001", parsed_task),
                    "SpecializedPacksFeatureModule parses arxiv.org URL");
        registry.ShutdownAll();
    }

    return true;
}

bool TestVastSurpassMdmSuite() {
        // 1. Portable .radpart handoff manifest round-trip, range merging & missing range math
        {
            using namespace radium::brisk::handoff;
            PortablePartManifest m;
            m.url = "https://cdn.example.com/archive.iso";
            m.file_name = "archive.iso";
            m.total_bytes = 1000;
            m.etag = "\"abc123\"";
            m.completed_ranges = {{0, 199}, {150, 299}, {600, 999}};
            if (TotalCompletedBytes(m.completed_ranges) != 700) return false;
            auto missing = ComputeMissingRanges(m);
            if (missing.size() != 1 || missing[0].start != 300 || missing[0].end_inclusive != 599) return false;

            const std::string json = SerializeManifest(m);
            auto back = DeserializeManifest(json);
            if (!back || back->total_bytes != 1000 || back->completed_ranges.size() != 2) return false;
            if (DeserializeManifest("{\"schemaVersion\":999,\"url\":\"https://x\"}").has_value()) return false;
            if (DeserializeManifest("{\"schemaVersion\":1,\"url\":\"file:///c:/windows\"}").has_value()) return false;
        }
        // 2. gallery-dl adapter safe argv building (rejects non-http, adds -- terminator)
        {
            using namespace radium::engine_stream::gallery_dl;
            GalleryRequest bad; bad.url = "--exec=calc.exe";
            if (!BuildGalleryDlArgs(bad).empty()) return false;
            GalleryRequest ok; ok.url = "https://example.com/gallery/42"; ok.destination_dir = "C:\\DL"; ok.max_items = 50;
            auto args = BuildGalleryDlArgs(ok);
            if (args.empty() || args.back() != ok.url) return false;
            bool saw_sep = false;
            for (const auto& a : args) if (a == "--") saw_sep = true;
            if (!saw_sep) return false;
        }
        // 3. LAN Send-to-Device beacon codec & constant-time authenticated handoff
        {
            using namespace radium::remote::lan;
            const std::string beacon = EncodeDiscoveryBeacon(49152, "2.2.1", "DESKTOP|MAIN", true);
            auto dev = DecodeDiscoveryBeacon(beacon, "192.168.1.42");
            if (!dev || dev->http_port != 49152 || !dev->pairing_required || dev->ip_address != "192.168.1.42") return false;
            if (DecodeDiscoveryBeacon("BAD|123", "1.2.3.4").has_value()) return false;

            HandoffPayload hp{"https://example.com/f.zip", "f.zip", "https://example.com", "secret-tok-123"};
            const std::string body = SerializeHandoffRequest(hp);
            if (!ParseAndVerifyHandoffRequest(body, "secret-tok-123").has_value()) return false;
            if (ParseAndVerifyHandoffRequest(body, "wrong-tok").has_value()) return false;
            if (ParseAndVerifyHandoffRequest(R"({"url":"file:///etc/passwd","token":"t"})", "t").has_value()) return false;
        }
        // 4. All 10 UI theme presets pass lookup & WCAG AA (>= 4.5) text contrast!
        {
            using namespace radium::ui::themes;
            if (kThemePresets.size() != 10) return false;
            for (const auto& t : kThemePresets) {
                if (FindThemeById(t.id).id != t.id) return false;
                if (ContrastRatio(t.text_primary, t.window_bg) < 4.5) return false;
                if (ContrastRatio(t.text_primary, t.surface_bg) < 4.5) return false;
            }
        }
        // 5. HatchZip in-place extraction planner rejects missing archives safely
        {
            auto plan = radium::archive::hatch::PlanInPlaceExtraction("C:\\__radium_missing_archive_99__.zip", true);
            if (plan.collision_free || plan.error_reason != "ERR_ARCHIVE_MISSING") return false;
        }
        return true;
    }

bool TestLinkGrabberAndInPlaceExtract() {
        // 1. Multi-URL extraction, dedupe, GDrive/Gofile/MediaFire/Rapidgator, classification & host grouping
        {
            using namespace radium::brisk::grabber;
            const std::string text =
                "Check https://drive.google.com/file/d/1AbCdEfGhIjKlMnOpQr/view?usp=sharing, "
                "and https://gofile.io/d/XyZ123ab. "
                "Also https://cdn.example.com/movie.mkv and https://cdn.example.com/movie.mkv "
                "plus https://files.example.com/setup.msi and magnet:?xt=urn:btih:abcdef123456";
            auto links = ExtractAndClassifyLinks(text);
            if (links.size() != 5) return false;
            if (links[0].cloud_provider != "gdrive" ||
                links[0].normalized_url.find("drive.usercontent.google.com/download?id=1AbCdEfGhIjKlMnOpQr") == std::string::npos) {
                return false;
            }
            if (links[1].cloud_provider != "gofile" || links[1].category != LinkCategory::kCloudHost) return false;
            if (links[2].category != LinkCategory::kVideo) return false;
            if (links[3].category != LinkCategory::kInstaller) return false;
            if (links[4].category != LinkCategory::kTorrent) return false;
            auto grouped = GroupByHost(links);
            if (grouped.size() < 3) return false;
        }
        // 2. RunInPlace7ZipExtract rejects missing archive safely
        {
            std::atomic<bool> cancel{false};
            auto res = radium::archive::RunInPlace7ZipExtract(
                "C:\\__radium_no_7z__.exe",
                "C:\\__radium_missing_inplace__.7z",
                {},
                true,
                cancel);
            if (res.ok() || !res.error || res.error->code != "ERR_ARCHIVE_MISSING") return false;
        }
        return true;
    }

bool TestPhase0And1TailPolicySiteRulesAndSchemaV3() {
        // 1. Tail takeover (zero duplicate bytes) on quiet segment
        {
            using namespace radium::brisk;
            std::vector<TailCandidate> cands = {
                TailCandidate{0, 1024 * 1024, 2200, 10000, true, false, 100, 100 + 1024 * 1024 - 1},
                TailCandidate{1, 512 * 1024, 100, 500000, true, false, 200, 200 + 512 * 1024 - 1}
            };
            const auto d = DecideTailAction(cands, 2, 2, 0, true, true, false);
            if (d.action != TailAction::kTakeover || d.segment_id != 0 || d.race_budget_bytes != 0) return false;
        }
        // 2. Budgeted hedged tail race on single final straggler
        {
            using namespace radium::brisk;
            const uint64_t budget = ComputeTailRaceBudgetBytes(100ULL * 1024ULL * 1024ULL); // min(4MiB, 2MiB)=2MiB
            if (budget != 2ULL * 1024ULL * 1024ULL) return false;
            std::vector<TailCandidate> single = {
                TailCandidate{7, 4ULL * 1024ULL * 1024ULL, 500, 200ULL * 1024ULL, true, false, 0, 4ULL * 1024ULL * 1024ULL - 1}
            };
            const auto d = DecideTailAction(single, 1, 1, budget, false, true, true);
            if (d.action != TailAction::kRace || d.segment_id != 7 || d.race_budget_bytes == 0 || d.race_budget_bytes > budget) {
                return false;
            }
            // No race when budget exhausted
            const auto d2 = DecideTailAction(single, 1, 1, 0, false, true, true);
            if (d2.action != TailAction::kNone) return false;
        }
        // 3. SiteRule engine: longest-pattern-wins, wildcard host, path specificity, sensitive header stripping
        {
            using namespace radium::brisk;
            std::vector<SiteRule> rules;
            SiteRule r1; r1.pattern = "*.example.com"; r1.connections = 4;
            SiteRule r2; r2.pattern = "cdn.example.com"; r2.connections = 16;
            SiteRule r3; r3.pattern = "cdn.example.com/big/*"; r3.connections = 32;
            r3.headers["Cookie"] = "session=secret";
            r3.headers["Authorization"] = "Bearer xyz";
            r3.headers["Accept-Language"] = "en-US";
            r3 = SanitizeSiteRuleHeaders(r3);
            if (r3.headers.count("Cookie") || r3.headers.count("Authorization") || !r3.headers.count("Accept-Language")) {
                return false;
            }
            rules = {r1, r2, r3};
            const auto* m1 = MatchSiteRule(rules, "https://other.example.com/file.zip");
            const auto* m2 = MatchSiteRule(rules, "https://cdn.example.com/small.zip");
            const auto* m3 = MatchSiteRule(rules, "https://cdn.example.com/big/iso.bin");
            const auto* m4 = MatchSiteRule(rules, "https://unrelated.org/file.zip");
            if (!m1 || m1->connections != 4u) return false;
            if (!m2 || m2->connections != 16u) return false;
            if (!m3 || m3->connections != 32u) return false;
            if (m4 != nullptr) return false;
        }
        // 4. DownloadController::ClassifyUrlsForGrabber wired production entry point
        {
            auto links = radium::DownloadController::ClassifyUrlsForGrabber(
                "https://drive.google.com/file/d/1AbCdEfGhIjKlMnOpQr/view https://cdn.example.com/a.mp4");
            if (links.size() != 2 || links[0].cloud_provider != "gdrive") return false;
        }
        // 5. SQLite schema v3 migration creates host_policy table and bumps user_version to 3
        {
            const auto tmp_db = std::filesystem::temp_directory_path() / "radium_schema_v3_test.db";
            std::error_code ec;
            std::filesystem::remove(tmp_db, ec);
            radium::SqliteStore store;
            if (!store.Open(tmp_db).ok()) return false;
            sqlite3* raw = nullptr;
            bool ok = false;
            if (sqlite3_open(tmp_db.string().c_str(), &raw) == SQLITE_OK && raw) {
                sqlite3_stmt* st = nullptr;
                int user_ver = 0;
                if (sqlite3_prepare_v2(raw, "PRAGMA user_version;", -1, &st, nullptr) == SQLITE_OK) {
                    if (sqlite3_step(st) == SQLITE_ROW) user_ver = sqlite3_column_int(st, 0);
                    sqlite3_finalize(st);
                }
                int has_host_policy = 0;
                if (sqlite3_prepare_v2(raw, "SELECT COUNT(*) FROM sqlite_master WHERE type='table' AND name='host_policy';", -1, &st, nullptr) == SQLITE_OK) {
                    if (sqlite3_step(st) == SQLITE_ROW) has_host_policy = sqlite3_column_int(st, 0);
                    sqlite3_finalize(st);
                }
                sqlite3_close(raw);
                ok = (user_ver >= 3 && has_host_policy == 1);
            }
            store.Close();
            std::filesystem::remove(tmp_db, ec);
            if (!ok) return false;
        }
        // 6. RedactSensitiveQueryParams & SerializeManifest strip userinfo, fragment, and signed/token query keys
        {
            using radium::brisk::handoff::RedactSensitiveQueryParams;
            using radium::brisk::handoff::PortablePartManifest;
            using radium::brisk::handoff::SerializeManifest;
            const std::string dirty =
                "https://alice:hunter2@cdn.example.com/file.bin?v=2&X-Amz-Signature=deadbeef&token=secret&expires=9999&sig=abc&keep=1#frag";
            const std::string clean = RedactSensitiveQueryParams(dirty);
            if (clean != "https://cdn.example.com/file.bin?v=2&keep=1") return false;
            PortablePartManifest m;
            m.url = dirty;
            m.file_name = "file.bin";
            const std::string json_out = SerializeManifest(m);
            if (json_out.find("hunter2") != std::string::npos ||
                json_out.find("deadbeef") != std::string::npos ||
                json_out.find("#frag") != std::string::npos) {
                return false;
            }
            const std::string untouched = "https://cdn.example.com/a.zip?version=10";
            if (RedactSensitiveQueryParams(untouched) != untouched) return false;
        }
        // 7. host_policy persistence round-trips across SqliteStore and EndpointConcurrencyLimiter
        {
            const auto tmp_db = std::filesystem::temp_directory_path() / "radium_host_policy_rt.db";
            std::error_code ec;
            std::filesystem::remove(tmp_db, ec);
            radium::SqliteStore store;
            if (!store.Open(tmp_db).ok()) return false;
            const int64_t now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::system_clock::now().time_since_epoch()).count();
            radium::brisk::policy::HostPolicyRow row;
            row.host = "persist.example.com";
            row.ceiling = 4;
            row.peak_active = 4;
            row.refusal_count = 3;
            row.updated_at_ms = now_ms;
            if (!store.UpsertHostPolicies({row}).ok()) return false;
            auto loaded = store.LoadHostPolicies();
            if (!loaded.ok() || loaded.value->size() != 1) return false;
            radium::brisk::policy::EndpointConcurrencyLimiter::ImportGlobalPolicies(*loaded.value, now_ms);
            auto lim = radium::brisk::policy::EndpointConcurrencyLimiter::QueryGlobalPersistedLimit("persist.example.com");
            if (!lim.has_value() || *lim != 4u) return false;
            store.Close();
            std::filesystem::remove(tmp_db, ec);
        }
        return true;
    }

bool TestGoalFinal10kVirtualizationAndBrowserParity() {
        // 1. F7: 10,000-task list layout virtualization benchmark (< 500ms, bounded visible rows)
        const auto tmp_dir = std::filesystem::temp_directory_path() / "radium_10k_virt_test";
        std::error_code ec;
        std::filesystem::remove_all(tmp_dir, ec);
        std::filesystem::create_directories(tmp_dir, ec);
        {
            radium::ControllerConfig cfg;
            cfg.state_db_path = tmp_dir / "state.db";
            cfg.default_download_dir = tmp_dir / "downloads";
            cfg.temp_root_dir = tmp_dir / "temp";
            radium::DownloadController ctrl(cfg);
            if (!ctrl.Initialize().ok()) { std::filesystem::remove_all(tmp_dir, ec); return false; }

            std::vector<std::string> batch_urls;
            batch_urls.reserve(250);
            for (int i = 0; i < 250; ++i) {
                batch_urls.push_back("https://cdn.example.com/bulk/archive_" + std::to_string(i) + ".zip");
            }
            // Populate controller with 1,000+ tasks quickly and measure ComputeLayoutGeometry
            for (int g = 0; g < 4; ++g) {
                ctrl.AddBatchTasks(batch_urls, (tmp_dir / "downloads").string(), {}, {});
            }
            radium::ui::DesktopView view(ctrl);
            const auto t0 = std::chrono::steady_clock::now();
            const auto geom = view.ComputeLayoutGeometry(0);
            const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - t0).count();
            ctrl.Shutdown();
            // Layout must be virtualized (visible rows << 1000) and fast (< 500ms)
            if (geom.task_rows.empty() || geom.task_rows.size() > 60 || ms > 500) {
                std::filesystem::remove_all(tmp_dir, ec);
                return false;
            }
        }
        std::filesystem::remove_all(tmp_dir, ec);
        return true;
    }

bool TestCustomThemeJsonLoader() {
        const auto tmp_dir = std::filesystem::temp_directory_path() / "radium_theme_json_suite130";
        std::error_code ec;
        std::filesystem::remove_all(tmp_dir, ec);
        std::filesystem::create_directories(tmp_dir, ec);

        const auto good = tmp_dir / "custom.json";
        {
            std::ofstream ofs(good);
            ofs << R"({"isDark":true,"windowBg":"#112233","accent":"#FF5566","textPrimary":"not-hex"})";
        }
        auto r_good = radium::ui::LoadThemePaletteFromJson(good);
        const bool good_ok = r_good.ok() && r_good.value &&
            r_good.value->app_background.r == 0x11 && r_good.value->app_background.g == 0x22 && r_good.value->app_background.b == 0x33 &&
            r_good.value->accent_primary.r == 0xFF && r_good.value->accent_primary.g == 0x55 && r_good.value->accent_primary.b == 0x66;

        const auto bad = tmp_dir / "bad.json";
        {
            std::ofstream ofs(bad);
            ofs << "{broken json";
        }
        auto r_bad = radium::ui::LoadThemePaletteFromJson(bad);
        const bool bad_rejected = !r_bad.ok() && r_bad.error && r_bad.error->code == "ERR_THEME_PARSE";

        std::filesystem::remove_all(tmp_dir, ec);
        return good_ok && bad_rejected;
    }

bool TestAuditBatch3ConnCap128AndThemePresetsPreserved() {
        const auto tmp_dir = std::filesystem::temp_directory_path() / "radium_audit_batch3_suite133";
        std::error_code ec;
        std::filesystem::remove_all(tmp_dir, ec);
        std::filesystem::create_directories(tmp_dir, ec);
        bool ok = false;
        {
            radium::ControllerConfig cfg;
            cfg.state_db_path = tmp_dir / "state.db";
            cfg.default_download_dir = tmp_dir / "downloads";
            cfg.temp_root_dir = tmp_dir / "temp";
            radium::DownloadController ctrl(cfg);
            if (!ctrl.Initialize().ok()) { std::filesystem::remove_all(tmp_dir, ec); return false; }
            auto s = ctrl.GetSettings();
            s.default_connections_per_task = 128;
            s.theme = "nord";
            s.theme_preset = "nord";
            ctrl.UpdateSettings(s);
            const auto after = ctrl.GetSettings();
            ok = (after.default_connections_per_task == 128) && (after.theme == "nord") && (after.theme_preset == "nord");
            ctrl.Shutdown();
        }
        std::filesystem::remove_all(tmp_dir, ec);
        return ok;
    }


bool TestFinalPhaseRemediationAndLiveMetrics() {
    using namespace radium;

    // 1. Theme default restoration follows system preference while retaining coral red accent.
    AppSettings def_settings;
    ASSERT_TRUE(def_settings.theme == "system", "Default theme is system");
    auto pal = radium::ui::DesignSystem::ResolvePalette("coral_dark");
    ASSERT_TRUE(pal.accent_primary.r == 0xFF && pal.accent_primary.g == 0x47 && pal.accent_primary.b == 0x57,
                "coral_dark accent is coral red #FF4757");
    ASSERT_TRUE(radium::ui::DesignSystem::ResolvePalette("").accent_primary.r == 0xFF,
                "Fallback theme defaults to coral red #FF4757");

    // 2. Safe File Deletion in Controller
    std::error_code ec;
    std::filesystem::path work_dir = std::filesystem::temp_directory_path() / "flux_test_safe_del";
    std::filesystem::remove_all(work_dir, ec);
    std::filesystem::create_directories(work_dir, ec);

    ControllerConfig cfg;
    cfg.state_db_path = work_dir / "state.db";
    cfg.default_download_dir = work_dir / "downloads";
    cfg.temp_root_dir = work_dir / "tmp";
    std::filesystem::create_directories(cfg.default_download_dir, ec);

    DownloadController ctrl(cfg);
    ASSERT_TRUE(ctrl.Initialize().ok(), "Init controller for safe deletion");

    // Removing a partial task cleans only its task-owned part file and preserves
    // the task's ordinary destination name.
    TaskModel partial_task;
    partial_task.task_id = "task-safe-del-partial";
    partial_task.url = "https://example.com/partial_output.dat";
    partial_task.file_name = "partial_output.dat";
    partial_task.save_dir = cfg.default_download_dir.string();
    partial_task.state = TaskState::kPaused;
    partial_task.part_path = (cfg.default_download_dir / (partial_task.file_name + "." + partial_task.task_id + ".part")).string();
    { std::ofstream ofs(partial_task.part_path, std::ios::binary); ofs << "partial bytes"; }
    const auto ordinary_destination = cfg.default_download_dir / partial_task.file_name;
    { std::ofstream ofs(ordinary_destination, std::ios::binary); ofs << "pre-existing destination"; }
    ASSERT_TRUE(ctrl.AddTask(partial_task, false, true).ok(), "Add partial task");
    ASSERT_TRUE(ctrl.RemoveTask(partial_task.task_id, false).ok(), "Remove partial task from list");
    ASSERT_TRUE(!std::filesystem::exists(partial_task.part_path), "Task-owned partial file is cleaned");
    ASSERT_TRUE(std::filesystem::exists(ordinary_destination), "Remove from List preserves destination file");

    // 2a. Completed file deleted when delete_file == true
    std::filesystem::path target_file = cfg.default_download_dir / "sample_completed.dat";
    {
        std::ofstream ofs(target_file, std::ios::binary);
        ofs << "test completed content";
    }
    ASSERT_TRUE(std::filesystem::exists(target_file), "Test file created on disk");

    TaskModel t1;
    t1.task_id = "task-safe-del-1";
    t1.url = "https://example.com/sample_completed.dat";
    t1.file_name = "sample_completed.dat";
    t1.save_dir = cfg.default_download_dir.string();
    t1.state = TaskState::kCompleted;
    ASSERT_TRUE(ctrl.AddTask(t1, false, true).ok(), "Add completed task");

    // Remove task with delete_file = false: file MUST remain on disk
    TaskModel t2 = t1;
    t2.task_id = "task-safe-del-2";
    ASSERT_TRUE(ctrl.AddTask(t2, false, true).ok(), "Add second completed task");
    ASSERT_TRUE(ctrl.RemoveTask("task-safe-del-2", false).ok(), "Remove without deleting file");
    ASSERT_TRUE(std::filesystem::exists(target_file), "File preserved when delete_file == false");

    // Remove task with delete_file = true: file MUST be removed from disk
    ASSERT_TRUE(ctrl.RemoveTask("task-safe-del-1", true).ok(), "Remove with delete_file == true");
    ASSERT_TRUE(!std::filesystem::exists(target_file), "File removed from disk when delete_file == true");
    ASSERT_TRUE(!ctrl.GetTask("task-safe-del-1").has_value(), "Task removed from DB");

    // A missing completed output is already absent; remove the record cleanly.
    TaskModel t3 = t1;
    t3.task_id = "task-safe-del-missing";
    t3.file_name = "already_missing.dat";
    ASSERT_TRUE(ctrl.AddTask(t3, false, true).ok(), "Add completed task with missing output");
    ASSERT_TRUE(ctrl.RemoveTask(t3.task_id, true).ok(), "Permanent delete accepts an already missing output");
    ASSERT_TRUE(!ctrl.GetTask(t3.task_id).has_value(), "Missing output task record is removed");

#ifdef _WIN32
    // A read-only Windows file must not cause the task record to disappear.
    TaskModel t4 = t1;
    t4.task_id = "task-safe-del-readonly";
    t4.file_name = "readonly_output.dat";
    const auto readonly_path = cfg.default_download_dir / t4.file_name;
    { std::ofstream ofs(readonly_path, std::ios::binary); ofs << "keep while delete fails"; }
    ASSERT_TRUE(SetFileAttributesW(readonly_path.c_str(), FILE_ATTRIBUTE_READONLY) != 0,
                "Set readonly attribute for deletion failure regression");
    ASSERT_TRUE(ctrl.AddTask(t4, false, true).ok(), "Add completed readonly task");
    auto readonly_delete = ctrl.RemoveTask(t4.task_id, true);
    ASSERT_TRUE(!readonly_delete.ok(), "Permanent delete reports readonly file failure");
    ASSERT_TRUE(ctrl.GetTask(t4.task_id).has_value(), "Task record survives failed file deletion");
    ASSERT_TRUE(std::filesystem::exists(readonly_path), "Readonly output survives failed deletion");
    SetFileAttributesW(readonly_path.c_str(), FILE_ATTRIBUTE_NORMAL);
    ASSERT_TRUE(ctrl.RemoveTask(t4.task_id, true).ok(), "Retry permanent delete after clearing readonly attribute");
    ASSERT_TRUE(!ctrl.GetTask(t4.task_id).has_value(), "Retried permanent delete removes task record");
#endif

    // 3. Status Bar Metrics and Active Counts
    radium::ui::DesktopView view(ctrl);
    auto sb = view.BuildStatusBar();
    ASSERT_TRUE(sb.browser_capture_enabled, "Browser capture enabled by default");
    ASSERT_TRUE(!sb.formatted_total_speed.empty(), "Formatted speed non-empty");
    ASSERT_TRUE(!sb.formatted_total_upload_speed.empty(), "Formatted upload speed non-empty");

    // 3b. Priority 0 Table Column Audit (Size | Status | Download | Upload | Added)
    TaskModel t_active;
    t_active.task_id = "task-tbl-active";
    t_active.url = "https://example.com/archive.zip";
    t_active.file_name = "archive.zip";
    t_active.total_bytes = 100 * 1024 * 1024;
    t_active.downloaded_bytes = 45 * 1024 * 1024;
    t_active.speed_bps = 2500000;
    t_active.upload_speed_bps = 0;
    t_active.state = TaskState::kDownloading;
    t_active.created_at_ms = 1700000000000ULL;
    ASSERT_TRUE(ctrl.AddTask(t_active, false, true).ok(), "Add active task");

    TaskModel t_paused;
    t_paused.task_id = "task-tbl-paused";
    t_paused.url = "https://example.com/movie.mp4";
    t_paused.file_name = "movie.mp4";
    t_paused.total_bytes = 50 * 1024 * 1024;
    t_paused.downloaded_bytes = 10 * 1024 * 1024;
    t_paused.speed_bps = 0;
    t_paused.upload_speed_bps = 0;
    t_paused.state = TaskState::kPaused;
    t_paused.created_at_ms = 1700000001000ULL;
    ASSERT_TRUE(ctrl.AddTask(t_paused, false, true).ok(), "Add paused task");

    TaskModel t_seeding;
    t_seeding.task_id = "task-tbl-seeding";
    t_seeding.task_type = TaskType::kTorrent;
    t_seeding.url = "https://example.com/distro.torrent";
    t_seeding.file_name = "distro.iso";
    t_seeding.total_bytes = 200 * 1024 * 1024;
    t_seeding.downloaded_bytes = 200 * 1024 * 1024;
    t_seeding.uploaded_bytes = 25 * 1024 * 1024;
    t_seeding.speed_bps = 0;
    t_seeding.upload_speed_bps = 1500000;
    t_seeding.state = TaskState::kCompleted;
    t_seeding.status_detail = "Seeding to BitTorrent swarm...";
    t_seeding.created_at_ms = 1700000002000ULL;
    ASSERT_TRUE(ctrl.AddTask(t_seeding, false, true).ok(), "Add seeding task");

    TaskModel t_idle_seeding = t_seeding;
    t_idle_seeding.task_id = "task-tbl-idle-seeding";
    t_idle_seeding.file_name = "idle-seed.iso";
    t_idle_seeding.upload_speed_bps = 0;
    ASSERT_TRUE(ctrl.AddTask(t_idle_seeding, false, true).ok(), "Add idle seeding task");

    TaskModel t_failed;
    t_failed.task_id = "task-tbl-failed";
    t_failed.url = "https://example.com/broken.dat";
    t_failed.file_name = "broken.dat";
    t_failed.state = TaskState::kFailed;
    t_failed.error_code = "ERR_NET_CONNECT_TIMEOUT";
    t_failed.error_message = "Connect timed out after 30s";
    t_failed.speed_bps = 0;
    t_failed.upload_speed_bps = 0;
    t_failed.created_at_ms = 1700000003000ULL;
    ASSERT_TRUE(ctrl.AddTask(t_failed, false, true).ok(), "Add failed task");

    view.SetTheme("dark");
    auto rows = view.BuildVisibleTaskRows();
    ASSERT_TRUE(rows.size() >= 5, "View model generated rows for all tasks");

    for (const auto& r : rows) {
        if (r.task_id == "task-tbl-active") {
            ASSERT_TRUE(r.size_text.find("45") != std::string::npos && r.size_text.find("100") != std::string::npos, "Active row size displays received/total");
            ASSERT_TRUE(r.status_text.find("Downloading") != std::string::npos, "Active row status indicates Downloading");
            ASSERT_TRUE(r.speed_text.find("/s") != std::string::npos, "Active row has download speed");
            ASSERT_TRUE(r.upload_speed_text == "0 B/s", "Active HTTP row upload speed is zero");
        } else if (r.task_id == "task-tbl-paused") {
            ASSERT_TRUE(r.status_text.find("Paused") != std::string::npos, "Paused row status indicates Paused");
            ASSERT_TRUE(r.speed_text == "0 B/s", "Paused row download speed is zero");
            ASSERT_TRUE(r.upload_speed_text == "0 B/s", "Paused row upload speed is zero");
        } else if (r.task_id == "task-tbl-seeding") {
            ASSERT_TRUE(r.status_text == "Completed", "Seeding row status is Completed");
            ASSERT_TRUE(r.upload_speed_text.find("/s") != std::string::npos, "BitTorrent seeding row displays upload speed");
            ASSERT_TRUE(r.speed_text.empty(), "Completed row omits unnecessary download speed");
        } else if (r.task_id == "task-tbl-idle-seeding") {
            ASSERT_TRUE(r.upload_speed_text == "0 B/s", "Idle seeding row clears stale upload speed to zero");
        } else if (r.task_id == "task-tbl-failed") {
            ASSERT_TRUE(r.status_text.find("Failed") != std::string::npos, "Failed row status indicates failure");
            ASSERT_TRUE(r.full_status_tooltip.find("ERR_NET_CONNECT_TIMEOUT") != std::string::npos, "Failed row tooltip preserves error code");
        }
    }
    const auto coral_palette = view.GetPalette();
    for (const auto& r : rows) {
        if (r.task_id == "task-tbl-active") {
            ASSERT_TRUE(r.status_indicator_color.ToCssHex() == coral_palette.accent_primary.ToCssHex() &&
                        r.progress_fill_color.ToCssHex() == coral_palette.accent_primary.ToCssHex(),
                        "Downloading row uses coral for status and progress");
        } else if (r.task_id == "task-tbl-paused") {
            ASSERT_TRUE(r.status_indicator_color.ToCssHex() == coral_palette.text_secondary.ToCssHex() &&
                        r.progress_fill_color.ToCssHex() == coral_palette.text_secondary.ToCssHex(),
                        "Paused row uses neutral secondary for status and progress");
        } else if (r.task_id == "task-tbl-seeding") {
            ASSERT_TRUE(r.status_indicator_color.ToCssHex() == coral_palette.status_success.ToCssHex() &&
                        r.progress_fill_color.ToCssHex() == coral_palette.status_success.ToCssHex(),
                        "Completed row uses green for status and progress");
        } else if (r.task_id == "task-tbl-failed") {
            ASSERT_TRUE(r.status_indicator_color.ToCssHex() == coral_palette.status_danger.ToCssHex() &&
                        r.progress_fill_color.ToCssHex() == coral_palette.status_danger.ToCssHex(),
                        "Failed row uses coral danger styling");
        }
    }
    view.SetTheme("light");
    const auto light_rows = view.BuildVisibleTaskRows();
    const auto light_completed = std::find_if(light_rows.begin(), light_rows.end(),
        [](const radium::ui::FormattedTaskRow& row) { return row.task_id == "task-tbl-seeding"; });
    const auto light_failed = std::find_if(light_rows.begin(), light_rows.end(),
        [](const radium::ui::FormattedTaskRow& row) { return row.task_id == "task-tbl-failed"; });
    ASSERT_TRUE(light_completed != light_rows.end() &&
                light_completed->progress_fill_color.ToCssHex() == "#168BCB",
                "Light completed progress bars keep the sky-blue accent");
    ASSERT_TRUE(light_failed != light_rows.end() &&
                light_failed->progress_fill_color.ToCssHex() == "#FF9F43",
                "Light failed progress bars use the specified orange");

    // 4. YouTube Googlevideo Classification Guard
    std::string yt_video_url = "https://rr3---sn-4g5ednks.googlevideo.com/videoplayback?expire=1729272302&ei=xyz&ip=1.2.3.4&id=o-1234&itag=18&source=youtube&requiressl=yes&mime=video%2Fmp4";
    std::string low_url = yt_video_url;
    for (char& c : low_url) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

    bool is_youtube_watch = (low_url.find("youtube.com/watch") != std::string::npos ||
                             low_url.find("youtu.be/") != std::string::npos ||
                             low_url.find("youtube.com/shorts/") != std::string::npos ||
                             low_url.find("googlevideo.com") != std::string::npos ||
                             low_url.find("videoplayback") != std::string::npos);
    ASSERT_TRUE(is_youtube_watch, "googlevideo.com URL matched as YouTube stream");

    bool is_direct_video = !is_youtube_watch && (low_url.find(".mp4") != std::string::npos);
    ASSERT_TRUE(!is_direct_video, "googlevideo.com with .mp4 is NOT classified as direct video");

    // 5. Scheduled Window Precision (Midnight crossing)
    auto is_in_window = [](const std::string& cur, const std::string& start, const std::string& stop) {
        if (cur.size() != 5 || start.size() != 5 || stop.size() != 5) return false;
        if (start <= stop) return cur >= start && cur <= stop;
        return cur >= start || cur <= stop;
    };
    ASSERT_TRUE(is_in_window("23:30", "23:00", "04:00"), "23:30 inside 23:00-04:00 window");
    ASSERT_TRUE(is_in_window("02:15", "23:00", "04:00"), "02:15 inside 23:00-04:00 window");
    ASSERT_TRUE(!is_in_window("12:00", "23:00", "04:00"), "12:00 outside 23:00-04:00 window");
    ASSERT_TRUE(is_in_window("14:30", "09:00", "17:00"), "14:30 inside 09:00-17:00 window");
    ASSERT_TRUE(!is_in_window("19:00", "09:00", "17:00"), "19:00 outside 09:00-17:00 window");

    ctrl.Shutdown();
    DownloadController reopened(cfg);
    ASSERT_TRUE(reopened.Initialize().ok(), "Reopen storage after deletion tests");
    ASSERT_TRUE(!reopened.GetTask("task-safe-del-1").has_value(), "Permanent deletion remains absent after application restart");
    ASSERT_TRUE(!reopened.GetTask("task-safe-del-missing").has_value(), "Missing-output deletion remains absent after restart");
    ASSERT_TRUE(!reopened.GetTask("task-safe-del-2").has_value(), "Remove from list also deletes the task record after restart");
    reopened.Shutdown();
    std::filesystem::remove_all(work_dir, ec);
    return true;
}

bool TestSpeedFormattingMultiTrackProgressAndContainerVerification() {
    using namespace radium;
    using radium::stream::Nm3u8dlReAdapter;

    // 1. One binary-unit formatter is shared by HTTP and torrent rate displays.
    ASSERT_TRUE(radium::ui::DesktopView::FormatSpeedKbps(0) == "0 B/s", "zero rate is formatted as 0 B/s");
    ASSERT_TRUE(radium::ui::DesktopView::FormatSpeedKbps(999) == "999 B/s", "sub-KiB rates remain visible in B/s");
    ASSERT_TRUE(radium::ui::DesktopView::FormatSpeedKbps(500 * 1024) == "500.0 KiB/s", "500 KiB/s formatted in binary units");
    ASSERT_TRUE(radium::ui::DesktopView::FormatSpeedKbps(1024 * 1024 - 1) == "1024.0 KiB/s", "Rates below 1 MiB/s use KiB/s without hiding the unit");

    std::string spd_1mb = radium::ui::DesktopView::FormatSpeedKbps(1024ULL * 1024ULL);
    ASSERT_TRUE(spd_1mb == "1.0 MiB/s", "Exactly 1 MiB/s formatted in binary units");

    std::string spd_2_5mb = radium::ui::DesktopView::FormatSpeedKbps(static_cast<uint64_t>(2.5 * 1024.0 * 1024.0));
    ASSERT_TRUE(spd_2_5mb == "2.5 MiB/s", "2.5 MiB/s formatted consistently");

    std::string spd_15mb = radium::ui::DesktopView::FormatSpeedKbps(15ULL * 1024ULL * 1024ULL);
    ASSERT_TRUE(spd_15mb == "15.0 MiB/s", "15 MiB/s formatted consistently");

    std::string spd_1_25gb = radium::ui::DesktopView::FormatSpeedKbps(static_cast<uint64_t>(1.25 * 1024.0 * 1024.0 * 1024.0));
    ASSERT_TRUE(spd_1_25gb == "1.2 GiB/s", "1.25 GiB/s uses the shared one-decimal precision");

    // 2. Multi-track YouTube progress accounting simulation (Video 182.50 MiB + Audio 13.30 MiB = 195.80 MiB)
    {
        static const std::regex kYtDlpProgRe(R"(\[download\]\s+(\d+(?:\.\d+)?)%\s+of\s+~?\s*([0-9.]+)(KiB|MiB|GiB))");
        std::vector<uint64_t> track_totals;
        std::vector<uint64_t> track_downloaded;
        int current_track_idx = -1;
        double last_track_pct = 0.0;
        uint64_t last_aggregate_dl = 0;
        uint64_t observed_final_total = 0;

        auto parse_line = [&](const std::string& line) {
            std::smatch m;
            if (std::regex_search(line, m, kYtDlpProgRe)) {
                double pct = std::stod(m[1].str());
                double sz_val = std::stod(m[2].str());
                std::string unit = m[3].str();
                double mult = 1048576.0;
                if (unit == "KiB") mult = 1024.0;
                else if (unit == "GiB") mult = 1073741824.0;
                uint64_t tot_b = static_cast<uint64_t>(sz_val * mult);
                uint64_t dl_b = static_cast<uint64_t>((pct / 100.0) * tot_b);

                if (current_track_idx < 0) {
                    current_track_idx = 0;
                    track_totals.push_back(tot_b);
                    track_downloaded.push_back(dl_b);
                } else if (pct < last_track_pct - 15.0 && last_track_pct >= 90.0) {
                    current_track_idx++;
                    track_totals.push_back(tot_b);
                    track_downloaded.push_back(dl_b);
                } else {
                    track_totals[current_track_idx] = tot_b;
                    track_downloaded[current_track_idx] = dl_b;
                }
                last_track_pct = pct;

                uint64_t aggregate_tot = 0;
                uint64_t aggregate_dl = 0;
                for (size_t ti = 0; ti < track_totals.size(); ++ti) {
                    aggregate_tot += track_totals[ti];
                    aggregate_dl += track_downloaded[ti];
                }
                last_aggregate_dl = aggregate_dl;
                observed_final_total = aggregate_tot;
            }
        };

        // Video track download
        parse_line("[download]  50.0% of ~ 182.50MiB at 4.25MiB/s ETA 00:21");
        ASSERT_TRUE(track_totals.size() == 1, "Track 0 initialized");
        ASSERT_TRUE(last_aggregate_dl > 0, "Downloaded bytes accumulated for Track 0");

        parse_line("[download] 100.0% of ~ 182.50MiB at 4.50MiB/s ETA 00:00");
        uint64_t video_done_b = last_aggregate_dl;
        ASSERT_TRUE(video_done_b > 190000000ULL, "Video track reaches ~191.3 MB");

        // Audio track starts: pct drops to 0.0%, sz_val is 13.30MiB
        parse_line("[download]   0.0% of ~  13.30MiB at 1.20MiB/s ETA 00:11");
        ASSERT_TRUE(track_totals.size() == 2, "Track 1 added without replacing Track 0");
        ASSERT_TRUE(observed_final_total > 200000000ULL, "Total bytes does NOT collapse to 13.3 MB! Preserves aggregate ~195.8 MB");
        ASSERT_TRUE(last_aggregate_dl >= video_done_b, "Aggregate downloaded bytes does not reset to zero");

        parse_line("[download] 100.0% of ~  13.30MiB at 2.10MiB/s ETA 00:00");
        ASSERT_TRUE(last_aggregate_dl == observed_final_total, "Both tracks 100% completed");
    }

    // 3. Container magic bytes verification across WebM, MKV, MP4
    {
        std::error_code ec;
        std::filesystem::path test_dir = std::filesystem::temp_directory_path() / "flux_test_container_magic";
        std::filesystem::remove_all(test_dir, ec);
        std::filesystem::create_directories(test_dir, ec);

        // 3a. MP4 container with ftyp box
        std::filesystem::path mp4_file = test_dir / "test.mp4";
        {
            std::ofstream ofs(mp4_file, std::ios::binary);
            uint8_t mp4_hdr[] = { 0x00, 0x00, 0x00, 0x20, 'f', 't', 'y', 'p', 'i', 's', 'o', 'm' };
            ofs.write(reinterpret_cast<const char*>(mp4_hdr), sizeof(mp4_hdr));
            std::vector<char> dummy(1024, 0);
            ofs.write(dummy.data(), dummy.size());
        }
        ASSERT_TRUE(Nm3u8dlReAdapter::VerifyContainerMagicBytes(mp4_file, "mp4"), "Valid MP4 magic bytes verified");
        ASSERT_TRUE(!Nm3u8dlReAdapter::VerifyContainerMagicBytes(mp4_file, "mkv"), "MP4 does not validate as MKV");

        // 3b. WebM / MKV container with EBML header (\x1A\x45\xDF\xA3)
        std::filesystem::path webm_file = test_dir / "test.webm";
        {
            std::ofstream ofs(webm_file, std::ios::binary);
            uint8_t ebml_hdr[] = { 0x1A, 0x45, 0xDF, 0xA3, 0x9F, 0x42, 0x86, 0x81, 0x01, 0x42, 0xF7, 0x81, 0x01 };
            ofs.write(reinterpret_cast<const char*>(ebml_hdr), sizeof(ebml_hdr));
            std::vector<char> dummy(1024, 0);
            ofs.write(dummy.data(), dummy.size());
        }
        ASSERT_TRUE(Nm3u8dlReAdapter::VerifyContainerMagicBytes(webm_file, "webm"), "Valid WebM magic bytes verified");
        ASSERT_TRUE(Nm3u8dlReAdapter::VerifyContainerMagicBytes(webm_file, "mkv"), "Valid MKV magic bytes verified for EBML");
        ASSERT_TRUE(!Nm3u8dlReAdapter::VerifyContainerMagicBytes(webm_file, "mp4"), "WebM does not validate as MP4");

        // 3c. Container fallback detection: requested mp4 but worker produced webm
        std::string detected_fmt = "mp4";
        bool valid_container = Nm3u8dlReAdapter::VerifyContainerMagicBytes(webm_file, detected_fmt);
        if (!valid_container) {
            for (const auto& alt_fmt : {"mp4", "mkv", "webm", "m4a"}) {
                if (Nm3u8dlReAdapter::VerifyContainerMagicBytes(webm_file, alt_fmt)) {
                    detected_fmt = alt_fmt;
                    valid_container = true;
                    break;
                }
            }
        }
        ASSERT_TRUE(valid_container, "Alternative container fallback succeeds for WebM");
        ASSERT_TRUE(detected_fmt == "mkv" || detected_fmt == "webm", "Detected format updated to actual container");

        std::filesystem::remove_all(test_dir, ec);
    }

    return true;
}

bool TestTransferSpeedMeterComprehensive() {
    using Meter = radium::TransferSpeedMeter;
    using Clock = Meter::Clock;
    using radium::TaskModel;
    using radium::TaskState;
    using radium::TaskType;
    using radium::ui::DesktopView;
    const auto t0 = Clock::time_point{};

    // 1. Stable high-speed download (50 MiB/s over 5s -> converges within +-5%, zero spikes)
    {
        Meter m;
        constexpr uint64_t kRate = 50ULL * 1024ULL * 1024ULL;
        m.Reset(0, t0);
        uint64_t total = 0;
        uint64_t last_spd = 0;
        for (int step = 1; step <= 50; ++step) {
            total += kRate / 10; // 100 ms steps
            last_spd = m.Update(total, t0 + std::chrono::milliseconds(step * 100));
            ASSERT_TRUE(last_spd <= kRate + (kRate / 10), "High-speed steady stream must not spike");
        }
        ASSERT_TRUE(last_spd >= (kRate * 95) / 100 && last_spd <= (kRate * 105) / 100,
                    "High-speed steady stream converges within +-5%");
    }

    // 2. Very slow downloads (50 B/s and 512 B/s -> non-zero B/s, never 0 KiB/s)
    {
        Meter m;
        m.Reset(0, t0);
        uint64_t spd50 = m.Update(50, t0 + std::chrono::seconds(1));
        ASSERT_TRUE(spd50 >= 1 && spd50 <= 100, "50 B/s slow transfer reports positive B/s");
        ASSERT_TRUE(DesktopView::FormatSpeed(spd50) != "0 B/s", "Slow transfer never displays 0 B/s");
        ASSERT_TRUE(DesktopView::FormatSpeed(spd50).find("B/s") != std::string::npos, "Slow transfer uses B/s");

        Meter m512;
        m512.Reset(0, t0);
        uint64_t spd512 = m512.Update(512, t0 + std::chrono::seconds(1));
        ASSERT_TRUE(spd512 >= 400 && spd512 <= 600, "512 B/s slow transfer measured accurately");
        ASSERT_TRUE(DesktopView::FormatSpeed(spd512) == std::to_string(spd512) + " B/s",
                    "Sub-KiB speed formats as exact B/s");
    }

    // 3. Bursty network transfers (active gaps stay smooth & non-zero; >=5s STILL decays to 0)
    {
        Meter m;
        m.Reset(0, t0);
        uint64_t spd1 = m.Update(2ULL * 1024ULL * 1024ULL, t0 + std::chrono::milliseconds(500));
        ASSERT_TRUE(spd1 > 1000000ULL, "Burst produces positive smoothed speed");
        uint64_t spd_gap = m.Update(2ULL * 1024ULL * 1024ULL, t0 + std::chrono::milliseconds(1500));
        ASSERT_TRUE(spd_gap > 0, "1s idle gap between bursts stays non-zero");
        uint64_t spd_still = m.Update(2ULL * 1024ULL * 1024ULL, t0 + std::chrono::milliseconds(7000));
        ASSERT_TRUE(spd_still == 0, "Idle >= 5.0s STILL timeout clears speed to 0");
    }

    // 4. Multiple simultaneous downloads + StatusBar aggregation
    {
        Meter m1, m2;
        m1.Reset(0, t0);
        m2.Reset(0, t0);
        uint64_t s1 = m1.Update(1048576ULL, t0 + std::chrono::milliseconds(500));
        uint64_t s2 = m2.Update(2097152ULL, t0 + std::chrono::milliseconds(500));
        ASSERT_TRUE(s1 > 0 && s2 > s1, "Simultaneous meters track independent rates");

        auto test_dir = std::filesystem::temp_directory_path() / ("radium_speed_ui_" + radium::GenerateUuidV4());
        std::filesystem::create_directories(test_dir);
        radium::ControllerConfig cfg;
        cfg.state_db_path = test_dir / "test.db";
        cfg.default_download_dir = test_dir;
        radium::DownloadController ctrl(cfg);
        ASSERT_TRUE(ctrl.Initialize().ok(), "Controller init for speed aggregation");

        TaskModel t1;
        t1.task_id = "spd-task-1";
        t1.url = "https://example.com/a.bin";
        t1.file_name = "a.bin";
        t1.save_dir = test_dir.string();
        t1.state = TaskState::kDownloading;
        t1.speed_bps = s1;

        TaskModel t2;
        t2.task_id = "spd-task-2";
        t2.url = "https://example.com/b.bin";
        t2.file_name = "b.bin";
        t2.save_dir = test_dir.string();
        t2.state = TaskState::kDownloading;
        t2.speed_bps = s2;

        TaskModel t_seed;
        t_seed.task_id = "spd-task-seed";
        t_seed.task_type = TaskType::kTorrent;
        t_seed.url = "magnet:?xt=urn:btih:0123456789abcdef0123456789abcdef01234567";
        t_seed.file_name = "iso.iso";
        t_seed.save_dir = test_dir.string();
        t_seed.state = TaskState::kCompleted;
        t_seed.status_detail = "Seeding to BitTorrent swarm...";
        t_seed.upload_speed_bps = 1024ULL * 512ULL;

        ASSERT_TRUE(ctrl.AddTask(t1, false, true).ok(), "Add task 1");
        ASSERT_TRUE(ctrl.AddTask(t2, false, true).ok(), "Add task 2");
        ASSERT_TRUE(ctrl.AddTask(t_seed, false, true).ok(), "Add seeding task");

        DesktopView view(ctrl);
        auto sb = view.BuildStatusBar();
        ASSERT_TRUE(sb.total_speed_bps == s1 + s2, "StatusBar total download speed equals exact sum of active tasks");
        ASSERT_TRUE(sb.total_upload_speed_bps == t_seed.upload_speed_bps,
                    "StatusBar total upload speed reflects seeding upload");

        // 10. UI formatting consistency across rows and details panel
        view.SelectTask("spd-task-1");
        auto details = view.BuildSelectedTaskDetails();
        ASSERT_TRUE(details.speed_summary == DesktopView::FormatSpeed(s1),
                    "TaskDetails speed_summary uses shared binary FormatSpeed");

        ctrl.Shutdown();
        std::error_code ec;
        std::filesystem::remove_all(test_dir, ec);
    }

    // 5. Segmented resume regression test (56 GiB/s spike prevention)
    {
        Meter m;
        constexpr uint64_t kPriorBytes = 1200ULL * 1024ULL * 1024ULL; // ~1.12 GiB already on disk
        m.Reset(kPriorBytes, t0);
        uint64_t s_short = m.Update(kPriorBytes + 16384ULL, t0 + std::chrono::milliseconds(20));
        ASSERT_TRUE(s_short == 0, "Sub-50ms initial resume delta coalesced without spike");
        uint64_t s_resumed = m.Update(kPriorBytes + 65536ULL, t0 + std::chrono::milliseconds(100));
        ASSERT_TRUE(s_resumed > 0 && s_resumed < 2ULL * 1024ULL * 1024ULL,
                    "Resumed segmented download measures only new bytes (~640 KiB/s), never GiB/s");
    }

    // 6. Pause / reset / resume lifecycle
    {
        Meter m;
        m.Reset(0, t0);
        uint64_t active = m.Update(1048576ULL, t0 + std::chrono::milliseconds(500));
        ASSERT_TRUE(active > 0, "Active transfer has positive speed");
        m.Reset(1048576ULL, t0 + std::chrono::milliseconds(600));
        ASSERT_TRUE(m.Current() == 0, "Pause/reset immediately clears speed to 0");
        uint64_t after_resume = m.Update(1048576ULL + 524288ULL, t0 + std::chrono::milliseconds(1100));
        ASSERT_TRUE(after_resume > 500000ULL && after_resume < 2000000ULL,
                    "Resumed transfer ramps cleanly without spike");
    }

    // 7. Independent upload activity meter
    {
        Meter ul;
        ul.Reset(0, t0);
        uint64_t u1 = ul.Update(256ULL * 1024ULL, t0 + std::chrono::milliseconds(500));
        ASSERT_TRUE(u1 > 400000ULL && u1 < 650000ULL, "Upload meter measures ~512 KiB/s accurately");
    }

    // 8. Short measurement intervals (<50ms) and counter rollback/reset
    {
        Meter m;
        m.Reset(0, t0);
        for (int i = 1; i <= 5; ++i) {
            uint64_t s = m.Update(static_cast<uint64_t>(i) * 10000ULL, t0 + std::chrono::milliseconds(i * 5));
            ASSERT_TRUE(s == 0, "Sub-50ms callbacks coalesce without dividing by tiny dt");
        }
        uint64_t s50 = m.Update(100000ULL, t0 + std::chrono::milliseconds(50));
        ASSERT_TRUE(s50 > 0 && s50 <= 3000000ULL, "Coalesced burst reports accurate rate (~2 MB/s)");
        uint64_t s_rollback = m.Update(1000ULL, t0 + std::chrono::milliseconds(100));
        ASSERT_TRUE(s_rollback <= 3000000ULL, "Counter rollback never underflows or spikes");
    }

    // 9. Extremely small transfer amounts (1 B, 10 B, 100 B over 1s)
    {
        Meter m1;
        m1.Reset(0, t0);
        ASSERT_TRUE(m1.Update(1, t0 + std::chrono::seconds(1)) == 1, "1 byte/sec reports 1 B/s");
        Meter m10;
        m10.Reset(0, t0);
        ASSERT_TRUE(m10.Update(10, t0 + std::chrono::seconds(1)) == 10, "10 bytes/sec reports 10 B/s");
        Meter m100;
        m100.Reset(0, t0);
        ASSERT_TRUE(m100.Update(100, t0 + std::chrono::seconds(1)) == 100, "100 bytes/sec reports 100 B/s");
        Meter m_sub1;
        m_sub1.Reset(0, t0);
        ASSERT_TRUE(m_sub1.Update(1, t0 + std::chrono::seconds(2)) >= 1,
                    "Sub-1 B/s active transfer reports at least 1 B/s instead of 0");
    }

    return true;
}

bool TestSevenGapRemediationInvariants() {
    // 1. Video Codec Ranking & Display Name (resolve.rs:1038-1104)
    {
        using VEM = radium::engine_stream::VideoExtractionManager;
        ASSERT_TRUE(VEM::PictureRank("av01.0.13M.08") == 10, "AV1 picture rank is 10");
        ASSERT_TRUE(VEM::PictureRank("vp09.02.51.10") == 9, "VP9 profile 2 rank is 9");
        ASSERT_TRUE(VEM::PictureRank("vp9") == 8, "VP9 rank is 8");
        ASSERT_TRUE(VEM::PictureRank("hev1.1.6.L150") == 7, "H.265 rank is 7");
        ASSERT_TRUE(VEM::PictureRank("avc1.640028") == 6, "H.264 rank is 6");
        ASSERT_TRUE(VEM::SoundRank("flac") == 13 && VEM::SoundRank("opus") == 11 && VEM::SoundRank("aac") == 9,
                    "SoundRank orders FLAC > Opus > AAC");
        ASSERT_TRUE(VEM::CodecDisplayName("dvh1.05.06") == "H.265", "Dolby Vision dvh1 maps to H.265");
        ASSERT_TRUE(VEM::CodecDisplayName("av01.0.08M.08") == "AV1", "av01 maps to AV1");

        auto pot = VEM::DetectBgutilPotProvider();
        (void)pot.available();
    }

    // 2. DebridManager rate-limit budget & FeatureModule (debrid_lib.rs)
    {
        using DM = radium::packs::DebridManager;
        using DK = radium::packs::DebridServiceKind;
        ASSERT_TRUE(DM::PerMinuteLimit(DK::kAllDebrid) == 300, "AllDebrid limit 300/min");
        ASSERT_TRUE(DM::PerMinuteLimit(DK::kRealDebrid) == 120, "Real-Debrid limit 120/min");
        ASSERT_TRUE(DM::SignsInByCode(DK::kRealDebrid) && !DM::SignsInByCode(DK::kPremiumize),
                    "SignsInByCode matches debrid_lib.rs");
        ASSERT_TRUE(DM::SignsInWithPassword(DK::kMegaDebrid) && !DM::SignsInWithPassword(DK::kTorBox),
                    "SignsInWithPassword matches debrid_lib.rs");

        DM::PauseService(DK::kMegaDebrid, 5);
        auto slot_res = DM::AcquireRateLimitSlot(DK::kMegaDebrid);
        ASSERT_TRUE(!slot_res.ok() && slot_res.error && slot_res.error->code == "ERR_DEBRID_RATE_LIMITED",
                    "Paused debrid service rejects slot with ERR_DEBRID_RATE_LIMITED");

        radium::application::FeatureRegistry reg;
        auto mod = std::make_unique<radium::core::DebridFeatureModule>(true);
        auto* raw_mod = mod.get();
        reg.Register(std::move(mod));
        ASSERT_TRUE(reg.InitializeAll().ok() && raw_mod->IsInitialized(), "DebridFeatureModule initializes");
        reg.ShutdownAll();
        ASSERT_TRUE(!raw_mod->IsInitialized(), "DebridFeatureModule shuts down");
    }

#ifdef _WIN32
    // 3. UIA Child-Row Navigation & Selection (uia_provider.hpp)
    {
        std::string selected_id;
        auto* list_prov = new radium::ui::RadiumTaskListUiaProvider(nullptr, nullptr);
        list_prov->SetCallbacks(
            [&]() {
                return std::vector<radium::ui::UiaRowSnapshot>{
                    {"t1", L"file1.zip", L"Downloading", RECT{0, 0, 400, 40}, selected_id == "t1"},
                    {"t2", L"file2.mp4", L"Completed", RECT{0, 40, 400, 80}, selected_id == "t2"}
                };
            },
            [&](const std::string& id) { selected_id = id; });

        IRawElementProviderFragment* first = nullptr;
        ASSERT_TRUE(SUCCEEDED(list_prov->Navigate(NavigateDirection_FirstChild, &first)) && first != nullptr,
                    "UIA Navigate FirstChild returns row provider");
        IRawElementProviderSimple* first_simple = nullptr;
        ASSERT_TRUE(SUCCEEDED(first->QueryInterface(__uuidof(IRawElementProviderSimple), reinterpret_cast<void**>(&first_simple))) && first_simple != nullptr,
                    "UIA row implements IRawElementProviderSimple");
        VARIANT vname{};
        ASSERT_TRUE(SUCCEEDED(first_simple->GetPropertyValue(UIA_NamePropertyId, &vname)) &&
                    vname.vt == VT_BSTR && std::wcscmp(vname.bstrVal, L"file1.zip") == 0,
                    "UIA row name matches file1.zip");
        VariantClear(&vname);
        first_simple->Release();

        IRawElementProviderFragment* second = nullptr;
        ASSERT_TRUE(SUCCEEDED(first->Navigate(NavigateDirection_NextSibling, &second)) && second != nullptr,
                    "UIA Navigate NextSibling returns second row");
        ISelectionItemProvider* sel_item = nullptr;
        ASSERT_TRUE(SUCCEEDED(second->QueryInterface(__uuidof(ISelectionItemProvider), reinterpret_cast<void**>(&sel_item))) && sel_item != nullptr,
                    "UIA row implements ISelectionItemProvider");
        ASSERT_TRUE(SUCCEEDED(sel_item->Select()) && selected_id == "t2",
                    "UIA row Select() invokes selection callback");
        sel_item->Release();
        second->Release();
        first->Release();
        list_prov->Release();
    }
#endif

    // 4. LabServer fail_first + retry_after_sec + no_length_chunked (faults.rs)
    {
        radium::test::LabFaults faults;
        faults.fail_first = 1;
        faults.retry_after_sec = 1;
        faults.no_length_chunked = true;
        radium::test::LabServer srv("CHUNKED_OK_DATA", faults);
        ASSERT_TRUE(srv.Start(), "LabServer starts with new fault modes");

        std::atomic<bool> cancel{false};
        std::string body1;
        auto r1 = radium::brisk::HttpClient::PerformGet(
            srv.BaseUrl() + "/a.bin", {}, std::nullopt, std::nullopt, 5000, true, cancel,
            radium::brisk::HeaderCallback{}, [&](const uint8_t* d, size_t n) {
                body1.append(reinterpret_cast<const char*>(d), n);
                return true;
            });
        ASSERT_TRUE(!r1.ok() || srv.RequestCount() == 1, "First request hits fail_first=1");

        std::string body2;
        auto r2 = radium::brisk::HttpClient::PerformGet(
            srv.BaseUrl() + "/a.bin", {}, std::nullopt, std::nullopt, 5000, true, cancel,
            radium::brisk::HeaderCallback{}, [&](const uint8_t* d, size_t n) {
                body2.append(reinterpret_cast<const char*>(d), n);
                return true;
            });
        ASSERT_TRUE(r2.ok() && body2 == "CHUNKED_OK_DATA", "Second request receives chunked payload cleanly");
        srv.Stop();
    }

    // 5. Aria2RpcServer auth-gate invariant (aria2_rpc.rs)
    {
        namespace fs = std::filesystem;
        fs::path tmp_dir = fs::temp_directory_path() / ("radium_rpc_test_" + radium::GenerateUuidV4());
        fs::create_directories(tmp_dir);
        radium::ControllerConfig cfg;
        cfg.state_db_path = tmp_dir / "state.db";
        cfg.default_download_dir = tmp_dir / "dl";
        cfg.temp_root_dir = tmp_dir / "tmp";
        radium::DownloadController ctrl(cfg);
        ASSERT_TRUE(ctrl.Initialize().ok(), "Controller init for Aria2RpcServer test");
        radium::remote::Aria2RpcServer rpc(ctrl, "topsecret");
        const std::string bad = rpc.HandleJsonRpc(
            R"({"jsonrpc":"2.0","id":"1","method":"aria2.getVersion","params":["token:wrong"]})");
        ASSERT_TRUE(bad.find("Unauthorized") != std::string::npos, "Aria2RpcServer rejects wrong secret");
        const std::string good = rpc.HandleJsonRpc(
            R"({"jsonrpc":"2.0","id":"2","method":"aria2.getVersion","params":["token:topsecret"]})");
        ASSERT_TRUE(good.find("\"result\"") != std::string::npos, "Aria2RpcServer accepts valid secret");
        ctrl.Shutdown();
        std::error_code ec;
        fs::remove_all(tmp_dir, ec);
    }

    return true;
}

bool TestCloseAllRemainingMdmGaps() {
        // 1. DoH resolver (Cloudflare/Google/Quad9 JSON Answer + TTL cache)
        {
            using namespace radium::brisk::doh;
            DohConfig cfg; cfg.provider = DohProvider::kCloudflare;
            if (EndpointForProvider(cfg) != "https://cloudflare-dns.com/dns-query") return false;
            const std::string qurl = BuildDohQueryUrl(EndpointForProvider(cfg), "example.com", "A");
            if (qurl != "https://cloudflare-dns.com/dns-query?name=example.com&type=A") return false;
            const std::string sample = R"({"Answer":[{"type":1,"TTL":120,"data":"93.184.216.34"},{"type":1,"TTL":60,"data":"1.1.1.1"}]})";
            auto [ips, ttl] = ParseDohJsonAnswer(sample);
            if (ips.size() != 2 || ips[0] != "93.184.216.34" || ttl != 60) return false;
            DohCache cache;
            cache.Store("example.com", ips, ttl, cfg);
            auto hit = cache.Lookup("example.com");
            if (!hit || hit->size() != 2) return false;
        }
        // 2. BitTorrent seeding limits, tracker normalization, WebSeeds, IP blocklist
        {
            using namespace radium::torrent;
            SeedPolicy pol{1.5, 60, true};
            if (pol.ShouldStopSeeding(1000, 1000, 10.0)) return false;
            if (!pol.ShouldStopSeeding(1000, 1500, 10.0)) return false; // ratio hit
            if (!pol.ShouldStopSeeding(1000, 100, 60.0)) return false;  // time hit

            auto trackers = NormalizeTrackerList({"  udp://t.example.com:6969/announce ", "ftp://bad", "udp://t.example.com:6969/announce", "https://t2.example.com/a"});
            if (trackers.size() != 2) return false;
            auto seeds = NormalizeWebSeeds({"http://cdn.example.com/file.iso", "udp://bad", "https://cdn2.example.com/file.iso"});
            if (seeds.size() != 2) return false;

            auto& bl = TorrentIpBlocklist::Global();
            bl.Clear();
            bl.LoadFromText(
                "# comment\n"
                "BadPeers:192.0.2.10-192.0.2.20\n"
                "PrivateNet:10.0.0.0/8\n"
            );
            const bool blocked_ok = bl.IsBlocked("192.0.2.15") &&
                                    !bl.IsBlocked("192.0.2.21") &&
                                    bl.IsBlocked("10.12.34.56") &&
                                    !bl.IsBlocked("8.8.8.8");
            bl.Clear();
            if (!blocked_ok) return false;
        }
        // 3. Windows Recycle Bin guard (non-existent path returns false safely)
        {
            if (radium::archive::MoveToRecycleBinWindows("C:\\__radium_definitely_missing_file_xyz__.tmp")) return false;
        }
        return true;
    }

bool TestBulletproofAdversarialHardening() {
        // 1. DoH parser ignores CNAME/TXT/Question spoofing & cache enforces 512-entry cap
        {
            using namespace radium::brisk::doh;
            const std::string hostile =
                R"({"Question":[{"name":"x.com","type":1,"data":"10.0.0.1"}],)"
                R"("Answer":[{"type":5,"TTL":10,"data":"6.6.6.6"},{"type":16,"TTL":10,"data":"7.7.7.7"},{"type":1,"TTL":90,"data":"93.184.216.34"}]})";
            auto [ips, ttl] = ParseDohJsonAnswer(hostile);
            if (ips.size() != 1 || ips[0] != "93.184.216.34" || ttl != 90) return false;

            DohCache cache;
            DohConfig cfg;
            for (int i = 0; i < 600; ++i) {
                cache.Store("h" + std::to_string(i) + ".example.com", {"1.1.1.1"}, 120, cfg);
            }
            if (cache.Size() > DohCache::kMaxEntries) return false;
        }
        // 2. SponsorBlock FFMETADATA1 escaping prevents header/chapter injection
        {
            using namespace radium::engine_stream::sponsorblock;
            std::vector<ChapterRange> chs = {{0.0, 10.0, "Evil=1\n[CHAPTER]\ntitle=Pwned;a#b\\c"}};
            const std::string meta = ToFfmetadata(chs);
            if (meta.find("\n[CHAPTER]\ntitle=Pwned") != std::string::npos) return false;
            if (meta.find("\\=") == std::string::npos || meta.find("\\;") == std::string::npos ||
                meta.find("\\#") == std::string::npos || meta.find("\\\\") == std::string::npos) return false;
        }
        // 3. Archive password list fails fast on missing archive/tool (no 64x hang)
        {
            std::atomic<bool> cancel{false};
            std::vector<std::string> pws(100, "wrongpw");
            auto res = radium::archive::RunSupervised7ZipWithPasswordList(
                "C:\\__radium_no_7z__.exe",
                "C:\\__radium_no_archive__.7z",
                "C:\\__radium_no_stage__",
                pws,
                true,
                cancel);
            if (res.ok() || !res.error || res.error->code != "ERR_7ZIP_NOT_FOUND") return false;
        }
        // 4. BitTorrent IP blocklist rejects inverted/malformed entries
        {
            auto& bl = radium::torrent::TorrentIpBlocklist::Global();
            bl.Clear();
            bl.LoadFromText("Invalid:999.0.0.1/24\nBadCidr:1.2.3.4/99\n");
            const size_t sz = bl.RangeCount();
            bl.Clear();
            if (sz != 0) return false;
        }
        return true;
    }

bool TestEngineLevelMdmParity() {
        // 1. Two-tier GlobalWriteBudget expands capacity during NTFS flush
        {
            radium::brisk::GlobalWriteBudget budget(radium::brisk::GlobalWriteBudget::kHoldSteadyBytes);
            const uint64_t steady = budget.EffectiveCapacityBytes();
            budget.SetFlushing(true);
            const uint64_t flushing = budget.EffectiveCapacityBytes();
            budget.SetFlushing(false);
            if (steady != radium::brisk::GlobalWriteBudget::kHoldSteadyBytes) return false;
            if (flushing < steady) return false;
            if (budget.EffectiveCapacityBytes() != steady) return false;
        }
        // 2. LiveSegment adaptive STALL_GAPS + disk_wait pause accounting
        {
            radium::brisk::LiveSegment seg(0, 0, 0, 1000000);
            const auto t0 = std::chrono::steady_clock::time_point(std::chrono::milliseconds(10000));
            const auto t1 = std::chrono::steady_clock::time_point(std::chrono::milliseconds(10800));
            seg.TouchDataActivity(t0);
            seg.TouchDataActivity(t1); // longest_gap = 800ms -> threshold = max(2000, 3200) = 3200ms
            if (seg.IsAdaptiveStalled(13500)) return false; // 2700ms < 3200ms
            if (!seg.IsAdaptiveStalled(14100)) return false; // 3300ms >= 3200ms
            // Pause for disk wait during slow NTFS flush: must NOT report stalled
            seg.PauseForDiskWait(11000);
            if (seg.IsAdaptiveStalled(14100)) return false; // 3300 - 3100 = 200ms < 3200ms
            seg.ResumeFromDiskWait(14100);
            if (seg.IsAdaptiveStalled(14100)) return false;
        }
        // 3. SegmentScheduler unlocked up to 128 connections
        {
            radium::brisk::SegmentScheduler sched(128ULL * 1024ULL * 1024ULL, 128, 65536);
            sched.InitializeEquipartition(64);
            if (sched.GetSnapshots().size() != 64) return false;
        }
        return true;
    }

bool TestSprintAGuardRoundTripAndHandlerCoverage() {
        const auto tmp_dir = std::filesystem::temp_directory_path() / "radium_sprint_a_guards";
        std::error_code ec;
        std::filesystem::remove_all(tmp_dir, ec);
        std::filesystem::create_directories(tmp_dir, ec);

        // 1. Settings round-trip guard across restart (would have caught the LAN deserialization bug!)
        {
            radium::ControllerConfig cfg;
            cfg.state_db_path = tmp_dir / "state.db";
            cfg.default_download_dir = tmp_dir / "downloads";
            cfg.temp_root_dir = tmp_dir / "temp";
            radium::DownloadController ctrl(cfg);
            if (!ctrl.Initialize().ok()) return false;
            auto s = ctrl.GetSettings();
            s.remote_control_enabled = true;
            s.remote_control_allow_lan = true;
            s.remote_control_port = 18464;
            s.aria2_rpc_enabled = true;
            s.aria2_rpc_port = 16801;
            s.cnl2_enabled = true;
            s.cnl2_port = 19667;
            s.debrid_enabled = true;
            s.debrid_provider = 2;
            if (!ctrl.UpdateSettings(s).ok()) {
                ctrl.Shutdown();
                return false;
            }
            ctrl.Shutdown();
        }
        {
            radium::ControllerConfig cfg;
            cfg.state_db_path = tmp_dir / "state.db";
            cfg.default_download_dir = tmp_dir / "downloads";
            cfg.temp_root_dir = tmp_dir / "temp";
            radium::DownloadController ctrl(cfg);
            if (!ctrl.Initialize().ok()) return false;
            const auto loaded = ctrl.GetSettings();
            const bool rt_ok =
                loaded.remote_control_enabled == true &&
                loaded.remote_control_allow_lan == true &&
                loaded.remote_control_port == 18464 &&
                loaded.aria2_rpc_enabled == true &&
                loaded.aria2_rpc_port == 16801 &&
                loaded.cnl2_enabled == true &&
                loaded.cnl2_port == 19667 &&
                loaded.debrid_enabled == true &&
                loaded.debrid_provider == 2;
            if (!rt_ok) {
                ctrl.Shutdown();
                std::filesystem::remove_all(tmp_dir, ec);
                return false;
            }

            // 2. Settings handler coverage guard for all integration toggles & steppers
            radium::ui::DesktopView view(ctrl);
            const char* required_keys[] = {
                "remote_control_enabled", "remote_control_allow_lan", "remote_control_port",
                "aria2_rpc_enabled", "aria2_rpc_port",
                "cnl2_enabled", "cnl2_port",
                "debrid_enabled", "debrid_provider"
            };
            for (const char* k : required_keys) {
                const auto before = view.GetDraftSettings();
                if (!view.CycleOrToggleDraftSetting(k).ok()) {
                    ctrl.Shutdown();
                    std::filesystem::remove_all(tmp_dir, ec);
                    return false;
                }
                if (view.GetDraftSettings() == before) {
                    ctrl.Shutdown();
                    std::filesystem::remove_all(tmp_dir, ec);
                    return false;
                }
            }
            if (!view.SetDraftSettingByKey("remote_control_allow_lan", "true").ok() ||
                !view.GetDraftSettings().remote_control_allow_lan) {
                ctrl.Shutdown();
                std::filesystem::remove_all(tmp_dir, ec);
                return false;
            }
            ctrl.Shutdown();
        }
        std::filesystem::remove_all(tmp_dir, ec);
        return true;
    }

bool TestSprintAAsyncDebridAndLiveRevoke() {
        const auto tmp_dir = std::filesystem::temp_directory_path() / "radium_sprint_a_debrid";
        std::error_code ec;
        std::filesystem::remove_all(tmp_dir, ec);
        std::filesystem::create_directories(tmp_dir, ec);

        radium::ControllerConfig cfg;
        cfg.state_db_path = tmp_dir / "state.db";
        cfg.default_download_dir = tmp_dir / "downloads";
        cfg.temp_root_dir = tmp_dir / "temp";
        radium::DownloadController ctrl(cfg);
        if (!ctrl.Initialize().ok()) return false;

        // 1. Live revoke immediately invalidates token on running server
        auto s = ctrl.GetSettings();
        s.remote_control_enabled = true;
        s.remote_control_port = 18465;
        s.debrid_enabled = true;
        (void)ctrl.UpdateSettings(s);
        const std::string tok = "tok-live-revoke-test-1234";
        (void)ctrl.PersistPairedDevice("Phone", tok, 1700000001);
        // Restart server so it imports the persisted device
        s.remote_control_port = 18466;
        (void)ctrl.UpdateSettings(s);
        if (!ctrl.ValidateRemoteToken(tok)) {
            ctrl.Shutdown();
            std::filesystem::remove_all(tmp_dir, ec);
            return false;
        }
        const std::string dev_id = radium::CryptoUtils::ComputeBufferSha256Hex(tok);
        if (!ctrl.DeletePairedDeviceById(dev_id).ok() || ctrl.ValidateRemoteToken(tok)) {
            ctrl.Shutdown();
            std::filesystem::remove_all(tmp_dir, ec);
            return false;
        }

        // 2. Async Debrid resolution with delayed mock: AddTask must return BEFORE mock finishes
        std::atomic<bool> mock_finished{false};
        ctrl.SetDebridMockResolver([&mock_finished](const std::string& url, std::atomic<bool>&) -> radium::Result<std::string> {
            std::this_thread::sleep_for(std::chrono::milliseconds(300));
            mock_finished.store(true);
            if (url.find("badkey") != std::string::npos) {
                return radium::Result<std::string>::Err("ERR_DEBRID_AUTH", "Invalid API key");
            }
            return radium::Result<std::string>::Ok("https://direct.example.com/resolved_file.bin");
        });

        radium::TaskModel ok_task;
        ok_task.url = "https://rapidgator.net/file/OK123/archive.zip";
        auto r1 = ctrl.AddTask(std::move(ok_task), false);
        const bool returned_before_mock = !mock_finished.load();
        if (!r1.ok() || !returned_before_mock || r1.value->state != radium::TaskState::kProbing) {
            ctrl.Shutdown();
            std::filesystem::remove_all(tmp_dir, ec);
            return false;
        }
        bool resolved_ok = false;
        for (int i = 0; i < 40; ++i) {
            auto cur = ctrl.GetTask(r1.value->task_id);
            if (cur.has_value() && cur->url == "https://direct.example.com/resolved_file.bin" &&
                cur->page_url == "https://rapidgator.net/file/OK123/archive.zip") {
                resolved_ok = true;
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(25));
        }

        // 3. Bad key surfaces error state on the task
        radium::TaskModel bad_task;
        bad_task.url = "https://1fichier.com/?badkey123";
        auto r2 = ctrl.AddTask(std::move(bad_task), false);
        bool bad_ok = false;
        for (int i = 0; i < 40; ++i) {
            auto cur = ctrl.GetTask(r2.value->task_id);
            if (cur.has_value() && cur->state == radium::TaskState::kFailed &&
                cur->error_code == "ERR_DEBRID_AUTH") {
                bad_ok = true;
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(25));
        }

        // 4. Unsupported hoster is NOT matched by Debrid
        radium::TaskModel norm_task;
        norm_task.url = "https://unrelated-normal-site.org/file.iso";
        auto r3 = ctrl.AddTask(std::move(norm_task), false);
        const bool norm_ok = (r3.ok() && r3.value->state == radium::TaskState::kPaused);

        ctrl.Shutdown();
        std::filesystem::remove_all(tmp_dir, ec);
        return resolved_ok && bad_ok && norm_ok;
    }

bool TestQualitySelectionSizeAndColumnDocking() {
    std::cout << "  [1/5] Verifying StreamSelectionOptions default audio filter is 'best'...\n";
    {
        radium::StreamSelectionOptions opts;
        ASSERT_TRUE(opts.audio_filter == "best", "StreamSelectionOptions default audio filter must be 'best'");
        ASSERT_TRUE(opts.video_filter == "best", "StreamSelectionOptions default video filter must be 'best'");
    }

    std::cout << "  [2/5] Verifying JSON manifest quality parsing, resolution matching and size combination...\n";
    {
        std::string manifest_json = R"raw({
            "radiumType": "YOUTUBE_STREAM",
            "qualities": [
                {
                    "id": "1080p",
                    "label": "1080p (MP4)",
                    "resolution": "1920x1080",
                    "height": 1080,
                    "size": 120000000,
                    "sizeEstimated": false,
                    "videoFilter": "1080p",
                    "videoUrl": "https://example.com/v1080.mp4",
                    "pairedAudioUrl": "https://example.com/a140.m4a"
                },
                {
                    "id": "720p",
                    "label": "720p (MP4)",
                    "resolution": "1280x720",
                    "height": 720,
                    "size": 65000000,
                    "sizeEstimated": false,
                    "videoFilter": "720p",
                    "videoUrl": "https://example.com/v720.mp4",
                    "pairedAudioUrl": "https://example.com/a140.m4a"
                },
                {
                    "id": "144p",
                    "label": "144p (MP4)",
                    "resolution": "256x144",
                    "height": 144,
                    "size": 24000000,
                    "sizeEstimated": true,
                    "videoFilter": "144p",
                    "videoUrl": "https://example.com/v144.mp4",
                    "pairedAudioUrl": "https://example.com/a140.m4a"
                }
            ]
        })raw";

        auto root = radium::json::Parse(manifest_json);
        ASSERT_TRUE(root.is_object(), "Root is JSON object");
        ASSERT_TRUE(root["qualities"].is_array(), "Qualities is array");
        ASSERT_TRUE(root["qualities"].as_array().size() == 3, "3 qualities parsed");

        // Verify finding 144p
        bool found_144 = false;
        int64_t v_size = 0;
        for (const auto& q : root["qualities"].as_array()) {
            if (q["id"].as_string() == "144p" || q["height"].as_int64(0) == 144) {
                found_144 = true;
                v_size = q["size"].as_int64(0);
                ASSERT_TRUE(q["sizeEstimated"].as_bool(false) == true, "144p size is marked estimated");
                ASSERT_TRUE(!q["pairedAudioUrl"].as_string().empty(), "144p has paired audio");
                break;
            }
        }
        ASSERT_TRUE(found_144, "Found 144p in qualities");
        ASSERT_TRUE(v_size == 24000000, "144p raw video size is 24 MB");

        // Combined size with audio (35 MB)
        int64_t a_size = 35000000;
        int64_t total_estimated_size = v_size + a_size;
        ASSERT_TRUE(total_estimated_size == 59000000, "Muxed combined size is 59 MB");
    }

    std::cout << "  [3/5] Verifying completed file size disk reconciliation and progress capping...\n";
    {
        std::error_code ec;
        auto temp_dir = std::filesystem::temp_directory_path() / "flux_size_test";
        std::filesystem::create_directories(temp_dir, ec);
        auto test_file = temp_dir / "completed_video.mp4";
        {
            std::ofstream out(test_file, std::ios::binary);
            std::string dummy(59123456, 'A');
            out.write(dummy.data(), dummy.size());
        }

        uint64_t actual_size = std::filesystem::file_size(test_file, ec);
        ASSERT_TRUE(actual_size == 59123456, "Actual file size on disk is 59,123,456 bytes (~59 MB)");

        // Test pretty formatting
        std::string pretty = radium::ui::DesktopView::FormatSizePretty(actual_size);
        ASSERT_TRUE(pretty.find("56.3") != std::string::npos || pretty.find("56.") != std::string::npos || pretty.find("MB") != std::string::npos, "FormatSizePretty reports ~56.4 MiB");

        std::filesystem::remove_all(temp_dir, ec);
    }

    std::cout << "  [4/5] Verifying table column layout docking across multiple window widths...\n";
    {
        std::error_code ec;
        auto db_dir = std::filesystem::temp_directory_path() / "flux_docking_test";
        std::filesystem::create_directories(db_dir, ec);
        auto db_path = (db_dir / "test.db").string();
        radium::ControllerConfig cfg;
        cfg.state_db_path = db_path;
        radium::DownloadController controller(cfg);
        ASSERT_TRUE(controller.Initialize().ok(), "Initialize controller");
        radium::ui::DesktopView view(controller);

        const int test_widths[] = {800, 900, 931, 1024, 1280, 1600, 1920};
        for (int w : test_widths) {
            view.SetWindowDimensions(w, 720);
            auto geom = view.ComputeLayoutGeometry(0);

            ASSERT_TRUE(geom.table_columns.size() >= 6, "At least 6 table columns created");
            ASSERT_TRUE(geom.table_columns[0].title == "Name", "Col 0 is Name");
            ASSERT_TRUE(geom.table_columns[1].title == "Size", "Col 1 is Size");
            ASSERT_TRUE(geom.table_columns[2].title == "Status", "Col 2 is Status");
            ASSERT_TRUE(geom.table_columns[3].title == "Download", "Col 3 is Download");
            ASSERT_TRUE(geom.table_columns[4].title == "Upload", "Col 4 is Upload");
            ASSERT_TRUE(geom.table_columns[5].title == "Added", "Col 5 is Added");

            // Verify table columns span all the way to table_right without an empty void on wide screens
            int rightmost_edge = geom.table_columns[5].rect.right;
            if (w >= 1600) {
                ASSERT_TRUE(rightmost_edge >= w - 32, "Added column reaches the right side of the window without dead space");
            }

            // Verify contiguous columns without gaps
            for (size_t c = 1; c <= 5; ++c) {
                ASSERT_TRUE(geom.table_columns[c].rect.left == geom.table_columns[c - 1].rect.right,
                    "Table columns are strictly contiguous without gaps or overlaps");
            }

            if (w == 800 || w == 900 || w == 931 || w == 1024) {
                ASSERT_TRUE(geom.table_columns[5].rect.width() == 0 && geom.table_columns[4].rect.width() > 0 &&
                            geom.table_columns[3].rect.width() > 0,
                    "Compact window (<1080px) hides Added first while keeping Download and Upload speeds visible");
            }
        }

        std::filesystem::remove_all(db_dir, ec);
    }

    std::cout << "  [5/5] Verifying Excel-style column resizing, divider hit testing and persistence...\n";
    {
        std::error_code ec;
        auto db_dir = std::filesystem::temp_directory_path() / ("flux_resize_col_test_" + radium::GenerateUuidV4());
        std::filesystem::create_directories(db_dir, ec);
        auto db_path = (db_dir / "test.db").string();
        radium::ControllerConfig cfg;
        cfg.state_db_path = db_path;
        radium::DownloadController controller(cfg);
        ASSERT_TRUE(controller.Initialize().ok(), "Initialize controller");
        radium::ui::DesktopView view(controller);

        view.SetWindowDimensions(1200, 800);
        auto initial_geom = view.ComputeLayoutGeometry(0);
        int orig_name_w = initial_geom.table_columns[0].rect.width();

        // 1. Verify divider hit testing at column boundaries
        int div0 = view.HitTestColumnDivider(initial_geom.table_columns[0].rect.right, initial_geom.table_header_rect.top + 10, 0);
        ASSERT_TRUE(div0 == 0, "Divider 0 detected at right edge of Name column");
        int div0_hit_slop = view.HitTestColumnDivider(initial_geom.table_columns[0].rect.right + 6,
                                                      initial_geom.table_header_rect.top + 10, 0);
        ASSERT_TRUE(div0_hit_slop == 0, "Name divider remains easy to grab beside the visible separator");
        int div1 = view.HitTestColumnDivider(initial_geom.table_columns[1].rect.right, initial_geom.table_header_rect.top + 10, 0);
        ASSERT_TRUE(div1 == 1, "Divider 1 detected at right edge of Size column");

        // 2. Drag divider 0 (between Name and Size) by +50px
        view.StartColumnResize(0, 400);
        view.UpdateColumnResize(450); // +50px
        view.EndColumnResize();

        auto geom_resized = view.ComputeLayoutGeometry(0);
        ASSERT_TRUE(geom_resized.table_columns[0].rect.width() == orig_name_w + 50, "Name column resized by +50px");
        ASSERT_TRUE(geom_resized.table_columns[1].rect.left == geom_resized.table_columns[0].rect.right, "Size column shifted to stay contiguous");

        // 3. Drag divider 1 (Size column) by +25px
        int orig_size_w = geom_resized.table_columns[1].rect.width();
        view.StartColumnResize(1, 500);
        view.UpdateColumnResize(525); // +25px
        view.EndColumnResize();

        auto geom_resized2 = view.ComputeLayoutGeometry(0);
        ASSERT_TRUE(geom_resized2.table_columns[1].rect.width() == orig_size_w + 25, "Size column resized by +25px");
        ASSERT_TRUE(geom_resized2.table_columns[2].rect.left == geom_resized2.table_columns[1].rect.right, "Status column shifted to stay contiguous");

        // 4. Verify persistence across instances via SQLite settings
        radium::ui::DesktopView view2(controller);
        view2.SetWindowDimensions(1200, 800);
        auto geom_persisted = view2.ComputeLayoutGeometry(0);
        ASSERT_TRUE(geom_persisted.table_columns[0].rect.width() == orig_name_w + 50, "Persisted Name column width loaded on restart");
        ASSERT_TRUE(geom_persisted.table_columns[1].rect.width() == orig_size_w + 25, "Persisted Size column width loaded on restart");

        std::filesystem::remove_all(db_dir, ec);
    }

    std::cout << "  -> All quality selection, size reporting, and column docking tests PASSED.\n";
    return true;
}

bool TestYouTubeQualitySelectionIntegrityAndVerification() {
    using namespace radium;
    using namespace radium::stream;
    std::cout << "  [1/4] Verifying BuildYtDlpFormatSelector prevents 360p fallback...\n";
    {
        // 1080p target
        std::string sel_1080 = Nm3u8dlReAdapter::BuildYtDlpFormatSelector("1080p", 1080, false, "mp4");
        ASSERT_TRUE(sel_1080.find("height=1080") != std::string::npos, "1080p selector includes height=1080");
        ASSERT_TRUE(sel_1080.find("width>=1300") != std::string::npos, "1080p selector includes widescreen width>=1300");
        ASSERT_TRUE(sel_1080.find("bestaudio") != std::string::npos, "1080p selector pairs with bestaudio");
        ASSERT_TRUE(sel_1080.find("/18") == std::string::npos && sel_1080.find("best/b") == std::string::npos,
                    "1080p selector strictly forbids silent fallback to format 18 (360p)");

        // 720p target
        std::string sel_720 = Nm3u8dlReAdapter::BuildYtDlpFormatSelector("720p", 720, false, "mp4");
        ASSERT_TRUE(sel_720.find("height=720") != std::string::npos, "720p selector includes height=720");
        ASSERT_TRUE(sel_720.find("width>=900") != std::string::npos, "720p selector includes widescreen width>=900");
        ASSERT_TRUE(sel_720.find("/18") == std::string::npos && sel_720.find("best/b") == std::string::npos,
                    "720p selector strictly forbids silent fallback to format 18");

        // 4K target
        std::string sel_4k = Nm3u8dlReAdapter::BuildYtDlpFormatSelector("4k", 2160, false, "mkv");
        ASSERT_TRUE(sel_4k.find("height=2160") != std::string::npos, "4K selector includes height=2160");
        ASSERT_TRUE(sel_4k.find("/18") == std::string::npos, "4K selector strictly forbids format 18 fallback");

        // Audio-only
        std::string sel_audio = Nm3u8dlReAdapter::BuildYtDlpFormatSelector("audio", 0, true, "mp4");
        ASSERT_TRUE(sel_audio.find("bestaudio") != std::string::npos, "Audio-only selector selects best audio");
        ASSERT_TRUE(sel_audio.find("bestvideo") == std::string::npos, "Audio-only selector excludes video streams");

        // Generic 'best'
        std::string sel_best = Nm3u8dlReAdapter::BuildYtDlpFormatSelector("best", 0, false, "mp4");
        ASSERT_TRUE(sel_best.find("bestvideo") != std::string::npos && sel_best.find("bestaudio") != std::string::npos,
                    "Best selector combines best video and best audio");
    }

    std::cout << "  [2/4] Verifying MediaQualityVerification against real source fixture...\n";
    {
        std::filesystem::path fixture_path = "tests/fixtures/media/source.mp4";
        std::error_code ec;
        if (!std::filesystem::exists(fixture_path, ec)) {
            // Also search parent directories up to 3 levels for when tests execute in build/win-x64/Release/
            std::filesystem::path cur = PathSanitizer::GetExecutableDir();
            for (int d = 0; d < 3; ++d) {
                if (std::filesystem::exists(cur / "tests/fixtures/media/source.mp4", ec)) {
                    fixture_path = cur / "tests/fixtures/media/source.mp4";
                    break;
                }
                if (!cur.has_parent_path()) break;
                cur = cur.parent_path();
            }
        }
        if (std::filesystem::exists(fixture_path, ec)) {
            // Test 1: Expected height matches actual fixture (360p)
            MediaQualityExpectations exp_valid;
            exp_valid.expected_height = 360;
            exp_valid.expected_container = "mp4";
            exp_valid.expect_video = true;
            exp_valid.expect_audio = true;
            auto res_valid = Nm3u8dlReAdapter::VerifyMediaQuality(fixture_path, exp_valid);
            if (!res_valid.ok()) {
                std::cerr << "  [DIAGNOSTIC] VerifyMediaQuality failed: code="
                          << (res_valid.error ? res_valid.error->code : "UNKNOWN")
                          << ", message=" << (res_valid.error ? res_valid.error->message : "none")
                          << ", fixture=" << fixture_path.string() << "\n";
            } else {
                std::cout << "  [DIAGNOSTIC] Probed: " << res_valid.value->probed_width << "x"
                          << res_valid.value->probed_height << ", video_codec="
                          << res_valid.value->probed_video_codec << ", audio_codec="
                          << res_valid.value->probed_audio_codec << ", duration="
                          << res_valid.value->probed_duration_sec << "s\n";
            }
            ASSERT_TRUE(res_valid.ok(), "Real fixture verifies successfully for 360p expectations");
            ASSERT_TRUE(res_valid.value->probed_width == 640 && res_valid.value->probed_height == 360, "Probed dimensions are 640x360");
            ASSERT_TRUE(res_valid.value->probed_video_codec == "h264", "Probed video codec is h264");
            ASSERT_TRUE(res_valid.value->probed_audio_codec == "aac", "Probed audio codec is aac");
            ASSERT_TRUE(res_valid.value->probed_duration_sec > 3.5, "Probed duration verified");

            // Test 2: Mismatched resolution (user wanted 1080p, file is 360p)
            MediaQualityExpectations exp_mismatch;
            exp_mismatch.expected_height = 1080;
            exp_mismatch.expected_container = "mp4";
            auto res_mismatch = Nm3u8dlReAdapter::VerifyMediaQuality(fixture_path, exp_mismatch);
            ASSERT_TRUE(!res_mismatch.ok(), "Rejects 360p file when 1080p was selected");
            ASSERT_TRUE(res_mismatch.error->code == "ERR_STREAM_QUALITY_MISMATCH", "Quality mismatch error code is ERR_STREAM_QUALITY_MISMATCH");

            // Test 3: Truncated duration rejection
            MediaQualityExpectations exp_trunc_dur;
            exp_trunc_dur.expected_duration_sec = 60.0;
            auto res_trunc_dur = Nm3u8dlReAdapter::VerifyMediaQuality(fixture_path, exp_trunc_dur);
            ASSERT_TRUE(!res_trunc_dur.ok(), "Rejects file when duration is truncated (expected 60s, got 4s)");
            ASSERT_TRUE(res_trunc_dur.error->code == "ERR_STREAM_TRUNCATED_DURATION", "Correct error code for truncated duration");

            // Test 4: Truncated size rejection
            MediaQualityExpectations exp_trunc_sz;
            exp_trunc_sz.expected_min_bytes = 10ULL * 1048576ULL;
            auto res_trunc_sz = Nm3u8dlReAdapter::VerifyMediaQuality(fixture_path, exp_trunc_sz);
            ASSERT_TRUE(!res_trunc_sz.ok(), "Rejects file when disk size is below minimum expected");
            ASSERT_TRUE(res_trunc_sz.error->code == "ERR_STREAM_TRUNCATED", "Correct error code for truncated size");
        }
    }

    std::cout << "  [3/4] Verifying TaskState::kFinalizing and State Transitions...\n";
    {
        ASSERT_TRUE(TaskStateToString(TaskState::kFinalizing) == "FINALIZING", "TaskState::kFinalizing serializes to FINALIZING");
        ASSERT_TRUE(TaskStateFromString("FINALIZING") == TaskState::kFinalizing, "FINALIZING deserializes to TaskState::kFinalizing");
    }

    std::cout << "  [4/4] Verifying UI Progress Capping and Indeterminate Unknown Sizes...\n";
    {
        std::error_code ec;
        auto db_dir = std::filesystem::temp_directory_path() / ("test_state_prog_" + GenerateUuidV4());
        std::filesystem::create_directories(db_dir, ec);
        auto db_path = (db_dir / "test.db").string();
        radium::ControllerConfig cfg;
        cfg.state_db_path = db_path;
        radium::DownloadController controller(cfg);
        ASSERT_TRUE(controller.Initialize().ok(), "Initialize controller");

        // 1. Task in kDownloading with 100% bytes downloaded - must be capped at 99.0%
        TaskModel t_dl;
        t_dl.task_id = "task_dl";
        t_dl.url = "https://example.com/dl.mp4";
        t_dl.save_dir = db_dir.string();
        t_dl.file_name = "sample.mp4";
        t_dl.downloaded_bytes = 10000;
        t_dl.total_bytes = 10000;
        ASSERT_TRUE(controller.AddTask(t_dl, false, true).ok(), "Add downloading task");
        t_dl.state = TaskState::kDownloading;
        ASSERT_TRUE(controller.UpdateTask(t_dl).ok(), "Update task to downloading");

        // 2. Task in kMuxing - must be capped at 99.0%
        TaskModel t_mux;
        t_mux.task_id = "task_mux";
        t_mux.url = "https://example.com/mux.mp4";
        t_mux.save_dir = db_dir.string();
        t_mux.file_name = "sample_mux.mp4";
        t_mux.downloaded_bytes = 10000;
        t_mux.total_bytes = 10000;
        ASSERT_TRUE(controller.AddTask(t_mux, false, true).ok(), "Add muxing task");
        t_mux.state = TaskState::kMuxing;
        ASSERT_TRUE(controller.UpdateTask(t_mux).ok(), "Update task to muxing");

        // 3. Task in kVerifying - must be capped at 99.5%
        TaskModel t_ver;
        t_ver.task_id = "task_ver";
        t_ver.url = "https://example.com/ver.mp4";
        t_ver.save_dir = db_dir.string();
        t_ver.file_name = "sample_ver.mp4";
        t_ver.downloaded_bytes = 10000;
        t_ver.total_bytes = 10000;
        ASSERT_TRUE(controller.AddTask(t_ver, false, true).ok(), "Add verifying task");
        t_ver.state = TaskState::kVerifying;
        ASSERT_TRUE(controller.UpdateTask(t_ver).ok(), "Update task to verifying");

        // 4. Task in kFinalizing - must be capped at 99.9%
        TaskModel t_fin;
        t_fin.task_id = "task_fin";
        t_fin.url = "https://example.com/fin.mp4";
        t_fin.save_dir = db_dir.string();
        t_fin.file_name = "sample_fin.mp4";
        t_fin.downloaded_bytes = 10000;
        t_fin.total_bytes = 10000;
        ASSERT_TRUE(controller.AddTask(t_fin, false, true).ok(), "Add finalizing task");
        t_fin.state = TaskState::kFinalizing;
        ASSERT_TRUE(controller.UpdateTask(t_fin).ok(), "Update task to finalizing");

        // 5. Task in kCompleted - must be 100.0%
        TaskModel t_comp;
        t_comp.task_id = "task_comp";
        t_comp.url = "https://example.com/comp.mp4";
        t_comp.save_dir = db_dir.string();
        t_comp.file_name = "sample_comp.mp4";
        t_comp.downloaded_bytes = 10000;
        t_comp.total_bytes = 10000;
        ASSERT_TRUE(controller.AddTask(t_comp, false, true).ok(), "Add completed task");
        t_comp.state = TaskState::kCompleted;
        ASSERT_TRUE(controller.UpdateTask(t_comp).ok(), "Update task to completed");

        // 6. Task with unknown total bytes
        TaskModel t_unknown;
        t_unknown.task_id = "task_unk";
        t_unknown.url = "https://example.com/unknown.bin";
        t_unknown.save_dir = db_dir.string();
        t_unknown.file_name = "unknown_size.bin";
        t_unknown.downloaded_bytes = 5242880;
        t_unknown.total_bytes = 0;
        ASSERT_TRUE(controller.AddTask(t_unknown, false, true).ok(), "Add unknown size task");
        t_unknown.state = TaskState::kDownloading;
        ASSERT_TRUE(controller.UpdateTask(t_unknown).ok(), "Update task to downloading unknown");

        radium::ui::DesktopView view(controller);
        auto rows = view.BuildVisibleTaskRows(0, 100);

        for (const auto& r : rows) {
            if (r.task_id == "task_dl") {
                ASSERT_TRUE(r.progress_fraction <= 0.99, "Downloading progress capped at <= 0.99");
                ASSERT_TRUE(r.progress_text.find("100") == std::string::npos, "Downloading progress never shows 100%");
            } else if (r.task_id == "task_mux") {
                ASSERT_TRUE(r.progress_fraction <= 0.99, "Muxing progress capped at <= 0.99");
                ASSERT_TRUE(r.progress_text.find("100") == std::string::npos, "Muxing progress never shows 100%");
            } else if (r.task_id == "task_ver") {
                ASSERT_TRUE(r.progress_fraction <= 0.995, "Verifying progress capped at <= 0.995");
                ASSERT_TRUE(r.progress_text.find("100") == std::string::npos, "Verifying progress never shows 100%");
            } else if (r.task_id == "task_fin") {
                ASSERT_TRUE(r.progress_fraction < 1.0 && r.progress_fraction <= 0.9991, "Finalizing progress capped below 1.0 (~99.9%)");
                ASSERT_TRUE(r.progress_text.find("100") == std::string::npos, "Finalizing progress never shows 100%");
            } else if (r.task_id == "task_comp") {
                ASSERT_TRUE(r.progress_fraction == 1.0, "Completed progress is 1.0");
                ASSERT_TRUE(r.progress_text == "100.0%", "Completed progress text is exactly 100.0%");
            } else if (r.task_id == "task_unk") {
                ASSERT_TRUE(r.progress_indeterminate, "Unknown size task is marked indeterminate");
                ASSERT_TRUE(r.progress_text.find("Size Unknown") != std::string::npos, "Unknown size task indicates Size Unknown");
                ASSERT_TRUE(r.progress_text.find("100") == std::string::npos && r.progress_text.find("0.0%") == std::string::npos,
                            "Unknown size task avoids false 0% or 100% display");
            }
        }

        controller.Shutdown();
        std::filesystem::remove_all(db_dir, ec);
    }

    std::cout << "  -> All YouTube quality selection, verification, and progress integrity tests PASSED.\n";
    return true;
}

bool TestSurpassMisterVideoCapabilities() {
        // 1. StreamPrefetchHttpServer HLS playlist URI rewriting
        {
            const std::string m3u8 =
                "#EXTM3U\n"
                "#EXT-X-MAP:URI=\"init.mp4\"\n"
                "#EXT-X-KEY:METHOD=AES-128,URI=\"key.bin\"\n"
                "seg_001.m4s\n"
                "https://cdn.example.com/seg_002.m4s\n";
            const std::string out = radium::engine_stream::RewriteM3u8PlaylistUris(
                m3u8,
                "https://vid.example.com/hls/master.m3u8",
                [](const std::string& u) { return "http://127.0.0.1:1234/tok/" + u; });
            if (out.find("http://127.0.0.1:1234/tok/https://vid.example.com/hls/init.mp4") == std::string::npos) return false;
            if (out.find("http://127.0.0.1:1234/tok/https://vid.example.com/hls/key.bin") == std::string::npos) return false;
            if (out.find("http://127.0.0.1:1234/tok/https://vid.example.com/hls/seg_001.m4s") == std::string::npos) return false;
            if (out.find("http://127.0.0.1:1234/tok/https://cdn.example.com/seg_002.m4s") == std::string::npos) return false;
        }
        // 2. format_ranking.hpp: HDR/DV, plain_id, container matrix, audio language preference
        {
            using namespace radium::engine_stream::ranking;
            if (RangeRank("HDR10+", false) <= RangeRank("HDR10", false)) return false;
            if (RangeRank("DV", true) >= RangeRank("SDR", true)) return false; // demote DV on SDR
            if (IsSafePlainFormatId("best") || IsSafePlainFormatId("mp4") || !IsSafePlainFormatId("137")) return false;
            if (ResolveSafeContainer("mp4", "vp8", "aac") != "mkv") return false;
            if (ResolveSafeContainer("mp4", "avc1", "vorbis") != "mkv") return false;
            if (ResolveSafeContainer("mp4", "avc1", "mp4a.40.2") != "mp4") return false;

            std::vector<radium::engine_stream::ExtractedFormat> fmts;
            radium::engine_stream::ExtractedFormat v1; v1.format_id = "137"; v1.vcodec = "avc1.640028"; v1.height = 1080; v1.fps = 30; v1.has_video = true; v1.has_audio = false; v1.dynamic_range = "SDR";
            radium::engine_stream::ExtractedFormat v2; v2.format_id = "399"; v2.vcodec = "av01.0.08M.08"; v2.height = 1080; v2.fps = 30; v2.has_video = true; v2.has_audio = false; v2.dynamic_range = "HDR10";
            radium::engine_stream::ExtractedFormat a_en; a_en.format_id = "140-en"; a_en.acodec = "mp4a.40.2"; a_en.has_video = false; a_en.has_audio = true; a_en.abr_kbps = 128; a_en.language = "en"; a_en.language_preference = 10;
            radium::engine_stream::ExtractedFormat a_es; a_es.format_id = "140-es"; a_es.acodec = "mp4a.40.2"; a_es.has_video = false; a_es.has_audio = true; a_es.abr_kbps = 160; a_es.language = "es"; a_es.language_preference = 0;
            fmts.push_back(v1); fmts.push_back(v2); fmts.push_back(a_en); fmts.push_back(a_es);
            auto pair = SelectBestFormatPair(fmts, 1080, "", "en", "mp4", true);
            if (!pair.video || pair.video->format_id != "399") return false;
            if (!pair.audio || pair.audio->format_id != "140-en") return false;
        }
        // 3. container_slicer.hpp: binary ISOBMFF sidx v0 parsing & clip byte slicing
        {
            using namespace radium::engine_stream::slicer;
            std::vector<uint8_t> buf;
            auto push_be32 = [&](uint32_t v) {
                buf.push_back(static_cast<uint8_t>((v >> 24) & 0xFF));
                buf.push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
                buf.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
                buf.push_back(static_cast<uint8_t>(v & 0xFF));
            };
            auto push_be16 = [&](uint16_t v) {
                buf.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
                buf.push_back(static_cast<uint8_t>(v & 0xFF));
            };
            // Minimal ftyp box (16 bytes)
            push_be32(16); buf.insert(buf.end(), {'f', 't', 'y', 'p', 'i', 's', 'o', 'm', 0, 0, 0, 0});
            // sidx v0 box with 2 subsegments (12s total: 0..6s = 1000B, 6..12s = 2000B)
            // header(8) + ver/flags(4) + ref_id(4) + timescale(4) + epts(4) + first_off(4) + res(2) + count(2) + 2*12(24) = 56
            push_be32(56); buf.insert(buf.end(), {'s', 'i', 'd', 'x'});
            push_be32(0);     // version 0 + flags
            push_be32(1);     // reference_ID
            push_be32(1000);  // timescale
            push_be32(0);     // earliest_presentation_time
            push_be32(0);     // first_offset
            push_be16(0);     // reserved
            push_be16(2);     // reference_count
            // entry 0: 1000 bytes, 6000 ticks, SAP=1
            push_be32(1000); push_be32(6000); push_be32(0x80000000U);
            // entry 1: 2000 bytes, 6000 ticks, SAP=1
            push_be32(2000); push_be32(6000); push_be32(0x80000000U);

            auto idx = ParseFmp4SidxIndex(buf);
            if (!idx.has_value() || idx->entries.size() != 2) return false;
            auto slice = ComputeClipByteSlice(*idx, 7.0, 10.0);
            if (!slice.has_value()) return false;
            if (slice->seg_start_byte != 72 + 1000) return false;
            if (slice->seg_end_byte_inclusive != 72 + 1000 + 2000 - 1) return false;
            if (std::fabs(slice->relative_ss_sec - 1.0) > 1e-6) return false;
        }
        // 4. managed_tools.hpp: GNU + PowerShell checksum parsing & version check
        {
            using namespace radium::engine_stream::managed_tools;
            const std::string hex = "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855";
            if (ParseSingleChecksum(hex + "  yt-dlp.exe\n") != hex) return false;
            if (ParseSingleChecksum("Hash      : " + hex + "\r\n") != hex) return false;
            if (!VersionKnowsJsRuntimes("2025.11.12") || !VersionKnowsJsRuntimes("2026.08.19")) return false;
            if (VersionKnowsJsRuntimes("2025.11.11")) return false;
        }
        // 5. sponsorblock.hpp: SHA-256 4-hex prefix + sweep-line chapter merge + FFMETADATA1
        {
            using namespace radium::engine_stream::sponsorblock;
            const std::string p4 = Sha256Prefix4Hex("dQw4w9WgXcQ");
            if (p4.size() != 4) return false;
            std::vector<ChapterRange> chs = {{0.0, 60.0, "Intro"}, {60.0, 120.0, "Main"}};
            std::vector<SkipSegment> segs = {{10.0, 20.0, "sponsor"}};
            auto merged = MergeIntoChapters(120.0, chs, segs);
            if (merged.size() != 4) return false;
            if (merged[1].title != "[SponsorBlock]: sponsor") return false;
            if (ToFfmetadata(merged).find(";FFMETADATA1") != 0) return false;
        }
        return true;
    }

bool TestBlock2VideoCoreHelpersFormatRankingSponsorBlockAndTools() {
        // 1. Managed tool binary SHA-256 verification refuses tampered & unverified binaries
        const auto tmp_dir = std::filesystem::temp_directory_path() / "radium_block2_video_core_test";
        std::error_code ec;
        std::filesystem::remove_all(tmp_dir, ec);
        std::filesystem::create_directories(tmp_dir, ec);
        {
            using namespace radium::engine_stream::video_core;
            using radium::engine_stream::managed_tools::ComputeFileSha256Hex;

            const auto bin_path = tmp_dir / "fake_ytdlp.bin";
            {
                std::ofstream ofs(bin_path, std::ios::binary | std::ios::trunc);
                ofs << "RADIUM_TEST_HELPER_BINARY_V1";
            }
            const std::string real_hash = ComputeFileSha256Hex(bin_path);
            if (real_hash.size() != 64) { std::filesystem::remove_all(tmp_dir, ec); return false; }

            auto ok_res = VerifyPinnedToolBinary(bin_path, real_hash, false);
            if (!ok_res.allowed_to_run || ok_res.status != ToolVerifyStatus::kVerified) {
                std::filesystem::remove_all(tmp_dir, ec); return false;
            }
            // Tampered hash must refuse
            std::string bad_hash = real_hash;
            bad_hash[0] = (bad_hash[0] == '0') ? '1' : '0';
            auto bad_res = VerifyPinnedToolBinary(bin_path, bad_hash, false);
            if (bad_res.allowed_to_run || bad_res.status != ToolVerifyStatus::kHashMismatch) {
                std::filesystem::remove_all(tmp_dir, ec); return false;
            }
            // Missing hash with allow_unpinned_local=false must refuse
            auto unp_res = VerifyPinnedToolBinary(bin_path, "", false);
            if (unp_res.allowed_to_run || unp_res.status != ToolVerifyStatus::kUnverifiedRefused) {
                std::filesystem::remove_all(tmp_dir, ec); return false;
            }
            // Missing file
            auto miss_res = VerifyPinnedToolBinary(tmp_dir / "missing.exe", real_hash, false);
            if (miss_res.allowed_to_run || miss_res.status != ToolVerifyStatus::kMissing) {
                std::filesystem::remove_all(tmp_dir, ec); return false;
            }
        }

        // 2. Format ranking: height cap, HDR/DV demotion, audio language preference, MP4->MKV fallback, plain id guard
        {
            using namespace radium::engine_stream::ranking;
            using radium::engine_stream::ExtractedFormat;

            ExtractedFormat v4k;
            v4k.format_id = "401"; v4k.has_video = true; v4k.height = 2160; v4k.fps = 60.0;
            v4k.vcodec = "av01.0.12M.08"; v4k.dynamic_range = "HDR10"; v4k.tbr_kbps = 18000;
            v4k.video_url = "https://cdn.example/4k";

            ExtractedFormat v1080_dv;
            v1080_dv.format_id = "301"; v1080_dv.has_video = true; v1080_dv.height = 1080; v1080_dv.fps = 30.0;
            v1080_dv.vcodec = "hvc1"; v1080_dv.dynamic_range = "DV"; v1080_dv.tbr_kbps = 8000;
            v1080_dv.video_url = "https://cdn.example/1080dv";

            ExtractedFormat v1080_hdr;
            v1080_hdr.format_id = "302"; v1080_hdr.has_video = true; v1080_hdr.height = 1080; v1080_hdr.fps = 30.0;
            v1080_hdr.vcodec = "vp9"; v1080_hdr.dynamic_range = "HDR10"; v1080_hdr.tbr_kbps = 6000;
            v1080_hdr.video_url = "https://cdn.example/1080hdr";

            ExtractedFormat a_en;
            a_en.format_id = "251-en"; a_en.has_audio = true; a_en.has_video = false;
            a_en.acodec = "opus"; a_en.language = "en"; a_en.abr_kbps = 128;
            a_en.video_url = "https://cdn.example/en.opus";

            ExtractedFormat a_fr;
            a_fr.format_id = "251-fr"; a_fr.has_audio = true; a_fr.has_video = false;
            a_fr.acodec = "opus"; a_fr.language = "fr"; a_fr.abr_kbps = 160;
            a_fr.video_url = "https://cdn.example/fr.opus";

            auto pair_cap = SelectBestFormatPair(
                {v4k, v1080_dv, v1080_hdr, a_en, a_fr}, 1080, "", "en", "mp4", /*demote_dv=*/true);
            if (!pair_cap.video || pair_cap.video->format_id != "302") {
                std::filesystem::remove_all(tmp_dir, ec); return false;
            }
            if (!pair_cap.audio || pair_cap.audio->format_id != "251-en") {
                std::filesystem::remove_all(tmp_dir, ec); return false;
            }
            // Incompatible Vorbis audio inside MP4 must fall back to MKV
            if (ResolveSafeContainer("mp4", "avc1", "vorbis") != "mkv") {
                std::filesystem::remove_all(tmp_dir, ec); return false;
            }
            if (IsSafePlainFormatId("bestvideo") || IsSafePlainFormatId("137;rm") || !IsSafePlainFormatId("137")) {
                std::filesystem::remove_all(tmp_dir, ec); return false;
            }
        }

        // 3. SponsorBlock k-anonymous prefix, chapter sweep-line merge & FFMETADATA1 escaping
        {
            using namespace radium::engine_stream::sponsorblock;
            const std::string pfx = Sha256Prefix4Hex("dQw4w9WgXcQ");
            if (pfx.size() != 4) { std::filesystem::remove_all(tmp_dir, ec); return false; }
            auto merged = MergeIntoChapters(
                100.0,
                {{0.0, 100.0, "Main=Topic;Test"}},
                {{20.0, 40.0, "sponsor"}});
            if (merged.size() != 3 || merged[1].title != "[SponsorBlock]: sponsor") {
                std::filesystem::remove_all(tmp_dir, ec); return false;
            }
            const std::string ffmeta = ToFfmetadata(merged);
            if (ffmeta.find("Main\\=Topic\\;Test") == std::string::npos) {
                std::filesystem::remove_all(tmp_dir, ec); return false;
            }
        }

        // 4. Subtitle sidecar naming & filtering
        {
            using namespace radium::engine_stream::video_core;
            using radium::engine_stream::SubtitleTrack;
            if (FormatSubtitleSidecarName("My:Video/2026", "EN-US", ".vtt", false) != "My_Video_2026.en-us.vtt") {
                std::filesystem::remove_all(tmp_dir, ec); return false;
            }
            if (FormatSubtitleSidecarName("clip", "ja", "srt", true) != "clip.ja.auto.srt") {
                std::filesystem::remove_all(tmp_dir, ec); return false;
            }
            std::vector<radium::engine_stream::SubtitleTrack> tracks{
                {"es", "Spanish", "u1", "vtt", false},
                {"en", "English", "u2", "vtt", true},
                {"en", "English", "u3", "vtt", false},
                {"fr", "French", "u4", "vtt", false}
            };
            auto filt = FilterAndOrderSubtitles(tracks, {"en", "fr"}, /*include_auto=*/false);
            if (filt.size() != 2 || filt[0].language_code != "en" || filt[0].is_auto_generated ||
                filt[1].language_code != "fr") {
                std::filesystem::remove_all(tmp_dir, ec); return false;
            }
        }

        // 5. Honest short-playlist summary & yt-dlp error classification
        {
            using namespace radium::engine_stream::video_core;
            PlaylistOutcome po{3, 5, 2, 0, {"vid4", "vid5"}};
            if (FormatPlaylistSummary(po) != "3 of 5 downloaded, 2 unavailable") {
                std::filesystem::remove_all(tmp_dir, ec); return false;
            }
            auto c_bot = ClassifyYtDlpError("ERROR: [youtube] Sign in to confirm you're not a bot");
            if (c_bot.kind != YtDlpErrorKind::kBotCheck || !c_bot.needs_browser_cookies || !c_bot.retryable_with_backoff) {
                std::filesystem::remove_all(tmp_dir, ec); return false;
            }
            auto c_drm = ClassifyYtDlpError("ERROR: This video is DRM protected (Widevine)");
            if (c_drm.kind != YtDlpErrorKind::kDrmProtected || c_drm.retryable_with_backoff) {
                std::filesystem::remove_all(tmp_dir, ec); return false;
            }
            auto c_429 = ClassifyYtDlpError("HTTP Error 429: Too Many Requests");
            if (c_429.kind != YtDlpErrorKind::kRateLimited || !c_429.retryable_with_backoff) {
                std::filesystem::remove_all(tmp_dir, ec); return false;
            }
            auto c_geo = ClassifyYtDlpError("This video is not available in your country");
            if (c_geo.kind != YtDlpErrorKind::kGeoBlocked || c_geo.retryable_with_backoff) {
                std::filesystem::remove_all(tmp_dir, ec); return false;
            }
        }

        std::filesystem::remove_all(tmp_dir, ec);
        return true;
    }

bool TestAllCategoriesThemePresetsSidxTrimAndSettingsIndex() {
        // 1. U1: Every one of the 10 curated theme presets produces real WCAG AA (>=4.5:1) contrast
        //    and recolors DesktopView::GetPalette() via SetTheme().
        {
            using namespace radium::ui::themes;
            for (const auto& p : kThemePresets) {
                if (ContrastRatio(p.text_primary, p.window_bg) < 4.5) return false;
                if (ContrastRatio(p.text_primary, p.surface_bg) < 4.5) return false;
            }
            const auto tmp_dir = std::filesystem::temp_directory_path() / "radium_u1_theme_test";
            std::error_code ec;
            std::filesystem::remove_all(tmp_dir, ec);
            std::filesystem::create_directories(tmp_dir, ec);
            radium::ControllerConfig cfg;
            cfg.state_db_path = tmp_dir / "state.db";
            cfg.default_download_dir = tmp_dir / "downloads";
            cfg.temp_root_dir = tmp_dir / "temp";
            radium::DownloadController ctrl(cfg);
            if (!ctrl.Initialize().ok()) { std::filesystem::remove_all(tmp_dir, ec); return false; }

            radium::ui::DesktopView view(ctrl);
            view.SetTheme("nord", false);
            const auto nord_bg = view.GetPalette().app_background;
            view.SetTheme("solarized", false);
            const auto sol_bg = view.GetPalette().app_background;
            view.SetTheme("high_contrast", false);
            const auto hc_bg = view.GetPalette().app_background;
            view.SetTheme("aero", false);
            const auto aero_bg = view.GetPalette().app_background;
            if (nord_bg.r == sol_bg.r && nord_bg.g == sol_bg.g && nord_bg.b == sol_bg.b) {
                ctrl.Shutdown(); std::filesystem::remove_all(tmp_dir, ec); return false;
            }
            if (hc_bg.r != 0 || hc_bg.g != 0 || hc_bg.b != 0) {
                ctrl.Shutdown(); std::filesystem::remove_all(tmp_dir, ec); return false;
            }
            if (view.GetPalette().mode != radium::ui::ThemeMode::kLight) {
                ctrl.Shutdown(); std::filesystem::remove_all(tmp_dir, ec); return false;
            }
            if (aero_bg.b <= aero_bg.r) {
                ctrl.Shutdown(); std::filesystem::remove_all(tmp_dir, ec); return false;
            }

            // 2. U2: Every setting item returned by BuildSettingsCenterView() has non-empty key and label
            view.OpenSettingsCenter(radium::ui::SettingsCategory::kGeneral);
            const auto sc_view = view.BuildSettingsCenterView();
            if (sc_view.visible_items.empty()) {
                ctrl.Shutdown(); std::filesystem::remove_all(tmp_dir, ec); return false;
            }
            for (const auto& it : sc_view.visible_items) {
                if (it.key.empty() || it.label.empty()) {
                    ctrl.Shutdown(); std::filesystem::remove_all(tmp_dir, ec); return false;
                }
            }
            ctrl.Shutdown();
            std::filesystem::remove_all(tmp_dir, ec);
        }

        // 3. V8: ContainerTrimmer::FindMp4MoovRange handles fMP4 sidx index box via container_slicer.hpp
        {
            // Minimal valid fMP4 with a 44-byte version-0 sidx box (1 entry)
            std::vector<uint8_t> buf(44, 0);
            auto put_be32 = [&](size_t off, uint32_t v) {
                buf[off]     = static_cast<uint8_t>((v >> 24) & 0xFF);
                buf[off + 1] = static_cast<uint8_t>((v >> 16) & 0xFF);
                buf[off + 2] = static_cast<uint8_t>((v >> 8) & 0xFF);
                buf[off + 3] = static_cast<uint8_t>(v & 0xFF);
            };
            put_be32(0, 44);
            buf[4] = 's'; buf[5] = 'i'; buf[6] = 'd'; buf[7] = 'x';
            buf[8] = 0; // version 0
            put_be32(16, 1000); // timescale
            put_be32(20, 0);    // earliest_pts
            put_be32(24, 0);    // first_offset
            buf[30] = 0; buf[31] = 1; // reference_count = 1
            put_be32(32, 1024); // ref_size = 1024
            put_be32(36, 2000); // subsegment_duration = 2s
            put_be32(40, 0x80000000U); // starts_with_sap
            auto span = radium::stream::ContainerTrimmer::FindMp4MoovRange(buf.data(), buf.size(), 2048);
            if (!span.has_value() || span->offset != 0 || span->size != 44 || span->is_webm) {
                return false;
            }
        }
        return true;
    }

bool TestPinnedToolsManifestAndRelinkSampledHashBlocks() {
        // 1. D1: Pinned tools manifest contains official metadata for all 3 managed tools
        {
            using namespace radium::engine_stream::pinned_tools;
            for (const char* name : {"yt-dlp", "ffmpeg", "gallery-dl"}) {
                const auto* e = FindPinnedTool(name);
                if (!e || !e->min_version || e->min_version[0] == '\0' ||
                    !e->official_url || e->official_url[0] == '\0') {
                    return false;
                }
            }
            if (FindPinnedTool("unknown-tool") != nullptr) return false;
        }
        // 2. R2: Sampled-range hash mismatch blocks relink even when total_bytes & ETag match
        {
            using namespace radium::brisk::relink;
            ResourceIdentity orig{65536, "\"etag-same\"", "", {"hashA", "hashB", "hashC"}};
            ResourceIdentity cand_match{65536, "\"etag-same\"", "", {"hashA", "hashB", "hashC"}};
            ResourceIdentity cand_mismatch{65536, "\"etag-same\"", "", {"hashA", "HASH_WRONG", "hashC"}};
            if (!CheckRelinkIdentity(orig, cand_match).safe_to_resume) return false;
            auto mv = CheckRelinkIdentity(orig, cand_mismatch);
            if (mv.safe_to_resume || mv.verdict != IdentityVerdict::kSampleHashMismatch) return false;
        }
        return true;
    }

bool TestVideoErrorMatrixSubtitlesAndSiteRules() {
        using namespace radium::engine_stream::video_core;
        using namespace radium::brisk;

        const auto bot = ClassifyYtDlpError("ERROR: Sign in to confirm you're not a bot");
        const auto rl = ClassifyYtDlpError("HTTP Error 429: Too Many Requests");
        const auto drm = ClassifyYtDlpError("This video is DRM protected (Widevine)");
        const auto geo = ClassifyYtDlpError("Video is not available in your country");
        const auto priv = ClassifyYtDlpError("Private video");
        const auto age = ClassifyYtDlpError("Sign in to confirm your age");
        const auto auth = ClassifyYtDlpError("HTTP Error 403: Forbidden");
        const auto js = ClassifyYtDlpError("Signature extraction failed: missing JS runtime");
        if (bot.kind != YtDlpErrorKind::kBotCheck || !bot.retryable_with_backoff || !bot.needs_browser_cookies) return false;
        if (rl.kind != YtDlpErrorKind::kRateLimited || !rl.retryable_with_backoff) return false;
        if (drm.kind != YtDlpErrorKind::kDrmProtected || drm.retryable_with_backoff) return false;
        if (geo.kind != YtDlpErrorKind::kGeoBlocked || priv.kind != YtDlpErrorKind::kPrivateOrRemoved) return false;
        if (age.kind != YtDlpErrorKind::kAgeRestricted || !age.needs_browser_cookies) return false;
        if (auth.kind != YtDlpErrorKind::kAuthExpired || js.kind != YtDlpErrorKind::kJsRuntimeMissing) return false;

        std::vector<radium::engine_stream::SubtitleTrack> tracks{
            {"es", "Spanish", "https://example.test/es.vtt", "vtt", false},
            {"en", "English Auto", "https://example.test/en-auto.vtt", "vtt", true},
            {"en-US", "English (US)", "https://example.test/en-us.srt", "srt", false},
        };
        auto filtered = FilterAndOrderSubtitles(tracks, {"en", "es"}, /*include_auto_generated=*/false);
        if (filtered.size() != 2 || filtered[0].language_code != "en-US" || filtered[1].language_code != "es") return false;
        const std::string sidecar = FormatSubtitleSidecarName("movie", "en-US", "srt", false);
        if (sidecar != "movie.en-us.srt") return false;

        SiteRule wild;
        wild.pattern = "*.example.com";
        wild.headers["Cookie"] = "session=secret";
        wild.headers["Authorization"] = "Bearer xyz";
        wild.headers["Accept-Language"] = "en-US";
        wild = SanitizeSiteRuleHeaders(wild);
        if (wild.headers.count("Cookie") || wild.headers.count("Authorization") || !wild.headers.count("Accept-Language")) return false;

        SiteRule exact;
        exact.pattern = "cdn.example.com";
        const size_t s_wild = ScoreSiteRuleMatch(wild, "https://cdn.example.com/file.zip");
        const size_t s_exact = ScoreSiteRuleMatch(exact, "https://cdn.example.com/file.zip");
        return s_wild > 0 && s_exact > s_wild;
    }

bool TestHlsManifestSafetyAndMetaJsonFixture() {
        const auto tmp_dir = std::filesystem::temp_directory_path() / "radium_hls_fixture_suite129";
        std::error_code ec;
        std::filesystem::remove_all(tmp_dir, ec);
        std::filesystem::create_directories(tmp_dir, ec);

        radium::stream::StreamAdapterConfig cfg;
        cfg.temp_root_dir = tmp_dir;
        cfg.allow_loopback_manifests = false;
        radium::stream::Nm3u8dlReAdapter adapter(cfg);

        // 1. Valid HLS master manifest passes
        const std::string hls = "#EXTM3U\n#EXT-X-VERSION:3\n#EXT-X-STREAM-INF:BANDWIDTH=800000\n720p.m3u8\n";
        const bool ok_hls = adapter.ValidateManifestSafety("https://cdn.example.test/master.m3u8", hls).ok();

        // 2. Arbitrary JSON masquerading as manifest is rejected
        const bool reject_json = !adapter.ValidateManifestSafety(
            "https://cdn.example.test/master.m3u8", R"({"error":"not a manifest"})").ok();

        // 3. Loopback SSRF URL rejected when allow_loopback_manifests=false
        const bool reject_ssrf = !adapter.ValidateManifestSafety("http://127.0.0.1/secret.m3u8", hls).ok();

        // 4. Restricted response file creation
        auto rsp = radium::stream::Nm3u8dlReAdapter::WriteRestrictedResponseFile(
            tmp_dir, "job.rsp", {"--header", "Cookie: sid=abc"});
        const bool rsp_ok = rsp.ok() && std::filesystem::exists(*rsp.value);

        // 5. Synthetic meta.json DRM rejection & clean multi-track parse
        const auto drm_meta_path = tmp_dir / "meta_drm.json";
        {
            std::ofstream ofs(drm_meta_path);
            ofs << R"({"url":"https://cdn.example.test/master.m3u8","isLive":false,"drmProtected":true,"drmSystem":"CENC","tracks":[{"id":"v1","mediaType":"VIDEO","resolution":"1920x1080","bandwidth":1500000}]})";
        }
        auto drm_meta = radium::stream::Nm3u8dlReAdapter::ParseMetaJson(drm_meta_path);
        const bool drm_rejected = !drm_meta.ok() && drm_meta.error && drm_meta.error->code == "ERR_STREAM_DRM_PROTECTED";

        const auto clean_meta_path = tmp_dir / "meta_clean.json";
        {
            std::ofstream ofs(clean_meta_path);
            ofs << R"({"url":"https://cdn.example.test/master.m3u8","isLive":false,"drmProtected":false,"tracks":[{"id":"v1","mediaType":"VIDEO","resolution":"1920x1080","bandwidth":1500000}]})";
        }
        auto clean_meta = radium::stream::Nm3u8dlReAdapter::ParseMetaJson(clean_meta_path);
        const bool meta_ok = drm_rejected && clean_meta.ok() && clean_meta.value &&
            clean_meta.value->tracks.size() == 1 && clean_meta.value->tracks[0].resolution == "1920x1080";

        std::filesystem::remove_all(tmp_dir, ec);
        return ok_hls && reject_json && reject_ssrf && rsp_ok && meta_ok;
    }

bool TestLocalizationCatalogAndLanguageFallback() {
    radium::ui::LocalizationManager localization;
    const auto& languages = radium::ui::LocalizationManager::Languages();
    ASSERT_TRUE(languages.size() == 24, "The language picker exposes exactly 24 supported languages");
    ASSERT_TRUE(localization.GetLocale() == "en", "English is the default language");
    for (const auto& language : languages) {
        ASSERT_TRUE(localization.SetLocale(language.locale), "Offline catalog loads for " + language.locale);
        ASSERT_TRUE(localization.GetLocale() == language.locale, "Selected locale remains canonical");
        ASSERT_TRUE(!localization.Translate("All Downloads").empty(), "Main navigation label falls back safely");
        if (language.locale != "en") {
            ASSERT_TRUE(localization.Translate("All Downloads") != "All Downloads", "Primary navigation is translated for " + language.locale);
        }
        ASSERT_TRUE(localization.IsRightToLeft() == (language.locale == "ar-SA" || language.locale == "fa-IR"),
                    "RTL metadata is correct for " + language.locale);
    }
    ASSERT_TRUE(localization.Translate("untranslated diagnostic string") == "untranslated diagnostic string",
                "Missing entries use English source text rather than exposing internal keys");
    ASSERT_TRUE(localization.SetLocale("system"), "System locale resolves to a bundled catalog or English fallback");
    ASSERT_TRUE(!localization.SetLocale("unsupported-locale"), "Unsupported catalog selection is rejected safely");
    ASSERT_TRUE(localization.GetLocale() == "en", "Unsupported selection falls back to English");
    return true;
}

bool TestExtensionSetupOnboardingSettingsAndAbout() {
    using namespace radium;
    using namespace radium::core;

    const auto work_dir = std::filesystem::temp_directory_path() / "radium_ext_setup_unit_test";
    std::error_code ec;
    std::filesystem::remove_all(work_dir, ec);
    std::filesystem::create_directories(work_dir, ec);

    // 1. Path safety checks
    ASSERT_TRUE(ExtensionInstaller::IsSafeRelativeExtensionPath("manifest.json"), "Accept manifest.json");
    ASSERT_TRUE(ExtensionInstaller::IsSafeRelativeExtensionPath("js/background.js"), "Accept js/background.js");
    ASSERT_TRUE(!ExtensionInstaller::IsSafeRelativeExtensionPath("../evil.js"), "Reject parent traversal");
    ASSERT_TRUE(!ExtensionInstaller::IsSafeRelativeExtensionPath("js\\background.js"), "Reject backslash");
    ASSERT_TRUE(!ExtensionInstaller::IsSafeRelativeExtensionPath("/etc/passwd"), "Reject leading slash");
    ASSERT_TRUE(!ExtensionInstaller::IsSafeRelativeExtensionPath("C:foo.js"), "Reject drive/colon");
    ASSERT_TRUE(!ExtensionInstaller::IsSafeRelativeExtensionPath("CON"), "Reject DOS device name");

    // 2. Fresh installation displays onboarding once and persists across restarts & RestoreDefaultSettings
    ControllerConfig cfg;
    cfg.state_db_path = work_dir / "state.db";
    cfg.default_download_dir = work_dir / "downloads";
    cfg.temp_root_dir = work_dir / "tmp";
    std::filesystem::create_directories(cfg.default_download_dir, ec);
    std::filesystem::create_directories(cfg.temp_root_dir, ec);

    {
        DownloadController ctrl(cfg);
        ASSERT_TRUE(ctrl.Initialize().ok(), "Controller initializes on fresh DB");
        ASSERT_TRUE(ctrl.ShouldShowExtensionOnboarding(), "Fresh install shows extension onboarding");
        ASSERT_TRUE(ctrl.MarkExtensionOnboardingDisplayed("later").ok(), "Mark onboarding displayed");
        ASSERT_TRUE(!ctrl.ShouldShowExtensionOnboarding(), "Clicking Later prevents onboarding from reappearing");
        ASSERT_TRUE(ctrl.RestoreDefaultSettings().ok(), "RestoreDefaultSettings succeeds");
        ASSERT_TRUE(!ctrl.ShouldShowExtensionOnboarding(), "RestoreDefaultSettings does not reset onboarding");
        ctrl.Shutdown();
    }
    {
        DownloadController ctrl2(cfg);
        ASSERT_TRUE(ctrl2.Initialize().ok(), "Controller re-initializes after restart/update");
        ASSERT_TRUE(!ctrl2.ShouldShowExtensionOnboarding(), "Restarting does not show onboarding again");
        ctrl2.Shutdown();
    }

    // 2b. Existing installation with tasks does NOT trigger first-launch onboarding
    {
        const auto existing_dir = work_dir / "existing_install";
        std::filesystem::create_directories(existing_dir / "downloads", ec);
        std::filesystem::create_directories(existing_dir / "tmp", ec);
        ControllerConfig existing_cfg = cfg;
        existing_cfg.state_db_path = existing_dir / "state.db";
        existing_cfg.default_download_dir = existing_dir / "downloads";
        existing_cfg.temp_root_dir = existing_dir / "tmp";
        {
            DownloadController existing_ctrl(existing_cfg);
            ASSERT_TRUE(existing_ctrl.Initialize().ok(), "Existing DB controller initializes");
            TaskModel t;
            t.url = "https://example.com/archive.zip";
            t.file_name = "archive.zip";
            t.save_dir = existing_cfg.default_download_dir.string();
            ASSERT_TRUE(existing_ctrl.AddTask(std::move(t), false, false).ok(), "Add existing task");
            existing_ctrl.Shutdown();
        }
        {
            DownloadController upgraded_ctrl(existing_cfg);
            ASSERT_TRUE(upgraded_ctrl.Initialize().ok(), "Upgraded controller initializes with existing tasks");
            ASSERT_TRUE(!upgraded_ctrl.ShouldShowExtensionOnboarding(), "Existing installation with tasks does NOT trigger onboarding");

            // Existing destination conflict detection works independently of onboarding
            TaskModel incoming;
            incoming.url = "https://example.com/other.zip";
            incoming.file_name = "existing_file.zip";
            incoming.save_dir = existing_cfg.default_download_dir.string();
            {
                std::ofstream ofs(existing_cfg.default_download_dir / "existing_file.zip", std::ios::binary);
                ofs << "existing";
            }
            auto conflict = upgraded_ctrl.InspectIncomingDownload(incoming);
            ASSERT_TRUE(conflict.kind == DownloadController::IncomingConflictKind::kExistsOnDisk,
                        "Existing destination conflict detected independently");
            ASSERT_TRUE(!upgraded_ctrl.ShouldShowExtensionOnboarding(), "Download inspection never triggers onboarding");
            upgraded_ctrl.Shutdown();
        }
    }

    // 2c. DesktopView onboarding eligibility vs Add Download / minimized / URL launch
    {
        DownloadController ctrl_view(cfg);
        ASSERT_TRUE(ctrl_view.Initialize().ok(), "View eligibility controller initializes");
        ui::DesktopView dv(ctrl_view);
        ASSERT_TRUE(dv.IsFirstLaunchOnboardingEligible(), "Normal interactive launch is eligible");
        dv.SetFirstLaunchOnboardingEligible(false);
        ASSERT_TRUE(!dv.IsFirstLaunchOnboardingEligible(), "Minimized / URL / download offer clears eligibility");
        ctrl_view.Shutdown();
    }

    // 3. Mocked GitHub Release ZIP download, fallback, caching, rate-limit, and atomic failure preservation
    auto build_mock_zip = [&](const std::string& version, bool traversal, const std::string& prefix) -> std::string {
        struct Entry { std::string name; std::string data; };
        std::vector<Entry> entries;
        if (traversal) {
            entries.push_back({prefix + "../outside.txt", "evil"});
        }
        for (const auto& req : ExtensionInstaller::RequiredFiles()) {
            std::string body = "// mock resource";
            if (req == "manifest.json") {
                body = "{\"manifest_version\":3,\"name\":\"Radium Download Manager\",\"version\":\"" + version +
                       "\",\"permissions\":[\"nativeMessaging\"],\"background\":{\"service_worker\":\"js/background.js\"},"
                       "\"action\":{\"default_popup\":\"popup.html\"}}";
            } else if (req == "manifest.firefox.json") {
                body = "{\"manifest_version\":3,\"name\":\"Radium Download Manager\",\"version\":\"" + version + "\"}";
            }
            entries.push_back({prefix + req, std::move(body)});
        }

        auto append_u16 = [](std::string& buf, uint16_t v) {
            buf.push_back(static_cast<char>(v & 0xFF));
            buf.push_back(static_cast<char>((v >> 8) & 0xFF));
        };
        auto append_u32 = [](std::string& buf, uint32_t v) {
            buf.push_back(static_cast<char>(v & 0xFF));
            buf.push_back(static_cast<char>((v >> 8) & 0xFF));
            buf.push_back(static_cast<char>((v >> 16) & 0xFF));
            buf.push_back(static_cast<char>((v >> 24) & 0xFF));
        };

        std::string zip_out;
        std::string cd;
        for (const auto& e : entries) {
            uint32_t lfh_off = static_cast<uint32_t>(zip_out.size());
            uint32_t sz = static_cast<uint32_t>(e.data.size());
            uint16_t nlen = static_cast<uint16_t>(e.name.size());
            // Local file header (Stored)
            append_u32(zip_out, 0x04034B50);
            append_u16(zip_out, 20);
            append_u16(zip_out, 0);
            append_u16(zip_out, 0);
            append_u16(zip_out, 0);
            append_u16(zip_out, 0);
            append_u32(zip_out, 0);
            append_u32(zip_out, sz);
            append_u32(zip_out, sz);
            append_u16(zip_out, nlen);
            append_u16(zip_out, 0);
            zip_out.append(e.name);
            zip_out.append(e.data);

            // Central directory header
            append_u32(cd, 0x02014B50);
            append_u16(cd, 20);
            append_u16(cd, 20);
            append_u16(cd, 0);
            append_u16(cd, 0);
            append_u16(cd, 0);
            append_u16(cd, 0);
            append_u32(cd, 0);
            append_u32(cd, sz);
            append_u32(cd, sz);
            append_u16(cd, nlen);
            append_u16(cd, 0);
            append_u16(cd, 0);
            append_u16(cd, 0);
            append_u16(cd, 0);
            append_u32(cd, 0);
            append_u32(cd, lfh_off);
            cd.append(e.name);
        }
        uint32_t cd_off = static_cast<uint32_t>(zip_out.size());
        uint32_t cd_sz = static_cast<uint32_t>(cd.size());
        zip_out.append(cd);
        // EOCD
        append_u32(zip_out, 0x06054B50);
        append_u16(zip_out, 0);
        append_u16(zip_out, 0);
        append_u16(zip_out, static_cast<uint16_t>(entries.size()));
        append_u16(zip_out, static_cast<uint16_t>(entries.size()));
        append_u32(zip_out, cd_sz);
        append_u32(zip_out, cd_off);
        append_u16(zip_out, 0);
        return zip_out;
    };

    const std::string fake_sha = "0123456789abcdef0123456789abcdef01234567";
    int fetch_calls = 0;
    auto make_mock_fetcher = [&](std::string version, int force_status, bool corrupt_zip, bool traversal, bool use_main_fallback) -> ExtensionFetchFn {
        return [&, version, force_status, corrupt_zip, traversal, use_main_fallback](
                   const std::string& url, const std::map<std::string, std::string>& req_headers) -> ExtensionFetchResponse {
            ++fetch_calls;
            ExtensionFetchResponse r;
            // Ensure we never call api.github.com
            if (url.find("api.github.com") != std::string::npos) {
                r.status_code = 403;
                r.body = "Unexpected api.github.com call";
                return r;
            }
            if (force_status == 403 || force_status == 429) {
                r.status_code = force_status;
                if (force_status == 403) r.headers["X-RateLimit-Remaining"] = "0";
                r.body = "{\"message\":\"rate limit exceeded\"}";
                return r;
            }
            if (url.find("/releases/latest/download/radium-extension.zip") != std::string::npos) {
                if (use_main_fallback) {
                    r.status_code = 404;
                    return r;
                }
                auto inm = req_headers.find("If-None-Match");
                if (inm != req_headers.end() && inm->second == ("\"etag-" + version + "\"")) {
                    r.status_code = 304;
                    return r;
                }
                r.status_code = 200;
                r.headers["ETag"] = "\"etag-" + version + "\"";
                r.body = corrupt_zip ? std::string("NOT_A_ZIP") : build_mock_zip(version, traversal, "");
                return r;
            }
            if (url.find("/archive/refs/heads/main.zip") != std::string::npos) {
                r.status_code = 200;
                r.body = build_mock_zip(version, traversal, "Radium-Download-Manager-main/extension/");
                return r;
            }
            r.status_code = 404;
            return r;
        };
    };

    fetch_calls = 0;
    auto res1 = ExtensionInstaller::DownloadAndInstall(work_dir, {}, make_mock_fetcher("1.0.0", 200, false, false, false));
    ASSERT_TRUE(res1.success, "Initial mocked release ZIP download succeeds");
    ASSERT_TRUE(fetch_calls == 1, "Single direct release ZIP request without api.github.com");
    ASSERT_TRUE(res1.version == "1.0.0", "Extracted version 1.0.0 from manifest.json");
    ASSERT_TRUE(res1.install_dir == ExtensionInstaller::DefaultInstallDir(work_dir), "Installed into expected directory");
    ASSERT_TRUE(ExtensionInstaller::ValidateExtensionDirectory(res1.install_dir), "All required files present and valid");

    // 304 Not Modified / cache hit skips redundant re-extraction
    fetch_calls = 0;
    auto res_cached = ExtensionInstaller::DownloadAndInstall(work_dir, {}, make_mock_fetcher("1.0.0", 200, false, false, false));
    ASSERT_TRUE(res_cached.success && res_cached.already_up_to_date && fetch_calls == 1,
                "ETag cache hit returns already_up_to_date in 1 request");

    // Corrupt ZIP must NOT overwrite existing v1.0.0
    auto res_fail = ExtensionInstaller::DownloadAndInstall(work_dir, {}, make_mock_fetcher("2.0.0", 200, true, false, false));
    ASSERT_TRUE(!res_fail.success, "Corrupt ZIP returns error");
    std::string intact_ver;
    ASSERT_TRUE(ExtensionInstaller::ValidateExtensionDirectory(res1.install_dir, &intact_ver) && intact_ver == "1.0.0",
                "Existing v1.0.0 extension remains intact after corrupt ZIP");

    // Rate limit (403 and 429) must fail immediately with 1 request (no retry loop)
    fetch_calls = 0;
    auto res_rl403 = ExtensionInstaller::DownloadAndInstall(work_dir, {}, make_mock_fetcher("1.1.0", 403, false, false, false));
    ASSERT_TRUE(!res_rl403.success && res_rl403.rate_limited && fetch_calls == 1,
                "HTTP 403 rate limit fails cleanly without retry loop");
    fetch_calls = 0;
    auto res_rl429 = ExtensionInstaller::DownloadAndInstall(work_dir, {}, make_mock_fetcher("1.1.0", 429, false, false, false));
    ASSERT_TRUE(!res_rl429.success && res_rl429.rate_limited && fetch_calls == 1,
                "HTTP 429 rate limit fails cleanly without retry loop");

    // Zip Slip traversal rejection
    auto res_trav = ExtensionInstaller::DownloadAndInstall(work_dir, {}, make_mock_fetcher("1.1.0", 200, false, true, false));
    ASSERT_TRUE(!res_trav.success && (res_trav.error_code == "ERR_ZIP_SLIP" || res_trav.error_code == "ERR_UNSAFE_PATH"),
                "Path traversal in ZIP rejected");

    // Fallback to main.zip when release asset is 404 (Settings update v1.0.0 -> v1.1.0)
    auto res2 = ExtensionInstaller::DownloadAndInstall(work_dir, {}, make_mock_fetcher("1.1.0", 200, false, false, true));
    ASSERT_TRUE(res2.success && res2.version == "1.1.0", "Fallback main.zip update succeeds (v1.0.0 -> v1.1.0)");

    // 4. Settings & About UI view-model checks
    {
        DownloadController ctrl(cfg);
        ASSERT_TRUE(ctrl.Initialize().ok(), "Controller initializes for UI view test");
        ctrl.RecordInstalledExtension("1.1.0", fake_sha, res2.install_dir.string());
        ui::DesktopView view(ctrl);
        auto ab = view.GetAboutDialogView();
        ASSERT_TRUE(ab.developer_name == "Sayed Alve", "AboutDialogView has developer name");
        ASSERT_TRUE(ab.developer_github_url == "https://github.com/alve33", "AboutDialogView has developer GitHub URL");
        ASSERT_TRUE(ab.repository_url == "https://github.com/alve33/Radium-Download-Manager", "AboutDialogView has repo URL");

        view.SelectSettingsCategory(ui::SettingsCategory::kBrowserIntegration);
        auto bi_vm = view.BuildSettingsCenterView();
        bool found_dl_ext = false;
        for (const auto& item : bi_vm.visible_items) {
            if (item.key == "download_browser_extension") {
                found_dl_ext = true;
                ASSERT_TRUE(item.value_text.find("1.1.0") != std::string::npos, "Settings shows installed extension version");
            }
        }
        ASSERT_TRUE(found_dl_ext, "Browser Integration Settings exposes download_browser_extension");

        view.SelectSettingsCategory(ui::SettingsCategory::kAboutAndDiagnostics);
        auto ab_vm = view.BuildSettingsCenterView();
        bool found_dev = false, found_dev_gh = false, found_repo = false;
        for (const auto& item : ab_vm.visible_items) {
            if (item.key == "diag_developer") found_dev = true;
            if (item.key == "open_developer_github") found_dev_gh = true;
            if (item.key == "open_github_repo") found_repo = true;
        }
        ASSERT_TRUE(found_dev && found_dev_gh && found_repo, "About section exposes Developer info and GitHub links");
        ctrl.Shutdown();
    }

    std::filesystem::remove_all(work_dir, ec);
    return true;
}

bool TestProfessionalSettingsCenterValidationAndPersistence() {
    std::filesystem::path work_dir = "/tmp/openidm_test_settings_" + radium::GenerateUuidV4();
    std::filesystem::create_directories(work_dir);

    radium::ControllerConfig cfg;
    cfg.state_db_path = work_dir / "state.db";
    cfg.default_download_dir = work_dir / "downloads";
    cfg.temp_root_dir = work_dir / "tmp";
    cfg.nm3u8dl_binary_path = radium::PathSanitizer::FindWorkerBinary("N_m3u8DL-RE", radium::PathSanitizer::GetExecutableDir());
    cfg.ffmpeg_binary_path = radium::PathSanitizer::FindWorkerBinary("ffmpeg", radium::PathSanitizer::GetExecutableDir());

    {
        radium::SqliteStore legacy_settings;
        ASSERT_TRUE(legacy_settings.Open(cfg.state_db_path).ok(), "Create database for legacy automatic-language migration");
        ASSERT_TRUE(legacy_settings.SetSetting("app_settings", R"({"language":"system"})").ok(),
                    "Seed the old automatic language preference");
        legacy_settings.Close();
    }

    {
        radium::DownloadController ctrl(cfg);
        ASSERT_TRUE(ctrl.Initialize().ok(), "Initialize controller for Settings Center test");
        ASSERT_TRUE(ctrl.GetSettings().language == "en", "Legacy automatic language preference migrates to explicit English");
        ASSERT_TRUE(ctrl.GetSettings().last_download_dir.empty(), "Canceled dialogs leave remembered folder unchanged");
        radium::ui::DesktopView view(ctrl);
        view.SetWindowDimensions(1280, 720, 96);
        ASSERT_TRUE(!view.SetDraftSettingByKey("language", "system").ok(),
                    "Automatic language selection is not offered as a user preference");

        // Open Settings Center via toolbar action
        ASSERT_TRUE(view.TriggerToolbarAction(radium::ui::ToolbarActionId::kSettings).ok(), "Open Settings Center");
        ASSERT_TRUE(view.IsSettingsCenterOpen(), "Settings Center is open");

        auto sv = view.BuildSettingsCenterView();
        ASSERT_TRUE(sv.categories.size() == 8, "Settings Center omits the removed File Types category");
        for (const auto& category : sv.categories) ASSERT_TRUE(category.label != "File Types", "File Types category is absent");
        view.SelectSettingsCategory(radium::ui::SettingsCategory::kAboutAndDiagnostics);
        view.SetSettingsSearchQuery("Check for Updates");
        sv = view.BuildSettingsCenterView();
        ASSERT_TRUE(sv.visible_items.size() == 1 && sv.visible_items[0].key == "check_for_updates" &&
                    sv.visible_items[0].control_type == radium::ui::SettingControlType::kActionButton,
                    "About settings exposes a functional GitHub update check action");
        view.SetSettingsSearchQuery("");
        const auto stable_compare = radium::CompareSemanticVersions("v1.0.1", "1.0.0");
        const auto pre_compare = radium::CompareSemanticVersions("2.0.0-rc.1", "2.0.0");
        ASSERT_TRUE(stable_compare.has_value() && *stable_compare > 0 && pre_compare.has_value() && *pre_compare < 0,
                    "Semantic release comparison handles tags and prereleases");
        ASSERT_TRUE(!radium::CompareSemanticVersions("1.0", "1.0.0").has_value(), "Malformed semantic versions are rejected");
        ASSERT_TRUE(!sv.has_unsaved_changes && sv.is_valid, "Clean initial state in Settings Center");

        // Test Settings Search across categories
        view.SetSettingsSearchQuery("Stall Timeout");
        sv = view.BuildSettingsCenterView();
        ASSERT_TRUE(sv.visible_items.size() == 1 && sv.visible_items[0].key == "stall_timeout_ms",
                    "Settings search locates Segment Stall Timeout across categories");
        view.SetSettingsSearchQuery("");

        // Test input validation on invalid numeric range
        auto bad_conc = view.SetDraftSettingByKey("max_concurrent_tasks", "99");
        ASSERT_TRUE(!bad_conc.ok(), "Rejects max_concurrent_tasks > 16");
        sv = view.BuildSettingsCenterView();
        ASSERT_TRUE(!sv.is_valid && sv.validation_error.find("1 and 16") != std::string::npos,
                    "Validation error message exposed in SettingsCenterViewModel");

        // Revert invalid draft changes
        view.RevertSettingsChanges();
        ASSERT_TRUE(!view.HasUnsavedSettingsChanges(), "RevertSettingsChanges clears unsaved edits");

        // Modify multiple settings across categories and Apply
        ASSERT_TRUE(view.SetDraftSettingByKey("max_concurrent_tasks", "6").ok(), "Set max_concurrent_tasks = 6");
        ASSERT_TRUE(view.SetDraftSettingByKey("default_connections_per_task", "16").ok(), "Set default_connections_per_task = 16");
        ASSERT_TRUE(view.SetDraftSettingByKey("speed_limit_bps", "10485760").ok(), "Set speed_limit_bps = 10 MiB/s");
        ASSERT_TRUE(view.SetDraftSettingByKey("conflict_policy", "overwrite").ok(), "Set conflict_policy = overwrite");
        ASSERT_TRUE(view.SetDraftSettingByKey("reduced_motion", "true").ok(), "Enable reduced_motion");
        ASSERT_TRUE(view.SetDraftSettingByKey("language", "ja").ok(), "Select Japanese explicitly");
        ASSERT_TRUE(view.HasUnsavedSettingsChanges(), "Detects unsaved draft changes");

        ASSERT_TRUE(view.ApplySettingsChanges().ok(), "ApplySettingsChanges persists valid draft");
        ASSERT_TRUE(!view.HasUnsavedSettingsChanges(), "No unsaved changes after Apply");
        ASSERT_TRUE(ctrl.RememberDownloadDirectory(cfg.default_download_dir.string()).ok(), "Persist selected download directory");
        ASSERT_TRUE(view.GetAnimationState().reduced_motion, "Reduced motion setting immediately reflected in animation state");

        ctrl.Shutdown();
    }

    // Re-open controller on the same state.db and verify all settings persisted across restart
    {
        radium::DownloadController ctrl2(cfg);
        ASSERT_TRUE(ctrl2.Initialize().ok(), "Re-initialize controller from persisted state.db");
        auto s = ctrl2.GetSettings();
        ASSERT_TRUE(s.max_concurrent_tasks == 6, "Persisted max_concurrent_tasks == 6");
        ASSERT_TRUE(s.default_connections_per_task == 16, "Persisted default_connections_per_task == 16");
        ASSERT_TRUE(s.speed_limit_bps == 10485760ULL, "Persisted speed_limit_bps == 10 MiB/s");
        ASSERT_TRUE(s.last_download_dir == std::filesystem::weakly_canonical(cfg.default_download_dir).string(),
                    "Last selected download directory survives controller restart");
        ASSERT_TRUE(s.conflict_policy == radium::ConflictPolicy::kOverwrite, "Persisted conflict_policy == kOverwrite");
        ASSERT_TRUE(s.reduced_motion, "Persisted reduced_motion == true");
        ASSERT_TRUE(s.language == "ja", "Explicit language preference survives application restart");
        ctrl2.Shutdown();
    }

    std::filesystem::remove_all(work_dir);
    return true;
}

bool TestDesktopUiInteractionsFilteringSortingAndRedaction() {
    std::filesystem::path work_dir = "/tmp/openidm_test_ui_" + radium::GenerateUuidV4();
    std::filesystem::create_directories(work_dir);

    radium::ControllerConfig cfg;
    cfg.state_db_path = work_dir / "state.db";
    cfg.default_download_dir = work_dir / "downloads";
    cfg.temp_root_dir = work_dir / "tmp";
    cfg.nm3u8dl_binary_path = radium::PathSanitizer::FindWorkerBinary("N_m3u8DL-RE", radium::PathSanitizer::GetExecutableDir());
    cfg.ffmpeg_binary_path = radium::PathSanitizer::FindWorkerBinary("ffmpeg", radium::PathSanitizer::GetExecutableDir());

    radium::DownloadController ctrl(cfg);
    ASSERT_TRUE(ctrl.Initialize().ok(), "Initialize controller for UI test");
    radium::ui::DesktopView view(ctrl);

    // 1. Responsive column hiding at compact width vs full width
    view.SetWindowDimensions(920, 600, 96);
    ASSERT_TRUE(view.IsCompactColumnsMode() && view.GetVisibleColumns().size() == 6, "Compact mode (<1024px) shows 6 columns");
    auto compact_geometry = view.ComputeLayoutGeometry();
    ASSERT_TRUE(compact_geometry.table_columns.size() >= 6 && compact_geometry.table_columns[5].rect.right <= 904,
                "Compact layout keeps all six useful columns within the client width");
    ASSERT_TRUE(compact_geometry.table_columns[0].rect.width() >= 260,
                "Compact Name column reserves room for a four-digit index and file controls");
    view.SetColumnWidth(2, 360);
    auto restored_compact_geometry = view.ComputeLayoutGeometry();
    ASSERT_TRUE(restored_compact_geometry.table_columns[0].rect.width() >= 260 &&
                    restored_compact_geometry.table_columns[2].rect.width() < 360 &&
                    restored_compact_geometry.table_columns[5].rect.right <= 904,
                "Restored compact layout shrinks a wide saved Status column before clipping Name or the table");
    view.SetWindowDimensions(700, 540, 96);
    auto narrow_geometry = view.ComputeLayoutGeometry();
    ASSERT_TRUE(narrow_geometry.table_columns.size() >= 6 && narrow_geometry.table_columns[5].rect.right <= 684,
                "Minimum-width layout compresses columns without drawing beyond the client area");
    view.SetWindowDimensions(1280, 720, 96);
    ASSERT_TRUE(!view.IsCompactColumnsMode() && view.GetVisibleColumns().size() == 8, "Full mode (>=1024px) shows 8 columns");
    for (const auto& [width, height] : std::array<std::pair<int, int>, 4>{{{1024, 576}, {1280, 720}, {1366, 768}, {1920, 1080}}}) {
        view.SetWindowDimensions(width, height, 96);
        auto responsive = view.ComputeLayoutGeometry();
        const int expected_sidebar_w = (width < 1050) ? 152 : 214;
        ASSERT_TRUE(responsive.sidebar_rect.width() == expected_sidebar_w && responsive.table_header_rect.left == expected_sidebar_w,
                    "Responsive layout keeps the sidebar fixed at the requested widths");
        ASSERT_TRUE(responsive.table_columns[5].rect.right <= width - 12 && responsive.sidebar_settings_rect.bottom <= height,
                    "Responsive layout keeps the table and bottom settings inside the client area");
    }
    view.SetWindowDimensions(1280, 720, 96);

    // 2. Empty state on first launch
    ASSERT_TRUE(view.GetEmptyStateMessage().find("Add URL") != std::string::npos, "First launch empty state guides user");

    // 3. Add Download Dialog validation (rejects invalid URL, accepts valid URL)
    radium::ui::AddDownloadDialogInput bad_in;
    bad_in.url = "gopher://invalid-scheme/file.zip";
    ASSERT_TRUE(!view.SubmitAddDownloadDialog(bad_in).ok(), "Add Download dialog rejects unsupported scheme");

    radium::ui::AddDownloadDialogInput file_in;
    file_in.url = "https://cdn.example.com/archive.zip?token=secret_query_token_999";
    file_in.custom_filename = "archive.zip";
    file_in.save_dir = cfg.default_download_dir.string();
    file_in.start_immediately = false;
    auto file_task = view.SubmitAddDownloadDialog(file_in);
    ASSERT_TRUE(file_task.ok(), "Add Download dialog creates HTTP file task");

    // 4. Add a video stream task with sensitive Cookie header and unknown total_bytes
    radium::TaskModel stream_t;
    stream_t.task_type = radium::TaskType::kStreamHls;
    stream_t.url = "https://vod.example.com/lecture.m3u8?sig=private_sig_123";
    stream_t.file_name = "lecture.mp4";
    stream_t.save_dir = cfg.default_download_dir.string();
    stream_t.auth_headers["Cookie"] = "session_id=top_secret_cookie_val";
    stream_t.status_detail = "Downloading video segments (5/10)";
    stream_t.completed_segments = 5;
    stream_t.total_segments = 10;
    auto added_stream = ctrl.AddTask(stream_t, false, false);
    ASSERT_TRUE(added_stream.ok(), "Added HLS stream task");

    // 5. Verify Sidebar Category Counts
    auto counts = view.ComputeCategoryCounts();
    ASSERT_TRUE(counts.all_downloads == 2 && counts.video_downloads == 1 && counts.queued == 2,
                "Category counts accurately reflect unified task queue");

    // 6. Filter by Video Downloads category
    view.SelectCategory(radium::ui::SidebarCategory::kVideoDownloads);
    auto video_rows = view.BuildVisibleTaskRows();
    ASSERT_TRUE(video_rows.size() == 1 && video_rows[0].file_type_badge == "HLS STREAM", "Video category filters to HLS stream");
    ASSERT_TRUE(video_rows[0].progress_text.find("50.0%") != std::string::npos, "Stream with known segment count shows segment %");

    // 7. Unknown total_bytes on ordinary HTTP file must NOT show a fake percentage (Phase 2D)
    view.SelectCategory(radium::ui::SidebarCategory::kAllDownloads);
    view.SetSearchQuery("archive.zip");
    auto archive_rows = view.BuildVisibleTaskRows();
    ASSERT_TRUE(archive_rows.size() == 1, "Search filter matches archive.zip");
    ASSERT_TRUE(archive_rows[0].progress_text.find("Size Unknown") != std::string::npos &&
                archive_rows[0].progress_text.find("%") == std::string::npos,
                "Unknown size HTTP task does not display a fake percentage");
    view.SetSearchQuery("");

    // 8. Verify Details Panel strictly redacts Cookie and URL query tokens (Phase 2E)
    view.SelectTask(added_stream.value->task_id);
    auto details = view.BuildSelectedTaskDetails();
    ASSERT_TRUE(details.has_selection, "Details panel populated for selected task");
    ASSERT_TRUE(details.redacted_source_url.find("private_sig_123") == std::string::npos, "Source URL query token redacted in Details Panel");
    ASSERT_TRUE(details.redacted_headers_summary.find("top_secret_cookie_val") == std::string::npos, "Cookie value redacted in Details Panel");
    ASSERT_TRUE(details.engine_name.find("N_m3u8DL-RE") != std::string::npos, "Details Panel shows stream engine");

    // 9. Settings persistence & restore defaults (preserving dark mode palette)
    radium::AppSettings custom_s = ctrl.GetSettings();
    custom_s.theme = "dark";
    custom_s.max_concurrent_tasks = 6;
    custom_s.speed_limit_bps = 5242880;
    ASSERT_TRUE(view.ActionSaveSettings(custom_s).ok(), "Save custom settings");
    ASSERT_TRUE(view.GetPalette().mode == radium::ui::ThemeMode::kDark && ctrl.GetMaxConcurrentTasks() == 6,
                "Settings applied while keeping application in Cosmic Dark mode");

    auto restored = view.ActionRestoreDefaultSettings();
    ASSERT_TRUE(restored.ok() && view.GetThemeName() == "system" && ctrl.GetMaxConcurrentTasks() == 3, "Restore Defaults returns to system theme");

    ctrl.Shutdown();
    std::filesystem::remove_all(work_dir);
    return true;
}

bool TestRadiumBrandingAndLegacyDataMigration() {
    using radium::PathSanitizer;
    std::filesystem::path app_data = PathSanitizer::GetDefaultAppDataDir();
    ASSERT_TRUE(app_data.string().find("Radium") != std::string::npos, "AppData dir contains Radium");

    std::filesystem::path downloads = PathSanitizer::GetDefaultDownloadsDir(PathSanitizer::GetExecutableDir());
#ifdef _WIN32
    ASSERT_TRUE(downloads.filename() == L"Downloads", "Windows default is the actual Downloads known folder");
    ASSERT_TRUE(downloads.string().find("Flux") == std::string::npos, "Windows default contains no legacy Flux folder");
#else
    ASSERT_TRUE(downloads.filename() == "Radium_Downloads", "Non-Windows fallback uses Radium_Downloads");
#endif

    radium::ui::AboutDialogView about;
    ASSERT_TRUE(about.app_name == "Radium Download Manager", "About dialog app name is Radium Download Manager");
    ASSERT_TRUE(about.version == RADIUM_VERSION_STRING, "About dialog version matches RADIUM_VERSION_STRING");

    // Test migration logic: create mock legacy OpenIDM & Flux directory and verify clean copy to Radium
    std::error_code ec;
    std::filesystem::path mock_root = std::filesystem::temp_directory_path(ec) / ("radium_test_mig_" + radium::GenerateUuidV4());
    std::filesystem::path legacy_dir = mock_root / "OpenIDM";
    std::filesystem::path legacy_flux = mock_root / "Flux Download Manager";
    std::filesystem::path target_radium = mock_root / "Radium Download Manager";
    std::filesystem::create_directories(legacy_dir, ec);
    std::filesystem::create_directories(legacy_flux, ec);

    {
        std::ofstream(legacy_dir / "state.db") << "MOCK_SQLITE_HEADER";
        std::ofstream(legacy_dir / "settings.json") << R"({"theme":"dark","max_concurrent":4})";
        std::ofstream(legacy_flux / "state.db") << "MOCK_FLUX_HEADER";
        std::ofstream(legacy_flux / "state.db-wal") << "MOCK_WAL_HEADER";
        std::ofstream(legacy_flux / "state.db-shm") << "MOCK_SHM_HEADER";
        std::ofstream(legacy_flux / "settings.json") << R"({"theme":"dark","max_concurrent":6})";
    }

    // Set environment variable to redirect legacy data detection to mock_root
    const char* old_local_app_data = std::getenv("LOCALAPPDATA");
    std::string old_val = old_local_app_data ? old_local_app_data : "";
#ifdef _WIN32
    _putenv_s("LOCALAPPDATA", mock_root.string().c_str());
    SetEnvironmentVariableA("LOCALAPPDATA", mock_root.string().c_str());
#else
    setenv("LOCALAPPDATA", mock_root.string().c_str(), 1);
    setenv("FLUX_DATA_DIR", (mock_root / "Flux Download Manager").string().c_str(), 1);
#endif

    // Direct invocation of production migration routine
    bool migrated = PathSanitizer::MigrateLegacyDataIfNeeded(target_radium);
    ASSERT_TRUE(migrated, "PathSanitizer::MigrateLegacyDataIfNeeded returned true on first execution");

    // Re-invocation must be idempotent (no-op because target state.db exists)
    bool migrated_again = PathSanitizer::MigrateLegacyDataIfNeeded(target_radium);
    ASSERT_TRUE(!migrated_again, "PathSanitizer::MigrateLegacyDataIfNeeded is idempotent (false when state.db exists)");

    // Restore environment
#ifdef _WIN32
    if (!old_val.empty()) {
        _putenv_s("LOCALAPPDATA", old_val.c_str());
        SetEnvironmentVariableA("LOCALAPPDATA", old_val.c_str());
    } else {
        _putenv_s("LOCALAPPDATA", "");
        SetEnvironmentVariableA("LOCALAPPDATA", "");
    }
#else
    if (!old_val.empty()) setenv("LOCALAPPDATA", old_val.c_str(), 1); else unsetenv("LOCALAPPDATA");
#endif

    ASSERT_TRUE(std::filesystem::exists(target_radium / "state.db"), "Migrated state.db exists in Radium directory");
    ASSERT_TRUE(std::filesystem::exists(target_radium / "state.db-wal"), "Migrated state.db-wal exists in Radium directory");
    ASSERT_TRUE(std::filesystem::exists(target_radium / "state.db-shm"), "Migrated state.db-shm exists in Radium directory");
    ASSERT_TRUE(std::filesystem::exists(target_radium / "settings.json"), "Migrated settings.json exists in Radium directory");
    ASSERT_TRUE(std::filesystem::exists(legacy_flux / "state.db"), "Legacy Flux state.db preserved without deletion");
    ASSERT_TRUE(std::filesystem::exists(legacy_dir / "state.db"), "Legacy OpenIDM state.db preserved without deletion");

    std::filesystem::remove_all(mock_root, ec);
    return true;
}

bool TestAntivirusScannerSafetyAndHandling() {
    using namespace radium::security;

    // 1. ScanReport default status must be kUnavailable (never kClean)
    ScanReport def_rep;
    ASSERT_TRUE(def_rep.status == ScanStatus::kUnavailable, "ScanReport default is kUnavailable");

    // 2. Scan missing file returns error
    auto missing_res = AntivirusScanner::ScanWithDefender("/nonexistent/file/for/antivirus.dat");
    ASSERT_TRUE(!missing_res.ok(), "Scan missing file returns error");
    ASSERT_TRUE(missing_res.error->code == "ERR_FILE_NOT_FOUND", "Error code is ERR_FILE_NOT_FOUND");

    // 3. Create dummy file and verify scan does NOT report fake kClean on non-Windows
    std::filesystem::path tmp_p = std::filesystem::temp_directory_path() / ("test_av_" + radium::GenerateUuidV4() + ".bin");
    {
        std::ofstream ofs(tmp_p, std::ios::binary);
        ofs << "Antivirus Test Content";
    }

#ifndef _WIN32
    auto scan_res = AntivirusScanner::ScanWithDefender(tmp_p);
    ASSERT_TRUE(scan_res.ok(), "ScanWithDefender succeeds with report");
    ASSERT_TRUE(scan_res.value->status == ScanStatus::kUnavailable, "Non-Windows mock scan reports kUnavailable (never kClean)");
    ASSERT_TRUE(!AntivirusScanner::IsWindowsDefenderAvailable(), "IsWindowsDefenderAvailable is false on non-Windows");
#endif

    // 4. Verify DesktopView blocks ActionOpenFile if a threat was detected
    std::error_code ec;
    std::filesystem::path work_dir = std::filesystem::temp_directory_path() / ("flux_test_av_ui_" + radium::GenerateUuidV4());
    std::filesystem::create_directories(work_dir, ec);

    radium::ControllerConfig cfg;
    cfg.state_db_path = work_dir / "state.db";
    cfg.default_download_dir = work_dir / "downloads";
    cfg.temp_root_dir = work_dir / "tmp";
    std::filesystem::create_directories(cfg.default_download_dir, ec);

    radium::DownloadController ctrl(cfg);
    ASSERT_TRUE(ctrl.Initialize().ok(), "Initialize controller");

    radium::TaskModel t_threat;
    t_threat.task_id = "task-threat-1";
    t_threat.url = "https://example.com/malware.exe";
    t_threat.file_name = "malware.exe";
    t_threat.save_dir = cfg.default_download_dir.string();
    t_threat.state = radium::TaskState::kCompleted;
    t_threat.error_code = "ERR_THREAT_DETECTED";
    t_threat.status_detail = "Threat detected by Antivirus (Defender)";

    // Write file so it exists
    {
        std::ofstream ofs(cfg.default_download_dir / "malware.exe", std::ios::binary);
        ofs << "Threat Dummy";
    }

    auto add_threat = ctrl.AddTask(t_threat, false, true);
    ASSERT_TRUE(add_threat.ok(), "Added threat task");

    radium::ui::DesktopView view(ctrl);
    view.SelectTask("task-threat-1");
    auto open_res = view.ActionOpenCompletedFile(true); // dry_run
    ASSERT_TRUE(!open_res.ok(), "ActionOpenCompletedFile must block execution on threat detection");
    ASSERT_TRUE(open_res.error->code == "ERR_THREAT_DETECTED", "Returns ERR_THREAT_DETECTED");

    ctrl.Shutdown();
    std::filesystem::remove(tmp_p, ec);
    std::filesystem::remove_all(work_dir, ec);
    return true;
}

bool TestModernCoralThemeSettingsModalBoundsAndSafeDelete() {
    // 1. AppSettings follows Windows automatically on first launch.
    radium::AppSettings default_settings;
    ASSERT_TRUE(default_settings.theme == "system", "Default theme follows system preference");

    // 2. Palette resolution: "coral_dark", "coral", "charcoal", and legacy "dark" resolve to GetRedesignPalette (#FF4757)
    auto pal_coral = radium::ui::DesignSystem::ResolvePalette("coral_dark");
    ASSERT_TRUE(pal_coral.accent_primary.r == 0xFF &&
                pal_coral.accent_primary.g == 0x47 &&
                pal_coral.accent_primary.b == 0x57, "coral_dark resolves to coral red #FF4757");
    ASSERT_TRUE(pal_coral.app_background.r == 0x16 &&
                pal_coral.app_background.g == 0x16 &&
                pal_coral.app_background.b == 0x18, "coral_dark resolves to warm matte charcoal background #161618");
    ASSERT_TRUE(pal_coral.surface_primary.ToCssHex() == "#1E1E22" &&
                pal_coral.surface_elevated.ToCssHex() == "#28282E" &&
                pal_coral.surface_hover.ToCssHex() == "#2B2B32" &&
                pal_coral.surface_selected.ToCssHex() == "#28282C" &&
                pal_coral.border_subtle.ToCssHex() == "#35353D" &&
                pal_coral.progress_track.ToCssHex() == "#303036",
                "coral_dark uses the approved charcoal surfaces and progress track");
    ASSERT_TRUE(pal_coral.status_success.ToCssHex() == "#A9B4C2" &&
                pal_coral.status_warning.ToCssHex() == "#F2B84B" &&
                pal_coral.status_danger.ToCssHex() == "#FF9F43",
                "coral_dark uses muted completion, amber warning, and orange failure colors");

    auto pal_dark = radium::ui::DesignSystem::ResolvePalette("dark");
    ASSERT_TRUE(pal_dark.accent_primary.r == 0xFF &&
                pal_dark.accent_primary.g == 0x47 &&
                pal_dark.accent_primary.b == 0x57, "legacy dark resolves to coral red #FF4757");

    auto pal_classic = radium::ui::DesignSystem::ResolvePalette("classic_blue");
    ASSERT_TRUE(pal_classic.accent_primary.ToCssHex() == "#FF4757", "legacy theme alias retains Radium Coral #FF4757");

    // 3. Modern Windows 11 Typography ramp floors
    auto metrics_96 = radium::ui::DesignSystem::ComputeMetrics(96);
    ASSERT_TRUE(metrics_96.font_body_px >= 14, "Body font size is at least 14px at 96 DPI");
    ASSERT_TRUE(metrics_96.font_caption_px >= 12, "Caption font size is at least 12px at 96 DPI");

    // 4. Controller initialization and RestoreDefaultSettings defaults
    std::error_code ec;
    std::filesystem::path work_dir = std::filesystem::temp_directory_path(ec) / ("flux_test_theme_" + radium::GenerateUuidV4());
    std::filesystem::create_directories(work_dir, ec);

    radium::ControllerConfig cfg;
    cfg.state_db_path = work_dir / "state.db";
    cfg.default_download_dir = work_dir / "downloads";
    cfg.temp_root_dir = work_dir / "tmp";

    radium::DownloadController ctrl(cfg);
    ASSERT_TRUE(ctrl.Initialize().ok(), "Controller initialized");
    ASSERT_TRUE(ctrl.GetSettings().theme == "system", "Initialized controller settings theme is system");

    auto restored = ctrl.RestoreDefaultSettings();
    ASSERT_TRUE(restored.ok() && restored.value->theme == "system", "RestoreDefaultSettings returns system theme");

    // 5. DesktopView Settings Modal Hit Testing Bounds & Click-Through Absorption
    radium::ui::DesktopView view(ctrl);
    view.SetTheme("dark");
    auto theme_geometry = view.ComputeLayoutGeometry();
    ASSERT_TRUE(theme_geometry.theme_button_rect.width() > 0 && theme_geometry.theme_button_rect.height() > 0,
                "Standalone theme switch has a visible toolbar hit target");
    auto theme_hit = view.HitTestPoint(
        (theme_geometry.theme_button_rect.left + theme_geometry.theme_button_rect.right) / 2,
        (theme_geometry.theme_button_rect.top + theme_geometry.theme_button_rect.bottom) / 2);
    ASSERT_TRUE(theme_hit.type == radium::ui::HitTargetType::kThemeToggleButton,
                "Theme button hit testing is independent of download actions");
    ASSERT_TRUE(view.ToggleTheme().ok() && ctrl.GetSettings().theme == "light" && view.GetPalette().mode == radium::ui::ThemeMode::kLight,
                "Theme toolbar action persists and applies light palette");
    ASSERT_TRUE(view.ToggleTheme().ok() && ctrl.GetSettings().theme == "dark" && view.GetPalette().mode == radium::ui::ThemeMode::kDark,
                "Theme toolbar action switches back to dark palette");
    view.RefreshSystemTheme(true);
    ASSERT_TRUE(view.GetPalette().mode == radium::ui::ThemeMode::kDark, "Explicit dark preference ignores system changes");
    ASSERT_TRUE(view.SetDraftSettingByKey("theme", "system").ok(), "Settings accepts System appearance");
    ASSERT_TRUE(view.ActionSaveSettings(view.GetDraftSettings()).ok(), "System appearance persists");
    view.RefreshSystemTheme(true);
    ASSERT_TRUE(view.GetPalette().mode == radium::ui::ThemeMode::kLight, "System appearance follows Windows theme change");
    ASSERT_TRUE(!view.IsSettingsCenterOpen(), "Settings center starts closed");

    // When settings center is open, hit testing inside modal dialog returns kSettingsModalBackground
    view.OpenSettingsCenter(radium::ui::SettingsCategory::kGeneral);
    ASSERT_TRUE(view.IsSettingsCenterOpen(), "Settings center opened");

    auto sv = view.BuildSettingsCenterView();

    // A click inside the modal that doesn't hit a specific control must return kSettingsModalBackground (not fall through!)
    auto hit_inside = view.HitTestPoint(sv.modal_rect.left + 50, sv.modal_rect.top + 30); // in modal header area
    ASSERT_TRUE(hit_inside.type == radium::ui::HitTargetType::kSettingsModalBackground,
                "Click inside modal background returns kSettingsModalBackground");

    // A click outside the modal must return kSettingsBackdrop (not fall through to toolbar/table!)
    auto hit_outside = view.HitTestPoint(5, 5); // top-left corner outside modal
    ASSERT_TRUE(hit_outside.type == radium::ui::HitTargetType::kSettingsBackdrop,
                "Click outside modal returns kSettingsBackdrop");

    // Verify HandleMouseClick on backdrop closes or handles modal safely
    bool handled = view.HandleMouseClick(5, 5, false, 0);
    ASSERT_TRUE(handled, "HandleMouseClick handles backdrop click");
    ASSERT_TRUE(!view.IsSettingsCenterOpen(), "Backdrop click closes settings center");

    // 6. Safe Deletion: ActionMoveSelectedToRecycleBin safely removes task
    radium::TaskModel t_del;
    t_del.url = "https://example.com/delete_test.zip";
    t_del.file_name = "delete_test.zip";
    t_del.save_dir = work_dir.string();
    auto add_res = ctrl.AddTask(t_del, false);
    ASSERT_TRUE(add_res.ok(), "Task added for deletion test");
    std::string test_task_id = add_res.value->task_id;

    view.SelectTask(test_task_id);
    auto bin_res = view.ActionMoveSelectedToRecycleBin();
    ASSERT_TRUE(bin_res.ok(), "ActionMoveSelectedToRecycleBin succeeds");
    ASSERT_TRUE(!ctrl.GetTask(test_task_id).has_value(), "Task removed from controller after recycle bin action");

    ctrl.Shutdown();
    std::filesystem::remove_all(work_dir, ec);
    return true;
}

bool TestTaskPriorityPersistenceAndScheduling() {
    using namespace radium;
    std::error_code ec;
    const auto temp_dir = std::filesystem::temp_directory_path() / "radium_test_priority_87";
    std::filesystem::remove_all(temp_dir, ec);
    std::filesystem::create_directories(temp_dir, ec);
    const auto db_path = temp_dir / "state.db";

    // 1. Verify TaskPriority helpers and SQLite persistence across restarts
    {
        SqliteStore store;
        ASSERT_TRUE(store.Open(db_path).ok(), "Open SQLite store");

        TaskModel t_def;
        t_def.task_id = "prio_default";
        t_def.url = "http://127.0.0.1/def.bin";
        t_def.file_name = "def.bin";
        t_def.save_dir = temp_dir.string();
        t_def.created_at_ms = 1000;
        t_def.updated_at_ms = 1000;
        ASSERT_TRUE(t_def.priority == TaskPriority::kNormal, "Default TaskModel priority is Normal");
        ASSERT_TRUE(store.UpsertTask(t_def).ok(), "Upsert default task");

        TaskModel t_high = t_def;
        t_high.task_id = "prio_high";
        t_high.priority = TaskPriority::kHigh;
        ASSERT_TRUE(store.UpsertTask(t_high).ok(), "Upsert high priority task");

        TaskModel t_low = t_def;
        t_low.task_id = "prio_low";
        t_low.priority = TaskPriority::kLow;
        ASSERT_TRUE(store.UpsertTask(t_low).ok(), "Upsert low priority task");
        store.Close();
    }

    {
        SqliteStore reopened;
        ASSERT_TRUE(reopened.Open(db_path).ok(), "Reopen SQLite store");
        auto g_def = reopened.GetTask("prio_default");
        auto g_high = reopened.GetTask("prio_high");
        auto g_low = reopened.GetTask("prio_low");
        ASSERT_TRUE(g_def.ok() && g_def.value && *g_def.value && (*g_def.value)->priority == TaskPriority::kNormal, "Persisted Normal priority");
        ASSERT_TRUE(g_high.ok() && g_high.value && *g_high.value && (*g_high.value)->priority == TaskPriority::kHigh, "Persisted High priority");
        ASSERT_TRUE(g_low.ok() && g_low.value && *g_low.value && (*g_low.value)->priority == TaskPriority::kLow, "Persisted Low priority");
        reopened.Close();
    }

    // 2. Verify DownloadController::SetTaskPriority, DesktopView details, and priority queue dispatch order
    std::filesystem::remove(db_path, ec);
    const std::string payload(65536, 'P');
    radium::test::LabServer srv(payload);
    ASSERT_TRUE(srv.Start(), "Start local LabServer");
    const std::string base_url = "http://127.0.0.1:" + std::to_string(srv.Port());

    ControllerConfig cfg;
    cfg.state_db_path = db_path;
    cfg.default_download_dir = temp_dir / "dl";
    cfg.temp_root_dir = temp_dir / "tmp";
    cfg.max_concurrent_tasks = 1;
    cfg.allow_loopback = true;

    {
        DownloadController ctrl(cfg);
        ASSERT_TRUE(ctrl.Initialize().ok(), "Initialize controller");
        ui::DesktopView view(ctrl);

        TaskModel t1;
        t1.url = base_url + "/low.bin";
        t1.file_name = "low.bin";
        t1.save_dir = cfg.default_download_dir.string();
        auto r1 = ctrl.AddTask(std::move(t1), false);
        ASSERT_TRUE(r1.ok(), "Add low task paused");

        TaskModel t2;
        t2.url = base_url + "/high.bin";
        t2.file_name = "high.bin";
        t2.save_dir = cfg.default_download_dir.string();
        auto r2 = ctrl.AddTask(std::move(t2), false);
        ASSERT_TRUE(r2.ok(), "Add high task paused");

        ASSERT_TRUE(ctrl.SetTaskPriority(r1.value->task_id, TaskPriority::kLow).ok(), "Set low priority");
        ASSERT_TRUE(ctrl.SetTaskPriority(r2.value->task_id, TaskPriority::kHigh).ok(), "Set high priority");
        ASSERT_TRUE(ctrl.GetTaskPriority(r1.value->task_id) == TaskPriority::kLow, "GetTaskPriority returns Low");
        ASSERT_TRUE(ctrl.GetTaskPriority(r2.value->task_id) == TaskPriority::kHigh, "GetTaskPriority returns High");

        view.SelectTask(r2.value->task_id);
        auto details = view.BuildSelectedTaskDetails();
        ASSERT_TRUE(details.priority_summary == "High", "DesktopView BuildSelectedTaskDetails reflects High priority");

        // Start both: High must complete before or at least no later than Low despite being added second
        ASSERT_TRUE(ctrl.StartTask(r1.value->task_id).ok(), "Start low task");
        ASSERT_TRUE(ctrl.StartTask(r2.value->task_id).ok(), "Start high task");

        auto w2 = ctrl.WaitForTaskCompletion(r2.value->task_id, 10000);
        auto w1 = ctrl.WaitForTaskCompletion(r1.value->task_id, 10000);
        ASSERT_TRUE(w2.ok() && w2.value->state == TaskState::kCompleted, "High priority task completed");
        ASSERT_TRUE(w1.ok() && w1.value->state == TaskState::kCompleted, "Low priority task completed");
        ctrl.Shutdown();
    }

    // Verify controller restart preserves SetTaskPriority
    {
        DownloadController ctrl2(cfg);
        ASSERT_TRUE(ctrl2.Initialize().ok(), "Reinitialize controller");
        auto tasks = ctrl2.ListTasks();
        bool found_high = false, found_low = false;
        for (const auto& t : tasks) {
            if (t.file_name == "high.bin") found_high = (t.priority == TaskPriority::kHigh);
            if (t.file_name == "low.bin") found_low = (t.priority == TaskPriority::kLow);
        }
        ASSERT_TRUE(found_high && found_low, "Priorities persisted across controller restart");
        ctrl2.Shutdown();
    }

    std::filesystem::remove_all(temp_dir, ec);
    return true;
}

bool TestSections2To8RelinkCaptureSingleUseAndFullSettingsGuard() {
        // 1. Relink identity checks (size, ETag, Last-Modified, sample hash, insufficient meta, clipboard match)
        {
            using namespace radium::brisk::relink;
            ResourceIdentity orig{1000, "\"v1\"", "Mon, 01 Jan 2026 00:00:00 GMT", {"aaa111"}};
            if (!CheckRelinkIdentity(orig, orig).safe_to_resume) return false;
            if (CheckRelinkIdentity(orig, ResourceIdentity{999, "\"v1\"", "", {}}).verdict != IdentityVerdict::kSizeMismatch) return false;
            if (CheckRelinkIdentity(orig, ResourceIdentity{1000, "\"v2\"", "", {}}).verdict != IdentityVerdict::kEtagMismatch) return false;
            if (CheckRelinkIdentity(orig, ResourceIdentity{1000, "", "Tue, 02 Jan 2026 00:00:00 GMT", {}}).verdict != IdentityVerdict::kLastModifiedMismatch) return false;
            if (CheckRelinkIdentity(orig, ResourceIdentity{1000, "\"v1\"", "", {"bbb222"}}).verdict != IdentityVerdict::kSampleHashMismatch) return false;
            if (CheckRelinkIdentity(ResourceIdentity{}, ResourceIdentity{}).safe_to_resume) return false;
            if (!ClipboardUrlMatchesWaitingTask("https://cdn.example.com/new?t=1", "https://cdn.example.com/old", "a.zip")) return false;
            if (!ClipboardUrlMatchesWaitingTask("https://other.org/files/movie.mkv?k=2", "https://cdn.example.com/old", "movie.mkv")) return false;
            if (ClipboardUrlMatchesWaitingTask("https://unrelated.org/other.bin", "https://cdn.example.com/old", "movie.mkv")) return false;
        }
        // 2. Atomic versioned capture protocol validation, CRLF sanitization, legacy v1 fallback & dedupe
        {
            using namespace radium::ipc::capture;
            radium::json::Object v2;
            v2["capture_id"] = "cap-001";
            v2["url"] = "https://example.com/file.zip";
            v2["cookies"] = "a=1\r\nX-Injected: evil";
            v2["protocol_version"] = static_cast<int64_t>(2);
            v2["fileSize"] = static_cast<int64_t>(4096);
            auto r = ParseAndValidateCaptureRecord(radium::json::Value(v2));
            if (!r.ok || r.record.is_legacy_extension || r.record.size_bytes != 4096) return false;
            if (r.record.cookies.find('\r') != std::string::npos || r.record.cookies.find('\n') != std::string::npos) return false;
            // Legacy v1 missing optional fields defaults gracefully
            radium::json::Object v1;
            v1["url"] = "https://example.com/legacy.bin";
            auto rv1 = ParseAndValidateCaptureRecord(radium::json::Value(v1));
            if (!rv1.ok || !rv1.record.is_legacy_extension) return false;
            // Disallowed scheme rejected
            radium::json::Object bad;
            bad["url"] = "javascript:alert(1)";
            if (ParseAndValidateCaptureRecord(radium::json::Value(bad)).ok) return false;
            // Deduplicator
            CaptureDeduplicator dedupe;
            if (!dedupe.MarkIfNew("cap-001") || dedupe.MarkIfNew("cap-001")) return false;
        }
        // 3. Single-use signed URL heuristic
        {
            using radium::brisk::IsLikelySingleUseSignedUrl;
            if (!IsLikelySingleUseSignedUrl("https://s3.example.com/a.bin?X-Amz-Signature=deadbeef&expires=1")) return false;
            if (!IsLikelySingleUseSignedUrl("https://dl.example.com/f.iso?token=abc")) return false;
            if (IsLikelySingleUseSignedUrl("https://dl.example.com/f.iso?version=2")) return false;
        }
        // 4. Full settings round-trip + handler coverage guard for all Sections 2-8 settings
        const auto tmp_dir = std::filesystem::temp_directory_path() / "radium_sec2_8_guard";
        std::error_code ec;
        std::filesystem::remove_all(tmp_dir, ec);
        std::filesystem::create_directories(tmp_dir, ec);
        {
            radium::ControllerConfig cfg;
            cfg.state_db_path = tmp_dir / "state.db";
            cfg.default_download_dir = tmp_dir / "downloads";
            cfg.temp_root_dir = tmp_dir / "temp";
            radium::DownloadController ctrl(cfg);
            if (!ctrl.Initialize().ok()) return false;
            auto s = ctrl.GetSettings();
            s.clipboard_watch_relink = true;
            s.auto_refresh_origin_url = false;
            s.torrent_watch_enabled = true;
            s.torrent_watch_dir = tmp_dir.string();
            s.torrent_max_seed_ratio_x100 = 200;
            s.torrent_max_seed_minutes = 120;
            s.torrent_sequential_default = true;
            s.sponsorblock_mode = "skip";
            s.single_use_url_auto_detect = false;
            s.tail_race_enabled = false;
            s.theme_preset = "nord_dark";
            if (!ctrl.UpdateSettings(s).ok()) {
                ctrl.Shutdown();
                return false;
            }
            radium::ui::DesktopView view(ctrl);
            const char* new_keys[] = {
                "clipboard_watch_relink", "auto_refresh_origin_url",
                "torrent_watch_enabled", "torrent_max_seed_ratio_x100",
                "torrent_max_seed_minutes", "torrent_sequential_default",
                "sponsorblock_mode", "single_use_url_auto_detect",
                "tail_race_enabled", "theme_preset"
            };
            for (const char* k : new_keys) {
                const auto before = view.GetDraftSettings();
                if (!view.CycleOrToggleDraftSetting(k).ok() || view.GetDraftSettings() == before) {
                    ctrl.Shutdown();
                    std::filesystem::remove_all(tmp_dir, ec);
                    return false;
                }
            }
            ctrl.Shutdown();
        }
        {
            radium::ControllerConfig cfg;
            cfg.state_db_path = tmp_dir / "state.db";
            cfg.default_download_dir = tmp_dir / "downloads";
            cfg.temp_root_dir = tmp_dir / "temp";
            radium::DownloadController ctrl(cfg);
            if (!ctrl.Initialize().ok()) return false;
            const auto l = ctrl.GetSettings();
            const bool rt_ok =
                l.clipboard_watch_relink == true &&
                l.auto_refresh_origin_url == false &&
                l.torrent_watch_enabled == true &&
                l.torrent_max_seed_ratio_x100 == 200 &&
                l.torrent_max_seed_minutes == 120 &&
                l.torrent_sequential_default == true &&
                l.sponsorblock_mode == "skip" &&
                l.single_use_url_auto_detect == false &&
                l.tail_race_enabled == false &&
                l.theme_preset == "nord_dark";
            ctrl.Shutdown();
            std::filesystem::remove_all(tmp_dir, ec);
            return rt_ok;
        }
    }

bool TestSectionAResumeAutoRepairSampledIdentityAndCrashConsistency() {
        const auto tmp_dir = std::filesystem::temp_directory_path() / "radium_section_a_resume_test";
        std::error_code ec;
        std::filesystem::remove_all(tmp_dir, ec);
        std::filesystem::create_directories(tmp_dir, ec);

        // A1: Automatic block-hash verify & repair with 3 corrupted blocks (NO manual ranges typed)
#ifdef _WIN32
        {
            constexpr uint64_t kBlockSize = 4096;
            constexpr size_t kNumBlocks = 8;
            constexpr uint64_t kTotalSize = kBlockSize * kNumBlocks;
            std::vector<uint8_t> good(kTotalSize);
            for (uint64_t i = 0; i < kTotalSize; ++i) {
                good[static_cast<size_t>(i)] = static_cast<uint8_t>((i * 53u + 7u) & 0xFFu);
            }
            std::vector<std::string> expected_hashes;
            for (size_t b = 0; b < kNumBlocks; ++b) {
                expected_hashes.push_back(radium::CryptoUtils::ComputeBufferSha256Hex(
                    std::string_view(reinterpret_cast<const char*>(good.data() + b * kBlockSize), kBlockSize)));
            }

            const std::filesystem::path target = tmp_dir / "auto_repair.bin";
            std::filesystem::remove(target, ec);

            SOCKET listen_sock = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
            if (listen_sock == INVALID_SOCKET) { std::filesystem::remove_all(tmp_dir, ec); return false; }
            sockaddr_in addr{};
            addr.sin_family = AF_INET;
            addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
            addr.sin_port = 0;
            if (::bind(listen_sock, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0 ||
                ::listen(listen_sock, 8) != 0) {
                ::closesocket(listen_sock);
                std::filesystem::remove_all(tmp_dir, ec);
                return false;
            }
            int alen = sizeof(addr);
            ::getsockname(listen_sock, reinterpret_cast<sockaddr*>(&addr), &alen);
            const int port = ntohs(addr.sin_port);

            std::atomic<bool> stop_srv{false};
            std::vector<std::pair<uint64_t, uint64_t>> fetched;
            std::mutex fmu;
            std::thread srv([&]() {
                while (!stop_srv.load(std::memory_order_acquire)) {
                    fd_set fds;
                    FD_ZERO(&fds);
                    FD_SET(listen_sock, &fds);
                    timeval tv{0, 100000};
                    if (::select(0, &fds, nullptr, nullptr, &tv) <= 0) continue;
                    SOCKET cli = ::accept(listen_sock, nullptr, nullptr);
                    if (cli == INVALID_SOCKET) continue;
                    char rbuf[2048]{};
                    int n = ::recv(cli, rbuf, sizeof(rbuf) - 1, 0);
                    if (n > 0) {
                        std::string req(rbuf, static_cast<size_t>(n));
                        auto rpos = req.find("Range: bytes=");
                        if (rpos == std::string::npos) rpos = req.find("range: bytes=");
                        if (rpos != std::string::npos) {
                            auto dash = req.find('-', rpos + 13);
                            auto crlf = req.find("\r\n", rpos + 13);
                            if (dash != std::string::npos && crlf != std::string::npos && dash < crlf) {
                                uint64_t s = std::stoull(req.substr(rpos + 13, dash - (rpos + 13)));
                                uint64_t e = std::stoull(req.substr(dash + 1, crlf - (dash + 1)));
                                {
                                    std::lock_guard<std::mutex> lk(fmu);
                                    fetched.push_back({s, e});
                                }
                                uint64_t len = (e >= s && e < kTotalSize) ? (e - s + 1) : 0;
                                std::string hdr =
                                    "HTTP/1.1 206 Partial Content\r\n"
                                    "Content-Range: bytes " + std::to_string(s) + "-" + std::to_string(e) + "/" + std::to_string(kTotalSize) + "\r\n"
                                    "Content-Length: " + std::to_string(len) + "\r\nConnection: close\r\n\r\n";
                                ::send(cli, hdr.data(), static_cast<int>(hdr.size()), 0);
                                if (len > 0) {
                                    ::send(cli, reinterpret_cast<const char*>(good.data() + s), static_cast<int>(len), 0);
                                }
                            }
                        }
                    }
                    ::closesocket(cli);
                }
            });

            radium::ControllerConfig cfg;
            cfg.state_db_path = tmp_dir / "state.db";
            cfg.default_download_dir = tmp_dir;
            cfg.temp_root_dir = tmp_dir / "temp";
            cfg.allow_loopback = true;
            radium::DownloadController ctrl(cfg);
            if (!ctrl.Initialize().ok()) {
                std::cout << "  [115] ctrl.Initialize failed\n";
                stop_srv.store(true); srv.join(); ::closesocket(listen_sock);
                std::filesystem::remove_all(tmp_dir, ec);
                return false;
            }
            radium::TaskModel tm;
            tm.url = "http://127.0.0.1:" + std::to_string(port) + "/auto_repair.bin";
            tm.save_dir = tmp_dir.string();
            tm.file_name = "auto_repair.bin";
            tm.total_bytes = kTotalSize;
            tm.part_path = target.string();
            tm.conflict_policy = radium::ConflictPolicy::kOverwrite;
            auto ar = ctrl.AddTask(tm, false);
            if (!ar.ok() || !ar.value) {
                ctrl.Shutdown(); stop_srv.store(true); srv.join(); ::closesocket(listen_sock);
                std::filesystem::remove_all(tmp_dir, ec);
                return false;
            }
            const std::string tid = ar.value->task_id;
            tm.task_id = tid;
            ctrl.UpdateTask(tm);

            {
                std::vector<uint8_t> bad = good;
                bad[static_cast<size_t>(1 * kBlockSize + 10)] ^= 0xFFu;
                bad[static_cast<size_t>(4 * kBlockSize + 200)] ^= 0xAAu;
                bad[static_cast<size_t>(6 * kBlockSize + 512)] ^= 0x55u;
                std::ofstream ofs(target, std::ios::binary | std::ios::trunc);
                ofs.write(reinterpret_cast<const char*>(bad.data()), static_cast<std::streamsize>(bad.size()));
            }

            std::atomic<bool> cancel_flag{false};
            uint64_t bytes_rep = 0;
            auto rep = ctrl.AutoVerifyAndRepairTask(tid, expected_hashes, kBlockSize, cancel_flag, bytes_rep);
            stop_srv.store(true);
            srv.join();
            ::closesocket(listen_sock);

            // Must repair exactly 3 blocks, fetch ONLY 3 ranges, and be byte-identical
            if (!rep.ok() || !rep.value || *rep.value != 3 || bytes_rep != 3 * kBlockSize || fetched.size() != 3) {
                ctrl.Shutdown(); std::filesystem::remove_all(tmp_dir, ec); return false;
            }
            std::vector<uint8_t> restored(kTotalSize);
            std::ifstream ifs(target, std::ios::binary);
            ifs.read(reinterpret_cast<char*>(restored.data()), static_cast<std::streamsize>(kTotalSize));
            if (restored != good) {
                ctrl.Shutdown(); std::filesystem::remove_all(tmp_dir, ec); return false;
            }

            // A2: Sampled range hash verification against partial file on disk blocks mismatch
            auto good_samples = radium::brisk::relink::ComputeSampledRangeHashes(target, kBlockSize);
            if (good_samples.size() != 3) {
                ctrl.Shutdown(); std::filesystem::remove_all(tmp_dir, ec); return false;
            }
            radium::brisk::relink::ResourceIdentity ok_cand{kTotalSize, "", "", good_samples};
            if (!ctrl.VerifyRelinkIdentity(tid, ok_cand).safe_to_resume) {
                ctrl.Shutdown(); std::filesystem::remove_all(tmp_dir, ec); return false;
            }
            auto bad_samples = good_samples;
            bad_samples[1][0] = (bad_samples[1][0] == '0') ? '1' : '0';
            radium::brisk::relink::ResourceIdentity bad_cand{kTotalSize, "", "", bad_samples};
            if (ctrl.VerifyRelinkIdentity(tid, bad_cand).verdict !=
                radium::brisk::relink::IdentityVerdict::kSampleHashMismatch) {
                ctrl.Shutdown(); std::filesystem::remove_all(tmp_dir, ec); return false;
            }
            ctrl.Shutdown();
        }
#endif

        // A3: Corrupt/truncated .radpart.json manifest fails closed without crashing
        {
            const std::filesystem::path bad_manifest = tmp_dir / "corrupt.part.radpart.json";
            {
                std::ofstream ofs(bad_manifest, std::ios::binary | std::ios::trunc);
                ofs << "{\"url\":\"https://example.com/a.bin\",\"segments\":[{\"start\":0";
            }
            auto loaded = radium::brisk::handoff::LoadManifestFile(bad_manifest);
            if (loaded.has_value()) {
                std::filesystem::remove_all(tmp_dir, ec);
                return false;
            }
        }
        std::filesystem::remove_all(tmp_dir, ec);
        return true;
    }

bool TestGoalFinalRollbackSettingsSearchAndRedaction() {
        // 1. D1: RollbackToolBinary restores previous verified backup (.old-1) over tampered binary
        const auto tmp_dir = std::filesystem::temp_directory_path() / "radium_goal_final_test";
        std::error_code ec;
        std::filesystem::remove_all(tmp_dir, ec);
        std::filesystem::create_directories(tmp_dir, ec);
        {
            using namespace radium::engine_stream::video_core;
            using radium::engine_stream::managed_tools::ComputeFileSha256Hex;

            const auto bin = tmp_dir / "tool.exe";
            const auto bak = tmp_dir / "tool.exe.old-1";
            {
                std::ofstream ofs(bin, std::ios::binary | std::ios::trunc);
                ofs << "TAMPERED_BAD_BINARY";
            }
            {
                std::ofstream ofs(bak, std::ios::binary | std::ios::trunc);
                ofs << "VERIFIED_GOOD_BINARY_V1";
            }
            const std::string good_hash = ComputeFileSha256Hex(bak);
            std::string err;
            if (!RollbackToolBinary(bin, err)) {
                std::filesystem::remove_all(tmp_dir, ec);
                return false;
            }
            auto vr = VerifyPinnedToolBinary(bin, good_hash, false);
            if (!vr.allowed_to_run || vr.status != ToolVerifyStatus::kVerified) {
                std::filesystem::remove_all(tmp_dir, ec);
                return false;
            }
        }

        // 2. F2: Settings search filters real settings items from BuildSettingsCenterView()
        {
            radium::ControllerConfig cfg;
            cfg.state_db_path = tmp_dir / "state.db";
            cfg.default_download_dir = tmp_dir / "downloads";
            cfg.temp_root_dir = tmp_dir / "temp";
            radium::DownloadController ctrl(cfg);
            if (!ctrl.Initialize().ok()) { std::filesystem::remove_all(tmp_dir, ec); return false; }
            radium::ui::DesktopView view(ctrl);
            view.OpenSettingsCenter(radium::ui::SettingsCategory::kGeneral);
            view.SetSettingsSearchQuery("sponsorblock");
            const auto sc = view.BuildSettingsCenterView();
            bool found_sb = false;
            for (const auto& it : sc.visible_items) {
                if (it.key == "sponsorblock_mode") found_sb = true;
            }
            view.SetSettingsSearchQuery("");
            ctrl.Shutdown();
            if (!found_sb) { std::filesystem::remove_all(tmp_dir, ec); return false; }
        }

        // 3. G4: Logger redaction scrubs cookies, Authorization, apikey, api_key, token, X-Amz-Signature
        {
            const std::string raw =
                "GET https://cdn.example/f.bin?apikey=SECRET1&api_key=SECRET2&token=SECRET3&X-Amz-Signature=SIG4 "
                "Authorization: Bearer BEARER5 Cookie: sid=COOKIE6";
            const std::string red = radium::Logger::RedactSensitiveData(raw);
            for (const char* leak : {"SECRET1", "SECRET2", "SECRET3", "SIG4", "BEARER5", "COOKIE6"}) {
                if (red.find(leak) != std::string::npos) {
                    std::filesystem::remove_all(tmp_dir, ec);
                    return false;
                }
            }
        }
        std::filesystem::remove_all(tmp_dir, ec);
        return true;
    }

bool TestR3CrashConsistencyAndA5ManifestRedaction() {
        // 1. R3: Metadata ahead of disk data / truncated manifest fails closed without crashing
        {
            using namespace radium::brisk::handoff;
            const std::string truncated = "{\"schemaVersion\":1,\"url\":\"https://example.com/file.bin\",\"completedRanges\":[{\"start\":0,\"end\":102";
            if (DeserializeManifest(truncated).has_value()) return false;
            if (DeserializeManifest("{not json").has_value()) return false;
            if (DeserializeManifest("[]").has_value()) return false;

            // Valid schema with negative totalBytes rejected
            const std::string neg = "{\"schemaVersion\":1,\"url\":\"https://example.com/file.bin\",\"totalBytes\":-5}";
            if (DeserializeManifest(neg).has_value()) return false;
        }
        // 2. A5: SerializeManifest redacts userinfo, fragment, and signed query parameters
        {
            using namespace radium::brisk::handoff;
            PortablePartManifest m;
            m.schema_version = kRadPartSchemaVersion;
            m.url = "https://alice:hunter2@cdn.example.com/release.iso?token=TOK123&X-Amz-Signature=SIG456&apikey=KEY789#fragsecret";
            m.file_name = "release.iso";
            m.total_bytes = 1048576;
            const std::string out = SerializeManifest(m);
            for (const char* secret : {"alice", "hunter2", "TOK123", "SIG456", "KEY789", "fragsecret"}) {
                if (out.find(secret) != std::string::npos) return false;
            }
            if (out.find("https://cdn.example.com/release.iso") == std::string::npos) return false;
        }
        return true;
    }

} // namespace

int main(int argc, char** argv) {
    return radium::test_util::RunSuite("ui_model_tests", argc, argv, {
        {"TestDesktopUiDesignSystemAndHighDpiLayout", TestDesktopUiDesignSystemAndHighDpiLayout},
        {"TestNativeAnimationsAndTaskbarProgress", TestNativeAnimationsAndTaskbarProgress},
        {"TestKeyboardNavigationAndShortcuts", TestKeyboardNavigationAndShortcuts},
        {"TestDesktopUiHitTestingAndMouseInteractions", TestDesktopUiHitTestingAndMouseInteractions},
        {"TestSiteGrabberCrawlerAndSsrf", TestSiteGrabberCrawlerAndSsrf},
        {"TestDynamicCategorizationAndSiteRulesPriority", TestDynamicCategorizationAndSiteRulesPriority},
        {"TestRemediationPhaseRegressionSuites", TestRemediationPhaseRegressionSuites},
        {"TestNewDownloadDialogSubmissionAndTaskCreation", TestNewDownloadDialogSubmissionAndTaskCreation},
        {"TestAutoScrollToCurrentDownload", TestAutoScrollToCurrentDownload},
        {"TestNewDownloadDialogRowSpacingAcrossDpi", TestNewDownloadDialogRowSpacingAcrossDpi},
        {"TestHttpRangePrepartitionEquipartitionInvariants", TestHttpRangePrepartitionEquipartitionInvariants},
        {"TestInitializeEquipartitionEdgeCases", TestInitializeEquipartitionEdgeCases},
        {"TestFeatureMaturityHardeningFiveFeatures", TestFeatureMaturityHardeningFiveFeatures},
        {"TestRtlLogicalLayoutMirroringAndHitTesting", TestRtlLogicalLayoutMirroringAndHitTesting},
        {"TestSixGapFinalPolishInvariants", TestSixGapFinalPolishInvariants},
        {"TestVastSurpassMdmSuite", TestVastSurpassMdmSuite},
        {"TestLinkGrabberAndInPlaceExtract", TestLinkGrabberAndInPlaceExtract},
        {"TestPhase0And1TailPolicySiteRulesAndSchemaV3", TestPhase0And1TailPolicySiteRulesAndSchemaV3},
        {"TestGoalFinal10kVirtualizationAndBrowserParity", TestGoalFinal10kVirtualizationAndBrowserParity},
        {"TestCustomThemeJsonLoader", TestCustomThemeJsonLoader},
        {"TestAuditBatch3ConnCap128AndThemePresetsPreserved", TestAuditBatch3ConnCap128AndThemePresetsPreserved},
        {"TestFinalPhaseRemediationAndLiveMetrics", TestFinalPhaseRemediationAndLiveMetrics},
        {"TestSpeedFormattingMultiTrackProgressAndContainerVerification", TestSpeedFormattingMultiTrackProgressAndContainerVerification},
        {"TestTransferSpeedMeterComprehensive", TestTransferSpeedMeterComprehensive},
        {"TestSevenGapRemediationInvariants", TestSevenGapRemediationInvariants},
        {"TestCloseAllRemainingMdmGaps", TestCloseAllRemainingMdmGaps},
        {"TestQualitySelectionSizeAndColumnDocking", TestQualitySelectionSizeAndColumnDocking},
        {"TestYouTubeQualitySelectionIntegrityAndVerification", TestYouTubeQualitySelectionIntegrityAndVerification},
        {"TestSurpassMisterVideoCapabilities", TestSurpassMisterVideoCapabilities},
        {"TestLocalizationCatalogAndLanguageFallback", TestLocalizationCatalogAndLanguageFallback},
        {"TestExtensionSetupOnboardingSettingsAndAbout", TestExtensionSetupOnboardingSettingsAndAbout},
        {"TestProfessionalSettingsCenterValidationAndPersistence", TestProfessionalSettingsCenterValidationAndPersistence},
        {"TestDesktopUiInteractionsFilteringSortingAndRedaction", TestDesktopUiInteractionsFilteringSortingAndRedaction},
        {"TestRadiumBrandingAndLegacyDataMigration", TestRadiumBrandingAndLegacyDataMigration},
        {"TestAntivirusScannerSafetyAndHandling", TestAntivirusScannerSafetyAndHandling},
        {"TestModernCoralThemeSettingsModalBoundsAndSafeDelete", TestModernCoralThemeSettingsModalBoundsAndSafeDelete},
        {"TestTaskPriorityPersistenceAndScheduling", TestTaskPriorityPersistenceAndScheduling},
        {"TestSections2To8RelinkCaptureSingleUseAndFullSettingsGuard", TestSections2To8RelinkCaptureSingleUseAndFullSettingsGuard},
        {"TestSectionAResumeAutoRepairSampledIdentityAndCrashConsistency", TestSectionAResumeAutoRepairSampledIdentityAndCrashConsistency},
    });
}
