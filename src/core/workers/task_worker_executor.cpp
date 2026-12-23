// SPDX-License-Identifier: Apache-2.0
#include "core/download_controller.hpp"
#include "core/detail/controller_helpers.hpp"
#include "brisk_engine/http_client.hpp"
#include "engine_stream/video_extractor.hpp"
#include "engine_stream/youtube_stream_prewarmer.hpp"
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

using namespace radium::detail;

void DownloadController::RunTaskWorker(std::string task_id, std::shared_ptr<ActiveTaskControl> ctrl) {
    TaskModel local_task;
    int stall_timeout_ms = radium::config::NetworkPoliciesConfig::kStallTimeoutMs;
    uint64_t min_split_bytes = radium::config::NetworkPoliciesConfig::kMinSplitBytes;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        auto it = m_tasks.find(task_id);
        if (it == m_tasks.end() || m_deleted_tasks.count(task_id)) {
            ctrl->finished.store(true);
            return;
        }
        local_task = it->second;
        stall_timeout_ms = m_cfg.stall_timeout_ms;
        min_split_bytes = m_cfg.min_split_bytes;
    }

    std::string task_type_str = TaskTypeToString(local_task.task_type);
    bool is_youtube_task = IsYouTubeOrSiteVideoTask(local_task);
    if (is_youtube_task) {
        task_type_str = "YOUTUBE_EXTRACTION";
    }

    RADIUM_LOG_INFO("Controller", "Dispatching task=" + task_id + " type=" + task_type_str +
                     " correlation_id=" + local_task.correlation_id + " url=" + local_task.url);

    if (!diagnostics::StartupDiagnosticRecorder::Instance().HasSession(task_id) &&
        (local_task.correlation_id.empty() || !diagnostics::StartupDiagnosticRecorder::Instance().HasSession(local_task.correlation_id))) {
        diagnostics::StartupDiagnosticRecorder::Instance().StartSession(
            task_id,
            local_task.correlation_id,
            local_task.page_url,
            local_task.url,
            local_task.file_name,
            task_type_str,
            local_task.stream_options.video_filter,
            local_task.total_bytes,
            0);
    }

    diagnostics::StartupDiagnosticRecorder::Instance().RecordEvent(
        task_id, "Scheduler dispatches task", "Worker thread executing for " + task_type_str);

    try {
        if (!PreflightConflictCheck(local_task, is_youtube_task)) {
            switch (local_task.task_type) {
                case TaskType::kMega:
                    ExecuteMegaTask(task_id, local_task, ctrl);
                    break;
                case TaskType::kFtp:
                    ExecuteFtpTask(task_id, local_task, ctrl);
                    break;
                case TaskType::kTorrent:
                    ExecuteTorrentTask(task_id, local_task, ctrl);
                    break;
                case TaskType::kRtsp:
                    ExecuteRtspTask(task_id, local_task, ctrl);
                    break;
                case TaskType::kHttpFile:
                    ExecuteHttpTask(task_id, local_task, ctrl, stall_timeout_ms, min_split_bytes);
                    break;
                default:
                    ExecuteStreamOrYouTubeTask(task_id, local_task, task_type_str, ctrl);
                    break;
            }
        }
    } catch (const std::exception& ex) {
        RADIUM_LOG_ERROR("Controller", "Unhandled exception in worker for task=" + task_id + ": " + ex.what());
        local_task.state = TaskState::kFailed;
        local_task.error_code = "ERR_WORKER_EXCEPTION";
        local_task.error_message = ex.what();
        local_task.status_detail = std::string("Failed: ") + ex.what();
    } catch (...) {
        RADIUM_LOG_ERROR("Controller", "Unknown unhandled exception in worker for task=" + task_id);
        local_task.state = TaskState::kFailed;
        local_task.error_code = "ERR_WORKER_EXCEPTION";
        local_task.error_message = "Unexpected worker error";
        local_task.status_detail = "Failed: Unexpected worker error";
    }

    FinalizeTaskOutcome(task_id, local_task, ctrl);
}

bool DownloadController::PreflightConflictCheck(TaskModel& local_task, bool is_youtube_task) {
    bool preflight_conflict = false;
    if (local_task.task_type != TaskType::kTorrent &&
        (local_task.conflict_policy == ConflictPolicy::kPrompt || local_task.conflict_policy == ConflictPolicy::kFailIfExists)) {
        std::string cand_name = local_task.file_name;
        if (cand_name.empty()) {
            cand_name = is_youtube_task ? "youtube_video.mp4" : PathSanitizer::ExtractFromUrl(local_task.url);
        }
        auto destination = PathSanitizer::ResolveSafeOutputPath(
            local_task.save_dir, cand_name, local_task.conflict_policy);
        if (!destination.ok() && destination.error->code == "ERR_FILE_EXISTS") {
            preflight_conflict = true;
            local_task.file_name = cand_name;
            local_task.error_code = local_task.conflict_policy == ConflictPolicy::kPrompt ? "ERR_FILE_EXISTS" : std::string{};
            local_task.error_message = local_task.conflict_policy == ConflictPolicy::kPrompt
                ? "Destination file already exists: " + PathSanitizer::PathToUtf8(PathSanitizer::Utf8ToPath(local_task.save_dir) / PathSanitizer::Utf8ToPath(cand_name))
                : std::string{};
            local_task.state = local_task.conflict_policy == ConflictPolicy::kPrompt ? TaskState::kFailed : TaskState::kCanceled;
            local_task.status_detail = local_task.conflict_policy == ConflictPolicy::kPrompt
                ? "Waiting for a file conflict choice"
                : "Canceled because the destination file already exists";
#ifdef _WIN32
            HWND hwnd_main = FindWindowW(L"Radium_MainWindowClass", nullptr);
            if (hwnd_main) PostMessageW(hwnd_main, WM_APP + 106 /* WM_RADIUM_SHOW_CONFLICT */, 0, 0);
#endif
        }
    }
    return preflight_conflict;
}

void DownloadController::ExecuteMegaTask(
    const std::string& task_id,
    TaskModel& local_task,
    const std::shared_ptr<ActiveTaskControl>& ctrl) {
    {
        std::filesystem::path save_dir_p = PathSanitizer::Utf8ToPath(local_task.save_dir);
        std::filesystem::path part_p = local_task.part_path.empty()
            ? (save_dir_p / (local_task.file_name + "." + local_task.task_id + ".part"))
            : PathSanitizer::Utf8ToPath(local_task.part_path);
        local_task.part_path = PathSanitizer::PathToUtf8(part_p);
        local_task.state = TaskState::kDownloading;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            auto it = m_tasks.find(task_id);
            if (it != m_tasks.end()) {
                it->second.part_path = local_task.part_path;
                it->second.state = TaskState::kDownloading;
                it->second.status_detail = "Connecting to MEGA...";
                m_metadata_gen.fetch_add(1, std::memory_order_release);
            }
        }

        mega::MegaDownloadEngine mega_engine;
        mega::MegaTransferOptions mega_opts;
        mega_opts.max_connections = std::clamp<uint32_t>(local_task.max_connections, 1u, 8u);
        auto pw_it = local_task.auth_headers.find("X-Mega-Password");
        if (pw_it != local_task.auth_headers.end()) {
            mega_opts.password = pw_it->second;
        }
        auto parsed_mega = mega::MegaUrlParser::ParseUrl(local_task.url);
        std::string url_handle = parsed_mega.ok() ? parsed_mega.value->handle : "";
        std::string url_child = parsed_mega.ok() ? parsed_mega.value->child_handle : "";
        auto is_placeholder_mega_name = [&](const std::string& n) {
            return n.empty() ||
                   n == "download" ||
                   n.rfind("download.", 0) == 0 ||
                   n.rfind("download (", 0) == 0 ||
                   n.rfind("mega_", 0) == 0 ||
                   (!url_handle.empty() && n == url_handle) ||
                   (!url_child.empty() && n == url_child);
        };
        const bool allow_name_update = !local_task.user_edited_filename || is_placeholder_mega_name(local_task.file_name);
        if (!is_placeholder_mega_name(local_task.file_name)) {
            mega_opts.target_file_name = local_task.file_name;
        }

        std::string override_name = allow_name_update ? "" : local_task.file_name;
        auto dl_res = mega_engine.Download(
            local_task.url,
            save_dir_p,
            override_name,
            part_p,
            mega_opts,
            ctrl->pause_requested,
            ctrl->cancel_requested,
            &ctrl->task_speed_limit_bps,
            [&](const mega::MegaProgress& mp) {
                if (ctrl->cancel_requested.load() || ctrl->pause_requested.load()) return;
                local_task.downloaded_bytes = mp.downloaded_bytes;
                local_task.total_bytes = mp.total_bytes;
                local_task.speed_bps = mp.speed_bps;
                std::string display_name = !mp.root_name.empty()
                    ? mp.root_name
                    : (mp.total_files <= 1 ? mp.current_file : "");
                if (allow_name_update && !display_name.empty()) {
                    local_task.file_name = display_name;
                }
                local_task.status_detail = mp.status_detail;
                {
                    std::lock_guard<std::mutex> lock(m_mutex);
                    auto it = m_tasks.find(task_id);
                    if (it != m_tasks.end() && !m_deleted_tasks.count(task_id)) {
                        if (it->second.state == TaskState::kCanceled || it->second.state == TaskState::kPaused ||
                            it->second.state == TaskState::kCompleted || it->second.state == TaskState::kFailed) return;
                        const bool changed = (it->second.state != TaskState::kDownloading) ||
                                             (allow_name_update && !display_name.empty() && it->second.file_name != display_name);
                        it->second.state = TaskState::kDownloading;
                        it->second.downloaded_bytes = mp.downloaded_bytes;
                        it->second.total_bytes = mp.total_bytes;
                        it->second.speed_bps = mp.speed_bps;
                        if (allow_name_update && !display_name.empty()) {
                            it->second.file_name = display_name;
                        }
                        it->second.status_detail = mp.status_detail;
                        m_dirty_progress_ids.insert(task_id);
                        m_progress_gen.fetch_add(1, std::memory_order_release);
                        if (changed) m_metadata_gen.fetch_add(1, std::memory_order_release);
                    }
                }
            });

        if (dl_res.ok()) {
            const auto& outcome = *dl_res.value;
            if (allow_name_update && !outcome.final_name.empty()) {
                local_task.file_name = outcome.final_name;
            }
            if (outcome.saved_files.size() == 1 && outcome.saved_files[0] == part_p) {
                auto commit_res = PathSanitizer::CommitPartFile(
                    part_p,
                    local_task.save_dir,
                    local_task.file_name,
                    local_task.conflict_policy);
                if (commit_res.ok()) {
                    local_task.file_name = PathSanitizer::PathToUtf8(commit_res.value->filename());
                    local_task.part_path.clear();
                    local_task.state = TaskState::kCompleted;
                    local_task.downloaded_bytes = outcome.total_downloaded_bytes;
                    local_task.total_bytes = outcome.total_downloaded_bytes;
                    local_task.completed_at_ms = NowEpochMs();
                    local_task.status_detail = "Completed (MEGA)";
                } else {
                    local_task.state = TaskState::kFailed;
                    local_task.error_code = commit_res.error->code;
                    local_task.error_message = commit_res.error->message;
                    local_task.status_detail = "Failed to commit: " + commit_res.error->message;
                }
            } else {
                // Multi-file MEGA folder download already committed files into save_dir/<folder_name>
                local_task.part_path.clear();
                local_task.state = TaskState::kCompleted;
                local_task.downloaded_bytes = outcome.total_downloaded_bytes;
                local_task.total_bytes = outcome.total_downloaded_bytes;
                local_task.completed_at_ms = NowEpochMs();
                local_task.status_detail = "Completed (MEGA Folder)";
            }
        } else {
            if (ctrl->cancel_requested.load() || dl_res.error->code == "ERR_MEGA_CANCELED") {
                local_task.state = TaskState::kCanceled;
                local_task.status_detail = "Canceled";
            } else if (ctrl->pause_requested.load() || dl_res.error->code == "ERR_MEGA_PAUSED") {
                local_task.state = TaskState::kPaused;
                local_task.status_detail = "Paused";
            } else {
                local_task.state = TaskState::kFailed;
                local_task.error_code = dl_res.error->code;
                local_task.error_message = dl_res.error->message;
                local_task.status_detail = "Failed: " + dl_res.error->message;
            }
        }
    }
}

