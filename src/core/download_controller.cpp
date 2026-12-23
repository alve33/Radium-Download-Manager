// SPDX-License-Identifier: Apache-2.0
#include "core/download_controller.hpp"
#include "core/detail/controller_helpers.hpp"
#include "brisk_engine/http_client.hpp"
#include "brisk_engine/single_use_url.hpp"
#include "engine_stream/container_trim.hpp"
#include "engine_stream/video_extractor.hpp"
#include "engine_torrent/torrent_watch_folder.hpp"
#include "mega/mega_engine.h"
#include "mega/mega_url_parser.h"

#include "common/central_config.hpp"
#include "common/crypto_utils.hpp"
#include "common/json_mini.hpp"
#include "common/logger.hpp"
#include "common/path_sanitizer.hpp"
#include "common/startup_diagnostic.hpp"
#include "platform/windows_integrations.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <iomanip>
#include <optional>
#include <set>
#include <sstream>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace radium {

#ifdef _WIN32
#include <timeapi.h>
#pragma comment(lib, "winmm.lib")
#endif

using namespace radium::detail;

DownloadController::DownloadController(ControllerConfig cfg)
    : m_cfg(std::move(cfg)),
      m_max_concurrent(m_cfg.max_concurrent_tasks),
      m_global_speed_limit_bps(m_cfg.global_speed_limit_bps) {
    m_settings.max_concurrent_tasks = m_cfg.max_concurrent_tasks;
    m_settings.speed_limit_bps = m_cfg.global_speed_limit_bps;
    m_settings.default_download_dir = m_cfg.default_download_dir.string();
    m_settings.stall_timeout_ms = m_cfg.stall_timeout_ms;
    m_settings.min_split_bytes = m_cfg.min_split_bytes;
}

void DownloadController::SetTorrentMetadataSelectionCallback(
    torrent::TorrentMetadataSelectionCallback callback) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_cfg.torrent_metadata_selection_callback = std::move(callback);
}

DownloadController::~DownloadController() {
    Shutdown();
#ifdef _WIN32
    timeEndPeriod(1);
#endif
}

Result<void> DownloadController::Initialize() {
    RADIUM_LOG_INFO("Controller", "Initialize: Creating directories");
    std::error_code ec;
    std::filesystem::create_directories(m_cfg.default_download_dir, ec);
    std::filesystem::create_directories(m_cfg.temp_root_dir, ec);

    RADIUM_LOG_INFO("Controller", "Initialize: Opening store at " + m_cfg.state_db_path.string());
    auto open_res = m_store.Open(m_cfg.state_db_path);
    if (!open_res.ok()) {
        RADIUM_LOG_ERROR("Controller", "Initialize: m_store.Open failed: " + open_res.error->message);
        return open_res;
    }

    RADIUM_LOG_INFO("Controller", "Initialize: Initializing startup diagnostics");
    // Initialize startup diagnostic storage directory
    diagnostics::StartupDiagnosticRecorder::Instance().InitializeStorage(m_cfg.state_db_path.parent_path());

    RADIUM_LOG_INFO("Controller", "Initialize: Recovering interrupted tasks");
    auto rec_res = m_store.RecoverInterruptedTasks(65536);
    if (rec_res.ok() && *rec_res.value > 0) {
        RADIUM_LOG_INFO("Controller", "Recovered " + std::to_string(*rec_res.value) + " interrupted tasks from SQLite WAL");
    }

    RADIUM_LOG_INFO("Controller", "Initialize: Listing tasks from store");
    auto loaded = m_store.ListTasks();
    std::vector<std::string> completed_torrent_ids;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (loaded.ok()) {
            std::string startup_hh_mm;
            if (m_cfg.local_time_override) {
                startup_hh_mm = m_cfg.local_time_override();
            } else {
                auto now_t = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
                std::tm local_tm{};
#ifdef _WIN32
                localtime_s(&local_tm, &now_t);
#else
                localtime_r(&now_t, &local_tm);
#endif
                char time_buf[16] = {0};
                std::strftime(time_buf, sizeof(time_buf), "%H:%M", &local_tm);
                startup_hh_mm = time_buf;
            }
            for (auto& t : *loaded.value) {
                if (t.scheduled && !t.schedule_stop_time_local.empty()) {
                    bool elapsed = HasScheduleWindowElapsed(startup_hh_mm, t.schedule_time_local, t.schedule_stop_time_local);
                    if (elapsed) {
                        t.scheduled = false;
                        t.status_detail = "Schedule Expired (Window elapsed while offline)";
                        t.schedule_time_local.clear();
                        t.schedule_stop_time_local.clear();
                        m_store.UpsertTask(t);
                    }
                }
                if (t.state == TaskState::kFailed && t.failure_notification_sent) {
                    m_notified_task_ids.insert(t.task_id);
                }
                if (t.task_type == TaskType::kTorrent && t.state == TaskState::kCompleted) {
                    completed_torrent_ids.push_back(t.task_id);
                }
                m_tasks[t.task_id] = std::move(t);
            }
        }
        RADIUM_LOG_INFO("Controller", "Initialize: Loading persisted settings");
        LoadPersistedSettingsLocked();
        if (auto hp_res = m_store.LoadHostPolicies(); hp_res.ok() && !hp_res.value->empty()) {
            brisk::policy::EndpointConcurrencyLimiter::ImportGlobalPolicies(*hp_res.value, NowEpochMs());
        }
        if (auto ds_res = m_store.GetSetting("debrid_account_status", ""); ds_res.ok() && !ds_res.value->empty()) {
            m_last_debrid_status = core::DebridAccountStatus::FromJson(*ds_res.value);
        }
        // Map persisted AppSettings into FeatureModuleConfig so enabled services actually start.
        // Note: handled below via SyncFeatureModulesFromSettings() after releasing m_mutex.

        // Existing installations with persisted tasks must not be treated as a fresh install
        // for first-launch browser extension onboarding.
        if (!m_tasks.empty()) {
            auto ob_res = m_store.GetSetting("extension_onboarding", "");
            if (!ob_res.ok() || ob_res.value->empty()) {
                json::Value obj = json::Object{};
                obj["completed"] = true;
                obj["action"] = "existing_install";
                obj["installedVersion"] = "";
                obj["installedCommit"] = "";
                obj["installDir"] = "";
                m_store.SetSetting("extension_onboarding", obj.dump());
            }
        }
    }

    m_stopping = false;
#ifdef _WIN32
    timeBeginPeriod(1);
#endif
    RADIUM_LOG_INFO("Controller", "Initialize: Starting scheduler and persistence threads");
    m_scheduler_thread = std::thread(&DownloadController::ScheduleLoop, this);
    m_persist_thread = std::thread(&DownloadController::PersistLoop, this);
    {
        std::lock_guard<std::mutex> clk(m_cleanup_mu);
        m_cleanup_stopping = false;
        m_cleanup_in_flight = false;
        m_cleanup_queue.clear();
    }
    m_cleanup_thread = std::thread(&DownloadController::TorrentCleanupLoop, this);
    for (const auto& tid : completed_torrent_ids) {
        ScheduleTorrentLeftoverCleanup(tid, m_cfg.torrent_cleanup_initial_delay_ms);
    }

    // Register & initialize feature modules via application::FeatureRegistry
    SyncFeatureModulesFromSettings();

    RADIUM_LOG_INFO("Controller", "Initialize: Complete");
    return Result<void>::Ok();
}


void DownloadController::Shutdown() {
    std::vector<std::shared_ptr<ActiveTaskControl>> to_join;
    std::vector<std::shared_ptr<SpeculativeTransaction>> txs_to_join;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_stopping) return;
        m_stopping = true;
        for (auto& [id, ctrl] : m_active) {
            ctrl->pause_requested.store(true);
            to_join.push_back(ctrl);
        }
        for (auto& [id, tx] : m_pending_txs) {
            std::lock_guard<std::mutex> tx_lk(tx->mu);
            if (!tx->accepted) {
                tx->cancelled = true;
                tx->state = SpeculativeTxState::kCancelled;
                tx->ctrl->cancel_requested.store(true);
            } else {
                tx->ctrl->pause_requested.store(true);
            }
            tx->cv.notify_all();
            txs_to_join.push_back(tx);
        }
        m_pending_txs.clear();
    }
    m_cv.notify_all();
    m_persist_cv.notify_all();
    {
        std::lock_guard<std::mutex> clk(m_cleanup_mu);
        m_cleanup_stopping = true;
    }
    m_cleanup_cv.notify_all();
    m_remote_module = nullptr;
    m_debrid_module = nullptr;
    CancelAndJoinAllDebridJobs();
    m_features.Clear();
    if (m_watch_folder) {
        m_watch_folder->Stop();
        m_watch_folder.reset();
    }
    StopPreviewServer();
    {
        auto dirty_hp = brisk::policy::EndpointConcurrencyLimiter::ExportGlobalDirtyPolicies();
        if (!dirty_hp.empty()) {
            std::lock_guard<std::mutex> lock(m_mutex);
            (void)m_store.UpsertHostPolicies(dirty_hp);
        }
    }
    if (m_scheduler_thread.joinable()) {
        m_scheduler_thread.join();
    }
    for (auto& ctrl : to_join) {
        if (ctrl->worker_thread.joinable()) {
            ctrl->worker_thread.join();
        }
    }
    for (auto& tx : txs_to_join) {
        if (tx->dest_thread.joinable()) {
            tx->dest_thread.join();
        }
        if (tx->bg_thread.joinable()) {
            tx->bg_thread.join();
        }
        std::lock_guard<std::mutex> tx_lk(tx->mu);
        if (!tx->accepted && !tx->staging_dir.empty()) {
            std::error_code ec;
            std::filesystem::remove_all(tx->staging_dir, ec);
        }
    }
    if (m_persist_thread.joinable()) {
        m_persist_thread.join();
    }
    if (m_cleanup_thread.joinable()) {
        m_cleanup_thread.join();
    }
    torrent::TorrentEngine::Shutdown();
    m_store.CheckpointWalTruncate();
    m_store.Close();
}


