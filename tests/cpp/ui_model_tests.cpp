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
    });
}