void DownloadController::ExecuteFtpTask(
    const std::string& task_id,
    TaskModel& local_task,
    const std::shared_ptr<ActiveTaskControl>& ctrl) {
    {
        auto ftp_url_res = ftp::FtpUrl::Parse(local_task.url);
        if (ftp_url_res.ok()) {
            std::filesystem::path part_p = std::filesystem::path(local_task.save_dir) / (local_task.file_name + "." + local_task.task_id + ".part");
            local_task.part_path = part_p.string();
            local_task.state = TaskState::kDownloading;
            {
                std::lock_guard<std::mutex> lock(m_mutex);
                auto it = m_tasks.find(task_id);
                if (it != m_tasks.end()) {
                    it->second.part_path = part_p.string();
                }
            }

            auto dl_res = ftp::FtpClient::DownloadFile(
                ftp_url_res.value.value(),
                part_p,
                local_task.downloaded_bytes,
                ctrl->pause_requested,
                ctrl->cancel_requested,
                ctrl->task_speed_limit_bps,
                [&](const ftp::FtpProgress& fp) {
                    if (ctrl->cancel_requested.load() || ctrl->pause_requested.load()) return;
                    local_task.downloaded_bytes = fp.downloaded_bytes;
                    local_task.total_bytes = fp.total_bytes;
                    local_task.speed_bps = fp.speed_bps;
                    {
                        std::lock_guard<std::mutex> lock(m_mutex);
                        auto it = m_tasks.find(task_id);
                        if (it != m_tasks.end() && !m_deleted_tasks.count(task_id)) {
                            if (it->second.state == TaskState::kCanceled || it->second.state == TaskState::kPaused ||
                                ((it->second.state == TaskState::kCompleted || it->second.state == TaskState::kFailed) &&
                                 fp.state != TaskState::kCompleted && fp.state != TaskState::kFailed)) return;
                            const bool state_changed = (it->second.state != fp.state);
                            it->second.state = fp.state;
                            it->second.downloaded_bytes = fp.downloaded_bytes;
                            it->second.total_bytes = fp.total_bytes;
                            it->second.speed_bps = fp.speed_bps;
                            it->second.status_detail = fp.status_detail;
                            m_dirty_progress_ids.insert(task_id);
                            m_progress_gen.fetch_add(1, std::memory_order_release);
                            if (state_changed) m_metadata_gen.fetch_add(1, std::memory_order_release);
                        }
                    }
                },
                m_global_limiter,
                &m_global_speed_limit_bps,
                10000,
                m_cfg.allow_loopback);

            if (dl_res.ok()) {
                uint64_t final_size = dl_res.value.value();
                bool checksum_ok = true;
                if (local_task.total_bytes > 0 && final_size != local_task.total_bytes) {
                    checksum_ok = false;
                    local_task.state = TaskState::kFailed;
                    local_task.error_code = "ERR_FTP_SIZE_MISMATCH";
                    local_task.error_message = "Downloaded FTP size (" + std::to_string(final_size) +
                        ") did not match expected size (" + std::to_string(local_task.total_bytes) + ")";
                    local_task.status_detail = "Failed: Size mismatch";
                } else if (!local_task.expected_sha256.empty()) {
                    auto calc_sha = CryptoUtils::ComputeFileSha256Hex(part_p);
                    auto to_low = [](std::string s) {
                        for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                        return s;
                    };
                    if (!calc_sha.ok() || to_low(calc_sha.value.value()) != to_low(local_task.expected_sha256)) {
                        checksum_ok = false;
                        local_task.state = TaskState::kFailed;
                        local_task.error_code = "ERR_CHECKSUM_MISMATCH";
                        local_task.error_message = "Downloaded FTP file SHA-256 did not match expected checksum";
                        local_task.status_detail = "Failed: SHA-256 mismatch";
                    }
                } else if (!local_task.expected_md5.empty()) {
                    auto calc_md5 = CryptoUtils::ComputeFileMd5Hex(part_p);
                    auto to_low = [](std::string s) {
                        for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                        return s;
                    };
                    if (!calc_md5.ok() || to_low(calc_md5.value.value()) != to_low(local_task.expected_md5)) {
                        checksum_ok = false;
                        local_task.state = TaskState::kFailed;
                        local_task.error_code = "ERR_CHECKSUM_MISMATCH";
                        local_task.error_message = "Downloaded FTP file MD5 did not match expected checksum";
                        local_task.status_detail = "Failed: MD5 mismatch";
                    }
                }
                if (checksum_ok) {
                    auto commit_res = PathSanitizer::CommitPartFile(
                        part_p,
                        local_task.save_dir,
                        local_task.file_name,
                        local_task.conflict_policy);
                    if (commit_res.ok()) {
                        local_task.file_name = PathSanitizer::PathToUtf8(commit_res.value->filename());
                        local_task.part_path.clear();
                        local_task.state = TaskState::kCompleted;
                        local_task.downloaded_bytes = final_size;
                        local_task.total_bytes = final_size;
                        local_task.completed_at_ms = NowEpochMs();
                        local_task.status_detail = "Completed (FTP)";
                    } else {
                        local_task.state = TaskState::kFailed;
                        local_task.error_code = commit_res.error->code;
                        local_task.error_message = commit_res.error->message;
                        local_task.status_detail = "Failed to commit: " + commit_res.error->message;
                    }
                }
            } else {
                if (ctrl->cancel_requested.load()) {
                    local_task.state = TaskState::kCanceled;
                    local_task.status_detail = "Canceled";
                } else if (ctrl->pause_requested.load()) {
                    local_task.state = TaskState::kPaused;
                    local_task.status_detail = "Paused";
                } else {
                    local_task.state = TaskState::kFailed;
                    local_task.error_code = dl_res.error->code;
                    local_task.error_message = dl_res.error->message;
                    local_task.status_detail = "Failed: " + dl_res.error->message;
                }
            }
        } else {
            local_task.state = TaskState::kFailed;
            local_task.error_code = ftp_url_res.error->code;
            local_task.error_message = ftp_url_res.error->message;
            local_task.status_detail = "Failed: " + ftp_url_res.error->message;
        }
    }
}