Result<TaskModel> DownloadController::AddTask(TaskModel task, bool start_immediately, bool force_duplicate) {
    if (task.url.empty()) {
        return Result<TaskModel>::Err("ERR_INVALID_URL", "Task URL cannot be empty");
    }
    if (const auto* pack = m_features.FindMatchingPack(task.url)) {
        pack->ParseTaskUrl(task.url, task);
    }
    if (task.url.find("ftp://") == 0 || task.url.find("ftps://") == 0) {
        task.task_type = TaskType::kFtp;
        auto ftp_res = ftp::FtpUrl::Parse(task.url);
        if (!ftp_res.ok()) return Result<TaskModel>::Err(ftp_res.error->code, ftp_res.error->message);
        if (task.file_name.empty()) task.file_name = ftp_res.value->file_name;
    } else if (task.url.find("magnet:?") == 0) {
        if constexpr (!radium::config::FeatureRegistry::kTorrentEngine.empty()) {
            task.task_type = TaskType::kTorrent;
            auto mag_res = torrent::TorrentParser::ParseMagnetUri(task.url);
            if (!mag_res.ok()) return Result<TaskModel>::Err(mag_res.error->code, mag_res.error->message);
            if (task.file_name.empty()) task.file_name = mag_res.value->name;
        } else {
            return Result<TaskModel>::Err("ERR_FEATURE_DISABLED", "Torrent downloads are disabled in build feature registry");
        }
    } else if (task.task_type == TaskType::kTorrent || [&]() {
                   auto has_torrent_ext = [](std::string_view s) {
                       if (s.size() <= 8) return false;
                       std::string_view suf = s.substr(s.size() - 8);
                       constexpr std::string_view kTor = ".torrent";
                       for (size_t i = 0; i < 8; ++i) {
                           char c = suf[i];
                           if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
                           if (c != kTor[i]) return false;
                       }
                       return true;
                   };
                   if (has_torrent_ext(task.url)) return true;
                   std::error_code check_ec;
                   auto p = PathSanitizer::Utf8ToPath(task.url);
                   return std::filesystem::exists(p, check_ec) &&
                          has_torrent_ext(PathSanitizer::PathToUtf8(p.extension()));
               }()) {
        if constexpr (!radium::config::FeatureRegistry::kTorrentEngine.empty()) {
            task.task_type = TaskType::kTorrent;
            std::error_code ec;
            auto tor_path = PathSanitizer::Utf8ToPath(task.url);
            if (std::filesystem::exists(tor_path, ec)) {
                auto tor_res = torrent::TorrentParser::ParseTorrentFile(tor_path);
                if (!tor_res.ok()) return Result<TaskModel>::Err(tor_res.error->code, tor_res.error->message);
                if (task.file_name.empty()) task.file_name = tor_res.value->name;
                task.total_bytes = task.torrent_file_paths.empty() ? tor_res.value->total_length : 0;
                if (task.torrent_file_paths.empty()) {
                    for (const auto& file : tor_res.value->files) {
                        task.torrent_file_paths.push_back(file.relative_path.generic_string());
                        task.torrent_file_selection.push_back(file.selected ? 1 : 0);
                    }
                    task.total_bytes = tor_res.value->selected_bytes();
                } else if (task.torrent_file_paths.size() == tor_res.value->files.size()) {
                    uint64_t selected_bytes = 0;
                    for (size_t i = 0; i < tor_res.value->files.size() && i < task.torrent_file_selection.size(); ++i) {
                        selected_bytes += task.torrent_file_selection[i] ? tor_res.value->files[i].length : 0;
                    }
                    task.total_bytes = selected_bytes;
                }
            }
        } else {
            return Result<TaskModel>::Err("ERR_FEATURE_DISABLED", "Torrent downloads are disabled in build feature registry");
        }
    } else if (stream::RtspMmsAdapter::IsStreamUrl(task.url)) {
        task.task_type = TaskType::kRtsp;
        if (task.file_name.empty()) task.file_name = "stream_" + GenerateUuidV4().substr(0, 8) + ".mp4";
    } else if (mega::MegaDownloadEngine::IsMegaUrl(task.url)) {
        task.task_type = TaskType::kMega;
        auto parsed_mega = mega::MegaUrlParser::ParseUrl(task.url);
        if (!parsed_mega.ok()) {
            return Result<TaskModel>::Err(parsed_mega.error->code, parsed_mega.error->message);
        }
        if (task.file_name.empty() || task.file_name == "download" || task.file_name == "download.bin") {
            task.file_name = parsed_mega.value->handle.empty()
                ? ("mega_" + GenerateUuidV4().substr(0, 8))
                : ("mega_" + parsed_mega.value->handle);
        }
    } else if (task.url.rfind("blob:", 0) == 0 && !task.part_path.empty()) {
        // Staged browser blob transfer from IPC download.completeChunkedTransfer
        task.task_type = TaskType::kHttpFile;
    } else {
        if (task.task_type == TaskType::kHttpFile && PathSanitizer::IsWebpageWatchUrl(task.url)) {
            return Result<TaskModel>::Err(
                "ERR_URL_IS_WEBPAGE",
                "The specified URL is an HTML webpage, not a direct media file or stream. "
                "To download video from this site, play it in your web browser with the Radium extension enabled."
            );
        }
        auto parsed_u = brisk::HttpClient::ParseUrl(task.url);
        if (!parsed_u.ok()) {
            return Result<TaskModel>::Err(parsed_u.error->code, parsed_u.error->message);
        }
    }

    if (!force_duplicate && task.task_type == TaskType::kHttpFile) {
        if (auto matched = TryMatchFreshLink(task)) {
            return Result<TaskModel>::Ok(*matched);
        }
    }

    // Detect Debrid-eligible hoster URL or magnet so AddTask can return IMMEDIATELY
    // in a visible "Resolving via <provider>..." state and resolve asynchronously.
    bool needs_debrid_resolve = false;
    std::string debrid_provider_name;
    if (m_debrid_module && m_debrid_module->IsEnabled() &&
        m_settings.debrid_enabled && m_debrid_module->CanHandleUrl(task.url)) {
        needs_debrid_resolve = true;
        debrid_provider_name = m_debrid_module->ProviderDisplayName();
        task.state = TaskState::kProbing;
        task.status_detail = "Resolving via " + debrid_provider_name + "...";
    }

    std::unique_lock<std::mutex> lock(m_mutex);
    if (!force_duplicate) {
        auto dup = core::DuplicateDetector::FindDuplicate(m_tasks, task.url, task.file_name, task.total_bytes, task.etag);
        if (dup.kind != core::DuplicateKind::kNone) {
            const auto& existing = dup.matched_task;
            if (existing.state == TaskState::kPaused ||
                existing.state == TaskState::kQueued ||
                existing.state == TaskState::kProbing ||
                existing.state == TaskState::kDownloading ||
                existing.state == TaskState::kMuxing) {
                return Result<TaskModel>::Ok(existing);
            }
        }
        if (!task.correlation_id.empty()) {
            for (const auto& [id, existing] : m_tasks) {
                if (existing.correlation_id == task.correlation_id &&
                    (existing.state == TaskState::kPaused ||
                     existing.state == TaskState::kQueued ||
                     existing.state == TaskState::kProbing ||
                     existing.state == TaskState::kDownloading ||
                     existing.state == TaskState::kMuxing)) {
                    return Result<TaskModel>::Ok(existing);
                }
            }
        }
    }

    if (task.task_id.empty()) {
        task.task_id = GenerateUuidV4();
    }
    m_deleted_tasks.erase(task.task_id);

    if (task.file_name.empty()) {
        std::string fallback_ext = (task.task_type == TaskType::kHttpFile) ? "" : task.stream_options.output_format;
        task.file_name = PathSanitizer::ExtractFromUrl(task.url, fallback_ext);
    } else {
        task.file_name = PathSanitizer::SanitizeFileName(task.file_name);
    }
    if (task.category.empty() || task.category == "General") {
        task.category = DetermineCategoryImpl(m_settings, task.file_name, task.url);
    }
    if (task.save_dir.empty()) {
        task.save_dir = ResolveCategorySaveDirImpl(m_settings, m_cfg.default_download_dir, task.category, task.url).string();
    }
    if (task.max_connections == 0) {
        task.max_connections = m_settings.default_connections_per_task;
    }
    if (!task.conflict_policy_explicit) {
        task.conflict_policy = m_settings.conflict_policy;
    }
    if (task.created_at_ms <= 0) {
        task.created_at_ms = NowEpochMs();
    }
    task.updated_at_ms = task.created_at_ms;
    if (!task.file_name.empty() && !task.save_dir.empty() &&
        task.state != TaskState::kCompleted && task.state != TaskState::kFailed) {
        auto reserved = core::DuplicateDetector::FindDestinationConflict(
            m_tasks, task.save_dir, task.file_name, task.task_id, true);
        if (reserved.kind != core::DuplicateKind::kNone) {
            if (task.conflict_policy == ConflictPolicy::kOverwrite) {
                return Result<TaskModel>::Err(
                    "ERR_DESTINATION_IN_USE",
                    "Destination is currently owned by another active or paused download: " +
                        PathSanitizer::PathToUtf8(std::filesystem::path(task.save_dir) / task.file_name));
            }
            if (!force_duplicate && (task.conflict_policy == ConflictPolicy::kPrompt || task.conflict_policy == ConflictPolicy::kFailIfExists)) {
                return Result<TaskModel>::Err(
                    "ERR_FILE_EXISTS",
                    "Destination is reserved by another download: " +
                        PathSanitizer::PathToUtf8(std::filesystem::path(task.save_dir) / task.file_name));
            }
        }

        if (task.conflict_policy == ConflictPolicy::kAutoRename) {
            std::string base_name = PathSanitizer::SanitizeFileName(task.file_name);
            auto dest_res = PathSanitizer::ResolveSafeOutputPath(task.save_dir, base_name, ConflictPolicy::kAutoRename);
            if (!dest_res.ok()) {
                return Result<TaskModel>::Err(dest_res.error->code, dest_res.error->message);
            }
            std::string cand_name = PathSanitizer::PathToUtf8(dest_res.value->filename());
            if (core::DuplicateDetector::FindDestinationConflict(m_tasks, task.save_dir, cand_name, task.task_id, true).kind != core::DuplicateKind::kNone) {
                std::filesystem::path p = PathSanitizer::Utf8ToPath(base_name);
                std::string stem = PathSanitizer::PathToUtf8(p.stem());
                std::string ext = PathSanitizer::PathToUtf8(p.extension());
                std::error_code ec;
                for (int i = 1; i <= 9999; ++i) {
                    std::string try_name = stem + " (" + std::to_string(i) + ")" + ext;
                    std::filesystem::path try_path = PathSanitizer::Utf8ToPath(task.save_dir) / PathSanitizer::Utf8ToPath(try_name);
                    std::filesystem::path try_part = try_path;
                    try_part += ".part";
                    if (!std::filesystem::exists(try_path, ec) &&
                        !std::filesystem::exists(try_part, ec) &&
                        core::DuplicateDetector::FindDestinationConflict(m_tasks, task.save_dir, try_name, task.task_id, true).kind == core::DuplicateKind::kNone) {
                        cand_name = try_name;
                        break;
                    }
                }
            }
            task.file_name = cand_name;
        } else if (!force_duplicate &&
                   (task.conflict_policy == ConflictPolicy::kPrompt || task.conflict_policy == ConflictPolicy::kFailIfExists)) {
            auto dest_res = PathSanitizer::ResolveSafeOutputPath(task.save_dir, task.file_name, task.conflict_policy);
            if (!dest_res.ok() && dest_res.error->code == "ERR_FILE_EXISTS") {
                return Result<TaskModel>::Err(
                    "ERR_FILE_EXISTS",
                    "Destination file already exists: " +
                        PathSanitizer::PathToUtf8(PathSanitizer::Utf8ToPath(task.save_dir) / PathSanitizer::Utf8ToPath(task.file_name)));
            }
        }
    }

    if (task.state != TaskState::kCompleted && task.state != TaskState::kFailed && task.state != TaskState::kDownloading) {
        task.state = (start_immediately && !task.scheduled) ? TaskState::kQueued : TaskState::kPaused;
        if (needs_debrid_resolve) {
            task.state = TaskState::kProbing;
            task.status_detail = "Resolving via " + debrid_provider_name + "...";
        } else {
            if (task.state == TaskState::kPaused) {
                task.pause_reason = task.scheduled ? PauseReason::kNone : PauseReason::kUser;
            }
            task.status_detail = (task.state == TaskState::kQueued)
                                     ? "Queued"
                                     : (task.scheduled ? ("Scheduled (" + task.schedule_time_local + ")") : "Paused");
        }
    }

    m_tasks[task.task_id] = task;
    m_metadata_gen.fetch_add(1, std::memory_order_release);
    if (!needs_debrid_resolve && task.state == TaskState::kQueued) {
        ProcessQueueLocked();
    }
    TaskModel to_persist = task;
    lock.unlock();

    // Persist outside m_mutex so UI/scheduler/workers never stall on SQLite I/O.
    auto db_res = m_store.UpsertTask(to_persist);
    if (!db_res.ok()) {
        RADIUM_LOG_ERROR("Controller", "AddTask persist failed: " + db_res.error->message);
    }

    if (needs_debrid_resolve) {
        StartDebridResolveJob(
            task.task_id,
            task.url,
            task.url.rfind("magnet:?", 0) == 0,
            start_immediately,
            debrid_provider_name);
    }

    // Wake the scheduler before optional diagnostic persistence. Startup
    // diagnostics can touch disk; they must not sit on the task dispatch path.
    m_cv.notify_all();

    // Record task initialization event in startup diagnostics
    {
        std::string type_name = "HTTP";
        if (task.task_type == TaskType::kStreamHls) type_name = "HLS";
        else if (task.task_type == TaskType::kStreamDash) type_name = "DASH";
        else if (task.task_type == TaskType::kTorrent) type_name = "Torrent";
        else if (task.url.find("youtube.com") != std::string::npos || task.url.find("youtu.be") != std::string::npos) type_name = "YouTube";

        if (!diagnostics::StartupDiagnosticRecorder::Instance().HasSession(task.task_id) &&
            (task.correlation_id.empty() || !diagnostics::StartupDiagnosticRecorder::Instance().HasSession(task.correlation_id))) {
            diagnostics::StartupDiagnosticRecorder::Instance().StartSession(
                task.task_id,
                task.correlation_id,
                task.page_url,
                task.url,
                task.file_name,
                type_name,
                task.stream_options.video_filter,
                task.total_bytes,
                0);
        }
    }

    return Result<TaskModel>::Ok(task);
}


Result<TaskModel> DownloadController::IngestCompletedTask(TaskModel task, const std::filesystem::path& staged_file_path) {
    std::error_code ec;
    if (!std::filesystem::exists(staged_file_path, ec)) {
        return Result<TaskModel>::Err("ERR_STAGED_FILE_NOT_FOUND", "Staged file not found: " + staged_file_path.string());
    }
    uint64_t file_size = std::filesystem::file_size(staged_file_path, ec);

    AppSettings settings_snapshot;
    std::filesystem::path default_dir;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        settings_snapshot = m_settings;
        default_dir = m_cfg.default_download_dir;
    }

    if (task.file_name.empty()) {
        task.file_name = "browser_file_" + GenerateUuidV4().substr(0, 8);
    } else {
        task.file_name = PathSanitizer::SanitizeFileName(task.file_name);
    }
    if (task.task_id.empty()) {
        task.task_id = GenerateUuidV4();
    }
    task.task_type = TaskType::kHttpFile;
    if (task.category.empty() || task.category == "General") {
        task.category = DetermineCategoryImpl(settings_snapshot, task.file_name, task.url);
    }
    if (task.save_dir.empty()) {
        task.save_dir = ResolveCategorySaveDirImpl(settings_snapshot, default_dir, task.category, task.url).string();
    }
    std::filesystem::create_directories(task.save_dir, ec);

    ConflictPolicy effective_policy = (task.conflict_policy != ConflictPolicy::kPrompt)
        ? task.conflict_policy
        : settings_snapshot.conflict_policy;
    auto staged_commit = PathSanitizer::CommitPartFile(
        staged_file_path, task.save_dir, task.file_name, effective_policy, file_size);
    if (!staged_commit.ok()) {
        return Result<TaskModel>::Err(staged_commit.error->code, staged_commit.error->message);
    }
    std::filesystem::path dest_path = *staged_commit.value;
    task.file_name = PathSanitizer::PathToUtf8(dest_path.filename());
    task.part_path.clear();
    task.error_code.clear();
    task.error_message.clear();

    if (task.created_at_ms <= 0) {
        task.created_at_ms = NowEpochMs();
    }
    task.updated_at_ms = NowEpochMs();
    task.completed_at_ms = task.updated_at_ms;
    task.state = TaskState::kCompleted;
    task.total_bytes = file_size;
    task.downloaded_bytes = file_size;
    task.speed_bps = 0;
    task.stream_percent = 100.0;
    task.completed_segments = 1;
    task.total_segments = 1;
    task.range_supported = false;
    task.status_detail = "Completed";

    // Antivirus scan
    bool av_available = m_cfg.av_available_override ? m_cfg.av_available_override() : security::AntivirusScanner::IsWindowsDefenderAvailable();
    if (av_available) {
        if (std::filesystem::exists(dest_path, ec)) {
            auto scan_res = m_cfg.av_scan_override ? m_cfg.av_scan_override(dest_path) : security::AntivirusScanner::ScanWithDefender(dest_path);
            if (scan_res.ok()) {
                if (scan_res.value->status == security::ScanStatus::kThreatDetected) {
                    task.state = TaskState::kFailed;
                    std::filesystem::remove(dest_path, ec);
                    task.status_detail = "Threat detected by Antivirus (" + scan_res.value->scanner_name + ")";
                    task.error_code = "ERR_THREAT_DETECTED";
                    task.error_message = "A security threat was detected in the downloaded file.";
                    RADIUM_LOG_WARN("Controller", "Antivirus threat detected in ingested file: " + dest_path.string());
                } else if (scan_res.value->status == security::ScanStatus::kClean) {
                    task.status_detail = "Completed (Antivirus Clean)";
                } else if (scan_res.value->status == security::ScanStatus::kScannerError) {
                    if (settings_snapshot.av_strict_mode) {
                        task.state = TaskState::kFailed;
                        task.error_code = "ERR_AV_SCAN_FAILED";
                        task.error_message = "Antivirus scanner failed in strict mode";
                        task.status_detail = "Failed: Antivirus scanner error (Strict mode)";
                    } else {
                        task.status_detail = "Completed (Antivirus Scan Failed)";
                    }
                } else {
                    task.status_detail = "Completed (Antivirus Skipped)";
                }
            } else {
                if (settings_snapshot.av_strict_mode) {
                    task.state = TaskState::kFailed;
                    task.error_code = "ERR_AV_SCAN_FAILED";
                    task.error_message = "Antivirus scanner error: " + scan_res.error->message;
                    task.status_detail = "Failed: Antivirus scan error (Strict mode)";
                } else {
                    task.status_detail = "Completed (Antivirus Scan Error: " + scan_res.error->message + ")";
                }
            }
        }
    } else {
        if (settings_snapshot.av_strict_mode) {
            task.state = TaskState::kFailed;
            task.error_code = "ERR_AV_UNAVAILABLE";
            task.error_message = "Antivirus scanner is unavailable in strict mode";
            task.status_detail = "Failed: Antivirus scanner unavailable (Strict mode)";
        } else {
            task.status_detail = "Completed (Not Scanned - Scanner Unavailable)";
        }
    }

    TaskNotificationCallback notification_callback;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_deleted_tasks.erase(task.task_id);
        const bool is_failure = (task.state == TaskState::kFailed);
        const bool should_notify = m_settings.show_completion_notification &&
            (is_failure ? !task.failure_notification_sent
                        : m_notified_task_ids.insert(task.task_id).second);
        if (should_notify) {
            if (is_failure) {
                task.failure_notification_sent = true;
                m_notified_task_ids.insert(task.task_id);
            }
            notification_callback = m_task_notification_callback;
        }
        m_tasks[task.task_id] = task;
        m_metadata_gen.fetch_add(1, std::memory_order_release);
        m_cv.notify_all();
    }
    auto db_res = m_store.UpsertTask(task);
    if (!db_res.ok()) {
        return Result<TaskModel>::Err(db_res.error->code, db_res.error->message);
    }
    if (notification_callback) notification_callback(TaskNotification{
        task.task_id, task.file_name, task.state == TaskState::kCompleted,
        task.state == TaskState::kCompleted ? "Download completed" : task.error_message});
    return Result<TaskModel>::Ok(task);
}

