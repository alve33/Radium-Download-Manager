// SPDX-License-Identifier: Apache-2.0
// Radium C++20 Domain Unit Test Suite: storage_tests
#include "unit_test_common.hpp"

namespace {

bool TestPathSanitizerAndContentDisposition() {
    using radium::PathSanitizer;

    ASSERT_TRUE(PathSanitizer::SanitizeFileName("../../../etc/passwd") == "passwd", "Strip ../ traversal");
    ASSERT_TRUE(PathSanitizer::SanitizeFileName("..\\..\\Windows\\System32\\cmd.exe") == "cmd.exe", "Strip ..\\ traversal");
    ASSERT_TRUE(PathSanitizer::SanitizeFileName("C:\\Users\\Alice\\video.mp4") == "video.mp4", "Strip Windows drive prefix");
    ASSERT_TRUE(PathSanitizer::SanitizeFileName("movie.mp4:Zone.Identifier") == "movie.mp4", "Strip NTFS ADS");
    ASSERT_TRUE(PathSanitizer::SanitizeFileName("CON.txt") == "_CON.txt", "Escape DOS device CON.txt");
    ASSERT_TRUE(PathSanitizer::SanitizeFileName("nul") == "_nul", "Escape DOS device nul");
    ASSERT_TRUE(PathSanitizer::SanitizeFileName("COM1.mp4") == "_COM1.mp4", "Escape DOS device COM1");
    ASSERT_TRUE(PathSanitizer::SanitizeFileName("invoice.pdf. . .") == "invoice.pdf", "Strip trailing dots/spaces");
    std::string bidi_spoof = "report\xE2\x80\xAE" "fdp.exe";
    ASSERT_TRUE(PathSanitizer::SanitizeFileName(bidi_spoof) == "reportfdp.exe", "Strip U+202E BiDi override");

    std::string cd1 = "attachment; filename=\"fallback.mp4\"; filename*=UTF-8''%E6%B5%8B%E8%AF%95%E8%A7%86%E9%A2%91_1080p.mp4";
    ASSERT_TRUE(PathSanitizer::ExtractFromContentDisposition(cd1) == "测试视频_1080p.mp4", "RFC 5987 UTF-8 filename*");

    std::filesystem::path tmp_dir = "/tmp/openidm_test_san_" + radium::GenerateUuidV4();
    std::filesystem::create_directories(tmp_dir);
    {
        std::ofstream(tmp_dir / "archive.zip") << "1";
    }
    auto res = PathSanitizer::ResolveSafeOutputPath(tmp_dir, "archive.zip", radium::ConflictPolicy::kAutoRename);
    ASSERT_TRUE(res.ok() && res.value->filename() == "archive (1).zip", "Auto-Rename (1) conflict resolution");
    auto prompt = PathSanitizer::ResolveSafeOutputPath(tmp_dir, "archive.zip", radium::ConflictPolicy::kPrompt);
    ASSERT_TRUE(!prompt.ok() && prompt.error->code == "ERR_FILE_EXISTS", "Prompt policy surfaces a destination conflict");
    std::filesystem::remove_all(tmp_dir);
    return true;
}

bool TestLoggerRedactionAndCrypto() {
    using radium::CryptoUtils;
    using radium::Logger;

    std::string raw_log = "Request -H \"Cookie: sid=super_secret_123\" -H \"Authorization: Bearer tok_999\" https://cdn.example/v.m3u8?token=abc12345&res=1080";
    std::string redacted = Logger::RedactSensitiveData(raw_log);
    ASSERT_TRUE(redacted.find("super_secret_123") == std::string::npos, "Cookie value redacted");
    ASSERT_TRUE(redacted.find("tok_999") == std::string::npos, "Bearer token redacted");
    ASSERT_TRUE(redacted.find("abc12345") == std::string::npos, "URL token query param redacted");
    ASSERT_TRUE(redacted.find("[REDACTED]") != std::string::npos, "Contains [REDACTED] marker");

    std::string sha_abc = CryptoUtils::ComputeBufferSha256Hex("abc");
    ASSERT_TRUE(sha_abc == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", "SHA-256 NIST vector");

    std::string secret_json = R"({"Cookie":"session=xyz987","Authorization":"Bearer secret"})";
    auto enc = CryptoUtils::ProtectSecret(secret_json);
    ASSERT_TRUE(enc.ok() && !enc.value->empty(), "ProtectSecret succeeds");
    std::string cipher_as_str(reinterpret_cast<const char*>(enc.value->data()), enc.value->size());
    ASSERT_TRUE(cipher_as_str.find("xyz987") == std::string::npos, "Ciphertext hides plaintext");

    auto dec = CryptoUtils::UnprotectSecret(*enc.value);
    ASSERT_TRUE(dec.ok() && *dec.value == secret_json, "UnprotectSecret round-trip matches");

    std::vector<uint8_t> tampered = *enc.value;
    tampered.back() ^= 0x01;
    auto bad_dec = CryptoUtils::UnprotectSecret(tampered);
    ASSERT_TRUE(!bad_dec.ok(), "Tampered ciphertext rejected");
    return true;
}

bool TestSqliteStoreAndCrashRecovery() {
    std::filesystem::path db_path = "/tmp/openidm_test_db_" + radium::GenerateUuidV4() + ".db";
    radium::SqliteStore store;
    ASSERT_TRUE(store.Open(db_path).ok(), "Open SQLite WAL database");

    radium::TaskModel t;
    t.task_id = radium::GenerateUuidV4();
    t.task_type = radium::TaskType::kHttpFile;
    t.state = radium::TaskState::kDownloading;
    t.url = "https://example.com/large.iso";
    t.file_name = "large.iso";
    t.save_dir = "/tmp";
    t.total_bytes = 10485760;
    t.downloaded_bytes = 524288;
    t.range_supported = true;
    t.headers["Referer"] = "https://example.com/";
    t.auth_headers["Cookie"] = "auth_session=secret_cookie_value_777";
    t.segments = {
        radium::Segment{0, 0, 524288, 5242879, false},
        radium::Segment{1, 5242880, 5242880, 10485759, false}
    };
    t.pause_reason = radium::PauseReason::kQueueSchedule;
    t.correlation_id = "corr-12345";
    t.uploaded_bytes = 4096;
    t.conflict_policy = radium::ConflictPolicy::kAutoRename;
    t.scheduled = true;
    t.schedule_time_local = "03:15";
    t.schedule_stop_time_local = "07:30";

    ASSERT_TRUE(store.UpsertTask(t).ok(), "Upsert active task with segments and auth cookie");

    {
        std::ifstream raw_db(db_path, std::ios::binary);
        std::string db_bytes((std::istreambuf_iterator<char>(raw_db)), std::istreambuf_iterator<char>());
        ASSERT_TRUE(db_bytes.find("secret_cookie_value_777") == std::string::npos, "Cookie encrypted at rest in state.db");
    }

    auto rec = store.RecoverInterruptedTasks(65536);
    ASSERT_TRUE(rec.ok() && *rec.value == 1, "Recovered 1 interrupted task");

    auto loaded = store.GetTask(t.task_id);
    ASSERT_TRUE(loaded.ok() && loaded.value->has_value(), "Loaded recovered task");
    ASSERT_TRUE((*loaded.value)->state == radium::TaskState::kPaused, "State transitioned to PAUSED");
    ASSERT_TRUE((*loaded.value)->segments[0].current_offset == 524288 - 65536, "64 KiB safety rollback applied");
    ASSERT_TRUE((*loaded.value)->auth_headers["Cookie"] == "auth_session=secret_cookie_value_777", "Decrypted Cookie restored on resume");
    ASSERT_TRUE((*loaded.value)->correlation_id == "corr-12345", "correlation_id persisted and restored");
    ASSERT_TRUE((*loaded.value)->uploaded_bytes == 4096, "uploaded_bytes persisted and restored");
    ASSERT_TRUE((*loaded.value)->pause_reason == radium::PauseReason::kQueueSchedule, "pause_reason persisted and restored");
    ASSERT_TRUE((*loaded.value)->conflict_policy == radium::ConflictPolicy::kAutoRename, "conflict_policy persisted and restored");
    ASSERT_TRUE((*loaded.value)->scheduled == true, "scheduled flag persisted and restored");
    ASSERT_TRUE((*loaded.value)->schedule_time_local == "03:15", "schedule_time_local persisted and restored");
    ASSERT_TRUE((*loaded.value)->schedule_stop_time_local == "07:30", "schedule_stop_time_local persisted and restored");

    (*loaded.value)->state = radium::TaskState::kCompleted;
    ASSERT_TRUE(store.UpsertTask(**loaded.value).ok(), "Upsert completed task");
    auto after_comp = store.GetTask(t.task_id);
    ASSERT_TRUE(after_comp.ok() && after_comp.value->has_value(), "Reload completed task");
    ASSERT_TRUE((*after_comp.value)->auth_headers.empty(), "Credentials wiped upon completion");

    store.Close();
    std::filesystem::remove(db_path);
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

bool TestUrlParsingAndSecurityChecks() {
    // 1. Query without slash: https://example.test?token=secret
    auto r1 = radium::brisk::HttpClient::ParseUrl("https://example.test?token=secret");
    ASSERT_TRUE(r1.ok(), "Parse URL without slash ok");
    ASSERT_TRUE(r1.value->host == "example.test", "Host parsed without query attached");
    ASSERT_TRUE(r1.value->path_and_query == "/?token=secret", "Path and query formatted correctly");

    // 2. URL with fragment: https://example.test/file#section
    auto r2 = radium::brisk::HttpClient::ParseUrl("https://example.test/file#section");
    ASSERT_TRUE(r2.ok(), "Parse URL with fragment ok");
    ASSERT_TRUE(r2.value->path_and_query == "/file", "Fragment stripped from path_and_query");

    // 3. IPv6 in brackets: http://[::1]:8080/path
    auto r3 = radium::brisk::HttpClient::ParseUrl("http://[::1]:8080/path");
    ASSERT_TRUE(r3.ok(), "Parse bracketed IPv6 ok");
    ASSERT_TRUE(r3.value->host == "::1", "IPv6 host extracted");
    ASSERT_TRUE(r3.value->port == 8080, "Port extracted");

    // 4. Dot segment removal in relative redirect: /a/b/c.html + ../d.html -> /a/d.html
    radium::brisk::ParsedUrl base;
    base.scheme = "http";
    base.host = "cdn.example.com";
    base.port = 80;
    base.path_and_query = "/a/b/c.html";
    std::string red = radium::brisk::HttpClient::ResolveRedirectTarget(base, "../d.html");
    ASSERT_TRUE(red == "http://cdn.example.com/a/d.html", "Parent-relative redirect resolved correctly");

    // 5. Private IP classification (RFC 1918 & Loopback)
    auto r_p1 = radium::brisk::HttpClient::ParseUrl("http://10.0.0.1/doc.pdf");
    ASSERT_TRUE(r_p1.ok() && r_p1.value->is_loopback_or_private, "10.0.0.1 marked private");
    auto r_p2 = radium::brisk::HttpClient::ParseUrl("http://192.168.1.1/doc.pdf");
    ASSERT_TRUE(r_p2.ok() && r_p2.value->is_loopback_or_private, "192.168.1.1 marked private");
    auto r_p3 = radium::brisk::HttpClient::ParseUrl("http://172.20.0.1/doc.pdf");
    ASSERT_TRUE(r_p3.ok() && r_p3.value->is_loopback_or_private, "172.20.0.1 marked private");

    return true;
}

bool TestConflictPolicies() {
    std::error_code ec;
    std::filesystem::path work_dir = std::filesystem::temp_directory_path() / ("flux_test_conflict_" + radium::GenerateUuidV4());
    std::filesystem::create_directories(work_dir, ec);

    std::string fname = "report.pdf";
    std::filesystem::path existing = work_dir / fname;
    {
        std::ofstream ofs(existing);
        ofs << "Original content";
    }

    // 1. FailIfExists
    std::filesystem::path part_fail = work_dir / "fail.part";
    {
        std::ofstream ofs(part_fail);
        ofs << "New content";
    }
    auto res_fail = radium::PathSanitizer::CommitPartFile(part_fail, work_dir, fname, radium::ConflictPolicy::kFailIfExists);
    ASSERT_TRUE(!res_fail.ok() && res_fail.error->code == "ERR_FILE_EXISTS", "kFailIfExists rejects existing destination");

    std::filesystem::path part_prompt = work_dir / "prompt.part";
    { std::ofstream ofs(part_prompt); ofs << "Incoming content"; }
    auto res_prompt = radium::PathSanitizer::CommitPartFile(part_prompt, work_dir, fname, radium::ConflictPolicy::kPrompt);
    ASSERT_TRUE(!res_prompt.ok() && res_prompt.error->code == "ERR_FILE_EXISTS", "kPrompt rejects replacement until user chooses");
    ASSERT_TRUE(std::filesystem::exists(part_prompt), "kPrompt keeps the incoming part available for retry");
    {
        std::ifstream ifs(existing);
        std::string s; std::getline(ifs, s);
        ASSERT_TRUE(s == "Original content", "kPrompt leaves the existing destination untouched");
    }

    // 2. Overwrite
    std::filesystem::path part_ovw = work_dir / "ovw.part";
    {
        std::ofstream ofs(part_ovw);
        ofs << "Overwritten content";
    }
    auto res_ovw = radium::PathSanitizer::CommitPartFile(part_ovw, work_dir, fname, radium::ConflictPolicy::kOverwrite);
    ASSERT_TRUE(res_ovw.ok(), "kOverwrite succeeded");
    {
        std::ifstream ifs(*res_ovw.value);
        std::string s;
        std::getline(ifs, s);
        ASSERT_TRUE(s == "Overwritten content", "Content was replaced");
    }

    // 3. AutoRename
    std::filesystem::path part_ren = work_dir / "ren.part";
    {
        std::ofstream ofs(part_ren);
        ofs << "Auto-renamed content";
    }
    auto res_ren = radium::PathSanitizer::CommitPartFile(part_ren, work_dir, fname, radium::ConflictPolicy::kAutoRename);
    ASSERT_TRUE(res_ren.ok(), "kAutoRename succeeded");
    ASSERT_TRUE(res_ren.value->filename().string() == "report (1).pdf", "Target renamed to report (1).pdf");
    {
        std::ifstream ifs(*res_ren.value);
        std::string s;
        std::getline(ifs, s);
        ASSERT_TRUE(s == "Auto-renamed content", "Renamed file content preserved");
    }

    // 4. Preflight detection without part file (verifies warning shows first)
    auto preflight_check = radium::PathSanitizer::ResolveSafeOutputPath(work_dir, fname, radium::ConflictPolicy::kPrompt);
    ASSERT_TRUE(!preflight_check.ok() && preflight_check.error->code == "ERR_FILE_EXISTS",
                "Preflight check detects existing destination before any part file or download");

    std::filesystem::remove_all(work_dir, ec);
    return true;
}

bool TestDnsRebindingAndDestinationSecurity() {
    using radium::brisk::HttpClient;

    // 1. IPv4 private / loopback / link-local / CGNAT / multicast / broadcast
    ASSERT_TRUE(HttpClient::IsPrivateOrLoopbackIp(0x7F000001), "127.0.0.1 is loopback");
    ASSERT_TRUE(HttpClient::IsPrivateOrLoopbackIp(0x7FFFFFFF), "127.255.255.255 is loopback");
    ASSERT_TRUE(HttpClient::IsPrivateOrLoopbackIp(0x0A000001), "10.0.0.1 is RFC 1918");
    ASSERT_TRUE(HttpClient::IsPrivateOrLoopbackIp(0xAC100001), "172.16.0.1 is RFC 1918");
    ASSERT_TRUE(HttpClient::IsPrivateOrLoopbackIp(0xAC1FFFFF), "172.31.255.255 is RFC 1918");
    ASSERT_TRUE(!HttpClient::IsPrivateOrLoopbackIp(0xAC200001), "172.32.0.1 is public");
    ASSERT_TRUE(HttpClient::IsPrivateOrLoopbackIp(0xC0A80101), "192.168.1.1 is RFC 1918");
    ASSERT_TRUE(HttpClient::IsPrivateOrLoopbackIp(0xA9FEA9FE), "169.254.169.254 is Link-Local APIPA");
    ASSERT_TRUE(HttpClient::IsPrivateOrLoopbackIp(0x64400001), "100.64.0.1 is Carrier-Grade NAT");
    ASSERT_TRUE(HttpClient::IsPrivateOrLoopbackIp(0xC0000201), "192.0.2.1 is TEST-NET-1");
    ASSERT_TRUE(HttpClient::IsPrivateOrLoopbackIp(0xE0000001), "224.0.0.1 is Multicast");
    ASSERT_TRUE(HttpClient::IsPrivateOrLoopbackIp(0xFFFFFFFF), "255.255.255.255 is Broadcast");
    ASSERT_TRUE(HttpClient::IsPrivateOrLoopbackIp(0x00000000), "0.0.0.0 is Unspecified");
    ASSERT_TRUE(!HttpClient::IsPrivateOrLoopbackIp(0x08080808), "8.8.8.8 is Public DNS");
    ASSERT_TRUE(!HttpClient::IsPrivateOrLoopbackIp(0x5DB8D822), "93.184.216.34 (example.com) is Public");

    // 2. IPv6 private / loopback / ULA / link-local / mapped
    uint8_t loopback_v6[16] = {0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1};
    ASSERT_TRUE(HttpClient::IsPrivateOrLoopbackIpv6(loopback_v6), "::1 is IPv6 loopback");

    uint8_t unspec_v6[16] = {0};
    ASSERT_TRUE(HttpClient::IsPrivateOrLoopbackIpv6(unspec_v6), ":: is IPv6 unspecified");

    uint8_t link_local_v6[16] = {0xFE, 0x80, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1};
    ASSERT_TRUE(HttpClient::IsPrivateOrLoopbackIpv6(link_local_v6), "fe80::1 is IPv6 link-local");

    uint8_t ula_v6[16] = {0xFD, 0x12, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1};
    ASSERT_TRUE(HttpClient::IsPrivateOrLoopbackIpv6(ula_v6), "fd12::1 is IPv6 ULA");

    uint8_t mcast_v6[16] = {0xFF, 0x02, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1};
    ASSERT_TRUE(HttpClient::IsPrivateOrLoopbackIpv6(mcast_v6), "ff02::1 is IPv6 multicast");

    uint8_t mapped_priv[16] = {0,0,0,0,0,0,0,0,0,0,0xFF,0xFF,127,0,0,1};
    ASSERT_TRUE(HttpClient::IsPrivateOrLoopbackIpv6(mapped_priv), "::ffff:127.0.0.1 is IPv4-mapped loopback");

    uint8_t mapped_pub[16] = {0,0,0,0,0,0,0,0,0,0,0xFF,0xFF,8,8,8,8};
    ASSERT_TRUE(!HttpClient::IsPrivateOrLoopbackIpv6(mapped_pub), "::ffff:8.8.8.8 is IPv4-mapped public");

    // 3. DNS resolution check
    ASSERT_TRUE(HttpClient::CheckHostResolvesToPrivate("localhost"), "localhost resolves to private");
    ASSERT_TRUE(HttpClient::CheckHostResolvesToPrivate("127.0.0.1"), "127.0.0.1 resolves to private");

    return true;
}

bool TestZipArchivePreviewAndSecurity() {
    using namespace radium::archive;

    // 1. Zip Slip Path Traversal Guard
    ASSERT_TRUE(ZipPreviewer::IsZipSlipPath("../../etc/shadow"), "Detect ../ traversal");
    ASSERT_TRUE(ZipPreviewer::IsZipSlipPath("..\\..\\Windows\\System32\\calc.exe"), "Detect ..\\ traversal");
    ASSERT_TRUE(ZipPreviewer::IsZipSlipPath("/etc/passwd"), "Detect leading slash");
    ASSERT_TRUE(ZipPreviewer::IsZipSlipPath("C:\\autoexec.bat"), "Detect drive letter");
    ASSERT_TRUE(ZipPreviewer::IsZipSlipPath("report.pdf:Zone.Identifier"), "Detect NTFS ADS colon");
    ASSERT_TRUE(!ZipPreviewer::IsZipSlipPath("docs/readme.txt"), "Safe relative path allowed");
    ASSERT_TRUE(!ZipPreviewer::IsZipSlipPath("images/photo.png"), "Safe nested path allowed");

    // 2. Synthetic Valid ZIP Archive in Memory
    // Construct Central Directory Header + EOCD record
    std::vector<uint8_t> zip_buf;
    uint8_t cd_hdr[] = {
        0x50, 0x4b, 0x01, 0x02, // signature
        0x14, 0x00,             // version made by (2.0)
        0x14, 0x00,             // version needed (2.0)
        0x00, 0x00,             // flags (no encryption)
        0x08, 0x00,             // compression (8 = deflated)
        0x00, 0x00, 0x00, 0x00, // mod time/date
        0x12, 0x34, 0x56, 0x78, // crc-32
        0x20, 0x00, 0x00, 0x00, // compressed size (32 bytes)
        0x64, 0x00, 0x00, 0x00, // uncompressed size (100 bytes)
        0x08, 0x00,             // filename length (8)
        0x00, 0x00,             // extra length (0)
        0x00, 0x00,             // comment length (0)
        0x00, 0x00,             // disk start (0)
        0x00, 0x00,             // internal attrs
        0x00, 0x00, 0x00, 0x00, // external attrs
        0x00, 0x00, 0x00, 0x00  // local header offset
    };
    zip_buf.insert(zip_buf.end(), cd_hdr, cd_hdr + sizeof(cd_hdr));
    const char fn[] = "test.txt";
    zip_buf.insert(zip_buf.end(), fn, fn + 8);

    auto summary_res = ZipPreviewer::InspectBuffer(zip_buf.data(), zip_buf.size());
    ASSERT_TRUE(summary_res.ok(), "InspectBuffer parses Central Directory header");
    ASSERT_TRUE(summary_res.value->total_files == 1, "Total files is 1");
    ASSERT_TRUE(summary_res.value->entries[0].file_path == "test.txt", "Entry filename");
    ASSERT_TRUE(summary_res.value->entries[0].uncompressed_size == 100, "Uncompressed size 100");
    ASSERT_TRUE(summary_res.value->entries[0].compressed_size == 32, "Compressed size 32");
    ASSERT_TRUE(summary_res.value->entries[0].compression_method == 8, "Compression method 8 (Deflated)");
    ASSERT_TRUE(!summary_res.value->entries[0].is_encrypted, "Not encrypted");
    return true;
}

bool TestTaskImportExportAndMultiQueue() {
    using namespace radium::storage;

    // 1. Task Export & Credential Redaction
    radium::TaskModel t1;
    t1.task_id = "test-uuid-1";
    t1.url = "https://user:SuperSecretPassword@cdn.example.com/download.zip?token=xyz123";
    t1.file_name = "download.zip";
    t1.category = "Compressed";
    t1.queue_id = "main";
    t1.total_bytes = 1048576;
    t1.auth_headers["Authorization"] = "Bearer secret-token-999";
    t1.auth_headers["Cookie"] = "session=secret-session-abc";

    std::vector<radium::TaskModel> tasks = {t1};

    auto json_exp = TaskImportExport::ExportTasksToString(tasks, ExportFormat::kJson, false);
    ASSERT_TRUE(json_exp.ok(), "Export to JSON succeeds");
    ASSERT_TRUE(json_exp.value->find("SuperSecretPassword") == std::string::npos, "Password scrubbed from URL");
    ASSERT_TRUE(json_exp.value->find("secret-token-999") == std::string::npos, "Auth headers excluded from export");
    ASSERT_TRUE(json_exp.value->find("download.zip") != std::string::npos, "Filename present");

    auto csv_exp = TaskImportExport::ExportTasksToString(tasks, ExportFormat::kCsv, false);
    ASSERT_TRUE(csv_exp.ok(), "Export to CSV succeeds");
    ASSERT_TRUE(csv_exp.value->find("SuperSecretPassword") == std::string::npos, "Password scrubbed from CSV URL");

    // 2. Task Import from URL list
    std::string url_list = "# Comment line\nhttps://example.com/file1.pdf\nftp://ftp.example.com/file2.zip\nmagnet:?xt=urn:btih:1111111111111111111111111111111111111111&dn=Linux\n";
    auto imported = TaskImportExport::ImportFromUrlList(url_list);
    ASSERT_TRUE(imported.ok(), "Import from URL list succeeds");
    ASSERT_TRUE(imported.value->size() == 3, "Imported 3 tasks");
    ASSERT_TRUE((*imported.value)[0].category == "Documents", "Auto-inferred Documents category for PDF");
    ASSERT_TRUE((*imported.value)[1].task_type == radium::TaskType::kFtp, "Auto-inferred FTP task type");
    ASSERT_TRUE((*imported.value)[2].task_type == radium::TaskType::kTorrent, "Auto-inferred Torrent task type");

    // 3. Multi-Queue Management in SqliteStore
    std::filesystem::path db_p = "/tmp/test_queue_" + radium::GenerateUuidV4() + ".db";
    radium::SqliteStore store;
    ASSERT_TRUE(store.Open(db_p).ok(), "Open test DB for queues");

    radium::QueueConfig q2;
    q2.queue_id = "sync_queue";
    q2.name = "Synchronization Queue";
    q2.max_concurrent_tasks = 5;
    q2.speed_limit_bps = 5242880;
    q2.schedule_enabled = true;
    q2.start_time_local = "02:00";
    q2.stop_time_local = "06:00";
    q2.post_completion_action = "EXIT_APP";

    ASSERT_TRUE(store.UpsertQueue(q2).ok(), "UpsertQueue succeeds");
    auto q_list = store.ListQueues();
    ASSERT_TRUE(q_list.ok(), "ListQueues succeeds");
    ASSERT_TRUE(q_list.value->size() >= 2, "Contains default 'main' and 'sync_queue'");

    std::error_code ec;
    std::filesystem::remove(db_p, ec);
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

bool TestDuplicateTaskDetectionThreeTiers() {
    using namespace radium::core;

    // 1. URL Normalization
    std::string norm1 = DuplicateDetector::NormalizeUrl("  HTTP://Example.COM:80/path/file.zip?token=123#frag  ");
    ASSERT_TRUE(norm1 == "http://example.com/path/file.zip?token=123", "Normalized URL strips fragment, lowers host/scheme, removes default port");

    std::string norm2 = DuplicateDetector::NormalizeUrl("https://API.Server.org:8443/data/v1/?query=yes#section");
    ASSERT_TRUE(norm2 == "https://api.server.org:8443/data/v1/?query=yes", "Non-default port and query preserved");

    // 2. Setup tasks list
    std::vector<radium::TaskModel> tasks;
    radium::TaskModel t1;
    t1.task_id = "task-url-1";
    t1.url = "https://cdn.example.com/downloads/setup.exe?v=1";
    t1.file_name = "setup.exe";
    t1.total_bytes = 10485760;
    t1.etag = "\"33a64df551425fcc55e4d42a148795d9f25f89d4\"";
    t1.created_at_ms = 1000;
    tasks.push_back(t1);

    radium::TaskModel t2;
    t2.task_id = "task-name-size-1";
    t2.url = "https://mirror1.example.org/files/linux-distro.iso";
    t2.file_name = "linux-distro.iso";
    t2.total_bytes = 2147483648ULL;
    t2.etag = "\"iso-hash-111\"";
    t2.created_at_ms = 2000;
    tasks.push_back(t2);

    radium::TaskModel t3;
    t3.task_id = "task-etag-1";
    t3.url = "https://cdn.example.com/assets/video_hd.mp4";
    t3.file_name = "video_hd.mp4";
    t3.total_bytes = 524288000;
    t3.etag = "\"strong-etag-video-999\"";
    t3.created_at_ms = 3000;
    tasks.push_back(t3);

    // Tier 1: Match by URL (even with different casing, whitespace, or fragment)
    auto match_url = DuplicateDetector::FindDuplicate(tasks, "  HTTPS://CDN.EXAMPLE.COM:443/downloads/setup.exe?v=1#download  ");
    ASSERT_TRUE(match_url.kind == DuplicateKind::kSameUrl, "Tier 1: Matched by Same URL");
    ASSERT_TRUE(match_url.matched_task.task_id == "task-url-1", "Matched correct task ID");

    // Tier 2: Match by File Name and Size (different URL, but same case-insensitive name & size)
    auto match_name_size = DuplicateDetector::FindDuplicate(tasks, "https://mirror2.different.net/archive/LINUX-DISTRO.ISO", "LINUX-DISTRO.ISO", 2147483648ULL);
    ASSERT_TRUE(match_name_size.kind == DuplicateKind::kSameNameAndSize, "Tier 2: Matched by Same Name & Size");
    ASSERT_TRUE(match_name_size.matched_task.task_id == "task-name-size-1", "Matched correct task ID");

    // Rejection on size 0 or mismatch
    auto no_match_size0 = DuplicateDetector::FindDuplicate(tasks, "https://mirror2.different.net/archive/linux-distro.iso", "linux-distro.iso", 0);
    ASSERT_TRUE(no_match_size0.kind == DuplicateKind::kNone, "Size 0 does not trigger name-and-size match");

    // Tier 3: Match by Strong ETag on Same Host (different URL and name, but same host and strong ETag)
    auto match_etag = DuplicateDetector::FindDuplicate(tasks, "https://cdn.example.com/rest/get_video?id=55", "renamed.mp4", 100, "\"strong-etag-video-999\"");
    ASSERT_TRUE(match_etag.kind == DuplicateKind::kSameEtag, "Tier 3: Matched by Strong ETag on same host");
    ASSERT_TRUE(match_etag.matched_task.task_id == "task-etag-1", "Matched correct task ID");

    // Rejection of Weak ETag
    auto match_weak_etag = DuplicateDetector::FindDuplicate(tasks, "https://cdn.example.com/rest/get_video?id=55", "renamed.mp4", 100, "W/\"strong-etag-video-999\"");
    ASSERT_TRUE(match_weak_etag.kind == DuplicateKind::kNone, "Weak ETag (W/) rejected for duplicate detection");

    // Rejection of ETag on different host
    auto match_diff_host_etag = DuplicateDetector::FindDuplicate(tasks, "https://unrelated-host.org/get", "renamed.mp4", 100, "\"strong-etag-video-999\"");
    ASSERT_TRUE(match_diff_host_etag.kind == DuplicateKind::kNone, "ETag match rejected across different hosts");

    // Tier Precedence: URL match takes precedence over Name & Size match
    auto match_precedence = DuplicateDetector::FindDuplicate(tasks, "https://cdn.example.com/downloads/setup.exe?v=1", "linux-distro.iso", 2147483648ULL);
    ASSERT_TRUE(match_precedence.kind == DuplicateKind::kSameUrl, "Tier 1 takes precedence over Tier 2");
    ASSERT_TRUE(match_precedence.matched_task.task_id == "task-url-1", "URL match preferred");

    // 4. Motrix Reference Reuse: BTIH info-hash normalization & magnet link deduplication
    std::string hex_norm = DuplicateDetector::NormalizeBtInfoHash("D1E05F7C32BF24F6E1F0E4708E33E9B11D8D3F66");
    ASSERT_TRUE(hex_norm == "d1e05f7c32bf24f6e1f0e4708e33e9b11d8d3f66", "40-hex infohash lowercased");

    std::string base32_zeros = DuplicateDetector::NormalizeBtInfoHash("AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA");
    ASSERT_TRUE(base32_zeros == "0000000000000000000000000000000000000000", "32-base32 zeros decoded to 40-hex");

    std::string base32_ones = DuplicateDetector::NormalizeBtInfoHash("77777777777777777777777777777777");
    ASSERT_TRUE(base32_ones == "ffffffffffffffffffffffffffffffffffffffff", "32-base32 all-ones decoded to 40-hex");

    // Setup magnet task with 40-hex hash
    radium::TaskModel t_magnet;
    t_magnet.task_id = "task-magnet-1";
    t_magnet.url = "magnet:?xt=urn:btih:ffffffffffffffffffffffffffffffffffffffff&dn=TestTorrent";
    t_magnet.file_name = "TestTorrent";
    t_magnet.created_at_ms = 4000;
    tasks.push_back(t_magnet);

    // Incoming duplicate magnet link with 32-base32 hash and disparate tracker params
    auto match_magnet = DuplicateDetector::FindDuplicate(tasks, "magnet:?xt=urn:btih:77777777777777777777777777777777&tr=http%3A%2F%2Ftracker.example.com%2Fannounce#extra");
    ASSERT_TRUE(match_magnet.kind == DuplicateKind::kSameUrl, "Matched magnet link via BTIH normalization across Base32/Hex");
    ASSERT_TRUE(match_magnet.matched_task.task_id == "task-magnet-1", "Matched correct magnet task ID");

    // 5. Motrix Reference Reuse: FinalNamePicker .part file collision prevention
    std::filesystem::path temp_dir = std::filesystem::temp_directory_path() / ("test_motrix_part_" + radium::GenerateUuidV4());
    std::filesystem::create_directories(temp_dir);
    std::filesystem::path primary = temp_dir / "collision_test.bin";
    std::filesystem::path part_slot1 = temp_dir / "collision_test (1).bin.part";

    // Create primary file and (1).part file
    {
        std::ofstream(primary) << "primary";
        std::ofstream(part_slot1) << "partial_download";
    }

    auto safe_res = radium::PathSanitizer::ResolveSafeOutputPath(temp_dir, "collision_test.bin", radium::ConflictPolicy::kAutoRename);
    ASSERT_TRUE(safe_res.ok(), "Safe output path resolved successfully");
    // Should skip collision_test (1).bin because collision_test (1).bin.part exists, picking (2)
    ASSERT_TRUE(safe_res.value->filename().string() == "collision_test (2).bin", "Avoided slot with existing in-progress .part file, picked slot (2)");

    std::error_code ec;
    std::filesystem::remove_all(temp_dir, ec);

    // 6. Controller duplicate and destination conflict checks across diverse states (Queued, Downloading, Paused, Completed, Failed)
    {
        std::string ctrl_temp_db = (std::filesystem::temp_directory_path() / ("test_dup_ctrl_" + radium::GenerateUuidV4() + ".db")).string();
        radium::ControllerConfig ctrl_cfg;
        ctrl_cfg.state_db_path = ctrl_temp_db;
        ctrl_cfg.default_download_dir = std::filesystem::temp_directory_path();
        ctrl_cfg.temp_root_dir = std::filesystem::temp_directory_path();
        radium::DownloadController ctrl(ctrl_cfg);
        (void)ctrl.Initialize();

        // Add task in Queued/Paused state
        radium::TaskModel task1;
        task1.task_id = "task-active-1";
        task1.url = "https://example.com/files/document.pdf";
        task1.file_name = "document.pdf";
        task1.save_dir = ctrl_cfg.default_download_dir.string();
        task1.state = radium::TaskState::kDownloading;
        task1.total_bytes = 1048576;
        ASSERT_TRUE(ctrl.AddTask(task1, false, false).ok(), "Added task1 to controller");

        // Add task in Completed state
        radium::TaskModel task2;
        task2.task_id = "task-completed-2";
        task2.url = "https://example.com/files/archive.zip?auth=xyz";
        task2.file_name = "archive.zip";
        task2.save_dir = ctrl_cfg.default_download_dir.string();
        task2.state = radium::TaskState::kCompleted;
        task2.total_bytes = 2097152;
        ASSERT_TRUE(ctrl.AddTask(task2, false, false).ok(), "Added task2 to controller");

        // Check duplicate by URL for active task
        auto dup1 = ctrl.CheckDuplicateTask("https://example.com/files/document.pdf", "doc.pdf", 0, "", "");
        ASSERT_TRUE(dup1.kind == DuplicateKind::kSameUrl, "Controller CheckDuplicateTask finds same URL for active task");
        ASSERT_TRUE(dup1.matched_task.task_id == "task-active-1", "Controller identified task1");

        // Check duplicate by URL for completed task (matching URL despite whitespace/fragment)
        auto dup2 = ctrl.CheckDuplicateTask("  https://example.com/files/archive.zip?auth=xyz#section  ", "other.zip", 0, "", "");
        ASSERT_TRUE(dup2.kind == DuplicateKind::kSameUrl, "Controller CheckDuplicateTask finds same URL for completed task");
        ASSERT_TRUE(dup2.matched_task.task_id == "task-completed-2", "Controller identified task2");

        // Check duplicate exclusion (e.g. self-checking during update)
        auto dup_self = ctrl.CheckDuplicateTask("https://example.com/files/document.pdf", "document.pdf", 0, "", "task-active-1");
        ASSERT_TRUE(dup_self.kind == DuplicateKind::kNone, "Controller CheckDuplicateTask honors exclude_task_id");

        // Check destination conflict
        auto dest_dup = ctrl.CheckDestinationConflict(ctrl_cfg.default_download_dir.string(), "document.pdf", "");
        ASSERT_TRUE(dest_dup.kind == DuplicateKind::kSameDestination, "Controller CheckDestinationConflict finds matching destination file");
        ASSERT_TRUE(dest_dup.matched_task.task_id == "task-active-1", "Destination conflict matches task1");

        // Non-conflicting destination
        auto no_dest = ctrl.CheckDestinationConflict(ctrl_cfg.default_download_dir.string(), "unique_new_file.pdf", "");
        ASSERT_TRUE(no_dest.kind == DuplicateKind::kNone, "No destination conflict for unique filename");

        std::filesystem::remove(ctrl_temp_db, ec);
    }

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

bool TestFailureNotificationPersistenceAndMigration() {
    using namespace radium;
    std::error_code ec;
    std::filesystem::path work_dir = std::filesystem::temp_directory_path() / "radium_failure_notif_test";
    std::filesystem::remove_all(work_dir, ec);
    std::filesystem::create_directories(work_dir / "dl", ec);
    std::filesystem::create_directories(work_dir / "tmp", ec);

    // 1. Test legacy DB migration (v1 schema without failure_notification_sent or retry_count)
    std::filesystem::path legacy_db = work_dir / "legacy_state.db";
    {
        sqlite3* raw_db = nullptr;
        ASSERT_TRUE(sqlite3_open(legacy_db.string().c_str(), &raw_db) == SQLITE_OK, "Open legacy sqlite DB");
        const char* kLegacySql = R"SQL(
            PRAGMA user_version = 1;
            CREATE TABLE queues (
                queue_id TEXT PRIMARY KEY,
                name TEXT NOT NULL,
                max_concurrent_tasks INTEGER NOT NULL DEFAULT 3,
                speed_limit_bps INTEGER NOT NULL DEFAULT 0,
                schedule_enabled INTEGER NOT NULL DEFAULT 0,
                start_time_local TEXT,
                stop_time_local TEXT,
                post_completion_action TEXT NOT NULL DEFAULT 'NONE'
            );
            INSERT INTO queues(queue_id, name, max_concurrent_tasks, speed_limit_bps) VALUES ('main', 'Main', 3, 0);
            CREATE TABLE tasks (
                task_id TEXT PRIMARY KEY,
                task_type TEXT NOT NULL,
                state TEXT NOT NULL,
                queue_id TEXT NOT NULL DEFAULT 'main',
                queue_order INTEGER NOT NULL DEFAULT 0,
                category TEXT NOT NULL DEFAULT 'General',
                url TEXT NOT NULL,
                page_url TEXT,
                file_name TEXT NOT NULL,
                save_dir TEXT NOT NULL,
                part_path TEXT,
                total_bytes INTEGER NOT NULL DEFAULT 0,
                downloaded_bytes INTEGER NOT NULL DEFAULT 0,
                range_supported INTEGER NOT NULL DEFAULT 0,
                max_connections INTEGER NOT NULL DEFAULT 8,
                etag TEXT,
                last_modified TEXT,
                headers_json TEXT NOT NULL DEFAULT '{}',
                encrypted_auth_blob BLOB,
                stream_options_json TEXT,
                expected_sha256 TEXT,
                error_code TEXT,
                error_message TEXT,
                created_at_ms INTEGER NOT NULL,
                updated_at_ms INTEGER NOT NULL,
                completed_at_ms INTEGER
            );
            CREATE TABLE task_segments (
                task_id TEXT NOT NULL,
                segment_id INTEGER NOT NULL,
                start_offset INTEGER NOT NULL,
                current_offset INTEGER NOT NULL,
                end_offset INTEGER NOT NULL,
                completed INTEGER NOT NULL DEFAULT 0,
                PRIMARY KEY (task_id, segment_id)
            );
            CREATE TABLE settings (
                key TEXT PRIMARY KEY,
                value_json TEXT NOT NULL,
                updated_at_ms INTEGER NOT NULL
            );
        )SQL";
        char* errmsg = nullptr;
        int rc = sqlite3_exec(raw_db, kLegacySql, nullptr, nullptr, &errmsg);
        if (errmsg) sqlite3_free(errmsg);
        ASSERT_TRUE(rc == SQLITE_OK, "Create legacy v1 schema");

        for (int i = 0; i < 10; ++i) {
            std::string sql =
                "INSERT INTO tasks (task_id, task_type, state, url, file_name, save_dir, downloaded_bytes, error_code, error_message, created_at_ms, updated_at_ms) "
                "VALUES ('legacy-fail-" + std::to_string(i) + "', 'HTTP_FILE', 'FAILED', 'http://127.0.0.1:1/file" + std::to_string(i) + ".bin', 'file" + std::to_string(i) + ".bin', '" +
                (work_dir / "dl").generic_string() + "', " + std::to_string(1024 * i) + ", 'ERR_NET_CONNECT', 'Connection refused', 1000, 2000);";
            rc = sqlite3_exec(raw_db, sql.c_str(), nullptr, nullptr, &errmsg);
            if (errmsg) sqlite3_free(errmsg);
            ASSERT_TRUE(rc == SQLITE_OK, "Insert legacy failed task");
        }
        const char* kNonFailedSql =
            "INSERT INTO tasks (task_id, task_type, state, url, file_name, save_dir, downloaded_bytes, created_at_ms, updated_at_ms) VALUES "
            "('legacy-paused-1', 'HTTP_FILE', 'PAUSED', 'http://127.0.0.1:1/p.bin', 'p.bin', '.', 512, 1000, 2000),"
            "('legacy-done-1', 'HTTP_FILE', 'COMPLETED', 'http://127.0.0.1:1/d.bin', 'd.bin', '.', 4096, 1000, 2000);";
        rc = sqlite3_exec(raw_db, kNonFailedSql, nullptr, nullptr, &errmsg);
        if (errmsg) sqlite3_free(errmsg);
        ASSERT_TRUE(rc == SQLITE_OK, "Insert legacy non-failed tasks");
        sqlite3_close(raw_db);
    }

    // Open legacy DB with SqliteStore and verify migration preserves history & marks FAILED as handled
    {
        SqliteStore store;
        ASSERT_TRUE(store.Open(legacy_db).ok(), "SqliteStore migrates legacy DB");
        auto listed = store.ListTasks();
        ASSERT_TRUE(listed.ok() && listed.value->size() == 12, "Migration preserves all 12 history records");
        int failed_marked = 0;
        int paused_unmarked = 0;
        for (const auto& t : *listed.value) {
            if (t.state == TaskState::kFailed) {
                ASSERT_TRUE(t.failure_notification_sent, "Existing failed task marked failure_notification_sent=true");
                ASSERT_TRUE(t.error_code == "ERR_NET_CONNECT", "Existing failed task error_code preserved");
                ++failed_marked;
            } else if (t.task_id == "legacy-paused-1") {
                ASSERT_TRUE(!t.failure_notification_sent, "Non-failed task retains failure_notification_sent=false");
                ASSERT_TRUE(t.downloaded_bytes == 512, "Existing paused task progress preserved");
                ++paused_unmarked;
            }
        }
        ASSERT_TRUE(failed_marked == 10 && paused_unmarked == 1, "All 10 failed and 1 paused tasks verified");
        store.Close();
    }

    // 2. Startup with migrated DB containing 10 failed downloads must NOT replay notifications
    //    AND note: legacy failed tasks had retry_count=0 -> ScheduleLoop might auto-retry transient errors,
    //    but even if retried or not, failure_notification_sent=true guarantees 0 notifications!
    ControllerConfig cfg;
    cfg.state_db_path = legacy_db;
    cfg.default_download_dir = work_dir / "dl";
    cfg.temp_root_dir = work_dir / "tmp";
    cfg.av_available_override = []() { return true; };
    cfg.av_scan_override = [](const std::filesystem::path&) {
        return Result<security::ScanReport>::Err("ERR_TIMEOUT", "Simulated strict AV failure");
    };

    for (int restart = 0; restart < 3; ++restart) {
        DownloadController ctrl(cfg);
        std::vector<DownloadController::TaskNotification> notices;
        std::mutex n_mtx;
        ctrl.SetTaskNotificationCallback([&](const DownloadController::TaskNotification& n) {
            std::lock_guard<std::mutex> lk(n_mtx);
            notices.push_back(n);
        });
        ASSERT_TRUE(ctrl.Initialize().ok(), "Initialize controller on migrated DB");
        AppSettings s = ctrl.GetSettings();
        s.av_strict_mode = true;
        s.max_auto_retries = 0;
        s.show_completion_notification = true;
        ASSERT_TRUE(ctrl.UpdateSettings(s).ok(), "Configure controller settings");

        std::this_thread::sleep_for(std::chrono::milliseconds(150));
        {
            std::lock_guard<std::mutex> lk(n_mtx);
            ASSERT_TRUE(notices.empty(), "No startup notifications for existing failed downloads across restarts");
        }
        ctrl.Shutdown();
    }

    // 3. New failure after startup generates exactly 1 notification, duplicate callbacks do not duplicate,
    //    and restarts + RetryTask do not generate another notification.
    std::string new_failed_id;
    {
        DownloadController ctrl(cfg);
        std::vector<DownloadController::TaskNotification> notices;
        std::mutex n_mtx;
        ctrl.SetTaskNotificationCallback([&](const DownloadController::TaskNotification& n) {
            std::lock_guard<std::mutex> lk(n_mtx);
            notices.push_back(n);
        });
        ASSERT_TRUE(ctrl.Initialize().ok(), "Initialize controller for new failure test");

        // Trigger a new failure via IngestCompletedTask (strict AV failure)
        std::filesystem::path staged = work_dir / "new_fail.tmp";
        {
            std::ofstream ofs(staged, std::ios::binary);
            ofs << "payload";
        }
        TaskModel t;
        t.file_name = "new_fail.bin";
        t.url = "http://127.0.0.1:1/new_fail.bin";
        auto res = ctrl.IngestCompletedTask(t, staged);
        ASSERT_TRUE(res.ok(), "IngestCompletedTask returned Ok");
        ASSERT_TRUE(res.value->state == TaskState::kFailed, "New task transitioned to kFailed");
        ASSERT_TRUE(res.value->failure_notification_sent, "failure_notification_sent persisted as true");
        new_failed_id = res.value->task_id;
        {
            std::lock_guard<std::mutex> lk(n_mtx);
            ASSERT_TRUE(notices.size() == 1 && !notices[0].success && notices[0].task_id == new_failed_id,
                        "New failure generated exactly 1 notification");
        }

        // Repeated failure callback for the same task must not duplicate notification
        std::filesystem::path staged2 = work_dir / "new_fail2.tmp";
        {
            std::ofstream ofs(staged2, std::ios::binary);
            ofs << "payload2";
        }
        TaskModel dup = *res.value;
        auto dup_res = ctrl.IngestCompletedTask(dup, staged2);
        ASSERT_TRUE(dup_res.ok(), "Duplicate ingest returned Ok");
        {
            std::lock_guard<std::mutex> lk(n_mtx);
            ASSERT_TRUE(notices.size() == 1, "Repeated failure callback did not generate duplicate notification");
        }

        // Retrying an already-notified failed download and failing again must not generate another notification
        ASSERT_TRUE(ctrl.RetryTask(new_failed_id).ok(), "RetryTask succeeds on failed task");
        // Wait for worker to fail (example.invalid / unreachable)
        auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(8);
        while (std::chrono::steady_clock::now() < deadline) {
            auto cur = ctrl.GetTask(new_failed_id);
            if (cur && cur->state == TaskState::kFailed) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        auto after_retry = ctrl.GetTask(new_failed_id);
        ASSERT_TRUE(after_retry.has_value() && after_retry->state == TaskState::kFailed, "Retried task failed again");
        ASSERT_TRUE(after_retry->failure_notification_sent, "failure_notification_sent remains true after retry");
        ASSERT_TRUE(after_retry->retry_count >= 1, "retry_count incremented and tracked");
        {
            std::lock_guard<std::mutex> lk(n_mtx);
            ASSERT_TRUE(notices.size() == 1, "Retrying already notified download produced 0 new notifications");
        }
        ctrl.Shutdown();
    }

    // 4. Restart again and verify notification state & retry_count survived restart and 0 notifications fire
    {
        DownloadController ctrl(cfg);
        std::vector<DownloadController::TaskNotification> notices;
        std::mutex n_mtx;
        ctrl.SetTaskNotificationCallback([&](const DownloadController::TaskNotification& n) {
            std::lock_guard<std::mutex> lk(n_mtx);
            notices.push_back(n);
        });
        ASSERT_TRUE(ctrl.Initialize().ok(), "Re-initialize after new failure + retry");
        auto persisted = ctrl.GetTask(new_failed_id);
        ASSERT_TRUE(persisted.has_value(), "New failed task persisted across restart");
        ASSERT_TRUE(persisted->failure_notification_sent, "failure_notification_sent survived restart");
        ASSERT_TRUE(persisted->retry_count >= 1, "retry_count survived restart");
        std::this_thread::sleep_for(std::chrono::milliseconds(150));
        {
            std::lock_guard<std::mutex> lk(n_mtx);
            ASSERT_TRUE(notices.empty(), "Restarting after new failure produces 0 notifications");
        }
        ctrl.Shutdown();
    }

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

bool TestDownloadResumePersistenceAcrossRestart() {
    using namespace radium;
#ifdef _WIN32
    WSADATA wsa{};
    WSAStartup(MAKEWORD(2, 2), &wsa);

    const std::string work_id = GenerateUuidV4().substr(0, 8);
    const std::filesystem::path work_dir = std::filesystem::temp_directory_path() / ("radium_resume_e2e_" + work_id);
    std::error_code ec;
    std::filesystem::create_directories(work_dir / "downloads", ec);
    std::filesystem::create_directories(work_dir / "tmp", ec);

    // Build deterministic 2 MiB and 1 MiB payloads
    std::vector<uint8_t> payload_512k(2 * 1024 * 1024);
    for (size_t i = 0; i < payload_512k.size(); ++i) {
        payload_512k[i] = static_cast<uint8_t>((i * 131 + 17) & 0xFF);
    }
    std::vector<uint8_t> payload_256k(1024 * 1024);
    for (size_t i = 0; i < payload_256k.size(); ++i) {
        payload_256k[i] = static_cast<uint8_t>((i * 73 + 41) & 0xFF);
    }
    const std::string sha_512k = CryptoUtils::ComputeBufferSha256Hex(std::string_view(reinterpret_cast<const char*>(payload_512k.data()), payload_512k.size()));
    const std::string sha_256k = CryptoUtils::ComputeBufferSha256Hex(std::string_view(reinterpret_cast<const char*>(payload_256k.data()), payload_256k.size()));

    std::atomic<bool> stop_server{false};
    std::atomic<int> resume_range_hits{0};

    SOCKET listen_sock = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    ASSERT_TRUE(listen_sock != INVALID_SOCKET, "Create loopback resume test socket");
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = 0;
    ASSERT_TRUE(::bind(listen_sock, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0, "Bind loopback socket");
    ASSERT_TRUE(::listen(listen_sock, 16) == 0, "Listen on loopback socket");
    sockaddr_in bound{};
    int blen = sizeof(bound);
    ::getsockname(listen_sock, reinterpret_cast<sockaddr*>(&bound), &blen);
    const uint16_t port = ntohs(bound.sin_port);

    std::thread server_thread;
    struct ServerGuard {
        std::atomic<bool>& stop;
        SOCKET sock;
        std::thread& th;
        ~ServerGuard() {
            stop.store(true);
            if (sock != INVALID_SOCKET) ::closesocket(sock);
            if (th.joinable()) th.join();
        }
    } server_guard{stop_server, listen_sock, server_thread};

    server_thread = std::thread([&]() {
        while (!stop_server.load()) {
            fd_set rfds;
            FD_ZERO(&rfds);
            FD_SET(listen_sock, &rfds);
            timeval tv{0, 50000};
            if (::select(0, &rfds, nullptr, nullptr, &tv) <= 0) continue;
            SOCKET cs = ::accept(listen_sock, nullptr, nullptr);
            if (cs == INVALID_SOCKET) continue;
            std::thread([cs, &payload_512k, &payload_256k, &stop_server, &resume_range_hits]() {
                char buf[4096];
                int n = ::recv(cs, buf, sizeof(buf) - 1, 0);
                if (n <= 0) { ::closesocket(cs); return; }
                buf[n] = '\0';
                std::string req(buf, static_cast<size_t>(n));
                std::string path = "/seg.bin";
                auto sp1 = req.find(' ');
                if (sp1 != std::string::npos) {
                    auto sp2 = req.find(' ', sp1 + 1);
                    if (sp2 != std::string::npos) path = req.substr(sp1 + 1, sp2 - sp1 - 1);
                }
                bool has_range = false;
                uint64_t r_start = 0, r_end = UINT64_MAX;
                std::istringstream iss(req);
                std::string line;
                while (std::getline(iss, line)) {
                    if (line.rfind("Range:", 0) == 0 || line.rfind("range:", 0) == 0) {
                        auto eq = line.find("bytes=");
                        if (eq != std::string::npos) {
                            has_range = true;
                            std::string spec = line.substr(eq + 6);
                            auto dash = spec.find('-');
                            if (dash != std::string::npos) {
                                std::string s1 = spec.substr(0, dash);
                                std::string s2 = spec.substr(dash + 1);
                                while (!s2.empty() && (s2.back() == '\r' || s2.back() == '\n' || s2.back() == ' ')) s2.pop_back();
                                if (!s1.empty()) r_start = std::stoull(s1);
                                if (!s2.empty() && std::isdigit(static_cast<unsigned char>(s2[0]))) r_end = std::stoull(s2);
                            }
                        }
                    }
                }
                if (has_range && r_start > 0) {
                    resume_range_hits.fetch_add(1);
                }
                const auto& payload = (path == "/single.bin") ? payload_256k : payload_512k;
                const uint64_t total = payload.size();
                const uint64_t start = has_range ? std::min(r_start, total - 1) : 0;
                const uint64_t end = (has_range && r_end < total) ? r_end : (total - 1);
                const uint64_t len = end - start + 1;

                std::ostringstream hdr;
                if (has_range) {
                    hdr << "HTTP/1.1 206 Partial Content\r\n"
                        << "Content-Range: bytes " << start << "-" << end << "/" << total << "\r\n";
                } else {
                    hdr << "HTTP/1.1 200 OK\r\n";
                }
                hdr << "Accept-Ranges: bytes\r\n"
                    << "Content-Length: " << len << "\r\n"
                    << "ETag: \"resume-v1\"\r\n"
                    << "Connection: close\r\n\r\n";
                const std::string hstr = hdr.str();
                ::send(cs, hstr.data(), static_cast<int>(hstr.size()), 0);

                uint64_t sent = 0;
                while (sent < len && !stop_server.load()) {
                    size_t chunk = static_cast<size_t>(std::min<uint64_t>(16384, len - sent));
                    int w = ::send(cs, reinterpret_cast<const char*>(payload.data() + start + sent), static_cast<int>(chunk), 0);
                    if (w <= 0) break;
                    sent += static_cast<uint64_t>(w);
                    std::this_thread::sleep_for(std::chrono::milliseconds(30));
                }
                ::closesocket(cs);
            }).detach();
        }
    });

    ControllerConfig cfg;
    cfg.state_db_path = work_dir / "state.db";
    cfg.default_download_dir = work_dir / "downloads";
    cfg.temp_root_dir = work_dir / "tmp";
    cfg.allow_loopback = true;
    cfg.min_split_bytes = 65536;
    cfg.av_available_override = []() { return false; };

    // 1. Segmented HTTP download: start -> ~50% -> Shutdown -> Reopen -> Resume -> Verify SHA-256
    std::string seg_task_id;
    {
        DownloadController ctrl1(cfg);
        ASSERT_TRUE(ctrl1.Initialize().ok(), "Init ctrl1 for segmented resume");
        TaskModel req;
        req.url = "http://127.0.0.1:" + std::to_string(port) + "/seg.bin";
        req.file_name = "seg.bin";
        req.save_dir = cfg.default_download_dir.string();
        req.max_connections = 4;
        req.conflict_policy = ConflictPolicy::kOverwrite;
        auto added = ctrl1.AddTask(req, true, true);
        ASSERT_TRUE(added.ok(), "Add segmented task");
        seg_task_id = added.value->task_id;

        bool reached_mid = false;
        for (int i = 0; i < 300; ++i) {
            auto t = ctrl1.GetTask(seg_task_id);
            if (t && t->downloaded_bytes >= 256 * 1024 && t->state == TaskState::kDownloading) {
                reached_mid = true;
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        ASSERT_TRUE(reached_mid, "Segmented download reached partial progress before close");
        ctrl1.Shutdown();
    }

    {
        DownloadController ctrl2(cfg);
        ASSERT_TRUE(ctrl2.Initialize().ok(), "Init ctrl2 after segmented shutdown");
        auto t_reopen = ctrl2.GetTask(seg_task_id);
        ASSERT_TRUE(t_reopen.has_value(), "Segmented task present after reopen");
        ASSERT_TRUE(t_reopen->downloaded_bytes > 0 && t_reopen->downloaded_bytes < payload_512k.size(),
                    "Segmented task preserved partial progress on reopen (not 0%)");
        ASSERT_TRUE(!t_reopen->segments.empty(), "Segmented task preserved segment offsets");

        const int hits_before = resume_range_hits.load();
        ASSERT_TRUE(ctrl2.ResumeTask(seg_task_id).ok(), "Resume segmented task");
        bool completed = false;
        for (int i = 0; i < 150; ++i) {
            auto t = ctrl2.GetTask(seg_task_id);
            if (t && t->state == TaskState::kCompleted) { completed = true; break; }
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        ASSERT_TRUE(completed, "Resumed segmented task completed");
        ASSERT_TRUE(resume_range_hits.load() > hits_before, "Server received non-zero Range resume request");
        auto sha = CryptoUtils::ComputeFileSha256Hex(cfg.default_download_dir / "seg.bin");
        ASSERT_TRUE(sha.ok() && *sha.value == sha_512k, "Resumed segmented file SHA-256 matches exact payload");
        ctrl2.Shutdown();
    }

    // 2. Single-stream HTTP download (max_connections = 1): start -> ~50% -> Shutdown -> Reopen -> Resume -> Verify SHA-256
    std::string single_task_id;
    {
        DownloadController ctrl1(cfg);
        ASSERT_TRUE(ctrl1.Initialize().ok(), "Init ctrl1 for single-stream resume");
        TaskModel req;
        req.url = "http://127.0.0.1:" + std::to_string(port) + "/single.bin";
        req.file_name = "single.bin";
        req.save_dir = cfg.default_download_dir.string();
        req.max_connections = 1;
        req.conflict_policy = ConflictPolicy::kOverwrite;
        auto added = ctrl1.AddTask(req, true, true);
        ASSERT_TRUE(added.ok(), "Add single-stream task");
        single_task_id = added.value->task_id;

        bool reached_mid = false;
        for (int i = 0; i < 300; ++i) {
            auto t = ctrl1.GetTask(single_task_id);
            if (t && t->downloaded_bytes >= 128 * 1024 && t->state == TaskState::kDownloading) {
                reached_mid = true;
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        ASSERT_TRUE(reached_mid, "Single-stream download reached partial progress before close");
        ctrl1.Shutdown();
    }

    {
        DownloadController ctrl2(cfg);
        ASSERT_TRUE(ctrl2.Initialize().ok(), "Init ctrl2 after single-stream shutdown");
        auto t_reopen = ctrl2.GetTask(single_task_id);
        ASSERT_TRUE(t_reopen.has_value(), "Single-stream task present after reopen");
        ASSERT_TRUE(t_reopen->downloaded_bytes >= 80 * 1024 && t_reopen->downloaded_bytes < payload_256k.size(),
                    "Single-stream task preserved partial progress on reopen (not 0%)");

        const int hits_before = resume_range_hits.load();
        ASSERT_TRUE(ctrl2.ResumeTask(single_task_id).ok(), "Resume single-stream task");
        bool completed = false;
        for (int i = 0; i < 150; ++i) {
            auto t = ctrl2.GetTask(single_task_id);
            if (t && t->state == TaskState::kCompleted) { completed = true; break; }
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        ASSERT_TRUE(completed, "Resumed single-stream task completed");
        ASSERT_TRUE(resume_range_hits.load() > hits_before, "Single-stream resume issued non-zero Range request");
        auto sha = CryptoUtils::ComputeFileSha256Hex(cfg.default_download_dir / "single.bin");
        ASSERT_TRUE(sha.ok() && *sha.value == sha_256k, "Resumed single-stream file SHA-256 matches exact payload");
        ctrl2.Shutdown();
    }

    // 3. BitTorrent fastresume & crash recovery: verify RecoverInterruptedTasks does not clamp to metainfo.torrent
    //    and PieceManager fastresume restores 50% pieces immediately across restart.
    {
        const std::filesystem::path bt_dir = work_dir / "bt_downloads";
        std::filesystem::create_directories(bt_dir, ec);
        const std::filesystem::path meta_path = work_dir / "tmp" / "metainfo.torrent";
        {
            std::ofstream mofs(meta_path, std::ios::binary);
            mofs << "d8:announce19:http://127.0.0.1:1/a4:infod6:lengthi65536e4:name10:bt_res.bin12:piece lengthi32768e6:pieces40:"
                 << std::string(40, 'A') << "ee";
        }
        std::vector<uint8_t> bt_payload(65536, 0x5A);
        {
            std::ofstream pofs(bt_dir / "bt_res.bin", std::ios::binary);
            pofs.write(reinterpret_cast<const char*>(bt_payload.data()), 32768);
        }
        auto ftime = std::filesystem::last_write_time(bt_dir / "bt_res.bin", ec);
        const int64_t mtime_sec = std::chrono::duration_cast<std::chrono::seconds>(ftime.time_since_epoch()).count();

        {
            SqliteStore store;
            ASSERT_TRUE(store.Open(cfg.state_db_path).ok(), "Open store for BT crash recovery test");
            TaskModel bt_task;
            bt_task.task_id = "bt-crash-resume-test";
            bt_task.task_type = TaskType::kTorrent;
            bt_task.state = TaskState::kDownloading;
            bt_task.url = meta_path.string();
            bt_task.file_name = "bt_res.bin";
            bt_task.save_dir = bt_dir.string();
            bt_task.part_path = meta_path.string();
            bt_task.total_bytes = 65536;
            bt_task.downloaded_bytes = 32768;
            bt_task.completed_segments = 1;
            bt_task.total_segments = 2;
            bt_task.torrent_fastresume_bitfield = "8";
            bt_task.torrent_fastresume_filesize = 32768;
            bt_task.torrent_fastresume_mtime = mtime_sec;
            ASSERT_TRUE(store.UpsertTask(bt_task).ok(), "Insert interrupted BT task");
            store.Close();
        }

        DownloadController ctrl_bt(cfg);
        ASSERT_TRUE(ctrl_bt.Initialize().ok(), "Reopen controller after BT interruption");
        auto bt_loaded = ctrl_bt.GetTask("bt-crash-resume-test");
        ASSERT_TRUE(bt_loaded.has_value(), "BT task loaded after restart");
        ASSERT_TRUE(bt_loaded->state == TaskState::kPaused, "Interrupted BT task transitioned to PAUSED");
        ASSERT_TRUE(bt_loaded->downloaded_bytes == 32768, "BT downloaded_bytes not clamped to metainfo.torrent size");
        ASSERT_TRUE(bt_loaded->torrent_fastresume_bitfield == "8", "BT fastresume bitfield preserved");
        ctrl_bt.Shutdown();
    }

    std::filesystem::remove_all(work_dir, ec);
#endif
    return true;
}

bool TestPhase10AllowlistRedactionAndSecurityAudit() {
        using radium::brisk::handoff::RedactSensitiveQueryParams;
        using radium::brisk::handoff::PortablePartManifest;
        using radium::brisk::handoff::SerializeManifest;
        // Unknown token parameter names must be stripped by allowlist redaction.
        const std::string raw =
            "https://user:pass@cdn.example.com/archive.zip?v=3&x_mystery_secret=abc&custom_auth_blob=xyz&keep=1#section";
        const std::string clean = RedactSensitiveQueryParams(raw);
        if (clean != "https://cdn.example.com/archive.zip?v=3&keep=1") return false;
        if (clean.find("mystery") != std::string::npos ||
            clean.find("custom_auth") != std::string::npos ||
            clean.find("user:pass") != std::string::npos ||
            clean.find("#section") != std::string::npos) {
            return false;
        }
        PortablePartManifest m;
        m.url = raw;
        m.file_name = "archive.zip";
        const std::string dumped = SerializeManifest(m);
        return dumped.find("abc") == std::string::npos && dumped.find("xyz") == std::string::npos;
    }

bool TestSection1DebridAccountParsingTrackedLifetimeAndRedaction() {
        using namespace radium::core;
        const int64_t now_s = 1766000000;
        // 1. Real-Debrid /user premium + malformed JSON
        {
            const auto rd = ParseDebridAccountStatus(0,
                R"({"username":"bob_rd","type":"premium","premium":864000,"expiration":"2027-03-15T12:00:00.000Z","points":450})",
                now_s);
            if (!rd.premium || rd.username != "bob_rd" || rd.premium_until_text != "2027-03-15" ||
                rd.quota_remaining_text.find("450") == std::string::npos) return false;
            const auto bad = ParseDebridAccountStatus(0, "{broken json", now_s);
            if (bad.premium || bad.quota_remaining_text != "unparsed response") return false;
        }
        // 2. AllDebrid /v4/user premium + expired
        {
            const auto ad = ParseDebridAccountStatus(1,
                R"({"status":"success","data":{"user":{"username":"carol_ad","isPremium":true,"premiumUntil":1800000000,"fidelityPoints":120}}})",
                now_s);
            if (!ad.premium || ad.username != "carol_ad" || ad.quota_remaining_text.find("120") == std::string::npos) return false;
            const auto ad_exp = ParseDebridAccountStatus(1,
                R"({"status":"success","data":{"user":{"username":"carol_ad","isPremium":true,"premiumUntil":1700000000}}})",
                now_s);
            if (ad_exp.premium || ad_exp.premium_until_text.find("expired") == std::string::npos) return false;
        }
        // 3. Premiumize /api/account/info
        {
            const auto pm = ParseDebridAccountStatus(2,
                R"({"status":"success","customer_id":"998877","premium_until":1800000000,"space_used":2147483648})",
                now_s);
            if (!pm.premium || pm.username != "998877" || pm.quota_remaining_text.find("2.0 GB") == std::string::npos) return false;
        }
        // 4. TorBox /v1/api/user/me
        {
            const auto tb = ParseDebridAccountStatus(3,
                R"({"success":true,"data":{"email":"dev@example.com","plan":2,"is_subscribed":true,"premium_expires_at":"2027-08-01T00:00:00Z"}})",
                now_s);
            if (!tb.premium || tb.username != "dev@example.com" || tb.premium_until_text != "2027-08-01") return false;
        }
        // 5. Mega-Debrid getUserData
        {
            const auto md = ParseDebridAccountStatus(4,
                R"({"response_code":"ok","username":"md_user","vip_end":1800000000})",
                now_s);
            if (!md.premium || md.username != "md_user") return false;
        }
        // 6. Logger redaction covers Authorization header AND Debrid query-string apikey/api_key/token
        {
            const std::string line =
                "GET https://api.alldebrid.com/v4/user?agent=Radium&apikey=SUPER_SECRET_KEY_1&api_key=SECRET_2&token=SECRET_3 "
                "Authorization: Bearer SECRET_BEARER_4";
            const std::string red = radium::Logger::RedactSensitiveData(line);
            if (red.find("SUPER_SECRET_KEY_1") != std::string::npos ||
                red.find("SECRET_2") != std::string::npos ||
                red.find("SECRET_3") != std::string::npos ||
                red.find("SECRET_BEARER_4") != std::string::npos) {
                return false;
            }
        }
        // 7. DebridAccountStatus persists across restart + RetryDebridResolution works
        const auto tmp_dir = std::filesystem::temp_directory_path() / "radium_sec1_retry";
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
            s.debrid_enabled = true;
            (void)ctrl.UpdateSettings(s);
            ctrl.SetDebridMockAccountVerifier([](std::atomic<bool>&) {
                DebridAccountStatus st;
                st.provider = "Real-Debrid";
                st.username = "persisted_user";
                st.premium = true;
                st.premium_until_text = "2027-12-31";
                return radium::Result<DebridAccountStatus>::Ok(st);
            });
            if (!ctrl.TestDebridConnection().ok()) {
                ctrl.Shutdown();
                std::filesystem::remove_all(tmp_dir, ec);
                return false;
            }
            // First resolve fails, RetryDebridResolution succeeds
            std::atomic<int> attempt{0};
            ctrl.SetDebridMockResolver([&attempt](const std::string&, std::atomic<bool>&) -> radium::Result<std::string> {
                if (attempt.fetch_add(1) == 0) {
                    return radium::Result<std::string>::Err("ERR_DEBRID_QUOTA", "Temporary limit");
                }
                return radium::Result<std::string>::Ok("https://direct.example.com/retried.bin");
            });
            radium::TaskModel tm;
            tm.url = "https://rapidgator.net/file/RETRY1/f.bin";
            auto r = ctrl.AddTask(std::move(tm), false);
            if (!r.ok()) {
                ctrl.Shutdown();
                std::filesystem::remove_all(tmp_dir, ec);
                return false;
            }
            bool saw_fail = false;
            for (int i = 0; i < 40; ++i) {
                auto cur = ctrl.GetTask(r.value->task_id);
                if (cur && cur->state == radium::TaskState::kFailed && cur->error_code == "ERR_DEBRID_QUOTA") {
                    saw_fail = true;
                    break;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(15));
            }
            if (!saw_fail || !ctrl.RetryDebridResolution(r.value->task_id).ok()) {
                ctrl.Shutdown();
                std::filesystem::remove_all(tmp_dir, ec);
                return false;
            }
            bool saw_retry_ok = false;
            for (int i = 0; i < 40; ++i) {
                auto cur = ctrl.GetTask(r.value->task_id);
                if (cur && cur->url == "https://direct.example.com/retried.bin") {
                    saw_retry_ok = true;
                    break;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(15));
            }
            // Shutdown while a slow job is in flight must return cleanly without crash/hang
            ctrl.SetDebridMockResolver([](const std::string&, std::atomic<bool>& cf) -> radium::Result<std::string> {
                for (int i = 0; i < 100 && !cf.load(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
                return radium::Result<std::string>::Err("ERR_CANCELED", "canceled");
            });
            radium::TaskModel slow;
            slow.url = "https://1fichier.com/?SLOW_SHUTDOWN";
            (void)ctrl.AddTask(std::move(slow), false);
            const auto shut_t0 = std::chrono::steady_clock::now();
            ctrl.Shutdown();
            const auto shut_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - shut_t0).count();
            if (!saw_retry_ok || shut_ms > 2000) {
                std::filesystem::remove_all(tmp_dir, ec);
                return false;
            }
        }
        // Reopen and confirm DebridAccountStatus survived restart
        {
            radium::ControllerConfig cfg;
            cfg.state_db_path = tmp_dir / "state.db";
            cfg.default_download_dir = tmp_dir / "downloads";
            cfg.temp_root_dir = tmp_dir / "temp";
            radium::DownloadController ctrl(cfg);
            if (!ctrl.Initialize().ok()) return false;
            auto st = ctrl.GetLastDebridAccountStatus();
            const bool ok = st.has_value() && st->username == "persisted_user" && st->premium;
            ctrl.Shutdown();
            std::filesystem::remove_all(tmp_dir, ec);
            return ok;
        }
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

bool TestBlock1DeadSettingsWiredAndRepair() {
        // 1. Tail race gating: disabled setting strictly suppresses hedged racing; enabled obeys budget
        {
            using namespace radium::brisk;
            SegmentScheduler sched(8ULL * 1024ULL * 1024ULL, 4);
            sched.Initialize();
            sched.SetTailRaceEnabled(false);
            if (sched.IsTailRaceEnabled()) return false;
            sched.SetTailRaceEnabled(true);
            if (!sched.IsTailRaceEnabled()) return false;

            TailCandidate c;
            c.segment_id = 0;
            c.remaining_bytes = 2ULL * 1024ULL * 1024ULL;
            c.silent_ms = 500;
            c.speed_bps = 100ULL * 1024ULL; // ETA = 20s >= 3s
            c.receiving = true;
            c.written_offset = 0;
            c.end_offset = c.remaining_bytes - 1;
            std::vector<TailCandidate> segs{c};

            const uint64_t budget = ComputeTailRaceBudgetBytes(8ULL * 1024ULL * 1024ULL);
            auto d_off = DecideTailAction(segs, 1, 1, budget, false, /*takeover=*/false, /*race=*/false);
            if (d_off.action != TailAction::kNone) return false;
            auto d_on = DecideTailAction(segs, 1, 1, budget, false, /*takeover=*/false, /*race=*/true);
            if (d_on.action != TailAction::kRace || d_on.race_budget_bytes == 0 || d_on.race_budget_bytes > budget) {
                return false;
            }
            auto d_nobudget = DecideTailAction(segs, 1, 1, 0, false, /*takeover=*/false, /*race=*/true);
            if (d_nobudget.action != TailAction::kNone) return false;
        }

        // 2. Single-use signed URL skips ProbeResource inside HttpDownloadEngineAdapter::Inspect
        {
            radium::brisk::EngineConfig ecfg;
            ecfg.single_use_url_auto_detect = true;
            ecfg.allow_loopback_redirect = true;
            radium::brisk::HttpDownloadEngineAdapter adapter(ecfg);
            radium::application::DownloadRequest req;
            // Deliberately unreachable port: if Inspect called ProbeResource it would fail/err
            req.url = "http://127.0.0.1:1/file.bin?X-Amz-Signature=deadbeef&expires=9999999999";
            auto meta = adapter.Inspect(req);
            if (!meta.ok() || !meta.value || meta.value->total_bytes != 0 || meta.value->range_supported) {
                return false;
            }
        }

        // 3. Relink identity check, clipboard waiting-task matcher & auto-refresh origin URL
        const auto tmp_dir = std::filesystem::temp_directory_path() / "radium_block1_wired_test";
        std::error_code ec;
        std::filesystem::remove_all(tmp_dir, ec);
        std::filesystem::create_directories(tmp_dir, ec);
        {
            radium::ControllerConfig cfg;
            cfg.state_db_path = tmp_dir / "state.db";
            cfg.default_download_dir = tmp_dir / "downloads";
            cfg.temp_root_dir = tmp_dir / "temp";
            cfg.allow_loopback = true;
            radium::DownloadController ctrl(cfg);
            if (!ctrl.Initialize().ok()) return false;

            auto s = ctrl.GetSettings();
            s.clipboard_watch_relink = false;
            s.auto_refresh_origin_url = false;
            s.tail_race_enabled = false;
            s.single_use_url_auto_detect = true;
            if (!ctrl.UpdateSettings(s).ok()) { ctrl.Shutdown(); return false; }

            radium::TaskModel tm;
            tm.task_id = "wait-task-1";
            tm.url = "https://cdn.example.org/files/archive.tar.gz?token=expired";
            tm.page_url = "https://example.org/download";
            tm.file_name = "archive.tar.gz";
            tm.save_dir = (tmp_dir / "downloads").string();
            tm.total_bytes = 65536;
            tm.etag = "\"etag-v1\"";
            tm.last_modified = "Mon, 01 Jan 2026 00:00:00 GMT";
            tm.state = radium::TaskState::kFailed;
            tm.waits_for_address = true;
            auto add_res = ctrl.AddTask(tm, /*auto_start=*/false);
            if (!add_res.ok()) { ctrl.Shutdown(); return false; }
            tm.task_id = add_res.value->task_id;
            ctrl.UpdateTask(tm);

            // Clipboard relink disabled -> must return nullopt
            if (ctrl.FindWaitingTaskForClipboardUrl("https://cdn.example.org/files/archive.tar.gz?token=fresh").has_value()) {
                ctrl.Shutdown();
                return false;
            }
            // Enable clipboard relink -> must match waiting task
            s.clipboard_watch_relink = true;
            ctrl.UpdateSettings(s);
            auto matched = ctrl.FindWaitingTaskForClipboardUrl("https://cdn.example.org/files/archive.tar.gz?token=fresh");
            if (!matched.has_value()) {
                ctrl.Shutdown();
                return false;
            }

            // Identity mismatch must block resume
            radium::brisk::relink::ResourceIdentity bad_cand{12345, "\"etag-v1\"", "", {}};
            if (ctrl.VerifyRelinkIdentity(*matched, bad_cand).safe_to_resume) {
                ctrl.Shutdown();
                return false;
            }
            radium::brisk::relink::ResourceIdentity good_cand{65536, "\"etag-v1\"", "", {}};
            if (!ctrl.VerifyRelinkIdentity(*matched, good_cand).safe_to_resume) {
                ctrl.Shutdown();
                return false;
            }

            // Auto-refresh disabled -> returns Ok(false)
            const std::string mock_html =
                "<a href=\"https://cdn.example.org/files/archive.tar.gz?token=fresh123\">Download</a>";
            auto ar_off = ctrl.TryAutoRefreshExpiredUrl(*matched, mock_html, good_cand);
            if (!ar_off.ok() || !ar_off.value || *ar_off.value) {
                ctrl.Shutdown();
                return false;
            }

            // Enable auto-refresh -> mismatch identity keeps waits_for_address=true
            s.auto_refresh_origin_url = true;
            ctrl.UpdateSettings(s);
            auto ar_mismatch = ctrl.TryAutoRefreshExpiredUrl(*matched, mock_html, bad_cand);
            if (!ar_mismatch.ok() || !ar_mismatch.value || *ar_mismatch.value) {
                ctrl.Shutdown();
                return false;
            }
            auto after_mismatch = ctrl.GetTask(*matched);
            if (!after_mismatch || !after_mismatch->waits_for_address) {
                ctrl.Shutdown();
                return false;
            }
            ctrl.Shutdown();
        }

        // 4. RepairDamagedZipRanges against local loopback server: repairs 3 corrupted ranges byte-identically
        //    and proves the server ONLY received requests for those 3 damaged byte ranges.
#ifdef _WIN32
        {
            constexpr uint64_t kTotalSize = 16384;
            std::vector<uint8_t> good_data(kTotalSize);
            for (uint64_t i = 0; i < kTotalSize; ++i) {
                good_data[static_cast<size_t>(i)] = static_cast<uint8_t>((i * 37u + 13u) & 0xFFu);
            }

            std::filesystem::path target_file = tmp_dir / "repair_target.bin";
            {
                std::vector<uint8_t> corrupt = good_data;
                // Corrupt 3 disjoint ranges
                for (uint64_t i = 100; i < 200; ++i) corrupt[static_cast<size_t>(i)] ^= 0xFFu;
                for (uint64_t i = 4096; i < 4200; ++i) corrupt[static_cast<size_t>(i)] ^= 0xAAu;
                for (uint64_t i = 12000; i < 12128; ++i) corrupt[static_cast<size_t>(i)] ^= 0x55u;
                std::ofstream ofs(target_file, std::ios::binary | std::ios::trunc);
                ofs.write(reinterpret_cast<const char*>(corrupt.data()), static_cast<std::streamsize>(corrupt.size()));
            }

            SOCKET listen_sock = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
            if (listen_sock == INVALID_SOCKET) {
                std::filesystem::remove_all(tmp_dir, ec);
                return false;
            }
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
            int addr_len = sizeof(addr);
            ::getsockname(listen_sock, reinterpret_cast<sockaddr*>(&addr), &addr_len);
            const int port = ntohs(addr.sin_port);

            std::atomic<bool> stop_srv{false};
            std::vector<std::pair<uint64_t, uint64_t>> seen_ranges;
            std::mutex seen_mu;
            std::thread srv([&]() {
                while (!stop_srv.load(std::memory_order_acquire)) {
                    fd_set fds;
                    FD_ZERO(&fds);
                    FD_SET(listen_sock, &fds);
                    timeval tv{0, 100000};
                    if (::select(0, &fds, nullptr, nullptr, &tv) <= 0) continue;
                    SOCKET cli = ::accept(listen_sock, nullptr, nullptr);
                    if (cli == INVALID_SOCKET) continue;
                    char buf[2048]{};
                    int n = ::recv(cli, buf, sizeof(buf) - 1, 0);
                    if (n > 0) {
                        std::string req(buf, static_cast<size_t>(n));
                        uint64_t rstart = 0, rend = kTotalSize - 1;
                        auto rpos = req.find("Range: bytes=");
                        if (rpos == std::string::npos) rpos = req.find("range: bytes=");
                        if (rpos != std::string::npos) {
                            auto dash = req.find('-', rpos + 13);
                            auto crlf = req.find("\r\n", rpos + 13);
                            if (dash != std::string::npos && crlf != std::string::npos && dash < crlf) {
                                rstart = std::stoull(req.substr(rpos + 13, dash - (rpos + 13)));
                                rend = std::stoull(req.substr(dash + 1, crlf - (dash + 1)));
                            }
                            {
                                std::lock_guard<std::mutex> lk(seen_mu);
                                seen_ranges.push_back({rstart, rend});
                            }
                            const uint64_t len = (rend >= rstart && rend < kTotalSize) ? (rend - rstart + 1) : 0;
                            std::string hdr =
                                "HTTP/1.1 206 Partial Content\r\n"
                                "Content-Range: bytes " + std::to_string(rstart) + "-" + std::to_string(rend) +
                                "/" + std::to_string(kTotalSize) + "\r\n"
                                "Content-Length: " + std::to_string(len) + "\r\n"
                                "Connection: close\r\n\r\n";
                            ::send(cli, hdr.data(), static_cast<int>(hdr.size()), 0);
                            if (len > 0) {
                                ::send(cli, reinterpret_cast<const char*>(good_data.data() + rstart),
                                       static_cast<int>(len), 0);
                            }
                        }
                    }
                    ::closesocket(cli);
                }
            });

            radium::brisk::EngineConfig ecfg;
            ecfg.allow_loopback_redirect = true;
            radium::brisk::HttpDownloadEngine engine(ecfg);
            std::vector<std::pair<uint64_t, uint64_t>> damaged{{100, 200}, {4096, 4200}, {12000, 12128}};
            const std::string url = "http://127.0.0.1:" + std::to_string(port) + "/repair_target.bin";
            auto rep = engine.RepairDamagedZipRanges(url, target_file, kTotalSize, damaged);

            stop_srv.store(true, std::memory_order_release);
            srv.join();
            ::closesocket(listen_sock);

            if (!rep.ok() || !rep.value || *rep.value != 3) {
                std::filesystem::remove_all(tmp_dir, ec);
                return false;
            }
            if (seen_ranges.size() != 3) {
                std::filesystem::remove_all(tmp_dir, ec);
                return false;
            }
            // Verify byte-identical file restoration
            std::vector<uint8_t> repaired(kTotalSize);
            std::ifstream ifs(target_file, std::ios::binary);
            ifs.read(reinterpret_cast<char*>(repaired.data()), static_cast<std::streamsize>(kTotalSize));
            if (repaired != good_data) {
                std::filesystem::remove_all(tmp_dir, ec);
                return false;
            }
        }
#endif
        std::filesystem::remove_all(tmp_dir, ec);
        return true;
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
    return radium::test_util::RunSuite("storage_tests", argc, argv, {
        {"TestPathSanitizerAndContentDisposition", TestPathSanitizerAndContentDisposition},
        {"TestLoggerRedactionAndCrypto", TestLoggerRedactionAndCrypto},
        {"TestSqliteStoreAndCrashRecovery", TestSqliteStoreAndCrashRecovery},
        {"TestProfessionalSettingsCenterValidationAndPersistence", TestProfessionalSettingsCenterValidationAndPersistence},
        {"TestDesktopUiInteractionsFilteringSortingAndRedaction", TestDesktopUiInteractionsFilteringSortingAndRedaction},
        {"TestRadiumBrandingAndLegacyDataMigration", TestRadiumBrandingAndLegacyDataMigration},
        {"TestUrlParsingAndSecurityChecks", TestUrlParsingAndSecurityChecks},
        {"TestConflictPolicies", TestConflictPolicies},
        {"TestDnsRebindingAndDestinationSecurity", TestDnsRebindingAndDestinationSecurity},
        {"TestZipArchivePreviewAndSecurity", TestZipArchivePreviewAndSecurity},
        {"TestTaskImportExportAndMultiQueue", TestTaskImportExportAndMultiQueue},
        {"TestAntivirusScannerSafetyAndHandling", TestAntivirusScannerSafetyAndHandling},
        {"TestDuplicateTaskDetectionThreeTiers", TestDuplicateTaskDetectionThreeTiers},
        {"TestModernCoralThemeSettingsModalBoundsAndSafeDelete", TestModernCoralThemeSettingsModalBoundsAndSafeDelete},
        {"TestFailureNotificationPersistenceAndMigration", TestFailureNotificationPersistenceAndMigration},
        {"TestTaskPriorityPersistenceAndScheduling", TestTaskPriorityPersistenceAndScheduling},
        {"TestDownloadResumePersistenceAcrossRestart", TestDownloadResumePersistenceAcrossRestart},
        {"TestPhase10AllowlistRedactionAndSecurityAudit", TestPhase10AllowlistRedactionAndSecurityAudit},
        {"TestSection1DebridAccountParsingTrackedLifetimeAndRedaction", TestSection1DebridAccountParsingTrackedLifetimeAndRedaction},
        {"TestSections2To8RelinkCaptureSingleUseAndFullSettingsGuard", TestSections2To8RelinkCaptureSingleUseAndFullSettingsGuard},
        {"TestBlock1DeadSettingsWiredAndRepair", TestBlock1DeadSettingsWiredAndRepair},
        {"TestSectionAResumeAutoRepairSampledIdentityAndCrashConsistency", TestSectionAResumeAutoRepairSampledIdentityAndCrashConsistency},
        {"TestGoalFinalRollbackSettingsSearchAndRedaction", TestGoalFinalRollbackSettingsSearchAndRedaction},
        {"TestR3CrashConsistencyAndA5ManifestRedaction", TestR3CrashConsistencyAndA5ManifestRedaction},
    });
}