void DownloadController::ExecuteTorrentTask(
    const std::string& task_id,
    TaskModel& local_task,
    const std::shared_ptr<ActiveTaskControl>& ctrl) {
    {
        torrent::TorrentInfo tinfo;
        Result<torrent::TorrentInfo> parse_res = Result<torrent::TorrentInfo>::Err("ERR_TORRENT_MALFORMED", "Torrent metainfo was not parsed");
        bool used_cached_metainfo = false;
        if (local_task.url.find("magnet:?") == 0) {
            std::error_code ec_meta;
            if (!local_task.part_path.empty() && std::filesystem::exists(local_task.part_path, ec_meta)) {
                auto cached_res = torrent::TorrentParser::ParseTorrentFile(local_task.part_path);
                if (cached_res.ok()) {
                    parse_res = std::move(cached_res);
                    used_cached_metainfo = true;
                }
            }
            if (!used_cached_metainfo) {
                if (local_task.part_path.empty()) {
                    local_task.part_path = (m_cfg.temp_root_dir / "torrents" / local_task.task_id / "metainfo.torrent").string();
                }
                parse_res = torrent::TorrentParser::ParseMagnetUri(local_task.url);
            }
        } else {
            parse_res = torrent::TorrentParser::ParseTorrentFile(local_task.url);
        }
        if (!parse_res.ok()) {
            local_task.state = TaskState::kFailed;
            local_task.error_code = parse_res.error->code;
            local_task.error_message = parse_res.error->message;
            local_task.status_detail = "Failed: " + parse_res.error->message;
            RADIUM_LOG_ERROR("Controller", "Torrent task " + task_id + " parse failed [" + local_task.error_code + "]: " + local_task.error_message);
        } else {
            tinfo = parse_res.value.value();
            if (!local_task.torrent_file_paths.empty() && tinfo.files.size() == local_task.torrent_file_paths.size()) {
                for (size_t i = 0; i < tinfo.files.size() && i < local_task.torrent_file_selection.size(); ++i) {
                    if (tinfo.files[i].relative_path.generic_string() == local_task.torrent_file_paths[i]) {
                        tinfo.files[i].selected = local_task.torrent_file_selection[i] != 0;
                        if (i < local_task.torrent_file_priorities.size()) {
                            tinfo.files[i].priority = local_task.torrent_file_priorities[i];
                        }
                    }
                }
            }
        }
        torrent::TorrentMetadataSelectionCallback metadata_selection;
        if (!used_cached_metainfo) {
            std::lock_guard<std::mutex> lock(m_mutex);
            metadata_selection = m_cfg.torrent_metadata_selection_callback;
        }
        auto last_torrent_db_sync = std::chrono::steady_clock::now();
        auto tor_dl = parse_res.ok() ? torrent::TorrentEngine::ExecuteTorrentDownload(
            local_task,
            tinfo,
            ctrl->pause_requested,
            ctrl->cancel_requested,
            ctrl->task_speed_limit_bps,
            [&](const torrent::TorrentProgress& tp) {
                if (ctrl->cancel_requested.load() || ctrl->pause_requested.load()) return;
                std::optional<TaskModel> persist_snapshot;
                {
                    std::lock_guard<std::mutex> lock(m_mutex);
                    auto it = m_tasks.find(task_id);
                    if (it != m_tasks.end() && !m_deleted_tasks.count(task_id)) {
                        if (it->second.state == TaskState::kCanceled || it->second.state == TaskState::kPaused) return;
                        if ((it->second.state == TaskState::kCompleted || it->second.state == TaskState::kFailed) &&
                            tp.state != TaskState::kCompleted && tp.state != TaskState::kFailed) {
                            RADIUM_LOG_WARN("Controller", "Ignoring stale torrent progress task=" + task_id +
                                             " phase=" + TaskStateToString(tp.state) + " after terminal state=" + TaskStateToString(it->second.state));
                            return;
                        }
                        const bool state_changed = (it->second.state != tp.state);
                        it->second.state = tp.state;
                        // received_bytes includes partial, not-yet-hash-verified
                        // torrent blocks for live UI progress. ExecuteTorrentDownload
                        // keeps local_task.downloaded_bytes verified-only, so these
                        // transient bytes are never committed as resumable progress.
                        it->second.downloaded_bytes = std::max(tp.downloaded_bytes, tp.received_bytes);
                        it->second.total_bytes = tp.total_bytes;
                        it->second.speed_bps = tp.speed_bps;
                        it->second.uploaded_bytes = tp.uploaded_bytes;
                        it->second.upload_speed_bps = tp.upload_speed_bps;
                        it->second.completed_segments = tp.completed_pieces;
                        it->second.total_segments = tp.total_pieces;
                        it->second.status_detail = tp.status_detail;
                        m_dirty_progress_ids.insert(task_id);
                        m_progress_gen.fetch_add(1, std::memory_order_release);
                        if (state_changed) m_metadata_gen.fetch_add(1, std::memory_order_release);
                        if (!local_task.part_path.empty()) {
                            it->second.part_path = local_task.part_path;
                        }
                        if (!tp.torrent_file_paths.empty()) {
                            it->second.torrent_file_paths = tp.torrent_file_paths;
                            it->second.torrent_file_selection = tp.torrent_file_selection;
                        }
                        if (!tp.fastresume_bitfield.empty()) {
                            it->second.torrent_fastresume_bitfield = tp.fastresume_bitfield;
                            it->second.torrent_fastresume_filesize = tp.fastresume_filesize;
                            it->second.torrent_fastresume_mtime = tp.fastresume_mtime;
                            auto now = std::chrono::steady_clock::now();
                            if (now - last_torrent_db_sync >= std::chrono::seconds(2)) {
                                last_torrent_db_sync = now;
                                persist_snapshot = it->second;
                                persist_snapshot->downloaded_bytes = tp.downloaded_bytes;
                            }
                        }
                        local_task.uploaded_bytes = tp.uploaded_bytes;
                    }
                }
                if (persist_snapshot.has_value() && !ctrl->cancel_requested.load() && !ctrl->pause_requested.load()) {
                    m_store.UpsertTask(*persist_snapshot);
                }
            },
            m_global_limiter,
            &m_global_speed_limit_bps,
            std::clamp<uint32_t>(m_settings.torrent_max_peers, 8u, 1000u),
            (m_settings.torrent_max_seed_ratio_x100 > 0 || m_settings.torrent_max_seed_minutes > 0),
            static_cast<double>(m_settings.torrent_max_seed_ratio_x100) / 100.0,
            m_settings.torrent_max_seed_minutes * 60u,
            std::move(metadata_selection),
            local_task.torrent_sequential || m_settings.torrent_sequential_default,
            &ctrl->task_priority,
            &ctrl->priority_speed_limit_bps,
            0,
            local_task.torrent_skip_hash_check,
            local_task.torrent_first_last_priority,
            local_task.torrent_content_layout) : Result<void>::Err(local_task.error_code, local_task.error_message);
        if (!tor_dl.ok() && parse_res.ok()) {
            if (ctrl->cancel_requested.load()) {
                local_task.state = TaskState::kCanceled;
                local_task.pause_reason = PauseReason::kNone;
                local_task.status_detail = "Canceled";
            } else if (ctrl->pause_requested.load() || tor_dl.error->code == "ERR_TORRENT_SELECTION_CANCELED") {
                local_task.state = TaskState::kPaused;
                local_task.pause_reason = PauseReason::kUser;
                local_task.status_detail = "Paused";
            } else {
                local_task.state = TaskState::kFailed;
                local_task.error_code = tor_dl.error->code;
                local_task.error_message = tor_dl.error->message;
                local_task.status_detail = "Failed: " + tor_dl.error->message;
            }
        }
    }
}

void DownloadController::ExecuteRtspTask(
    const std::string& task_id,
    TaskModel& local_task,
    const std::shared_ptr<ActiveTaskControl>& ctrl) {
    {
        stream::RtspMmsAdapter rtsp_ad(m_cfg.ffmpeg_binary_path, m_cfg.allow_loopback);
        auto rtsp_res = rtsp_ad.ExecuteStreamCapture(
            local_task,
            ctrl->pause_requested,
            ctrl->cancel_requested,
            [&](const stream::RtspProgress& rp) {
                if (ctrl->cancel_requested.load() || ctrl->pause_requested.load()) return;
                std::lock_guard<std::mutex> lock(m_mutex);
                auto it = m_tasks.find(task_id);
                if (it != m_tasks.end() && !m_deleted_tasks.count(task_id)) {
                    if (it->second.state == TaskState::kCanceled || it->second.state == TaskState::kPaused) return;
                    if ((it->second.state == TaskState::kCompleted || it->second.state == TaskState::kFailed) &&
                        rp.state != TaskState::kCompleted && rp.state != TaskState::kFailed) {
                        return;
                    }
                    const bool state_changed = (it->second.state != rp.state);
                    it->second.state = rp.state;
                    it->second.downloaded_bytes = rp.downloaded_bytes;
                    it->second.speed_bps = rp.speed_bps;
                    it->second.status_detail = rp.status_detail;
                    m_dirty_progress_ids.insert(task_id);
                    m_progress_gen.fetch_add(1, std::memory_order_release);
                    if (state_changed) {
                        m_metadata_gen.fetch_add(1, std::memory_order_release);
                    }
                }
            });
        if (!rtsp_res.ok()) {
            if (ctrl->cancel_requested.load()) {
                local_task.state = TaskState::kCanceled;
                local_task.status_detail = "Canceled";
            } else if (ctrl->pause_requested.load()) {
                local_task.state = TaskState::kPaused;
                local_task.status_detail = "Paused";
            } else {
                local_task.state = TaskState::kFailed;
                local_task.error_code = rtsp_res.error->code;
                local_task.error_message = rtsp_res.error->message;
                local_task.status_detail = "Failed: " + rtsp_res.error->message;
            }
        }
    }
}