Result<std::vector<TaskModel>> DownloadController::AddBatchTasks(
    const std::vector<std::string>& urls,
    const std::string& page_url,
    const std::map<std::string, std::string>& headers,
    const std::map<std::string, std::string>& auth_headers) {

    std::vector<TaskModel> added;
    for (const auto& u : urls) {
        TaskModel t;
        t.url = u;
        t.page_url = page_url;
        t.headers = headers;
        t.auth_headers = auth_headers;
        if (u.find(".m3u8") != std::string::npos) {
            t.task_type = TaskType::kStreamHls;
        } else if (u.find(".mpd") != std::string::npos) {
            t.task_type = TaskType::kStreamDash;
        } else {
            t.task_type = TaskType::kHttpFile;
        }
        auto res = AddTask(std::move(t), true, false);
        if (res.ok()) {
            added.push_back(*res.value);
        }
    }
    return Result<std::vector<TaskModel>>::Ok(std::move(added));
}

Result<stream::StreamProbeResult> DownloadController::ProbeStream(
    const std::string& manifest_url,
    const std::map<std::string, std::string>& headers,
    const std::map<std::string, std::string>& auth_headers,
    const std::string& cached_manifest_body) {

    stream::StreamAdapterConfig scfg{
        m_cfg.nm3u8dl_binary_path,
        m_cfg.ffmpeg_binary_path,
        m_cfg.temp_root_dir,
        m_cfg.allow_loopback
    };
    stream::Nm3u8dlReAdapter adapter(std::move(scfg));
    return adapter.ProbeManifest(manifest_url, headers, auth_headers, cached_manifest_body);
}


Result<void> DownloadController::StartTask(const std::string& task_id) {
    std::optional<TaskModel> to_persist;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        auto it = m_tasks.find(task_id);
        if (it == m_tasks.end()) return Result<void>::Err("ERR_NOT_FOUND", "Task not found");
        if (it->second.state == TaskState::kPaused || it->second.state == TaskState::kFailed ||
            it->second.state == TaskState::kQueued) {
            it->second.scheduled = false;
            it->second.schedule_time_local.clear();
            it->second.schedule_stop_time_local.clear();
            it->second.pause_reason = PauseReason::kNone;
            it->second.state = TaskState::kQueued;
            m_notified_task_ids.erase(task_id);
            it->second.status_detail = "Queued";
            it->second.error_code.clear();
            it->second.error_message.clear();
            m_metadata_gen.fetch_add(1, std::memory_order_release);
            to_persist = it->second;
            ProcessQueueLocked();
            m_cv.notify_all();
        }
    }
    if (to_persist.has_value()) {
        m_store.UpsertTask(*to_persist);
    }
    return Result<void>::Ok();
}

Result<void> DownloadController::PauseTask(const std::string& task_id) {
    {
        std::lock_guard<std::mutex> lk(m_mutex);
        CancelPendingDebridLocked(task_id);
    }
    bool notify_scheduler = false;
    std::optional<TaskModel> to_persist;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        auto it = m_tasks.find(task_id);
        if (it == m_tasks.end()) return Result<void>::Err("ERR_NOT_FOUND", "Task not found");
        it->second.pause_reason = PauseReason::kUser;
        if (it->second.state == TaskState::kQueued) {
            it->second.state = TaskState::kPaused;
            it->second.status_detail = "Paused";
            m_metadata_gen.fetch_add(1, std::memory_order_release);
            to_persist = it->second;
            notify_scheduler = true;
        } else {
            auto ait = m_active.find(task_id);
            if (ait != m_active.end()) {
                // Do not synchronously wait for network workers on the UI/IPC caller.
                // The worker observes this flag, exits its current I/O operation, and
                // performs the final persistence merge without resurrecting the task.
                ait->second->pause_requested.store(true);
                it->second.state = TaskState::kPaused;
                it->second.status_detail = "Pausing...";
                it->second.speed_bps = 0;
                it->second.upload_speed_bps = 0;
                m_metadata_gen.fetch_add(1, std::memory_order_release);
                to_persist = it->second;
                ProcessQueueLocked();
                notify_scheduler = true;
            }
        }
    }
    if (notify_scheduler) {
        m_cv.notify_all();
    }
    if (to_persist.has_value()) {
        m_store.UpsertTask(*to_persist);
    }
    return Result<void>::Ok();
}

Result<void> DownloadController::ResumeTask(const std::string& task_id) {
    std::optional<TaskModel> to_persist;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        auto it = m_tasks.find(task_id);
        if (it == m_tasks.end()) return Result<void>::Err("ERR_NOT_FOUND", "Task not found");
        if (it->second.state == TaskState::kPaused || it->second.state == TaskState::kFailed) {
            it->second.scheduled = false;
            it->second.schedule_time_local.clear();
            it->second.schedule_stop_time_local.clear();
            it->second.pause_reason = PauseReason::kNone;
            it->second.state = TaskState::kQueued;
            it->second.status_detail = "Queued (Resuming)";
            it->second.error_code.clear();
            it->second.error_message.clear();
            m_metadata_gen.fetch_add(1, std::memory_order_release);
            to_persist = it->second;
            ProcessQueueLocked();
            m_cv.notify_all();
        }
    }
    if (to_persist.has_value()) {
        m_store.UpsertTask(*to_persist);
    }
    return Result<void>::Ok();
}

Result<void> DownloadController::CancelTask(const std::string& task_id, bool wait_for_exit) {
    {
        std::lock_guard<std::mutex> lk(m_mutex);
        CancelPendingDebridLocked(task_id);
    }
    std::shared_ptr<ActiveTaskControl> ctrl;
    std::string part_to_remove;
    std::optional<TaskModel> to_persist;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        auto it = m_tasks.find(task_id);
        if (it == m_tasks.end()) return Result<void>::Err("ERR_NOT_FOUND", "Task not found");
        if (it->second.state == TaskState::kCompleted) {
            return Result<void>::Err("ERR_ALREADY_COMPLETED", "Completed task cannot be canceled");
        }
        auto ait = m_active.find(task_id);
        if (ait != m_active.end() && !ait->second->finished.load()) {
            ctrl = ait->second;
            ctrl->cancel_requested.store(true);
            if (!wait_for_exit) {
                it->second.status_detail = "Canceling...";
                m_progress_gen.fetch_add(1, std::memory_order_release);
                m_metadata_gen.fetch_add(1, std::memory_order_release);
                return Result<void>::Ok();
            }
        } else {
            part_to_remove = it->second.part_path;
            it->second.part_path.clear();
            it->second.segments.clear();
            it->second.downloaded_bytes = 0;
            it->second.speed_bps = 0;
            it->second.upload_speed_bps = 0;
            it->second.state = TaskState::kCanceled;
            it->second.status_detail = "Canceled";
            it->second.error_code.clear();
            it->second.error_message.clear();
            it->second.auth_headers.clear();
            m_dirty_progress_ids.erase(task_id);
            m_metadata_gen.fetch_add(1, std::memory_order_release);
            to_persist = it->second;
            ProcessQueueLocked();
            m_cv.notify_all();
        }
    }
    if (ctrl) {
        while (!ctrl->finished.load()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            auto it = m_tasks.find(task_id);
            if (it != m_tasks.end()) {
                part_to_remove = it->second.part_path;
                it->second.part_path.clear();
                it->second.segments.clear();
                it->second.downloaded_bytes = 0;
                it->second.speed_bps = 0;
                it->second.upload_speed_bps = 0;
                it->second.state = TaskState::kCanceled;
                it->second.status_detail = "Canceled";
                it->second.error_code.clear();
                it->second.error_message.clear();
                it->second.auth_headers.clear();
                m_dirty_progress_ids.erase(task_id);
                m_metadata_gen.fetch_add(1, std::memory_order_release);
                to_persist = it->second;
            }
            ProcessQueueLocked();
        }
        m_cv.notify_all();
    }
    if (!part_to_remove.empty()) {
        std::error_code ec;
        std::filesystem::remove_all(part_to_remove, ec);
    }
    if (to_persist.has_value()) {
        m_store.UpsertTask(*to_persist);
    }
    return Result<void>::Ok();
}

Result<void> DownloadController::RetryTask(const std::string& task_id) {
    std::string part_to_remove;
    TaskModel to_persist;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        auto it = m_tasks.find(task_id);
        if (it == m_tasks.end()) return Result<void>::Err("ERR_NOT_FOUND", "Task not found");
        auto& t = it->second;
        if (t.state != TaskState::kFailed && t.state != TaskState::kCanceled && t.state != TaskState::kPaused) {
            return Result<void>::Err("ERR_INVALID_STATE", "Only failed, canceled, or paused tasks can be retried");
        }

        // Deactivate any old schedules on Retry so task runs immediately
        t.scheduled = false;
        t.schedule_time_local.clear();
        t.schedule_stop_time_local.clear();
        t.pause_reason = PauseReason::kNone;

        // Clean up temporary files on Retry only for canceled tasks or unrecoverable validator/corruption errors
        if (t.state == TaskState::kCanceled ||
            t.error_code == "ERR_HTTP_VALIDATOR_MISMATCH" ||
            t.error_code == "ERR_STORAGE_PART_CORRUPTED" ||
            t.error_code == "ERR_STREAM_DRM_PROTECTED") {
            part_to_remove = t.part_path;
            if (t.error_code == "ERR_HTTP_VALIDATOR_MISMATCH" || t.error_code == "ERR_STORAGE_PART_CORRUPTED") {
                t.part_path.clear();
                t.segments.clear();
                t.downloaded_bytes = 0;
                t.etag.clear();
                t.last_modified.clear();
            }
        }

        ++t.retry_count;
        t.state = TaskState::kQueued;
        t.status_detail = "Queued (Retry #" + std::to_string(t.retry_count) + ")";
        t.error_code.clear();
        t.error_message.clear();
        m_metadata_gen.fetch_add(1, std::memory_order_release);
        to_persist = t;
        ProcessQueueLocked();
        m_cv.notify_all();
    }
    if (!part_to_remove.empty()) {
        std::error_code ec;
        std::filesystem::remove_all(part_to_remove, ec);
    }
    m_store.UpsertTask(to_persist);
    return Result<void>::Ok();
}

Result<void> DownloadController::RemoveTask(const std::string& task_id, bool delete_file) {
    {
        std::lock_guard<std::mutex> lk(m_mutex);
        CancelPendingDebridLocked(task_id);
    }
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        auto it = m_tasks.find(task_id);
        if (it == m_tasks.end()) return Result<void>::Err("ERR_NOT_FOUND", "Task not found");
        if (m_deleted_tasks.count(task_id)) {
            return Result<void>::Err("ERR_TASK_REMOVING", "Task removal is already in progress");
        }
        m_deleted_tasks.insert(task_id);
    }

    // Stop active worker if running and cleanly join thread
    std::shared_ptr<ActiveTaskControl> ctrl;
    std::thread worker_to_join;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        auto ait = m_active.find(task_id);
        if (ait != m_active.end()) {
            ctrl = ait->second;
            ctrl->cancel_requested.store(true);
        }
    }
    if (ctrl) {
        auto start_wait = std::chrono::steady_clock::now();
        while (!ctrl->finished.load() && 
               std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start_wait).count() < 3000) {
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
        std::lock_guard<std::mutex> lock(m_mutex);
        auto ait = m_active.find(task_id);
        if (ait != m_active.end()) {
            if (ait->second->worker_thread.joinable()) {
                worker_to_join = std::move(ait->second->worker_thread);
            }
            m_active.erase(ait);
            ProcessQueueLocked();
        }
    }
    if (worker_to_join.joinable()) {
        worker_to_join.join();
    }

    TaskModel task_snapshot;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        const auto it = m_tasks.find(task_id);
        if (it == m_tasks.end()) {
            m_deleted_tasks.erase(task_id);
            return Result<void>::Err("ERR_NOT_FOUND", "Task not found");
        }
        task_snapshot = it->second;
    }

    auto fail_removal = [this, &task_id](const std::string& code, const std::string& message) {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_deleted_tasks.erase(task_id);
        m_cv.notify_all();
        return Result<void>::Err(code, message);
    };

    // Clean only the task-owned partial/temp path. Keep the completed user output
    // untouched unless the explicit permanent-delete action was requested.
    if (!task_snapshot.part_path.empty()) {
        std::error_code ec;
        std::filesystem::remove_all(task_snapshot.part_path, ec);
        if (ec) {
            RADIUM_LOG_ERROR("Controller", "Failed to remove partial output " + task_snapshot.part_path + ": " + ec.message());
            return fail_removal("ERR_PART_DELETE_FAILED", "Failed to remove partial download data: " + ec.message());
        }
    }

    // Delete physical file(s) permanently when requested (regardless of task state: paused, completed, failed)
    if (delete_file) {
        auto remove_output_path = [&](const std::string& relative_path, bool recursive) -> Result<void> {
            const auto output_path = ResolveTaskOutputPath(
                std::filesystem::u8path(task_snapshot.save_dir), std::filesystem::u8path(relative_path));
            if (!output_path.has_value()) {
                return Result<void>::Err("ERR_FILE_DELETE_FAILED", "Refusing to delete a path outside the download folder.");
            }

            std::error_code ec;
            const auto file_status = std::filesystem::symlink_status(*output_path, ec);
            if (ec == std::errc::no_such_file_or_directory ||
                (!ec && file_status.type() == std::filesystem::file_type::not_found)) {
                return Result<void>::Ok();
            }
            if (ec) {
                return Result<void>::Err("ERR_FILE_DELETE_FAILED", "Failed to inspect file on disk: " + ec.message());
            }
#ifdef _WIN32
            const DWORD attributes = GetFileAttributesW(output_path->c_str());
            if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_READONLY) != 0) {
                return Result<void>::Err("ERR_FILE_DELETE_FAILED", "The downloaded file is read-only. Clear its read-only attribute and retry.");
            }