void DownloadController::ExecuteHttpTask(
    const std::string& task_id,
    TaskModel& local_task,
    const std::shared_ptr<ActiveTaskControl>& ctrl,
    int stall_timeout_ms,
    uint64_t min_split_bytes) {
    {
        if (local_task.url.rfind("blob:", 0) == 0 && !local_task.part_path.empty()) {
            auto ingest_res = IngestCompletedTask(local_task, PathSanitizer::Utf8ToPath(local_task.part_path));
            if (ingest_res.ok()) {
                local_task = *ingest_res.value;
            } else {
                local_task.state = TaskState::kFailed;
                local_task.error_code = ingest_res.error->code;
                local_task.error_message = ingest_res.error->message;
                local_task.status_detail = (ingest_res.error->code == "ERR_FILE_EXISTS")
                    ? "Waiting for a file conflict choice"
                    : ("Failed: " + ingest_res.error->message);
                if (ingest_res.error->code == "ERR_FILE_EXISTS") {
#ifdef _WIN32
                    HWND hwnd_main = FindWindowW(L"Radium_MainWindowClass", nullptr);
                    if (hwnd_main) PostMessageW(hwnd_main, WM_APP + 106 /* WM_RADIUM_SHOW_CONFLICT */, 0, 0);
#endif
                }
            }
        } else {
        brisk::EngineConfig ecfg = BuildHttpEngineConfig(local_task, stall_timeout_ms, min_split_bytes);

        std::vector<std::string> urls_to_try;
        urls_to_try.push_back(local_task.url);
        for (const auto& alt : local_task.alternate_urls) {
            if (!alt.empty() && alt != local_task.url) {
                urls_to_try.push_back(alt);
            }
        }

        Result<std::filesystem::path> res = Result<std::filesystem::path>::Err("ERR_NOT_ATTEMPTED", "Transfer not attempted");
        size_t start_idx = (local_task.current_url_index < urls_to_try.size()) ? local_task.current_url_index : 0;

        for (size_t uidx = start_idx; uidx < urls_to_try.size(); ++uidx) {
            if (ctrl->cancel_requested.load() || ctrl->pause_requested.load()) break;

            const std::string& candidate_url = urls_to_try[uidx];
            if (uidx != start_idx) {
                RADIUM_LOG_INFO("Controller", "Attempting alternate mirror (" + std::to_string(uidx) + "): " + candidate_url);
                // Strip auth_headers when probing/failing over to an alternate mirror origin.
                const std::map<std::string, std::string> empty_auth;
                auto probe_res = brisk::HttpClient::ProbeResource(
                    candidate_url, local_task.headers, empty_auth, ecfg.net_opts, m_cfg.allow_loopback);
                if (probe_res.ok()) {
                    const uint64_t mirror_total = probe_res.value->has_range_total
                        ? probe_res.value->range_total
                        : (probe_res.value->has_content_length ? probe_res.value->content_length : 0);
                    if (local_task.total_bytes > 0 && mirror_total > 0 && mirror_total != local_task.total_bytes) {
                        RADIUM_LOG_WARN("Controller", "Mirror size mismatch (" +
                                         std::to_string(mirror_total) + " vs " +
                                         std::to_string(local_task.total_bytes) + "). Skipping mirror: " + candidate_url);
                        continue;
                    }
                } else {
                    RADIUM_LOG_WARN("Controller", "Mirror probe failed: " + candidate_url + " (" + probe_res.error->message + ")");
                    continue;
                }
                local_task.auth_headers.clear();
                local_task.url = candidate_url;
                local_task.current_url_index = static_cast<uint32_t>(uidx);
                std::optional<TaskModel> mirror_save;
                {
                    std::lock_guard<std::mutex> lock(m_mutex);
                    auto it = m_tasks.find(task_id);
                    if (it != m_tasks.end()) {
                        it->second.url = candidate_url;
                        it->second.current_url_index = static_cast<uint32_t>(uidx);
                        mirror_save = it->second;
                        m_metadata_gen.fetch_add(1, std::memory_order_release);
                    }
                }
                if (mirror_save.has_value()) {
                    m_store.UpsertTask(*mirror_save);
                }
            }

            brisk::HttpDownloadEngine engine(ecfg);
            res = engine.ExecuteDownload(
                local_task,
                ctrl->pause_requested,
                ctrl->cancel_requested,
                ctrl->task_speed_limit_bps,
                [&](const brisk::EngineProgress& ep) {
                    if (ctrl->cancel_requested.load() || ctrl->pause_requested.load()) return;
                    {
                        std::lock_guard<std::mutex> lock(m_mutex);
                        auto it = m_tasks.find(task_id);
                        if (it != m_tasks.end() && !m_deleted_tasks.count(task_id)) {
                            auto& t = it->second;
                            if (t.state == TaskState::kCanceled || t.state == TaskState::kPaused ||
                                ((t.state == TaskState::kCompleted || t.state == TaskState::kFailed) &&
                                 ep.state != TaskState::kCompleted && ep.state != TaskState::kFailed)) return;
                            const bool state_changed = (t.state != ep.state) || (t.file_name != ep.resolved_filename && !ep.resolved_filename.empty());
                            t.state = ep.state;
                            t.downloaded_bytes = ep.downloaded_bytes;
                            t.total_bytes = ep.total_bytes;
                            t.speed_bps = ep.speed_bps;
                            t.range_supported = ep.range_supported;
                            if (!ep.status_detail.empty()) {
                                t.status_detail = ep.status_detail;
                            } else if (!local_task.status_detail.empty()) {
                                t.status_detail = local_task.status_detail;
                            }
                            if (!ep.resolved_filename.empty()) t.file_name = ep.resolved_filename;
                            if (!ep.part_path.empty()) t.part_path = ep.part_path;
                            if (!ep.etag.empty()) t.etag = ep.etag;
                            if (!ep.last_modified.empty()) t.last_modified = ep.last_modified;
                            t.segments = !ep.durable_segments.empty() ? ep.durable_segments : ep.segments;
                            m_dirty_progress_ids.insert(task_id);
                            m_progress_gen.fetch_add(1, std::memory_order_release);
                            if (state_changed) {
                                m_metadata_gen.fetch_add(1, std::memory_order_release);
                            }
                        }
                    }
                    diagnostics::StartupDiagnosticRecorder::Instance().UpdateProgress(
                        task_id, ep.downloaded_bytes, ep.total_bytes);
                },
                m_global_limiter,
                &m_global_speed_limit_bps,
                nullptr,
                &ctrl->task_priority,
                &ctrl->priority_speed_limit_bps);

            if (res.ok() || ctrl->cancel_requested.load() || ctrl->pause_requested.load()) {
                break;
            }
        }
        if (!res.ok()) {
            if (ctrl->cancel_requested.load()) {
                local_task.state = TaskState::kCanceled;
                local_task.status_detail = "Canceled";
            } else if (ctrl->pause_requested.load()) {
                local_task.state = TaskState::kPaused;
                local_task.status_detail = "Paused";
            } else if (res.error->code == "ERR_STREAM_MANIFEST_NOT_VIDEO") {
                const bool is_dash_manifest = (res.error->message.find("<MPD>") != std::string::npos);
                RADIUM_LOG_WARN("Controller", "HTTP task " + task_id +
                                " returned a streaming manifest; auto-retrying as " +
                                (is_dash_manifest ? "STREAM_DASH" : "STREAM_HLS") + " (URL: " + local_task.url + ")");
                std::error_code rm_ec;
                if (!local_task.part_path.empty()) {
                    std::filesystem::remove(local_task.part_path, rm_ec);
                    local_task.part_path.clear();
                }
                local_task.task_type = is_dash_manifest ? TaskType::kStreamDash : TaskType::kStreamHls;
                local_task.category = "Video";
                local_task.downloaded_bytes = 0;
                local_task.total_bytes = 0;
                local_task.error_code.clear();
                local_task.error_message.clear();
                local_task.status_detail = is_dash_manifest ? "Switching to DASH stream..." : "Switching to HLS stream...";
                ExecuteStreamOrYouTubeTask(task_id, local_task, is_dash_manifest ? "STREAM_DASH" : "STREAM_HLS", ctrl);
            } else {
                local_task.state = TaskState::kFailed;
                local_task.error_code = res.error->code;
                local_task.error_message = res.error->message;
                local_task.status_detail = "Failed: " + res.error->message;
                RADIUM_LOG_ERROR("Controller", "HTTP task " + task_id + " FAILED [" + local_task.error_code + "]: " + local_task.error_message + " (URL: " + local_task.url + ")");
            }
        }
        }
    }
}

void DownloadController::ExecuteStreamOrYouTubeTask(
    const std::string& task_id,
    TaskModel& local_task,
    const std::string& task_type_str,
    const std::shared_ptr<ActiveTaskControl>& ctrl) {
    {
        stream::StreamAdapterConfig scfg{
            m_cfg.nm3u8dl_binary_path,
            m_cfg.ffmpeg_binary_path,
            m_cfg.temp_root_dir,
            m_cfg.allow_loopback
        };
        scfg.sponsorblock_mode = m_settings.sponsorblock_mode;
        stream::Nm3u8dlReAdapter adapter(std::move(scfg));
        Result<std::filesystem::path> res;
        bool is_yt = (task_type_str == "YOUTUBE_EXTRACTION" ||
                      local_task.url.find("googlevideo.com") != std::string::npos ||
                      local_task.url.find("youtube.com/watch") != std::string::npos ||
                      local_task.url.find("youtu.be/") != std::string::npos ||
                      local_task.url.find("youtube.com/shorts/") != std::string::npos ||
                      local_task.stream_options.cached_manifest_body.find("\"radiumType\":\"YOUTUBE_STREAM\"") != std::string::npos || local_task.stream_options.cached_manifest_body.find("\"fluxType\":\"YOUTUBE_STREAM\"") != std::string::npos ||
                      local_task.stream_options.cached_manifest_body.find("\"fluxType\": \"YOUTUBE_STREAM\"") != std::string::npos);
        auto progress_cb = [&](const stream::StreamProgress& sp) {
            if (ctrl->cancel_requested.load() || ctrl->pause_requested.load()) return;
            std::lock_guard<std::mutex> lock(m_mutex);
            auto it = m_tasks.find(task_id);
            if (it != m_tasks.end() && !m_deleted_tasks.count(task_id)) {
                if (it->second.state == TaskState::kCanceled || it->second.state == TaskState::kPaused) return;
                if ((it->second.state == TaskState::kCompleted || it->second.state == TaskState::kFailed) &&
                    sp.phase != TaskState::kCompleted && sp.phase != TaskState::kFailed) {
                    RADIUM_LOG_WARN("Controller", "Ignoring stale stream progress task=" + task_id +
                                     " phase=" + TaskStateToString(sp.phase) + " after terminal state=" + TaskStateToString(it->second.state));
                    return;
                }
                auto& t = it->second;
                const bool state_changed = (t.state != sp.phase);
                t.state = sp.phase;
                t.downloaded_bytes = sp.downloaded_bytes;
                t.total_bytes = sp.total_bytes;
                t.speed_bps = sp.speed_bps;
                t.stream_percent = sp.percent;
                t.completed_segments = sp.completed_segments;
                t.total_segments = sp.total_segments;
                t.status_detail = sp.status_line;
                m_dirty_progress_ids.insert(task_id);
                m_progress_gen.fetch_add(1, std::memory_order_release);
                if (state_changed) m_metadata_gen.fetch_add(1, std::memory_order_release);
            }
            diagnostics::StartupDiagnosticRecorder::Instance().UpdateProgress(
                task_id, sp.downloaded_bytes, sp.total_bytes);
        };

        if (is_yt) {
            res = adapter.ExecuteYouTubeExtraction(
                local_task,
                ctrl->pause_requested,
                ctrl->cancel_requested,
                ctrl->task_speed_limit_bps.load(),
                progress_cb);
        } else {
            res = adapter.ExecuteStreamDownload(
                local_task,
                ctrl->pause_requested,
                ctrl->cancel_requested,
                ctrl->task_speed_limit_bps.load(),
                progress_cb);
        }
        if (!res.ok()) {
            if (ctrl->cancel_requested.load()) {
                local_task.state = TaskState::kCanceled;
                local_task.status_detail = "Canceled";
            } else if (ctrl->pause_requested.load()) {
                local_task.state = TaskState::kPaused;
                local_task.status_detail = "Paused";
            } else {
                local_task.state = TaskState::kFailed;
                local_task.error_code = res.error->code;
                local_task.error_message = res.error->message;
                local_task.status_detail = "Failed: " + res.error->message;
                RADIUM_LOG_ERROR("Controller", "Stream task " + task_id + " FAILED [" + local_task.error_code + "]: " + local_task.error_message + " (URL: " + local_task.url + ")");
            }
        }
    }
}