#endif
            if (recursive && file_status.type() == std::filesystem::file_type::directory) {
                std::filesystem::remove_all(*output_path, ec);
            } else {
                std::filesystem::remove(*output_path, ec);
            }
            if (ec) {
                return Result<void>::Err("ERR_FILE_DELETE_FAILED", "Failed to delete file from disk: " + ec.message());
            }
            return Result<void>::Ok();
        };

        if (task_snapshot.task_type == TaskType::kTorrent && !task_snapshot.torrent_file_paths.empty()) {
            // Multi-file torrents are written at their metadata-relative paths;
            // task.file_name is only the torrent's display/root name and may not
            // exist on disk. Delete each selected payload and propagate failures.
            for (size_t i = 0; i < task_snapshot.torrent_file_paths.size(); ++i) {
                if (i < task_snapshot.torrent_file_selection.size() && !task_snapshot.torrent_file_selection[i]) continue;
                auto result = remove_output_path(task_snapshot.torrent_file_paths[i], false);
                if (!result.ok()) {
                    RADIUM_LOG_ERROR("Controller", "Failed to permanently delete torrent payload for task " + task_id + ": " + result.error->message);
                    return fail_removal(result.error->code, result.error->message);
                }
            }
        } else {
            auto result = remove_output_path(task_snapshot.file_name, true);
            if (!result.ok()) {
                RADIUM_LOG_ERROR("Controller", "Failed to permanently delete output for task " + task_id + ": " + result.error->message);
                return fail_removal(result.error->code, result.error->message);
            }
        }

        // Clean up partial extension file if present
        if (task_snapshot.task_type != TaskType::kTorrent) {
            auto part_ext_path = ResolveTaskOutputPath(
                std::filesystem::u8path(task_snapshot.save_dir), std::filesystem::u8path(task_snapshot.file_name + ".part"));
            if (!part_ext_path.has_value()) {
                return fail_removal("ERR_FILE_DELETE_FAILED", "Refusing to delete a partial file outside the download folder.");
            }
            std::error_code part_ec;
            std::filesystem::remove(*part_ext_path, part_ec);
            if (part_ec && part_ec != std::errc::no_such_file_or_directory) {
                return fail_removal("ERR_FILE_DELETE_FAILED", "Failed to delete partial output file: " + part_ec.message());
            }
        }
    }

    // Persist removal before erasing the in-memory model so a storage failure
    // cannot make the task disappear only until the next refresh/restart.
    auto db_result = m_store.DeleteTask(task_id);
    if (!db_result.ok()) {
        return fail_removal(db_result.error->code, db_result.error->message);
    }

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_tasks.erase(task_id);
        // Worker completion is synchronized above; no callback can resurrect it.
        m_deleted_tasks.erase(task_id);
        m_dirty_progress_ids.erase(task_id);
        m_metadata_gen.fetch_add(1, std::memory_order_release);
    }
    m_cv.notify_all();
    return Result<void>::Ok();
}

Result<void> DownloadController::UpdateTask(const TaskModel& task) {
    TaskModel to_persist;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        auto it = m_tasks.find(task.task_id);
        if (it == m_tasks.end() || m_deleted_tasks.count(task.task_id)) {
            return Result<void>::Err("ERR_NOT_FOUND", "Task not found");
        }
        it->second = task;
        it->second.updated_at_ms = NowEpochMs();
        m_metadata_gen.fetch_add(1, std::memory_order_release);
        to_persist = it->second;
    }
    auto db_res = m_store.UpsertTask(to_persist);
    if (!db_res.ok()) {
        return Result<void>::Err(db_res.error->code, db_res.error->message);
    }
    m_cv.notify_all();
    return Result<void>::Ok();
}

Result<int> DownloadController::ClearCompletedHistory() {
    std::vector<std::string> to_remove;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        for (const auto& [id, t] : m_tasks) {
            if (t.state == TaskState::kCompleted || t.state == TaskState::kCanceled) {
                to_remove.push_back(id);
            }
        }
        for (const auto& id : to_remove) {
            m_deleted_tasks.insert(id);
            m_tasks.erase(id);
            m_dirty_progress_ids.erase(id);
        }
        if (!to_remove.empty()) {
            m_metadata_gen.fetch_add(1, std::memory_order_release);
        }
    }
    if (!to_remove.empty()) {
        m_store.DeleteTasksBatch(to_remove);
    }
    return Result<int>::Ok(static_cast<int>(to_remove.size()));
}

void DownloadController::PauseAllTasks() {
    std::vector<TaskModel> batch;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        for (auto& [id, t] : m_tasks) {
            if (t.state == TaskState::kQueued) {
                t.pause_reason = PauseReason::kUser;
                t.state = TaskState::kPaused;
                t.status_detail = "Paused";
                batch.push_back(t);
            } else if (t.state == TaskState::kProbing ||
                       t.state == TaskState::kDownloading ||
                       t.state == TaskState::kMuxing) {
                t.pause_reason = PauseReason::kUser;
                auto ait = m_active.find(id);
                if (ait != m_active.end()) {
                    ait->second->pause_requested.store(true);
                    t.state = TaskState::kPaused;
                    t.status_detail = "Pausing...";
                    t.speed_bps = 0;
                    batch.push_back(t);
                }
            }
        }
        if (!batch.empty()) {
            m_metadata_gen.fetch_add(1, std::memory_order_release);
        }
    }
    if (!batch.empty()) {
        m_store.UpsertTasksBatch(batch);
    }
    m_cv.notify_all();
}

void DownloadController::ResumeAllTasks() {
    std::vector<TaskModel> batch;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        for (auto& [id, t] : m_tasks) {
            if (t.state == TaskState::kPaused && (!t.scheduled || t.pause_reason == PauseReason::kUser)) {
                // Resume All is an explicit user action and has the same meaning as
                // Resume on an individual task, including clearing its old schedule.
                t.scheduled = false;
                t.schedule_time_local.clear();
                t.schedule_stop_time_local.clear();
                t.state = TaskState::kQueued;
                t.pause_reason = PauseReason::kNone;
                t.status_detail = "Queued";
                batch.push_back(t);
            }
        }
        if (!batch.empty()) {
            m_metadata_gen.fetch_add(1, std::memory_order_release);
        }
        ProcessQueueLocked();
        m_cv.notify_all();
    }
    if (!batch.empty()) {
        m_store.UpsertTasksBatch(batch);
    }
}

void DownloadController::StartAllTasks() {
    std::vector<TaskModel> batch;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        for (auto& [id, t] : m_tasks) {
            if ((t.state == TaskState::kPaused || t.state == TaskState::kFailed || t.state == TaskState::kQueued) && !t.scheduled) {
                t.scheduled = false;
                t.schedule_time_local.clear();
                t.schedule_stop_time_local.clear();
                t.pause_reason = PauseReason::kNone;
                t.state = TaskState::kQueued;
                t.status_detail = "Queued";
                t.error_code.clear();
                t.error_message.clear();
                batch.push_back(t);
            }
        }
        if (!batch.empty()) {
            m_metadata_gen.fetch_add(1, std::memory_order_release);
        }
        ProcessQueueLocked();
        m_cv.notify_all();
    }
    if (!batch.empty()) {
        m_store.UpsertTasksBatch(batch);
    }
}

Result<void> DownloadController::RefreshTaskUrl(
    const std::string& task_id,
    const std::string& new_url,
    const std::map<std::string, std::string>& new_headers,
    const std::map<std::string, std::string>& new_auth_headers) {

    PauseTask(task_id);
    std::unique_lock<std::mutex> lock(m_mutex);
    auto it = m_tasks.find(task_id);
    if (it == m_tasks.end()) return Result<void>::Err("ERR_NOT_FOUND", "Task not found");

    it->second.url = new_url;

    // Clean replacement of auth headers
    if (!new_auth_headers.empty()) {
        it->second.auth_headers = new_auth_headers;
    }

    // Clean replacement of cookies (XDM rule: refreshed cookie replaces stale one instead of merging)
    bool has_new_cookie = false;
    for (const auto& [k, v] : new_headers) {
        std::string kl = k;
        for (char& c : kl) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (kl == "cookie") {
            has_new_cookie = true;
            break;
        }
    }
    if (has_new_cookie) {
        for (auto hit = it->second.headers.begin(); hit != it->second.headers.end();) {
            std::string kl = hit->first;
            for (char& c : kl) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            if (kl == "cookie") {
                hit = it->second.headers.erase(hit);
            } else {
                ++hit;
            }
        }
    }
    for (const auto& [k, v] : new_headers) it->second.headers[k] = v;

    it->second.retry_count = 0;
    it->second.waits_for_address = false;
    it->second.pause_reason = PauseReason::kNone;
    m_auto_refresh_last_ms.erase(task_id);
    m_auto_refresh_attempts.erase(task_id);
    m_notified_task_ids.erase(task_id);
    it->second.state = TaskState::kQueued;
    it->second.status_detail = "Queued (Refreshed URL)";
    it->second.error_code.clear();
    it->second.error_message.clear();
    m_metadata_gen.fetch_add(1, std::memory_order_release);
    TaskModel to_persist = it->second;
    lock.unlock();
    m_store.UpsertTask(to_persist);
    m_cv.notify_all();
    return Result<void>::Ok();
}

namespace {

std::string ToLowerDomainAscii(std::string_view input) {
    std::string out;
    out.reserve(input.size());
    for (unsigned char ch : input) {
        out.push_back((ch >= 'A' && ch <= 'Z') ? static_cast<char>(ch - 'A' + 'a') : static_cast<char>(ch));
    }
    return out;
}

bool EqualsIgnoreCaseDomainAscii(std::string_view lhs, std::string_view rhs) {
    if (lhs.size() != rhs.size()) return false;
    for (size_t i = 0; i < lhs.size(); ++i) {
        unsigned char a = static_cast<unsigned char>(lhs[i]);
        unsigned char b = static_cast<unsigned char>(rhs[i]);
        if (a >= 'A' && a <= 'Z') a = static_cast<unsigned char>(a - 'A' + 'a');
        if (b >= 'A' && b <= 'Z') b = static_cast<unsigned char>(b - 'A' + 'a');
        if (a != b) return false;
    }
    return true;
}

bool IsIpv4DomainLiteral(const std::vector<std::string_view>& labels) {
    if (labels.size() != 4) return false;
    for (std::string_view label : labels) {
        if (label.empty() || label.size() > 3) return false;
        unsigned int value = 0;
        for (char ch : label) {
            if (ch < '0' || ch > '9') return false;
            value = value * 10u + static_cast<unsigned int>(ch - '0');
        }
        if (value > 255u) return false;
    }
    return true;
}

bool IsCommonCcSecondLevelLabel(std::string_view label) {
    return label == "co" || label == "com" || label == "net" || label == "org" ||
           label == "gov" || label == "edu" || label == "ac" || label == "or" ||
           label == "ne" || label == "go" || label == "gob" || label == "nic" ||
           label == "mil";
}

bool IsRefreshableErrorCode(std::string_view code) {
    return code == "ERR_HTTP_403_EXPIRED_OR_AUTH" ||
           code == "ERR_HTTP_AUTH_CHALLENGE" ||
           code == "ERR_LINK_EXPIRED";
}

} // namespace

std::string DownloadController::ExtractRegistrableDomain(const std::string& url) {
    const auto parsed = brisk::HttpClient::ParseUrl(url);
    if (!parsed.ok() || !parsed.value.has_value() || parsed.value->host.empty()) return {};

    std::string host = ToLowerDomainAscii(parsed.value->host);
    while (!host.empty() && host.back() == '.') host.pop_back();
    if (host.empty()) return {};
    if (host.find(':') != std::string::npos) return host; // IPv6 literal

    std::vector<std::string_view> labels;
    size_t pos = 0;
    while (pos < host.size()) {
        const size_t dot = host.find('.', pos);
        if (dot == std::string::npos) {
            labels.emplace_back(host.data() + pos, host.size() - pos);
            break;
        }
        if (dot > pos) labels.emplace_back(host.data() + pos, dot - pos);
        pos = dot + 1;
    }
    if (labels.empty() || IsIpv4DomainLiteral(labels) || labels.size() <= 2) return host;

    const std::string_view tld = labels.back();
    const std::string_view sld = labels[labels.size() - 2];
    const bool keep_three = (tld.size() == 2 &&
                             std::isalpha(static_cast<unsigned char>(tld[0])) &&
                             std::isalpha(static_cast<unsigned char>(tld[1])) &&
                             IsCommonCcSecondLevelLabel(sld));
    if (keep_three) {
        const std::string_view domain = labels[labels.size() - 3];
        std::string result;
        result.reserve(domain.size() + 1 + sld.size() + 1 + tld.size());
        result.append(domain).push_back('.');
        result.append(sld).push_back('.');
        result.append(tld);
        return result;
    }
    std::string result;
    result.reserve(sld.size() + 1 + tld.size());
    result.append(sld).push_back('.');
    result.append(tld);
    return result;
}

bool DownloadController::IsExpiringSiteUrl(const std::string& url) {
    const std::string domain = ExtractRegistrableDomain(url);
    return domain == "rapidgator.net" || domain == "rg.to";
}

std::optional<TaskModel> DownloadController::TryMatchFreshLink(const TaskModel& offer) {
    const std::string offer_domain = ExtractRegistrableDomain(offer.url);
    const std::string offer_page_domain = offer.page_url.empty() ? std::string{} : ExtractRegistrableDomain(offer.page_url);
    if (offer.url.empty() || offer.file_name.empty()) return std::nullopt;

    std::string best_id;
    bool best_exact_size = false;
    int64_t best_created_at_ms = -1;
    bool has_best = false;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        for (const auto& [task_id, task] : m_tasks) {
            if (task.task_type != TaskType::kHttpFile) continue;
            if (task.state == TaskState::kCompleted || task.state == TaskState::kCanceled) continue;
            if (task.url == offer.url) continue;

            const bool eligible =
                task.waits_for_address ||
                ((task.state == TaskState::kFailed || task.state == TaskState::kPaused) &&
                 IsRefreshableErrorCode(task.error_code));
            if (!eligible) continue;

            const std::string task_url_domain = ExtractRegistrableDomain(task.url);
            const std::string task_page_domain =
                task.page_url.empty() ? std::string{} : ExtractRegistrableDomain(task.page_url);
            const bool same_site =
                (!task_url_domain.empty() && task_url_domain == offer_domain) ||
                (!task_page_domain.empty() && task_page_domain == offer_page_domain);
            if (!same_site) continue;

            if (task.file_name.empty() || !EqualsIgnoreCaseDomainAscii(task.file_name, offer.file_name)) {
                continue;
            }
            if (offer.total_bytes > 0 && task.total_bytes > 0 && offer.total_bytes != task.total_bytes) {
                continue;
            }

            const bool exact_size = (offer.total_bytes > 0 && task.total_bytes == offer.total_bytes);
            const bool is_better =
                !has_best ||
                (exact_size && !best_exact_size) ||
                (exact_size == best_exact_size && task.created_at_ms > best_created_at_ms);
            if (is_better) {
                has_best = true;
                best_id = task_id;
                best_exact_size = exact_size;
                best_created_at_ms = task.created_at_ms;
            }
        }
        if (!has_best) return std::nullopt;
        if (!offer.post_body.empty() || EqualsIgnoreCaseDomainAscii(offer.http_method, "POST")) {
            auto it = m_tasks.find(best_id);
            if (it != m_tasks.end()) {
                it->second.http_method = offer.http_method;
                it->second.post_body = offer.post_body;
                it->second.post_content_type = offer.post_content_type;
            }
        }
    }

    auto ref_res = RefreshTaskUrl(best_id, offer.url, offer.headers, offer.auth_headers);
    if (!ref_res.ok()) return std::nullopt;

    std::lock_guard<std::mutex> lock(m_mutex);
    auto it = m_tasks.find(best_id);
    if (it == m_tasks.end()) return std::nullopt;
    RADIUM_LOG_INFO("Controller", "Freshlink matched offer for '" + offer.file_name + "' -> resumed task " + best_id);
    return it->second;
}

void DownloadController::SetMaxConcurrentTasks(uint32_t max_tasks) {
    uint32_t clamped = std::clamp(max_tasks, 1u, 16u);
    m_max_concurrent.store(clamped);
    std::string serialized;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_settings.max_concurrent_tasks = clamped;
        serialized = SerializeAppSettings(m_settings);
        ProcessQueueLocked();
    }
    if (auto sres = m_store.SetSetting("app_settings", serialized); !sres.ok()) {
        RADIUM_LOG_WARN("Controller", "Failed to persist max_concurrent_tasks: " + sres.error->message);
    }
    m_cv.notify_all();
}

uint32_t DownloadController::GetMaxConcurrentTasks() const {
    return m_max_concurrent.load();
}

void DownloadController::SetGlobalSpeedLimit(uint64_t bps) {
    m_global_speed_limit_bps.store(bps);
    std::string serialized;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_settings.speed_limit_bps = bps;
        serialized = SerializeAppSettings(m_settings);
        RebalanceActivePrioritiesLocked();
    }
    if (auto sres = m_store.SetSetting("app_settings", serialized); !sres.ok()) {
        RADIUM_LOG_WARN("Controller", "Failed to persist speed_limit_bps: " + sres.error->message);
    }
}

uint64_t DownloadController::GetGlobalSpeedLimit() const {
    return m_global_speed_limit_bps.load();
}

Result<void> DownloadController::SetTaskSpeedLimit(const std::string& task_id, uint64_t bps) {
    TaskModel to_persist;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        auto it = m_tasks.find(task_id);
        if (it == m_tasks.end() || m_deleted_tasks.count(task_id)) {
            return Result<void>::Err("ERR_NOT_FOUND", "Task not found");
        }
        it->second.speed_limit_bps = bps;
        auto ait = m_active.find(task_id);
        if (ait != m_active.end() && ait->second) {
            ait->second->task_speed_limit_bps.store(bps);
        }
        m_metadata_gen.fetch_add(1, std::memory_order_release);
        to_persist = it->second;
    }
    m_store.UpsertTask(to_persist);
    return Result<void>::Ok();
}

uint64_t DownloadController::GetTaskSpeedLimit(const std::string& task_id) const {
    std::lock_guard<std::mutex> lock(m_mutex);
    auto it = m_tasks.find(task_id);
    if (it != m_tasks.end()) return it->second.speed_limit_bps;
    return 0;
}

Result<void> DownloadController::SetTaskPriority(const std::string& task_id, TaskPriority priority) {
    TaskModel to_persist;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        auto it = m_tasks.find(task_id);
        if (it == m_tasks.end() || m_deleted_tasks.count(task_id)) {
            return Result<void>::Err("ERR_NOT_FOUND", "Task not found");
        }
        it->second.priority = priority;
        auto ait = m_active.find(task_id);
        if (ait != m_active.end() && ait->second) {
            ait->second->task_priority.store(static_cast<int>(priority), std::memory_order_relaxed);
        }
        RebalanceActivePrioritiesLocked();
        m_metadata_gen.fetch_add(1, std::memory_order_release);
        to_persist = it->second;
    }
    auto persist_res = m_store.UpsertTask(to_persist);
    m_cv.notify_all();
    return persist_res;
}

TaskPriority DownloadController::GetTaskPriority(const std::string& task_id) const {
    std::lock_guard<std::mutex> lock(m_mutex);
    auto it = m_tasks.find(task_id);
    if (it != m_tasks.end()) return it->second.priority;
    return TaskPriority::kNormal;
}

Result<void> DownloadController::AddAlternateUrl(const std::string& task_id, const std::string& alt_url) {
    if (alt_url.empty()) {
        return Result<void>::Err("ERR_INVALID_URL", "Alternate URL cannot be empty");
    }
    TaskModel to_persist;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        auto it = m_tasks.find(task_id);
        if (it == m_tasks.end() || m_deleted_tasks.count(task_id)) {
            return Result<void>::Err("ERR_NOT_FOUND", "Task not found");
        }
        for (const auto& existing : it->second.alternate_urls) {
            if (existing == alt_url) return Result<void>::Ok();
        }
        it->second.alternate_urls.push_back(alt_url);
        to_persist = it->second;
    }
    m_store.UpsertTask(to_persist);
    return Result<void>::Ok();
}

std::vector<std::string> DownloadController::GetAlternateUrls(const std::string& task_id) const {
    std::lock_guard<std::mutex> lock(m_mutex);
    auto it = m_tasks.find(task_id);
    if (it != m_tasks.end()) return it->second.alternate_urls;
    return {};
}

Result<void> DownloadController::SetTaskSchedule(
    const std::string& task_id,
    const std::string& start_time_local,
    const std::string& stop_time_local) {
    if (!IsValidTimeFormat(start_time_local)) {
        return Result<void>::Err("ERR_INVALID_SCHEDULE", "Invalid start time format (expected HH:MM 00:00-23:59)");
    }
    if (!IsValidTimeFormat(stop_time_local)) {
        return Result<void>::Err("ERR_INVALID_SCHEDULE", "Invalid stop time format (expected HH:MM 00:00-23:59)");
    }
    std::unique_lock<std::mutex> lock(m_mutex);
    auto it = m_tasks.find(task_id);
    if (it == m_tasks.end() || m_deleted_tasks.count(task_id)) {
        return Result<void>::Err("ERR_NOT_FOUND", "Task not found");
    }
    const bool user_paused = it->second.pause_reason == PauseReason::kUser &&
                             it->second.state != TaskState::kCompleted &&
                             it->second.state != TaskState::kCanceled;
    const bool was_schedule_paused = it->second.state == TaskState::kPaused &&
                                     it->second.pause_reason == PauseReason::kQueueSchedule;
    it->second.scheduled = !start_time_local.empty();
    it->second.schedule_time_local = start_time_local;
    it->second.schedule_stop_time_local = stop_time_local;
    if (user_paused) {
        // User intent outranks task and queue schedules. Editing a schedule must
        // never clear an explicit pause or make the task eligible for auto-retry.
        it->second.pause_reason = PauseReason::kUser;
        if (it->second.state == TaskState::kPaused) {
            it->second.status_detail = "Paused (User)";
        }
    } else if (it->second.scheduled) {
        it->second.pause_reason = PauseReason::kQueueSchedule;
        if (it->second.state == TaskState::kQueued) {
            it->second.state = TaskState::kPaused;
            it->second.status_detail = "Scheduled (" + start_time_local + ")";
        }
    } else if (was_schedule_paused) {
        // Removing a schedule does not itself start the task. Resume remains an
        // explicit user action, matching the behavior for other paused tasks.
        it->second.pause_reason = PauseReason::kNone;
        it->second.status_detail = "Paused (Schedule Removed)";
    }
    m_metadata_gen.fetch_add(1, std::memory_order_release);
    TaskModel to_persist = it->second;
    lock.unlock();
    m_store.UpsertTask(to_persist);
    m_cv.notify_all();
    return Result<void>::Ok();
}

AppSettings DownloadController::GetSettings() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_settings;
}

Result<void> DownloadController::RememberDownloadDirectory(const std::string& directory) {
    if (directory.empty()) return Result<void>::Err("ERR_INVALID_DOWNLOAD_DIR", "Download directory cannot be empty");
    std::error_code ec;
    const auto path = std::filesystem::weakly_canonical(std::filesystem::path(directory), ec);
    if (ec || !std::filesystem::is_directory(path, ec))
        return Result<void>::Err("ERR_INVALID_DOWNLOAD_DIR", "Selected download directory is not available");
    std::string serialized;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_settings.last_download_dir = path.string();
        serialized = SerializeAppSettings(m_settings);
    }
    return m_store.SetSetting("app_settings", serialized);
}

void DownloadController::SetTaskNotificationCallback(TaskNotificationCallback callback) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_task_notification_callback = std::move(callback);
}

Result<void> DownloadController::UpdateSettings(const AppSettings& settings) {
    if (settings.proxy_mode != "direct" && settings.proxy_mode != "system" && settings.proxy_mode != "manual")
        return Result<void>::Err("ERR_SETTINGS_PROXY_MODE", "Proxy mode must be direct, system, or manual");
    if (settings.proxy_mode == "manual" && settings.proxy_server.empty())
        return Result<void>::Err("ERR_SETTINGS_PROXY_SERVER", "Manual proxy mode requires a server address");
    std::string serialized_settings;
    std::filesystem::path dir_to_create;
    bool feature_settings_changed = false;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        const bool directory_changed = settings.default_download_dir != m_settings.default_download_dir;
        feature_settings_changed =
            settings.remote_control_enabled != m_settings.remote_control_enabled ||
            settings.remote_control_allow_lan != m_settings.remote_control_allow_lan ||
            settings.remote_control_port != m_settings.remote_control_port ||
            settings.aria2_rpc_enabled != m_settings.aria2_rpc_enabled ||
            settings.aria2_rpc_port != m_settings.aria2_rpc_port ||
            settings.aria2_rpc_secret != m_settings.aria2_rpc_secret ||
            settings.cnl2_enabled != m_settings.cnl2_enabled ||
            settings.cnl2_port != m_settings.cnl2_port ||
            settings.debrid_enabled != m_settings.debrid_enabled ||
            settings.debrid_provider != m_settings.debrid_provider ||
            settings.debrid_api_key_encrypted != m_settings.debrid_api_key_encrypted;
        m_settings = settings;
        // Transparently DPAPI-protect plaintext aria2_rpc_secret at rest.
        if (!m_settings.aria2_rpc_secret.empty() &&
            m_settings.aria2_rpc_secret.rfind("dpapi:", 0) != 0) {
            auto enc = CryptoUtils::ProtectSecret(m_settings.aria2_rpc_secret);
            if (enc.ok()) {
                m_settings.aria2_rpc_secret = "dpapi:" + CryptoUtils::Base64Encode(
                    std::string_view(reinterpret_cast<const char*>(enc.value->data()), enc.value->size()));
            }
        }
        if (directory_changed) {
            const auto factory_dir = PathSanitizer::GetDefaultDownloadsDir(PathSanitizer::GetExecutableDir()).string();
            m_settings.default_download_dir_user_selected = settings.default_download_dir != factory_dir;
            m_settings.last_download_dir = settings.default_download_dir;
        }
        m_settings.max_concurrent_tasks = std::clamp(m_settings.max_concurrent_tasks, 1u, 16u);
        m_settings.default_connections_per_task = std::clamp(m_settings.default_connections_per_task, 1u, 128u);
        m_settings.stall_timeout_ms = std::clamp(m_settings.stall_timeout_ms, 500, 60000);
        m_settings.min_split_bytes = std::clamp<uint64_t>(m_settings.min_split_bytes, 65536ULL, 10485760ULL);
        m_settings.min_capture_size_bytes = std::clamp<uint64_t>(m_settings.min_capture_size_bytes, 0ULL, 10737418240ULL);
        m_settings.max_auto_retries = std::clamp<uint32_t>(m_settings.max_auto_retries, 0u, 50u);
        m_settings.retry_interval_sec = std::clamp<uint32_t>(m_settings.retry_interval_sec, 1u, 3600u);
        if (m_settings.theme != "coral_dark" && m_settings.theme != "dark" && m_settings.theme != "light" &&
            m_settings.theme != "system" && m_settings.theme != "classic_blue" && m_settings.theme != "classic" &&
            m_settings.theme != "high_contrast" && m_settings.theme != "metro" && m_settings.theme != "fluent_slate" &&
            m_settings.theme != "emerald" && m_settings.theme != "aero" && m_settings.theme != "nord" &&
            m_settings.theme != "solarized") {
            m_settings.theme = "coral_dark";
        }
        static const std::set<std::string> supported_languages{
            "en", "ja", "zh-CN", "zh-TW", "ko", "es", "fr", "vi", "pt-BR", "de-DE", "ru-RU", "it-IT",
            "nl-NL", "pl-PL", "tr-TR", "id-ID", "ar-SA", "fa-IR", "uk-UA", "cs-CZ", "ro-RO", "th-TH", "sv-SE", "el-GR"
        };
        if (!supported_languages.contains(m_settings.language)) m_settings.language = "en";
        if (!m_settings.default_download_dir.empty()) {
            m_cfg.default_download_dir = m_settings.default_download_dir;
            dir_to_create = m_cfg.default_download_dir;
        }
        m_cfg.stall_timeout_ms = m_settings.stall_timeout_ms;
        m_cfg.min_split_bytes = m_settings.min_split_bytes;
        m_max_concurrent.store(m_settings.max_concurrent_tasks);
        m_global_speed_limit_bps.store(m_settings.speed_limit_bps);
        serialized_settings = SerializeAppSettings(m_settings);
    }
    if (!dir_to_create.empty()) {
        std::error_code ec;
        std::filesystem::create_directories(dir_to_create, ec);
    }
    auto sres = m_store.SetSetting("app_settings", serialized_settings);
    if (!sres.ok()) return sres;
    if (feature_settings_changed) {
        SyncFeatureModulesFromSettings();
    }
    m_cv.notify_all();
    return Result<void>::Ok();
}

Result<AppSettings> DownloadController::RestoreDefaultSettings() {
    AppSettings defaults;
    defaults.theme = std::string(radium::config::DefaultSettingsConfig::kTheme);
    defaults.max_concurrent_tasks = radium::config::DefaultSettingsConfig::kMaxConcurrentTasks;
    defaults.speed_limit_bps = radium::config::DefaultSettingsConfig::kSpeedLimitBps;
    defaults.default_connections_per_task = radium::config::DefaultSettingsConfig::kDefaultConnectionsPerTask;
    defaults.default_download_dir = PathSanitizer::GetDefaultDownloadsDir(PathSanitizer::GetExecutableDir()).string();
    defaults.default_download_dir_user_selected = false;
    defaults.conflict_policy = ConflictPolicy::kPrompt;
    defaults.auto_start_downloads = radium::config::DefaultSettingsConfig::kAutoStartDownloads;
    defaults.stall_timeout_ms = radium::config::DefaultSettingsConfig::kStallTimeoutMs;
    defaults.min_split_bytes = radium::config::DefaultSettingsConfig::kMinSplitBytes;
    defaults.browser_capture_enabled = radium::config::DefaultSettingsConfig::kBrowserCaptureEnabled;
    defaults.min_capture_size_bytes = radium::config::DefaultSettingsConfig::kMinCaptureSizeBytes;
    defaults.close_to_tray = radium::config::DefaultSettingsConfig::kCloseToTray;
    defaults.start_minimized = radium::config::DefaultSettingsConfig::kStartMinimized;
    defaults.reduced_motion = radium::config::DefaultSettingsConfig::kReducedMotion;
    defaults.show_completion_notification = radium::config::DefaultSettingsConfig::kShowCompletionNotification;

    defaults.proxy_mode = std::string(radium::config::DefaultSettingsConfig::kProxyMode);
    defaults.proxy_server = "";
    defaults.proxy_bypass = "";
    defaults.proxy_username = "";
    defaults.proxy_password_encrypted = "";
    defaults.server_auth_username = "";
    defaults.server_auth_password_encrypted = "";
    defaults.custom_extension_categories = {};
    defaults.site_rules = {};
    defaults.max_auto_retries = radium::config::DefaultSettingsConfig::kMaxAutoRetries;
    defaults.retry_interval_sec = radium::config::DefaultSettingsConfig::kRetryIntervalSec;
    defaults.queue_completion_action = std::string(radium::config::DefaultSettingsConfig::kQueueCompletionAction);

    auto ures = UpdateSettings(defaults);
    if (!ures.ok()) return Result<AppSettings>::Err(ures.error->code, ures.error->message);
    return Result<AppSettings>::Ok(defaults);
}