void DownloadController::FinalizeTaskOutcome(
    const std::string& task_id,
    TaskModel& local_task,
    const std::shared_ptr<ActiveTaskControl>& ctrl) {
    local_task.speed_bps = 0;
    local_task.updated_at_ms = NowEpochMs();

    if (ctrl->cancel_requested.load()) {
        local_task.state = TaskState::kCanceled;
        local_task.status_detail = "Canceled";
    } else if (ctrl->pause_requested.load() && local_task.state != TaskState::kCompleted && local_task.state != TaskState::kFailed) {
        local_task.state = TaskState::kPaused;
        local_task.status_detail = "Paused";
    }

    if (local_task.state == TaskState::kCompleted) {
        FinalizeAndScanCompletedTask(task_id, local_task);
    }

    // BUG-007 Fix: Granular merge under m_mutex without resurrecting deleted tasks
    bool should_persist = false;
    TaskModel to_save;
    TaskNotificationCallback callback;
    bool notify = false;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (!m_deleted_tasks.count(task_id)) {
            auto it = m_tasks.find(task_id);
            if (it != m_tasks.end()) {
                auto& t = it->second;
                // Terminal state protection: Never overwrite a user-canceled task with completed
                if (t.state == TaskState::kCanceled && local_task.state == TaskState::kCompleted) {
                    local_task.state = TaskState::kCanceled;
                    local_task.status_detail = "Canceled";
                }
                if (t.state == TaskState::kPaused && ctrl->pause_requested.load() &&
                    local_task.state != TaskState::kCanceled) {
                    local_task.state = TaskState::kPaused;
                    local_task.status_detail = "Paused";
                }
                // BUG-001 Fix: If the task has already been transitioned to kQueued (e.g. by ResumeTask or RefreshTaskUrl),
                // do NOT clobber it back to kPaused from this unwinding worker thread!
                if (t.state == TaskState::kQueued && local_task.state == TaskState::kPaused) {
                    // Retain kQueued so the scheduler can launch a new worker
                } else {
                    t.state = local_task.state;
                }
                t.file_name = local_task.file_name;
                t.category = local_task.category;
                t.part_path = local_task.part_path;
                t.total_bytes = local_task.total_bytes;
                t.downloaded_bytes = local_task.downloaded_bytes;
                t.speed_bps = 0;
                t.upload_speed_bps = 0;
                t.uploaded_bytes = local_task.uploaded_bytes;
                t.stream_percent = local_task.stream_percent;
                t.completed_segments = local_task.completed_segments;
                t.total_segments = local_task.total_segments;
                t.range_supported = local_task.range_supported;
                t.status_detail = local_task.status_detail;
                t.etag = local_task.etag;
                t.last_modified = local_task.last_modified;
                t.segments = local_task.segments;
                if (!local_task.torrent_file_paths.empty()) {
                    t.torrent_file_paths = local_task.torrent_file_paths;
                    t.torrent_file_selection = local_task.torrent_file_selection;
                }
                if (!local_task.torrent_fastresume_bitfield.empty()) {
                    t.torrent_fastresume_bitfield = local_task.torrent_fastresume_bitfield;
                    t.torrent_fastresume_filesize = local_task.torrent_fastresume_filesize;
                    t.torrent_fastresume_mtime = local_task.torrent_fastresume_mtime;
                }
                t.error_code = local_task.error_code;
                t.error_message = local_task.error_message;
                if (t.state == TaskState::kFailed &&
                    (t.error_code == "ERR_HTTP_403_EXPIRED_OR_AUTH" ||
                     t.error_code == "ERR_HTTP_AUTH_CHALLENGE" ||
                     t.error_code == "ERR_LINK_EXPIRED" ||
                     t.error_code == "ERR_HTTP_410_GONE" ||
                     (t.error_code == "ERR_HTTP_404_NOT_FOUND" && IsExpiringSiteUrl(t.url)))) {
                    t.waits_for_address = true;
                }
                t.updated_at_ms = local_task.updated_at_ms;
                t.completed_at_ms = local_task.completed_at_ms;
                if (t.state == TaskState::kCompleted || t.state == TaskState::kCanceled) {
                    t.auth_headers.clear();
                }

                const bool retry_pending = t.state == TaskState::kFailed &&
                    t.retry_count < m_settings.max_auto_retries &&
                    IsTransientRetryableError(t.error_code);
                if (t.state == TaskState::kFailed && !retry_pending &&
                    m_settings.show_completion_notification && !t.failure_notification_sent) {
                    // Persist failure_notification_sent before submitting the notification
                    // to guarantee at-most-once delivery across crashes and restarts.
                    t.failure_notification_sent = true;
                    m_notified_task_ids.insert(task_id);
                    callback = m_task_notification_callback;
                    notify = static_cast<bool>(callback);
                } else if (t.state == TaskState::kCompleted &&
                           m_settings.show_completion_notification &&
                           m_notified_task_ids.insert(task_id).second) {
                    callback = m_task_notification_callback;
                    notify = static_cast<bool>(callback);
                }

                to_save = t;
                m_dirty_progress_ids.erase(task_id);
                m_metadata_gen.fetch_add(1, std::memory_order_release);
                should_persist = true;
            }
        }
        // Promote queued work immediately whenever a task leaves an active state.
        ProcessQueueLocked();
    }
    if (should_persist) {
        // Automatic mid-download expired stream relink via YouTubeStreamPrewarmer
        bool auto_relinked = false;
        if (to_save.state == TaskState::kFailed && to_save.waits_for_address &&
            !to_save.page_url.empty() && to_save.retry_count < 2 &&
            (to_save.page_url.find("youtube.com") != std::string::npos ||
             to_save.page_url.find("youtu.be") != std::string::npos)) {
            auto& prewarmer = stream::YouTubeStreamPrewarmer::Instance();
            prewarmer.Invalidate(to_save.page_url);
            prewarmer.PrewarmAsync("", to_save.page_url);
            std::string fresh_v, fresh_a, fresh_res;
            std::map<std::string, std::string> fresh_headers;
            if (prewarmer.ResolveSync(
                    "", to_save.page_url, to_save.stream_options.video_filter,
                    fresh_v, fresh_a, fresh_res, nullptr, &fresh_headers, nullptr,
                    std::chrono::milliseconds(5000)) &&
                !fresh_v.empty() && fresh_v != to_save.url) {
                RADIUM_LOG_INFO("TaskWorker", "Auto-relinking expired stream URL for task " + task_id);
                auto relink_res = RefreshTaskUrl(task_id, fresh_v, fresh_headers, {});
                if (relink_res.ok()) {
                    auto_relinked = true;
                    std::lock_guard<std::mutex> lk(m_mutex);
                    if (auto it = m_tasks.find(task_id); it != m_tasks.end()) {
                        it->second.retry_count = to_save.retry_count + 1;
                    }
                }
            }
        } else if (to_save.state == TaskState::kFailed && to_save.waits_for_address &&
                   !to_save.page_url.empty() && m_settings.auto_refresh_origin_url) {
            auto ar_res = TryAutoRefreshExpiredUrl(task_id);
            if (ar_res.ok() && ar_res.value.has_value() && *ar_res.value) {
                auto_relinked = true;
            }
        }
        if (auto_relinked) {
            ctrl->finished.store(true);
            m_cv.notify_all();
            return;
        }

        auto persist_res = m_store.UpsertTask(to_save);
        if (notify && persist_res.ok()) {
            callback(TaskNotification{task_id, to_save.file_name,
                to_save.state == TaskState::kCompleted,
                to_save.state == TaskState::kCompleted ? "Download completed" : to_save.error_message});
        }

        // Record terminal status in startup diagnostic recorder
        diagnostics::StartupDiagnosticRecorder::Instance().CompleteSession(
            task_id,
            to_save.state == TaskState::kCompleted,
            to_save.error_message);

        bool schedule_torrent_cleanup = false;
        if (to_save.state == TaskState::kCompleted) {
            const std::filesystem::path save_dir_p = PathSanitizer::Utf8ToPath(to_save.save_dir);
            const std::filesystem::path final_p = save_dir_p / PathSanitizer::Utf8ToPath(to_save.file_name);
            bool motw_enabled = true;
            {
                std::lock_guard<std::mutex> lk(m_mutex);
                motw_enabled = m_settings.mark_of_the_web;
            }
            if (to_save.task_type == TaskType::kTorrent) {
                std::error_code ec;
                if (std::filesystem::is_regular_file(final_p, ec)) {
                    platform::WindowsIntegrations::WriteZoneIdentifier(final_p, to_save.url, to_save.page_url, motw_enabled);
                } else if (!to_save.torrent_file_paths.empty()) {
                    std::vector<std::filesystem::path> tagged;
                    auto tag_if_regular = [&](const std::filesystem::path& cand) {
                        std::error_code f_ec;
                        if (!std::filesystem::is_regular_file(cand, f_ec)) return;
                        for (const auto& prev : tagged) {
                            if (PathSanitizer::PathsEquivalent(prev, cand)) return;
                        }
                        tagged.push_back(cand);
                        platform::WindowsIntegrations::WriteZoneIdentifier(cand, to_save.url, to_save.page_url, motw_enabled);
                    };
                    for (size_t i = 0; i < to_save.torrent_file_paths.size(); ++i) {
                        if (i < to_save.torrent_file_selection.size() && to_save.torrent_file_selection[i] == 0) {
                            continue;
                        }
                        const std::filesystem::path rel = PathSanitizer::Utf8ToPath(to_save.torrent_file_paths[i]);
                        if (rel.empty()) continue;
                        tag_if_regular(save_dir_p / rel);
                        if (!to_save.file_name.empty()) {
                            tag_if_regular(final_p / rel);
                        }
                    }
                }
                schedule_torrent_cleanup = true;
            } else {
                platform::WindowsIntegrations::WriteZoneIdentifier(final_p, to_save.url, to_save.page_url, motw_enabled);
            }
            if (to_save.post_action != PostCompletionAction::kNone) {
                platform::WindowsIntegrations::ExecutePostCompletionAction(to_save.post_action, final_p);
            }
        }
    }

    ctrl->finished.store(true);
    m_cv.notify_all();
    if (to_save.state == TaskState::kCompleted && to_save.task_type == TaskType::kTorrent) {
        ScheduleTorrentLeftoverCleanup(task_id, m_cfg.torrent_cleanup_initial_delay_ms);
    }
}

void DownloadController::FinalizeAndScanCompletedTask(const std::string& task_id, TaskModel& local_task) {
    // Post-Download Antivirus Scan (outside m_mutex to avoid locking controller for up to 30s)
    bool av_strict_mode = false;
    {
        std::lock_guard<std::mutex> lk(m_mutex);
        av_strict_mode = m_settings.av_strict_mode;
    }
    bool av_available = m_cfg.av_available_override ? m_cfg.av_available_override() : security::AntivirusScanner::IsWindowsDefenderAvailable();
    if (av_available) {
        std::filesystem::path final_p = std::filesystem::path(local_task.save_dir) / local_task.file_name;
        std::error_code ec;
        if (std::filesystem::exists(final_p, ec)) {
            // Update state to kFinalizing during scan so UI and IPC reflect that post-processing is running
            {
                std::lock_guard<std::mutex> lock(m_mutex);
                auto it = m_tasks.find(task_id);
                if (it != m_tasks.end() && !m_deleted_tasks.count(task_id)) {
                    it->second.state = TaskState::kFinalizing;
                    it->second.status_detail = "Finalizing output (Antivirus scan in progress)...";
                    m_metadata_gen.fetch_add(1, std::memory_order_release);
                }
            }
            auto scan_res = m_cfg.av_scan_override ? m_cfg.av_scan_override(final_p) : security::AntivirusScanner::ScanWithDefender(final_p);
            if (scan_res.ok()) {
                if (scan_res.value->status == security::ScanStatus::kThreatDetected) {
                    local_task.state = TaskState::kFailed;
                    local_task.status_detail = "Threat detected by Antivirus (" + scan_res.value->scanner_name + ")";
                    local_task.error_code = "ERR_THREAT_DETECTED";
                    local_task.error_message = "A security threat was detected in the downloaded file.";
                    RADIUM_LOG_WARN("Controller", "Antivirus threat detected: " + final_p.string());
                    std::error_code rm_ec;
                    std::filesystem::remove(final_p, rm_ec);
                } else if (scan_res.value->status == security::ScanStatus::kClean) {
                    local_task.state = TaskState::kCompleted;
                    local_task.status_detail = "Completed (Antivirus Clean)";
                } else if (scan_res.value->status == security::ScanStatus::kScannerError) {
                    if (av_strict_mode) {
                        local_task.state = TaskState::kFailed;
                        local_task.error_code = "ERR_AV_SCAN_FAILED";
                        local_task.error_message = "Antivirus scanner failed in strict mode";
                        local_task.status_detail = "Failed: Antivirus scanner error (Strict mode)";
                    } else {
                        local_task.status_detail = "Completed (Antivirus Scan Failed)";
                    }
                } else {
                    local_task.state = TaskState::kCompleted;
                    local_task.status_detail = "Completed (Antivirus Skipped)";
                }
            } else {
                if (av_strict_mode) {
                    local_task.state = TaskState::kFailed;
                    local_task.error_code = "ERR_AV_SCAN_FAILED";
                    local_task.error_message = "Antivirus scanner error: " + scan_res.error->message;
                    local_task.status_detail = "Failed: Antivirus scan error (Strict mode)";
                } else {
                    local_task.status_detail = "Completed (Antivirus Scan Error: " + scan_res.error->message + ")";
                }
            }
        }
    } else {
        if (av_strict_mode) {
            local_task.state = TaskState::kFailed;
            local_task.error_code = "ERR_AV_UNAVAILABLE";
            local_task.error_message = "Antivirus scanner is unavailable in strict mode";
            local_task.status_detail = "Failed: Antivirus scanner unavailable (Strict mode)";
        } else {
            local_task.status_detail = "Completed (Not Scanned - Scanner Unavailable)";
        }
    }
}