bool DownloadController::AreWorkersAvailable() const {
    const int64_t now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
    const int64_t last_ms = m_workers_checked_ms.load(std::memory_order_acquire);
    if (last_ms > 0 && (now_ms - last_ms) < 10000) {
        return m_workers_available_cached.load(std::memory_order_relaxed);
    }
    std::error_code ec;
    const bool avail = std::filesystem::exists(m_cfg.nm3u8dl_binary_path, ec) &&
                       std::filesystem::exists(m_cfg.ffmpeg_binary_path, ec);
    m_workers_available_cached.store(avail, std::memory_order_relaxed);
    m_workers_checked_ms.store(now_ms, std::memory_order_release);
    return avail;
}

brisk::EngineConfig DownloadController::BuildHttpEngineConfig(
    const TaskModel& task, int stall_timeout_ms, uint64_t min_split_bytes) const {
    brisk::EngineConfig ecfg;
    ecfg.stall_timeout_ms = stall_timeout_ms;
    ecfg.min_split_bytes = min_split_bytes;
    ecfg.allow_loopback_redirect = m_cfg.allow_loopback;
    {
        std::lock_guard<std::mutex> lk(m_mutex);
        ecfg.tail_race_enabled = m_settings.tail_race_enabled;
        ecfg.single_use_url_auto_detect = m_settings.single_use_url_auto_detect;
    }

    std::string p_mode, p_serv, p_by, p_user, p_pass_enc, s_user, s_pass_enc;
    {
        std::lock_guard<std::mutex> lk(m_mutex);
        p_mode = m_settings.proxy_mode;
        p_serv = m_settings.proxy_server;
        p_by = m_settings.proxy_bypass;
        p_user = m_settings.proxy_username;
        p_pass_enc = m_settings.proxy_password_encrypted;
        s_user = m_settings.server_auth_username;
        s_pass_enc = m_settings.server_auth_password_encrypted;
        ecfg.net_opts.identity_presets = m_settings.identity_presets;
        ecfg.net_opts.enable_bot_check_fallback = m_settings.enable_bot_check_fallback;
    }

    ecfg.net_opts.http_method = task.http_method;
    ecfg.net_opts.post_body = task.post_body;
    ecfg.net_opts.post_content_type = task.post_content_type;
    ecfg.net_opts.proxy_mode = p_mode;
    ecfg.net_opts.proxy_server = p_serv;
    ecfg.net_opts.proxy_bypass = p_by;
    ecfg.net_opts.proxy_username = p_user;
    if (!p_pass_enc.empty()) {
        auto raw = detail::HexStrToBytes(p_pass_enc);
        auto unp = CryptoUtils::UnprotectSecret(raw);
        if (unp.ok()) ecfg.net_opts.proxy_password = *unp.value;
    }
    ecfg.net_opts.server_auth_username = s_user;
    if (!s_pass_enc.empty()) {
        auto raw = detail::HexStrToBytes(s_pass_enc);
        auto unp = CryptoUtils::UnprotectSecret(raw);
        if (unp.ok()) ecfg.net_opts.server_auth_password = *unp.value;
    }
    ecfg.net_opts.enable_integrated_auth = true;
    return ecfg;
}

void DownloadController::OnSystemSuspend() {
    std::vector<std::string> ids;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        for (const auto& [id, t] : m_tasks) {
            if (t.state == TaskState::kQueued || t.state == TaskState::kProbing ||
                t.state == TaskState::kDownloading || t.state == TaskState::kMuxing) {
                ids.push_back(id);
            }
        }
    }
    for (const auto& id : ids) {
        PauseTask(id);
    }
    {
        std::vector<TaskModel> batch;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            for (const auto& id : ids) {
                auto it = m_tasks.find(id);
                if (it != m_tasks.end() && it->second.state == TaskState::kPaused) {
                    it->second.pause_reason = PauseReason::kSystemSuspend;
                    it->second.status_detail = "Paused (System Suspend)";
                    batch.push_back(it->second);
                }
            }
            if (!batch.empty()) {
                m_metadata_gen.fetch_add(1, std::memory_order_release);
            }
        }
        if (!batch.empty()) {
            m_store.UpsertTasksBatch(batch);
        }
    }
}

void DownloadController::OnSystemResume() {
    std::vector<TaskModel> batch;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        for (auto& [id, t] : m_tasks) {
            // Only resume tasks that were automatically paused due to system suspend (CTRL-02)
            // User-paused tasks (pause_reason == kUser) remain strictly paused!
            if (t.state == TaskState::kPaused && t.pause_reason == PauseReason::kSystemSuspend && !t.scheduled) {
                t.state = TaskState::kQueued;
                t.pause_reason = PauseReason::kNone;
                t.status_detail = "Queued (Resumed after sleep)";
                batch.push_back(t);
            }
        }
        if (!batch.empty()) {
            m_metadata_gen.fetch_add(1, std::memory_order_release);
        }
        ProcessQueueLocked();
        m_cv.notify_all();
    }
    if (!batch.empty()) {
        m_store.UpsertTasksBatch(batch);
    }
}

std::vector<TaskModel> DownloadController::ListTasks() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    std::vector<TaskModel> out;
    out.reserve(m_tasks.size());
    for (const auto& [id, t] : m_tasks) {
        out.push_back(t);
    }
    std::sort(out.begin(), out.end(), [](const TaskModel& a, const TaskModel& b) {
        return a.created_at_ms > b.created_at_ms;
    });
    return out;
}

std::vector<TaskModel> DownloadController::ListActiveTasks() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    std::vector<TaskModel> out;
    for (const auto& [id, t] : m_tasks) {
        if (t.state == TaskState::kProbing ||
            t.state == TaskState::kDownloading ||
            t.state == TaskState::kMuxing ||
            t.state == TaskState::kVerifying ||
            t.state == TaskState::kFinalizing) {
            out.push_back(t);
        }
    }
    if (out.size() > 1) {
        std::sort(out.begin(), out.end(), [](const TaskModel& a, const TaskModel& b) {
            return a.created_at_ms > b.created_at_ms;
        });
    }
    return out;
}

std::vector<TaskSummary> DownloadController::ListTaskSummaries() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    std::vector<TaskSummary> out;
    out.reserve(m_tasks.size());
    for (const auto& [id, t] : m_tasks) {
        TaskSummary s;
        s.task_id = t.task_id;
        s.task_type = t.task_type;
        s.state = t.state;
        s.pause_reason = t.pause_reason;
        s.category = t.category;
        s.url = t.url;
        s.page_url = t.page_url;
        s.file_name = t.file_name;
        s.save_dir = t.save_dir;
        s.status_detail = t.status_detail;
        s.error_code = t.error_code;
        s.error_message = t.error_message;
        s.total_bytes = t.total_bytes;
        s.downloaded_bytes = t.downloaded_bytes;
        s.uploaded_bytes = t.uploaded_bytes;
        s.speed_bps = t.speed_bps;
        s.upload_speed_bps = t.upload_speed_bps;
        s.speed_limit_bps = t.speed_limit_bps;
        s.priority = t.priority;
        s.created_at_ms = t.created_at_ms;
        s.completed_at_ms = t.completed_at_ms;
        s.scheduled = t.scheduled;
        s.range_supported = t.range_supported;
        s.total_segments = t.total_segments;
        s.completed_segments = t.completed_segments;
        s.stream_percent = t.stream_percent;
        s.schedule_time_local = t.schedule_time_local;
        out.push_back(std::move(s));
    }
    std::sort(out.begin(), out.end(), [](const TaskSummary& a, const TaskSummary& b) {
        return a.created_at_ms > b.created_at_ms;
    });
    return out;
}

std::optional<TaskModel> DownloadController::GetTask(const std::string& task_id) const {
    std::lock_guard<std::mutex> lock(m_mutex);
    auto it = m_tasks.find(task_id);
    if (it != m_tasks.end()) return it->second;
    return std::nullopt;
}

bool DownloadController::HasActiveTasks() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    for (const auto& [id, t] : m_tasks) {
        if (t.state == TaskState::kDownloading ||
            t.state == TaskState::kProbing ||
            t.state == TaskState::kMuxing ||
            t.state == TaskState::kVerifying ||
            t.state == TaskState::kFinalizing) {
            return true;
        }
    }
    return false;
}

size_t DownloadController::GetTaskCount() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_tasks.size();
}

Result<TaskModel> DownloadController::WaitForTaskCompletion(const std::string& task_id, int timeout_ms) {
    auto last_progress = std::chrono::steady_clock::now();
    uint64_t last_bytes = 0;
    while (true) {
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            auto it = m_tasks.find(task_id);
            if (it == m_tasks.end()) {
                return Result<TaskModel>::Err("ERR_NOT_FOUND", "Task not found");
            }
            auto st = it->second.state;
            auto ait = m_active.find(task_id);
            bool worker_done = (ait == m_active.end() || ait->second->finished.load());
            if (worker_done && (st == TaskState::kCompleted || st == TaskState::kFailed ||
                                st == TaskState::kPaused || st == TaskState::kCanceled)) {
                return Result<TaskModel>::Ok(it->second);
            }
            if (it->second.downloaded_bytes > last_bytes) {
                last_bytes = it->second.downloaded_bytes;
                last_progress = std::chrono::steady_clock::now();
            }
        }
        auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - last_progress).count();
        if (timeout_ms > 0 && elapsed > timeout_ms) {
            return Result<TaskModel>::Err("ERR_TIMEOUT", "Timed out waiting for task completion");
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
}

Result<void> DownloadController::UpsertQueue(const QueueConfig& queue) {
    return m_store.UpsertQueue(queue);
}

std::vector<QueueConfig> DownloadController::ListQueues() {
    auto res = m_store.ListQueues();
    return res.ok() ? res.value.value() : std::vector<QueueConfig>{};
}

Result<void> DownloadController::MoveTaskToQueue(const std::string& task_id, const std::string& new_queue_id) {
    TaskModel to_persist;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        auto it = m_tasks.find(task_id);
        if (it == m_tasks.end()) return Result<void>::Err("ERR_NOT_FOUND", "Task not found");
        it->second.queue_id = new_queue_id;
        m_metadata_gen.fetch_add(1, std::memory_order_release);
        to_persist = it->second;
    }
    m_store.UpsertTask(to_persist);
    return Result<void>::Ok();
}

Result<std::vector<crawler::GrabbedItem>> DownloadController::CrawlSite(
    const crawler::SiteGrabberConfig& cfg,
    std::atomic<bool>& cancel_requested,
    crawler::GrabbedItemCallback on_item_found) {
    return crawler::SiteGrabber::Crawl(cfg, cancel_requested, on_item_found);
}

Result<security::ScanReport> DownloadController::ScanTaskFile(const std::string& task_id) {
    std::filesystem::path file_p;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        auto it = m_tasks.find(task_id);
        if (it == m_tasks.end()) return Result<security::ScanReport>::Err("ERR_NOT_FOUND", "Task not found");
        file_p = std::filesystem::path(it->second.save_dir) / it->second.file_name;
    }
    return security::AntivirusScanner::ScanWithDefender(file_p);
}

Result<archive::ZipArchiveSummary> DownloadController::PreviewZipArchive(const std::filesystem::path& zip_path) {
    return archive::ZipPreviewer::InspectArchive(zip_path);
}

Result<std::string> DownloadController::ExportTasksData(storage::ExportFormat format, bool include_credentials) {
    std::vector<TaskModel> task_list = ListTasks();
    return storage::TaskImportExport::ExportTasksToString(task_list, format, include_credentials);
}

Result<int> DownloadController::ImportTasksData(const std::string& data, storage::ExportFormat format) {
    Result<std::vector<TaskModel>> imported;
    if (format == storage::ExportFormat::kJson) {
        imported = storage::TaskImportExport::ImportFromJson(data);
    } else {
        imported = storage::TaskImportExport::ImportFromCsv(data);
    }
    if (!imported.ok()) return Result<int>::Err(imported.error->code, imported.error->message);

    int count = 0;
    for (auto& t : imported.value.value()) {
        auto add_res = AddTask(std::move(t), true, false);
        if (add_res.ok()) count++;
    }
    return Result<int>::Ok(count);
}

Result<std::vector<uint8_t>> DownloadController::CreateTorrent(
    const std::filesystem::path& source_path,
    const torrent::TorrentCreatorOptions& options) {
    return torrent::TorrentCreator::CreateTorrent(source_path, options);
}

Result<void> DownloadController::CreateTorrentFile(
    const std::filesystem::path& source_path,
    const std::filesystem::path& output_torrent_path,
    const torrent::TorrentCreatorOptions& options) {
    return torrent::TorrentCreator::CreateTorrentFile(source_path, output_torrent_path, options);
}

Result<void> DownloadController::AddTrackersToTask(const std::string& task_id, const std::vector<std::string>& new_trackers) {
    return torrent::TorrentEngine::AddTrackersToTask(task_id, new_trackers);
}

Result<void> DownloadController::AddWebSeedsToTask(const std::string& task_id, const std::vector<std::string>& web_seeds) {
    return torrent::TorrentEngine::AddWebSeedsToTask(task_id, web_seeds);
}

Result<torrent::TorrentSwarmDetails> DownloadController::GetTorrentSwarmDetails(const std::string& task_id) {
    return torrent::TorrentEngine::GetSwarmDetails(task_id);
}

Result<void> DownloadController::SetTorrentSequentialMode(const std::string& task_id, bool enable) {
    return torrent::TorrentEngine::SetSequentialMode(task_id, enable);
}

void DownloadController::ConfigureTorrentWatchFolder(const std::filesystem::path& watch_dir) {
    if (m_watch_folder) {
        m_watch_folder->Stop();
        m_watch_folder.reset();
    }
    if (watch_dir.empty()) return;
    m_watch_folder = std::make_unique<torrent::TorrentWatchFolder>(
        watch_dir,
        [this](const std::string& discovered_target) {
            TaskModel t;
            t.url = discovered_target;
            t.task_type = TaskType::kTorrent;
            (void)AddTask(std::move(t), true);
        });
    m_watch_folder->Start();
}

Result<int> DownloadController::ImportRssTorrentFeed(
    const std::string& xml_body,
    const std::string& filter_regex,
    bool auto_start) {
    auto items = torrent::RssTorrentFeedParser::ParseFeedXml(xml_body);
    int added = 0;
    for (const auto& item : items) {
        if (item.torrent_url.empty()) continue;
        if (!filter_regex.empty() &&
            !torrent::RssTorrentFeedParser::MatchesFilter(item.title, filter_regex, "", "")) {
            continue;
        }
        TaskModel t;
        t.url = item.torrent_url;
        t.file_name = PathSanitizer::SanitizeFileName(item.title);
        t.task_type = TaskType::kTorrent;
        if (AddTask(std::move(t), auto_start).ok()) {
            ++added;
        }
    }
    return Result<int>::Ok(added);
}

std::vector<std::string> DownloadController::BuildTrimmedStreamCommand(
    const std::string& input_url,
    const std::filesystem::path& output_path,
    double start_sec,
    double end_sec) {
    return stream::ContainerTrimmer::BuildFfmpegTrimArgs(
        input_url, PathSanitizer::PathToUtf8(output_path), start_sec, end_sec);
}

std::string DownloadController::GetPreviewUrl(const std::string& task_id) {
    std::lock_guard<std::mutex> lock(m_mutex);
    auto it = m_tasks.find(task_id);
    if (it == m_tasks.end()) return {};
    const TaskModel& t = it->second;
    if (t.url.empty() || !engine_stream::IsAllowedUpstreamScheme(t.url)) return {};
    if (!m_preview_server) {
        m_preview_server = std::make_unique<engine_stream::StreamPrefetchHttpServer>();
    }
    if (!m_preview_server->IsRunning() && !m_preview_server->Start()) {
        return {};
    }
    engine_stream::PrefetchSource src;
    src.url = t.url;
    src.headers = t.headers;
    for (const auto& [k, v] : t.auth_headers) {
        src.headers[k] = v;
    }
    if (t.total_bytes > 0) src.total_size = t.total_bytes;
    src.is_playlist = (t.task_type == TaskType::kStreamHls);
    src.local_part_path = t.part_path;
    return m_preview_server->RegisterSourceUrl(std::move(src));
}

void DownloadController::StopPreviewServer() {
    std::unique_ptr<engine_stream::StreamPrefetchHttpServer> server;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        server = std::move(m_preview_server);
    }
    if (server) {
        server->Stop();
    }
}

Result<void> DownloadController::ClearLearnedHostPolicies() {
    brisk::policy::EndpointConcurrencyLimiter::ClearGlobalPolicies();
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_store.ClearHostPolicies();
}

void DownloadController::SyncFeatureModulesFromSettings() {
    core::FeatureModuleConfig fcfg;
    std::string blocklist_path;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        fcfg = m_cfg.features;
        blocklist_path = m_settings.torrent_ip_blocklist_path;
        fcfg.enable_remote_control = fcfg.enable_remote_control || m_settings.remote_control_enabled;
        fcfg.remote_control_allow_lan = m_settings.remote_control_allow_lan;
        if (m_settings.remote_control_enabled) {
            fcfg.remote_control_port = m_settings.remote_control_port > 0
                                           ? m_settings.remote_control_port
                                           : static_cast<uint16_t>(8463);
        }
        fcfg.enable_aria2_rpc = fcfg.enable_aria2_rpc || m_settings.aria2_rpc_enabled;
        if (m_settings.aria2_rpc_enabled) {
            fcfg.aria2_rpc_port = m_settings.aria2_rpc_port > 0
                                      ? m_settings.aria2_rpc_port
                                      : static_cast<uint16_t>(6800);
            if (!m_settings.aria2_rpc_secret.empty()) {
                if (m_settings.aria2_rpc_secret.rfind("dpapi:", 0) == 0) {
                    auto raw_b64 = m_settings.aria2_rpc_secret.substr(6);
                    auto blob = CryptoUtils::Base64Decode(raw_b64);
                    if (!blob.empty()) {
                        auto dec = CryptoUtils::UnprotectSecret(blob);
                        if (dec.ok()) {
                            fcfg.aria2_rpc_secret = *dec.value;
                        }
                    }
                } else {
                    fcfg.aria2_rpc_secret = m_settings.aria2_rpc_secret;
                }
            }
        }
        fcfg.enable_cnl2 = fcfg.enable_cnl2 || m_settings.cnl2_enabled;
        if (m_settings.cnl2_enabled) {
            fcfg.cnl2_port = m_settings.cnl2_port > 0
                                 ? m_settings.cnl2_port
                                 : static_cast<uint16_t>(9666);
        }
    }

    m_remote_module = nullptr;
    m_debrid_module = nullptr;
    CancelAndJoinAllDebridJobs();
    m_features.Clear();
    m_features.Register(std::make_unique<core::SpecializedPacksFeatureModule>(fcfg.enable_specialized_packs));
    auto debrid_mod = std::make_unique<core::DebridFeatureModule>(fcfg.enable_debrid || m_settings.debrid_enabled);
    if (m_settings.debrid_enabled && !m_settings.debrid_api_key_encrypted.empty()) {
        auto blob = CryptoUtils::Base64Decode(m_settings.debrid_api_key_encrypted);
        if (!blob.empty()) {
            auto dec = CryptoUtils::UnprotectSecret(blob);
            if (dec.ok()) {
                debrid_mod->ConfigureProvider(m_settings.debrid_provider, *dec.value);
            }
        }
    }
    m_debrid_module = debrid_mod.get();
    m_features.Register(std::move(debrid_mod));
    auto rc_mod = std::make_unique<core::RemoteControlFeatureModule>(
        *this, fcfg.remote_control_port, fcfg.remote_control_token, fcfg.enable_remote_control, fcfg.remote_control_allow_lan);
    m_remote_module = rc_mod.get();
    m_features.Register(std::move(rc_mod));

    // Apply persisted BitTorrent IP blocklist (T4) and networking settings live on init and settings updates.
    {
        torrent::TorrentSessionSettings tns;
        int64_t global_ul_limit = 0;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            tns.listen_port = m_settings.torrent_listen_port;
            tns.proxy_type = m_settings.torrent_proxy_type;
            tns.proxy_hostname = m_settings.torrent_proxy_hostname;
            tns.proxy_port = m_settings.torrent_proxy_port;
            tns.proxy_username = m_settings.torrent_proxy_username;
            tns.outgoing_interface = m_settings.torrent_outgoing_interface;
            tns.anonymous_mode = m_settings.torrent_anonymous_mode;
            if (!m_settings.torrent_proxy_password_encrypted.empty()) {
                auto blob = CryptoUtils::Base64Decode(m_settings.torrent_proxy_password_encrypted);
                if (!blob.empty()) {
                    auto dec = CryptoUtils::UnprotectSecret(blob);
                    if (dec.ok()) {
                        tns.proxy_password = *dec.value;
                    }
                }
            }
            global_ul_limit = static_cast<int64_t>(m_settings.torrent_global_upload_limit_bps);
        }
        radium::torrent::TorrentEngine::SetGlobalUploadLimitBps(global_ul_limit);
        radium::torrent::TorrentEngine::ApplySessionSettings(tns);
    }
    if (!blocklist_path.empty()) {
        std::error_code bl_ec;
        if (std::filesystem::exists(blocklist_path, bl_ec) && std::filesystem::is_regular_file(blocklist_path, bl_ec)) {
            std::ifstream ifs(blocklist_path);
            if (ifs) {
                std::ostringstream oss;
                oss << ifs.rdbuf();
                radium::torrent::TorrentIpBlocklist::Global().LoadFromText(oss.str());
                radium::torrent::TorrentEngine::RefreshIpFilter();
            }
        }
    }
    m_features.Register(std::make_unique<core::Aria2RpcFeatureModule>(
        *this, fcfg.aria2_rpc_port, fcfg.aria2_rpc_secret, fcfg.enable_aria2_rpc));
    m_features.Register(std::make_unique<core::Cnl2FeatureModule>(
        *this, fcfg.cnl2_port, fcfg.enable_cnl2));
    if (auto feat_res = m_features.InitializeAll(); !feat_res.ok()) {
        RADIUM_LOG_WARN("Controller", "Feature module init warning: " + feat_res.error->message);
    }
    // Live torrent watch folder sync
    if (m_settings.torrent_watch_enabled && !m_settings.torrent_watch_dir.empty()) {
        ConfigureTorrentWatchFolder(PathSanitizer::Utf8ToPath(m_settings.torrent_watch_dir));
    } else if (m_watch_folder) {
        m_watch_folder->Stop();
        m_watch_folder.reset();
    }
}

Result<std::string> DownloadController::GenerateRemotePairingCode() {
    if (!m_remote_module || !m_remote_module->IsRunning()) {
        return Result<std::string>::Err(
            "ERR_REMOTE_NOT_RUNNING",
            "Remote Control server is not running. Enable it in Settings first.");
    }
    const std::string code = m_remote_module->GeneratePairingCode();
    if (code.empty()) {
        return Result<std::string>::Err(
            "ERR_REMOTE_PAIR_FAILED",
            "Could not generate pairing code on the running Remote Control server.");
    }
    return Result<std::string>::Ok(code);
}

bool DownloadController::IsRemoteControlRunning() const noexcept {
    return m_remote_module && m_remote_module->IsRunning();
}

Result<void> DownloadController::PersistPairedDevice(
    const std::string& name,
    const std::string& raw_token,
    int64_t paired_at_epoch_s) {
    if (raw_token.empty()) return Result<void>::Err("ERR_INVALID", "Empty pairing token");
    auto enc = CryptoUtils::ProtectSecret(raw_token);
    if (!enc.ok()) {
        return Result<void>::Err("ERR_DPAPI_PROTECT", "Failed to DPAPI-protect paired device token");
    }
    SqliteStore::PairedDeviceRow row;
    row.device_id = CryptoUtils::ComputeBufferSha256Hex(raw_token);
    row.name = name.empty() ? "Paired Device" : name;
    row.token_dpapi = "dpapi:" + CryptoUtils::Base64Encode(
        std::string_view(reinterpret_cast<const char*>(enc.value->data()), enc.value->size()));
    row.paired_at_epoch_s = paired_at_epoch_s;
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_store.UpsertPairedDevice(row);
}

std::vector<DownloadController::PersistedPairedDevice> DownloadController::LoadPersistedPairedDevices() const {
    std::vector<PersistedPairedDevice> out;
    std::lock_guard<std::mutex> lock(m_mutex);
    auto rows = const_cast<SqliteStore&>(m_store).LoadPairedDevices();
    if (!rows.ok()) return out;
    for (const auto& r : *rows.value) {
        if (r.token_dpapi.rfind("dpapi:", 0) != 0) continue;
        auto blob = CryptoUtils::Base64Decode(r.token_dpapi.substr(6));
        if (blob.empty()) continue;
        auto dec = CryptoUtils::UnprotectSecret(blob);
        if (!dec.ok() || dec.value->empty()) continue;
        out.push_back(PersistedPairedDevice{*dec.value, r.name, r.paired_at_epoch_s});
    }
    return out;
}

Result<void> DownloadController::DeletePairedDeviceById(const std::string& device_id) {
    if (m_remote_module) {
        (void)m_remote_module->RevokeDeviceById(device_id, /*persist=*/false);
    }
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_store.DeletePairedDevice(device_id);
}

bool DownloadController::ValidateRemoteToken(const std::string& token) const {
    return m_remote_module && m_remote_module->ValidateToken(token);
}

Result<std::string> DownloadController::TestDebridConnection() {
    if (!m_debrid_module || !m_settings.debrid_enabled) {
        return Result<std::string>::Err("ERR_DEBRID_DISABLED", "Enable Debrid in Settings first.");
    }
    std::atomic<bool> cancel_flag{false};
    auto res = m_debrid_module->VerifyAccount(cancel_flag);
    if (!res.ok()) {
        return Result<std::string>::Err(
            res.error ? res.error->code : "ERR_DEBRID_VERIFY",
            res.error ? res.error->message : "Debrid verification failed");
    }
    {
        std::lock_guard<std::mutex> lk(m_mutex);
        m_last_debrid_status = *res.value;
    }
    (void)m_store.SetSetting("debrid_account_status", res.value->ToJson());
    return Result<std::string>::Ok(res.value->FormatSummary());
}

std::optional<core::DebridAccountStatus> DownloadController::GetLastDebridAccountStatus() const {
    std::lock_guard<std::mutex> lk(m_mutex);
    return m_last_debrid_status;
}

Result<void> DownloadController::RetryDebridResolution(const std::string& task_id) {
    std::string raw_url;
    std::string prov;
    {
        std::lock_guard<std::mutex> lk(m_mutex);
        if (!m_debrid_module || !m_settings.debrid_enabled) {
            return Result<void>::Err("ERR_DEBRID_DISABLED", "Debrid is disabled.");
        }
        auto it = m_tasks.find(task_id);
        if (it == m_tasks.end()) {
            return Result<void>::Err("ERR_NOT_FOUND", "Task not found.");
        }
        raw_url = it->second.page_url.empty() ? it->second.url : it->second.page_url;
        if (!m_debrid_module->CanHandleUrl(raw_url)) {
            return Result<void>::Err("ERR_DEBRID_UNSUPPORTED", "Task URL is not a supported Debrid hoster or magnet.");
        }
        prov = m_debrid_module->ProviderDisplayName();
        it->second.state = TaskState::kProbing;
        it->second.error_code.clear();
        it->second.error_message.clear();
        it->second.status_detail = "Resolving via " + prov + "...";
        it->second.updated_at_ms = NowEpochMs();
        (void)m_store.UpsertTask(it->second);
        m_metadata_gen.fetch_add(1, std::memory_order_acq_rel);
    }
    StartDebridResolveJob(task_id, raw_url, raw_url.rfind("magnet:?", 0) == 0, /*auto_start=*/true, prov);
    return Result<void>::Ok();
}

std::optional<std::string> DownloadController::FindWaitingTaskForClipboardUrl(
    std::string_view clipboard_url) const {
    std::lock_guard<std::mutex> lk(m_mutex);
    if (!m_settings.clipboard_watch_relink) return std::nullopt;
    for (const auto& [id, t] : m_tasks) {
        if (!t.waits_for_address) continue;
        if (brisk::relink::ClipboardUrlMatchesWaitingTask(clipboard_url, t.url, t.file_name)) {
            return id;
        }
    }
    return std::nullopt;
}

brisk::relink::IdentityCheckResult DownloadController::VerifyRelinkIdentity(
    const std::string& task_id,
    const brisk::relink::ResourceIdentity& candidate) const {
    std::lock_guard<std::mutex> lk(m_mutex);
    auto it = m_tasks.find(task_id);
    if (it == m_tasks.end()) {
        return brisk::relink::IdentityCheckResult{
            brisk::relink::IdentityVerdict::kInsufficientMetadata, false, "Task not found."};
    }
    brisk::relink::ResourceIdentity orig;
    orig.total_bytes = it->second.total_bytes;
    orig.etag = it->second.etag;
    orig.last_modified = it->second.last_modified;
    if (!it->second.part_path.empty()) {
        orig.sample_range_sha256 = brisk::relink::ComputeSampledRangeHashes(
            std::filesystem::path(it->second.part_path), 4096);
    } else if (!it->second.save_dir.empty() && !it->second.file_name.empty()) {
        orig.sample_range_sha256 = brisk::relink::ComputeSampledRangeHashes(
            std::filesystem::path(it->second.save_dir) / (it->second.file_name + "." + it->second.task_id + ".part"), 4096);
    }
    return brisk::relink::CheckRelinkIdentity(orig, candidate);
}