namespace {

std::string ToLowerAsciiStr(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s) {
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }
    return out;
}

std::string TrimWhitespaceAscii(std::string_view s) {
    size_t start = 0;
    while (start < s.size() && (s[start] == ' ' || s[start] == '\t' || s[start] == '\r' || s[start] == '\n')) {
        ++start;
    }
    size_t end = s.size();
    while (end > start && (s[end - 1] == ' ' || s[end - 1] == '\t' || s[end - 1] == '\r' || s[end - 1] == '\n')) {
        --end;
    }
    return std::string(s.substr(start, end - start));
}

bool EqualsIgnoreCaseAscii(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) !=
            std::tolower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

#ifdef _WIN32
bool IsTransientWin32FileError(DWORD err) {
    return err == ERROR_SHARING_VIOLATION ||
           err == ERROR_LOCK_VIOLATION ||
           err == ERROR_ACCESS_DENIED ||
           err == ERROR_USER_MAPPED_FILE ||
           err == ERROR_DELETE_PENDING ||
           err == ERROR_BUSY;
}
#endif

} // namespace

bool DownloadController::IsTorrentLeftoverZoneIdentifier(std::string_view ads_content, const TaskModel& task) {
    bool has_zone_transfer = false;
    std::string host_url;
    size_t pos = 0;
    while (pos < ads_content.size()) {
        size_t nl = ads_content.find('\n', pos);
        if (nl == std::string_view::npos) nl = ads_content.size();
        std::string line = TrimWhitespaceAscii(ads_content.substr(pos, nl - pos));
        pos = (nl < ads_content.size()) ? (nl + 1) : ads_content.size();
        if (line.empty()) continue;
        if (EqualsIgnoreCaseAscii(line, "[ZoneTransfer]")) {
            has_zone_transfer = true;
            continue;
        }
        constexpr std::string_view kHostPrefix = "HostUrl=";
        if (line.size() > kHostPrefix.size() &&
            EqualsIgnoreCaseAscii(std::string_view(line).substr(0, kHostPrefix.size()), kHostPrefix)) {
            host_url = TrimWhitespaceAscii(std::string_view(line).substr(kHostPrefix.size()));
        }
    }
    if (!has_zone_transfer || host_url.empty()) {
        return false;
    }

    if (!task.url.empty() && EqualsIgnoreCaseAscii(host_url, task.url)) {
        return true;
    }
    if (!task.part_path.empty() && EqualsIgnoreCaseAscii(host_url, task.part_path)) {
        return true;
    }
    if (task.task_type == TaskType::kTorrent) {
        const std::string lower_host = ToLowerAsciiStr(host_url);
        if (lower_host.rfind("magnet:", 0) == 0) {
            return true;
        }
        constexpr std::string_view kTorrentExt = ".torrent";
        if (lower_host.size() > kTorrentExt.size() &&
            lower_host.compare(lower_host.size() - kTorrentExt.size(), kTorrentExt.size(), kTorrentExt) == 0) {
            return true;
        }
    }
    return false;
}

void DownloadController::ScheduleTorrentLeftoverCleanup(const std::string& task_id, uint32_t delay_ms) {
    if (task_id.empty()) return;
    const auto not_before = std::chrono::steady_clock::now() + std::chrono::milliseconds(delay_ms);
    {
        std::lock_guard<std::mutex> clk(m_cleanup_mu);
        if (m_cleanup_stopping) return;
        for (auto& job : m_cleanup_queue) {
            if (job.task_id == task_id) {
                if (not_before < job.not_before) {
                    job.not_before = not_before;
                }
                job.attempt = 0;
                m_cleanup_cv.notify_all();
                return;
            }
        }
        m_cleanup_queue.push_back(TorrentCleanupJob{task_id, 0, not_before});
    }
    m_cleanup_cv.notify_all();
}

bool DownloadController::IsTorrentLeftoverCleanupIdle() const {
    std::lock_guard<std::mutex> clk(m_cleanup_mu);
    return !m_cleanup_in_flight && m_cleanup_queue.empty();
}

DownloadController::LeftoverCleanupOutcome DownloadController::ProcessTorrentLeftoverCleanup(
    const std::string& task_id,
    std::string* out_reason) {
    auto set_reason = [&](const std::string& r) {
        if (out_reason) *out_reason = r;
    };

    TaskModel task;
    std::filesystem::path save_dir_p;
    std::filesystem::path candidate;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_deleted_tasks.count(task_id)) {
            set_reason("task deleted");
            return LeftoverCleanupOutcome::kSkipped;
        }
        auto it = m_tasks.find(task_id);
        if (it == m_tasks.end()) {
            set_reason("task not found");
            return LeftoverCleanupOutcome::kSkipped;
        }
        auto ait = m_active.find(task_id);
        if (ait != m_active.end() && ait->second && !ait->second->finished.load()) {
            set_reason("task worker still active");
            return LeftoverCleanupOutcome::kRetryableError;
        }

        task = it->second;
        if (task.task_type != TaskType::kTorrent || task.state != TaskState::kCompleted) {
            set_reason("task is not a completed torrent");
            return LeftoverCleanupOutcome::kSkipped;
        }

        const std::string detail_lower = ToLowerAsciiStr(task.status_detail);
        if (detail_lower.find("seeding") != std::string::npos ||
            detail_lower.find("checking") != std::string::npos ||
            detail_lower.find("moving") != std::string::npos ||
            detail_lower.find("finalizing") != std::string::npos ||
            detail_lower.find("writing") != std::string::npos) {
            set_reason("torrent is still seeding, checking, moving, or writing");
            return LeftoverCleanupOutcome::kSkipped;
        }

        if (task.save_dir.empty() || task.file_name.empty()) {
            set_reason("missing save_dir or file_name");
            return LeftoverCleanupOutcome::kSkipped;
        }
        if (task.file_name.find('/') != std::string::npos || task.file_name.find('\\') != std::string::npos) {
            set_reason("file_name contains path separators");
            return LeftoverCleanupOutcome::kSkipped;
        }

        save_dir_p = PathSanitizer::Utf8ToPath(task.save_dir);
        candidate = save_dir_p / PathSanitizer::Utf8ToPath(task.file_name);
        if (!PathSanitizer::PathsEquivalent(candidate.parent_path(), save_dir_p)) {
            set_reason("candidate escapes save_dir");
            return LeftoverCleanupOutcome::kSkipped;
        }

        // Never delete a path reserved by another active, queued, or paused task
        for (const auto& [other_id, other] : m_tasks) {
            if (other_id == task_id || m_deleted_tasks.count(other_id)) continue;
            bool other_active = core::DuplicateDetector::IsTaskReservingDestination(other.state);
            if (!other_active) {
                auto oait = m_active.find(other_id);
                if (oait != m_active.end() && oait->second && !oait->second->finished.load()) {
                    other_active = true;
                }
            }
            if (!other_active) continue;

            const std::filesystem::path other_save = PathSanitizer::Utf8ToPath(other.save_dir);
            if (!other.save_dir.empty() && !other.file_name.empty()) {
                if (PathSanitizer::PathsEquivalent(candidate, other_save / PathSanitizer::Utf8ToPath(other.file_name))) {
                    set_reason("path reserved by another task");
                    return LeftoverCleanupOutcome::kSkipped;
                }
            }
            if (!other.url.empty() && PathSanitizer::PathsEquivalent(candidate, PathSanitizer::Utf8ToPath(other.url))) {
                set_reason("path matches another task url");
                return LeftoverCleanupOutcome::kSkipped;
            }
            if (!other.part_path.empty() && PathSanitizer::PathsEquivalent(candidate, PathSanitizer::Utf8ToPath(other.part_path))) {
                set_reason("path matches another task part_path");
                return LeftoverCleanupOutcome::kSkipped;
            }
            for (const auto& rel_str : other.torrent_file_paths) {
                const std::filesystem::path rel = PathSanitizer::Utf8ToPath(rel_str);
                if (rel.empty()) continue;
                if (PathSanitizer::PathsEquivalent(candidate, other_save / rel) ||
                    (!other.file_name.empty() &&
                     PathSanitizer::PathsEquivalent(candidate, other_save / PathSanitizer::Utf8ToPath(other.file_name) / rel))) {
                    set_reason("path matches another task torrent file");
                    return LeftoverCleanupOutcome::kSkipped;
                }
            }
        }
    }

    // All filesystem & engine checks run outside m_mutex
    if (torrent::TorrentEngine::GetSwarmDetails(task_id).ok()) {
        set_reason("torrent handle still active in engine");
        return LeftoverCleanupOutcome::kSkipped;
    }

    if (task.total_bytes == 0) {
        set_reason("torrent total_bytes is zero");
        return LeftoverCleanupOutcome::kSkipped;
    }

    const std::wstring fname_w = candidate.filename().wstring();
    if (fname_w.empty() || fname_w.front() == L'.') {
        set_reason("candidate is empty or dotfile");
        return LeftoverCleanupOutcome::kSkipped;
    }
    if (candidate.has_extension()) {
        set_reason("candidate has a file extension");
        return LeftoverCleanupOutcome::kSkipped;
    }

    if (!task.url.empty() && PathSanitizer::PathsEquivalent(candidate, PathSanitizer::Utf8ToPath(task.url))) {
        set_reason("candidate matches task url");
        return LeftoverCleanupOutcome::kSkipped;
    }
    if (!task.part_path.empty() && PathSanitizer::PathsEquivalent(candidate, PathSanitizer::Utf8ToPath(task.part_path))) {
        set_reason("candidate matches task part_path");
        return LeftoverCleanupOutcome::kSkipped;
    }

    for (const auto& rel_str : task.torrent_file_paths) {
        const std::filesystem::path rel = PathSanitizer::Utf8ToPath(rel_str);
        if (rel.empty()) continue;
        if (PathSanitizer::PathsEquivalent(candidate, save_dir_p / rel) ||
            PathSanitizer::PathsEquivalent(candidate, save_dir_p / PathSanitizer::Utf8ToPath(task.file_name) / rel)) {
            set_reason("candidate is a listed torrent payload file");
            return LeftoverCleanupOutcome::kSkipped;
        }
    }

#ifdef _WIN32
    const DWORD attrs = GetFileAttributesW(candidate.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES) {
        const DWORD err = GetLastError();
        if (err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND) {
            set_reason("candidate not found");
            return LeftoverCleanupOutcome::kNotFound;
        }
        if (IsTransientWin32FileError(err)) {
            set_reason("transient GetFileAttributesW error=" + std::to_string(err));
            return LeftoverCleanupOutcome::kRetryableError;
        }
        set_reason("permanent GetFileAttributesW error=" + std::to_string(err));
        return LeftoverCleanupOutcome::kPermanentError;
    }
    if ((attrs & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT |
                  FILE_ATTRIBUTE_SYSTEM | FILE_ATTRIBUTE_DEVICE | FILE_ATTRIBUTE_OFFLINE)) != 0) {
        set_reason("candidate is directory, reparse point, or special file");
        return LeftoverCleanupOutcome::kSkipped;
    }
#else
    std::error_code st_ec;
    auto st = std::filesystem::symlink_status(candidate, st_ec);
    if (st_ec) {
        set_reason("symlink_status error: " + st_ec.message());
        return LeftoverCleanupOutcome::kPermanentError;
    }
    if (!std::filesystem::exists(st)) {
        set_reason("candidate not found");
        return LeftoverCleanupOutcome::kNotFound;
    }
    if (!std::filesystem::is_regular_file(st)) {
        set_reason("candidate is not a regular file");
        return LeftoverCleanupOutcome::kSkipped;
    }
#endif

    std::error_code sz_ec;
    const uint64_t sz = std::filesystem::file_size(candidate, sz_ec);
    if (sz_ec) {
#ifdef _WIN32
        const DWORD err = static_cast<DWORD>(sz_ec.value());
        if (IsTransientWin32FileError(err)) {
            set_reason("transient file_size error=" + std::to_string(err));
            return LeftoverCleanupOutcome::kRetryableError;
        }
#endif
        set_reason("file_size error: " + sz_ec.message());
        return LeftoverCleanupOutcome::kPermanentError;
    }
    if (sz != 0) {
        set_reason("candidate size is non-zero (" + std::to_string(sz) + " bytes)");
        return LeftoverCleanupOutcome::kSkipped;
    }

    auto ads = platform::WindowsIntegrations::ReadZoneIdentifier(candidate);
    if (!ads.has_value()) {
        set_reason("missing or unreadable Zone.Identifier ADS");
        return LeftoverCleanupOutcome::kSkipped;
    }
    if (!IsTorrentLeftoverZoneIdentifier(*ads, task)) {
        set_reason("Zone.Identifier does not match torrent task");
        return LeftoverCleanupOutcome::kSkipped;
    }

    // Re-verify size == 0 immediately prior to delete
    std::error_code sz_ec2;
    const uint64_t sz2 = std::filesystem::file_size(candidate, sz_ec2);
    if (sz_ec2 || sz2 != 0) {
        set_reason("candidate changed before deletion");
        return LeftoverCleanupOutcome::kSkipped;
    }

#ifdef _WIN32
    if (DeleteFileW(candidate.c_str())) {
        RADIUM_LOG_INFO("TorrentCleanup",
                        "Removed 0-byte extensionless torrent leftover task=" + task_id +
                        " path=" + PathSanitizer::PathToUtf8(candidate));
        set_reason("removed");
        return LeftoverCleanupOutcome::kRemoved;
    }
    const DWORD del_err = GetLastError();
    if (del_err == ERROR_FILE_NOT_FOUND || del_err == ERROR_PATH_NOT_FOUND) {
        set_reason("candidate disappeared before deletion");
        return LeftoverCleanupOutcome::kNotFound;
    }
    if (IsTransientWin32FileError(del_err)) {
        RADIUM_LOG_WARN("TorrentCleanup",
                        "Retryable delete failure task=" + task_id +
                        " path=" + PathSanitizer::PathToUtf8(candidate) +
                        " win32_err=" + std::to_string(del_err));
        set_reason("transient DeleteFileW error=" + std::to_string(del_err));
        return LeftoverCleanupOutcome::kRetryableError;
    }
    RADIUM_LOG_WARN("TorrentCleanup",
                    "Permanent delete failure task=" + task_id +
                    " path=" + PathSanitizer::PathToUtf8(candidate) +
                    " win32_err=" + std::to_string(del_err));
    set_reason("permanent DeleteFileW error=" + std::to_string(del_err));
    return LeftoverCleanupOutcome::kPermanentError;
#else
    std::error_code rm_ec;
    if (std::filesystem::remove(candidate, rm_ec)) {
        RADIUM_LOG_INFO("TorrentCleanup",
                        "Removed 0-byte extensionless torrent leftover task=" + task_id +
                        " path=" + PathSanitizer::PathToUtf8(candidate));
        set_reason("removed");
        return LeftoverCleanupOutcome::kRemoved;
    }
    set_reason("remove failed: " + rm_ec.message());
    return LeftoverCleanupOutcome::kPermanentError;
#endif
}

void DownloadController::TorrentCleanupLoop() {
    for (;;) {
        TorrentCleanupJob job;
        {
            std::unique_lock<std::mutex> clk(m_cleanup_mu);
            for (;;) {
                if (m_cleanup_stopping) {
                    return;
                }
                if (m_cleanup_queue.empty()) {
                    m_cleanup_cv.wait(clk, [&]() {
                        return m_cleanup_stopping || !m_cleanup_queue.empty();
                    });
                    continue;
                }
                size_t earliest_idx = 0;
                for (size_t i = 1; i < m_cleanup_queue.size(); ++i) {
                    if (m_cleanup_queue[i].not_before < m_cleanup_queue[earliest_idx].not_before) {
                        earliest_idx = i;
                    }
                }
                const auto now = std::chrono::steady_clock::now();
                if (now < m_cleanup_queue[earliest_idx].not_before) {
                    m_cleanup_cv.wait_until(clk, m_cleanup_queue[earliest_idx].not_before, [&]() {
                        return m_cleanup_stopping;
                    });
                    continue;
                }
                job = std::move(m_cleanup_queue[earliest_idx]);
                m_cleanup_queue.erase(m_cleanup_queue.begin() + static_cast<std::ptrdiff_t>(earliest_idx));
                m_cleanup_in_flight = true;
                break;
            }
        }

        std::string reason;
        const LeftoverCleanupOutcome outcome = ProcessTorrentLeftoverCleanup(job.task_id, &reason);

        {
            std::lock_guard<std::mutex> clk(m_cleanup_mu);
            m_cleanup_in_flight = false;
            if (outcome == LeftoverCleanupOutcome::kRetryableError &&
                !m_cleanup_stopping &&
                (job.attempt + 1) < m_cfg.torrent_cleanup_max_attempts) {
                const uint32_t shift = std::min<uint32_t>(job.attempt, 6u);
                uint32_t delay_ms = m_cfg.torrent_cleanup_retry_delay_ms * (1u << shift);
                if (m_cfg.torrent_cleanup_retry_delay_ms > 0 && delay_ms < 10u) {
                    delay_ms = 10u;
                }
                delay_ms = std::min<uint32_t>(delay_ms, 30000u);
                m_cleanup_queue.push_back(TorrentCleanupJob{
                    job.task_id,
                    job.attempt + 1,
                    std::chrono::steady_clock::now() + std::chrono::milliseconds(delay_ms)
                });
            } else if (outcome == LeftoverCleanupOutcome::kRetryableError ||
                       outcome == LeftoverCleanupOutcome::kPermanentError) {
                RADIUM_LOG_WARN("TorrentCleanup",
                                "Giving up cleanup for task=" + job.task_id + " reason=" + reason);
            } else if (outcome == LeftoverCleanupOutcome::kSkipped) {
                RADIUM_LOG_INFO("TorrentCleanup",
                                "Skipped cleanup for task=" + job.task_id + " reason=" + reason);
            }
        }
    }
}


} // namespace radium