Result<bool> DownloadController::TryAutoRefreshExpiredUrl(
    const std::string& task_id,
    std::string_view origin_html_override,
    const std::optional<brisk::relink::ResourceIdentity>& candidate_identity_override) {
    TaskModel task;
    std::map<std::string, std::string> req_headers;
    uint32_t attempt = 0;
    const int64_t now_ms = NowEpochMs();
    {
        std::lock_guard<std::mutex> lk(m_mutex);
        if (!m_settings.auto_refresh_origin_url) {
            return Result<bool>::Ok(false);
        }
        auto it = m_tasks.find(task_id);
        if (it == m_tasks.end()) {
            return Result<bool>::Err("ERR_NOT_FOUND", "Task not found.");
        }
        task = it->second;
        if (!task.waits_for_address || task.page_url.empty()) {
            return Result<bool>::Ok(false);
        }
        if (task.page_url.rfind("http://", 0) != 0 && task.page_url.rfind("https://", 0) != 0) {
            it->second.status_detail = "Waiting for new address (invalid origin page URL)";
            return Result<bool>::Ok(false);
        }
        attempt = m_auto_refresh_attempts[task_id];
        if (attempt >= 3) {
            it->second.status_detail = "Waiting for new address (auto-refresh limit reached)";
            return Result<bool>::Ok(false);
        }
        const int64_t backoff_ms = 3000LL << attempt; // 3s, 6s, 12s
        if (auto lit = m_auto_refresh_last_ms.find(task_id);
            lit != m_auto_refresh_last_ms.end() && (now_ms - lit->second) < backoff_ms) {
            return Result<bool>::Ok(false);
        }
        m_auto_refresh_last_ms[task_id] = now_ms;
        m_auto_refresh_attempts[task_id] = attempt + 1;
        for (const auto& [k, v] : task.headers) req_headers[k] = v;
        for (const auto& [k, v] : task.auth_headers) req_headers[k] = v;
    }

    auto set_wait_reason = [&](const std::string& reason) {
        std::lock_guard<std::mutex> lk(m_mutex);
        if (auto it = m_tasks.find(task_id); it != m_tasks.end()) {
            it->second.waits_for_address = true;
            it->second.status_detail = "Waiting for new address (" + reason + ")";
            it->second.updated_at_ms = NowEpochMs();
            (void)m_store.UpsertTask(it->second);
            m_metadata_gen.fetch_add(1, std::memory_order_acq_rel);
        }
    };

    std::string html;
    if (!origin_html_override.empty()) {
        html.assign(origin_html_override);
    } else {
        std::atomic<bool> cancel_flag{false};
        constexpr size_t kMaxOriginBytes = 512 * 1024;
        auto get_res = brisk::HttpClient::PerformGet(
            task.page_url, req_headers, std::nullopt, std::nullopt,
            8000, m_cfg.allow_loopback, cancel_flag,
            [](const brisk::HttpResponseMeta& meta) {
                return meta.status_code >= 200 && meta.status_code < 400;
            },
            [&](const uint8_t* data, size_t len) {
                if (html.size() >= kMaxOriginBytes) return false;
                const size_t take = std::min(len, kMaxOriginBytes - html.size());
                html.append(reinterpret_cast<const char*>(data), take);
                return html.size() < kMaxOriginBytes;
            });
        if (!get_res.ok() || html.empty()) {
            set_wait_reason("origin page fetch failed");
            return Result<bool>::Ok(false);
        }
    }

    // Extract candidate href/src/content URLs from origin HTML matching filename or same registrable domain.
    std::string candidate_url;
    const std::string orig_domain = ExtractRegistrableDomain(task.url);
    const std::string target_fname = task.file_name;
    auto is_http_char = [](unsigned char c) {
        return std::isalnum(c) || c == ':' || c == '/' || c == '.' || c == '-' ||
               c == '_' || c == '?' || c == '=' || c == '&' || c == '%' || c == '+' || c == '~';
    };
    size_t scan = 0;
    while (scan < html.size()) {
        const size_t p_https = html.find("https://", scan);
        const size_t p_http = html.find("http://", scan);
        size_t pos = std::min(p_https, p_http);
        if (pos == std::string::npos) break;
        size_t end = pos;
        while (end < html.size() && is_http_char(static_cast<unsigned char>(html[end]))) {
            ++end;
        }
        std::string found = html.substr(pos, end - pos);
        // Basic HTML entity unescape for &amp;
        size_t amp = 0;
        while ((amp = found.find("&amp;", amp)) != std::string::npos) {
            found.replace(amp, 5, "&");
            amp += 1;
        }
        scan = end;
        if (found == task.url || found == task.page_url) continue;
        const bool fname_match = !target_fname.empty() && found.find(target_fname) != std::string::npos;
        const bool domain_match = !orig_domain.empty() && ExtractRegistrableDomain(found) == orig_domain;
        if (fname_match && (domain_match || found.find("token") != std::string::npos || found.find("sig") != std::string::npos)) {
            candidate_url = std::move(found);
            break;
        }
        if (candidate_url.empty() && fname_match) {
            candidate_url = found;
        }
    }

    if (candidate_url.empty()) {
        set_wait_reason("no fresh download URL found on origin page");
        return Result<bool>::Ok(false);
    }

    brisk::relink::ResourceIdentity cand_id;
    if (candidate_identity_override.has_value()) {
        cand_id = *candidate_identity_override;
    } else if (!(m_settings.single_use_url_auto_detect && brisk::IsLikelySingleUseSignedUrl(candidate_url))) {
        auto probe = brisk::HttpClient::ProbeResource(
            candidate_url, task.headers, task.auth_headers, {}, m_cfg.allow_loopback, 6000);
        if (!probe.ok() || !probe.value) {
            set_wait_reason("candidate URL probe failed");
            return Result<bool>::Ok(false);
        }
        cand_id.total_bytes = probe.value->content_length;
        cand_id.etag = probe.value->etag;
        cand_id.last_modified = probe.value->last_modified;
    } else {
        // Never fabricate candidate identity from the task itself; single-use URLs cannot be
        // pre-verified via HEAD without burning the token, so wait for explicit user relink.
        set_wait_reason("single-use URL cannot be pre-verified without burning link; please confirm relink manually");
        return Result<bool>::Ok(false);
    }

    auto verdict = VerifyRelinkIdentity(task_id, cand_id);
    if (!verdict.safe_to_resume) {
        set_wait_reason("identity mismatch: " + verdict.reason);
        return Result<bool>::Ok(false);
    }

    auto ref = RefreshTaskUrl(task_id, candidate_url, task.headers, task.auth_headers);
    if (!ref.ok()) {
        set_wait_reason("relink failed: " + (ref.error ? ref.error->message : "unknown"));
        return Result<bool>::Ok(false);
    }
    return Result<bool>::Ok(true);
}

Result<size_t> DownloadController::VerifyAndRepairTask(
    const std::string& task_id,
    const std::vector<std::pair<uint64_t, uint64_t>>& damaged_ranges) {
    TaskModel t;
    {
        std::lock_guard<std::mutex> lk(m_mutex);
        auto it = m_tasks.find(task_id);
        if (it == m_tasks.end()) {
            return Result<size_t>::Err("ERR_NOT_FOUND", "Task not found");
        }
        t = it->second;
    }
    if (t.url.empty() || t.total_bytes == 0) {
        return Result<size_t>::Err("ERR_REPAIR_INVALID", "Task lacks URL or known total size for range repair");
    }
    const std::filesystem::path target = std::filesystem::path(t.save_dir) / t.file_name;
    if (!std::filesystem::exists(target)) {
        return Result<size_t>::Err("ERR_REPAIR_MISSING_FILE", "Target file does not exist on disk");
    }
    brisk::EngineConfig ecfg = BuildHttpEngineConfig(t, m_cfg.stall_timeout_ms, m_cfg.min_split_bytes);
    brisk::HttpDownloadEngine engine(ecfg);
    return engine.RepairDamagedZipRanges(t.url, target, t.total_bytes, damaged_ranges);
}

Result<size_t> DownloadController::AutoVerifyAndRepairTask(
    const std::string& task_id,
    const std::vector<std::string>& expected_block_sha256s,
    uint64_t block_size,
    std::atomic<bool>& cancel_flag,
    uint64_t& bytes_repaired_out) {
    bytes_repaired_out = 0;
    TaskModel t;
    {
        std::lock_guard<std::mutex> lk(m_mutex);
        auto it = m_tasks.find(task_id);
        if (it == m_tasks.end()) {
            return Result<size_t>::Err("ERR_NOT_FOUND", "Task not found");
        }
        t = it->second;
        it->second.status_detail = "Verifying & repairing damaged ranges...";
        m_metadata_gen.fetch_add(1, std::memory_order_acq_rel);
    }
    if (t.url.empty() || t.total_bytes == 0) {
        return Result<size_t>::Err("ERR_REPAIR_INVALID", "Task lacks URL or total size");
    }
    const std::filesystem::path target = std::filesystem::path(t.save_dir) / t.file_name;
    brisk::EngineConfig ecfg = BuildHttpEngineConfig(t, m_cfg.stall_timeout_ms, m_cfg.min_split_bytes);
    brisk::HttpDownloadEngine engine(ecfg);
    auto res = engine.VerifyAndAutoRepairByBlockHashes(
        t.url, target, t.total_bytes, expected_block_sha256s, block_size, cancel_flag, bytes_repaired_out);
    {
        std::lock_guard<std::mutex> lk(m_mutex);
        if (auto it = m_tasks.find(task_id); it != m_tasks.end()) {
            if (res.ok() && res.value) {
                it->second.status_detail = (*res.value == 0)
                    ? "Verified OK (0 damaged blocks)"
                    : ("Repaired " + std::to_string(*res.value) + " block(s), " +
                       std::to_string(bytes_repaired_out) + " bytes");
            } else {
                it->second.status_detail = "Verify/repair failed: " + (res.error ? res.error->message : "unknown");
            }
            it->second.updated_at_ms = NowEpochMs();
            (void)m_store.UpsertTask(it->second);
            m_metadata_gen.fetch_add(1, std::memory_order_acq_rel);
        }
    }
    return res;
}

void DownloadController::SetDebridMockResolver(
    std::function<Result<std::string>(const std::string&, std::atomic<bool>&)> fn) {
    if (m_debrid_module) {
        m_debrid_module->SetMockResolver(std::move(fn));
    }
}

void DownloadController::SetDebridMockAccountVerifier(
    std::function<Result<core::DebridAccountStatus>(std::atomic<bool>&)> fn) {
    if (m_debrid_module) {
        m_debrid_module->SetMockAccountVerifier(std::move(fn));
    }
}

void DownloadController::ReapCompletedDebridJobs() {
    std::vector<DebridResolveJob> finished;
    {
        std::lock_guard<std::mutex> lk(m_mutex);
        for (auto it = m_debrid_jobs.begin(); it != m_debrid_jobs.end(); ) {
            if (it->done && it->done->load(std::memory_order_acquire)) {
                finished.push_back(std::move(*it));
                it = m_debrid_jobs.erase(it);
            } else {
                ++it;
            }
        }
    }
    for (auto& j : finished) {
        if (j.thread.joinable()) j.thread.join();
    }
}

void DownloadController::StartDebridResolveJob(
    std::string task_id,
    std::string raw_url,
    bool is_magnet,
    bool auto_start,
    std::string prov) {
    ReapCompletedDebridJobs();
    auto state_ptr = m_debrid_module ? m_debrid_module->SharedState() : nullptr;
    auto cancel_ptr = std::make_shared<std::atomic<bool>>(false);
    auto done_ptr = std::make_shared<std::atomic<bool>>(false);
    std::lock_guard<std::mutex> lk(m_mutex);
    DebridResolveJob job;
    job.task_id = task_id;
    job.cancel_flag = cancel_ptr;
    job.done = done_ptr;
    job.thread = std::thread([this, state_ptr, cancel_ptr, done_ptr, task_id, raw_url, is_magnet, auto_start, prov]() {
        const auto t_start = std::chrono::steady_clock::now();
        Result<std::string> resolved = core::DebridFeatureModule::ResolveWithState(
            state_ptr, raw_url, is_magnet, *cancel_ptr);
        const auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - t_start).count();
        {
            std::lock_guard<std::mutex> lk2(m_mutex);
            if (!m_stopping && !m_deleted_tasks.count(task_id) && !cancel_ptr->load()) {
                auto it = m_tasks.find(task_id);
                if (it != m_tasks.end() && it->second.state == TaskState::kProbing) {
                    TaskModel& t = it->second;
                    if (resolved.ok() && resolved.value && !resolved.value->empty()) {
                        t.page_url = raw_url;
                        t.url = *resolved.value;
                        t.task_type = TaskType::kHttpFile;
                        t.state = auto_start ? TaskState::kQueued : TaskState::kPaused;
                        t.status_detail = "Resolved via " + prov + " (" + std::to_string(elapsed_ms) + " ms)";
                        t.error_code.clear();
                        t.error_message.clear();
                    } else {
                        t.state = TaskState::kFailed;
                        t.error_code = resolved.error ? resolved.error->code : "ERR_DEBRID_RESOLVE";
                        t.error_message = resolved.error ? resolved.error->message : "Debrid resolution failed";
                        t.status_detail = prov + " failed (" + std::to_string(elapsed_ms) + " ms): " + t.error_message;
                    }
                    t.updated_at_ms = NowEpochMs();
                    (void)m_store.UpsertTask(t);
                    m_metadata_gen.fetch_add(1, std::memory_order_acq_rel);
                }
            }
        }
        done_ptr->store(true, std::memory_order_release);
        m_cv.notify_all();
    });
    m_debrid_jobs.push_back(std::move(job));
}

void DownloadController::CancelPendingDebridLocked(const std::string& task_id) {
    for (auto& j : m_debrid_jobs) {
        if (j.task_id == task_id && j.cancel_flag) {
            j.cancel_flag->store(true, std::memory_order_release);
        }
    }
}

void DownloadController::CancelAndJoinAllDebridJobs() {
    std::vector<DebridResolveJob> jobs;
    {
        std::lock_guard<std::mutex> lk(m_mutex);
        for (auto& j : m_debrid_jobs) {
            if (j.cancel_flag) j.cancel_flag->store(true, std::memory_order_release);
        }
        jobs = std::move(m_debrid_jobs);
        m_debrid_jobs.clear();
    }
    for (auto& j : jobs) {
        if (j.thread.joinable()) j.thread.join();
    }
}

std::vector<brisk::grabber::GrabbedLink> DownloadController::ClassifyUrlsForGrabber(
    const std::string& text,
    size_t max_links) {
    return brisk::grabber::ExtractAndClassifyLinks(text, max_links);
}

} // namespace radium
