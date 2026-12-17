// SPDX-License-Identifier: Apache-2.0
#include "core/download_controller.hpp"
#include "core/detail/controller_helpers.hpp"
#include "brisk_engine/http_client.hpp"
#include "engine_stream/video_extractor.hpp"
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

Result<std::string> DownloadController::BeginSpeculativeOffer(
    TaskModel draft_task,
    SpeculativeDecisionCallback on_decision,
    int64_t ipc_recv_qpc_us) {
    const int64_t t2 = (ipc_recv_qpc_us > 0) ? ipc_recv_qpc_us : QpcNowUs();
    if (draft_task.url.empty()) {
        return Result<std::string>::Err("ERR_INVALID_URL", "Task URL cannot be empty");
    }

    if (draft_task.task_id.empty()) {
        draft_task.task_id = GenerateUuidV4();
    }
    const std::string tx_id = draft_task.task_id;

    // Resolve filename, category, and save_dir in-memory without blocking on disk/network
    AppSettings settings_copy;
    std::filesystem::path default_dl_dir;
    std::filesystem::path temp_root;
    std::filesystem::path nm3u8dl_bin;
    std::filesystem::path ffmpeg_bin;
    bool allow_loopback = false;
    std::vector<std::shared_ptr<SpeculativeTransaction>> txs_to_reap;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        settings_copy = m_settings;
        default_dl_dir = m_cfg.default_download_dir;
        temp_root = m_cfg.temp_root_dir;
        nm3u8dl_bin = m_cfg.nm3u8dl_binary_path;
        ffmpeg_bin = m_cfg.ffmpeg_binary_path;
        allow_loopback = m_cfg.allow_loopback;

        // Reap completed/cancelled speculative transactions whose threads are finished (join OUTSIDE m_mutex)
        for (auto it = m_pending_txs.begin(); it != m_pending_txs.end();) {
            auto& old_tx = it->second;
            bool reapable = false;
            {
                std::lock_guard<std::mutex> tx_lk(old_tx->mu);
                reapable = old_tx->dest_check_done &&
                           (!old_tx->speculative_eligible || old_tx->engine_finished) &&
                           (old_tx->cancelled || old_tx->accepted ||
                            old_tx->state == SpeculativeTxState::kConflictRejected);
            }
            if (reapable) {
                txs_to_reap.push_back(std::move(old_tx));
                it = m_pending_txs.erase(it);
            } else {
                ++it;
            }
        }
    }
    for (auto& old_tx : txs_to_reap) {
        if (old_tx->dest_thread.joinable()) old_tx->dest_thread.join();
        if (old_tx->bg_thread.joinable()) old_tx->bg_thread.join();
    }

    if (draft_task.file_name.empty()) {
        std::string fallback_ext = (draft_task.task_type == TaskType::kHttpFile)
            ? ""
            : draft_task.stream_options.output_format;
        draft_task.file_name = PathSanitizer::ExtractFromUrl(draft_task.url, fallback_ext);
    } else {
        draft_task.file_name = PathSanitizer::SanitizeFileName(draft_task.file_name);
    }
    if (draft_task.category.empty() || draft_task.category == "General") {
        draft_task.category = DetermineCategoryImpl(settings_copy, draft_task.file_name, draft_task.url);
    }
    if (draft_task.save_dir.empty()) {
        if (!settings_copy.last_download_dir.empty()) {
            draft_task.save_dir = settings_copy.last_download_dir;
        } else {
            draft_task.save_dir = ResolveCategorySaveDirImpl(
                settings_copy, default_dl_dir, draft_task.category, draft_task.url).string();
        }
    }
    if (draft_task.max_connections == 0) {
        draft_task.max_connections = settings_copy.default_connections_per_task;
    }

    if (mega::MegaDownloadEngine::IsMegaUrl(draft_task.url)) {
        draft_task.task_type = TaskType::kMega;
        auto parsed_mega = mega::MegaUrlParser::ParseUrl(draft_task.url);
        if (parsed_mega.ok() && (draft_task.file_name.empty() || draft_task.file_name == "download" || draft_task.file_name == "download.bin")) {
            draft_task.file_name = parsed_mega.value->handle.empty()
                ? "mega_download"
                : ("mega_" + parsed_mega.value->handle);
        }
    }

    const bool is_http_get =
        draft_task.task_type == TaskType::kHttpFile &&
        (draft_task.url.rfind("http://", 0) == 0 || draft_task.url.rfind("https://", 0) == 0) &&
        draft_task.http_method != "POST" &&
        !PathSanitizer::IsWebpageWatchUrl(draft_task.url);

    const bool is_stream_eligible =
        draft_task.task_type == TaskType::kStreamHls ||
        draft_task.task_type == TaskType::kStreamDash ||
        (draft_task.task_type == TaskType::kHttpFile && PathSanitizer::IsWebpageWatchUrl(draft_task.url));

    const bool is_speculative_eligible = is_http_get || is_stream_eligible;

    auto tx = std::make_shared<SpeculativeTransaction>();
    tx->tx_id = tx_id;
    tx->draft_task = draft_task;
    tx->speculative_eligible = is_speculative_eligible;
    tx->state = SpeculativeTxState::kPreflighting;
    tx->metrics.t2_ipc_recv_us = t2;
    tx->metrics.t3_tx_created_us = QpcNowUs();

    if (is_http_get) {
        tx->staging_dir = temp_root / ("spec_" + tx_id);
        std::filesystem::path part_p = tx->staging_dir / (draft_task.file_name + "." + tx_id + ".part");
        tx->draft_task.part_path = PathSanitizer::PathToUtf8(part_p);
    } else if (is_stream_eligible) {
        tx->staging_dir = temp_root / tx_id;
        tx->draft_task.part_path = PathSanitizer::PathToUtf8(tx->staging_dir);
    }

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_stopping) {
            return Result<std::string>::Err("ERR_SHUTDOWN", "Controller is shutting down");
        }
        m_pending_txs[tx_id] = tx;
    }

    // Task A: Launch speculative background HTTP or stream download immediately (if eligible)
    if (is_speculative_eligible) {
        tx->metrics.t4_bg_queued_us = QpcNowUs();
        tx->bg_thread = std::thread([this, tx, settings_copy, temp_root, nm3u8dl_bin, ffmpeg_bin, allow_loopback, is_stream_eligible]() {
            TaskModel local_task;
            {
                std::lock_guard<std::mutex> tx_lk(tx->mu);
                if (tx->cancelled || tx->state == SpeculativeTxState::kConflictRejected) {
                    tx->engine_finished = true;
                    tx->ctrl->finished.store(true);
                    return;
                }
                tx->state = SpeculativeTxState::kPrefetching;
                local_task = tx->draft_task;
                tx->metrics.t6_http_init_us = QpcNowUs();
            }

            auto wait_fn = [tx](std::atomic<bool>& cancel_flag, TaskModel& task_to_commit) -> bool {
                std::unique_lock<std::mutex> tx_lk(tx->mu);
                tx->cv.wait(tx_lk, [&]() {
                    return (tx->accepted && tx->registered_in_tasks) || tx->cancelled || cancel_flag.load();
                });
                if (tx->cancelled || cancel_flag.load() || !tx->accepted) {
                    return false;
                }
                task_to_commit.save_dir = tx->draft_task.save_dir;
                task_to_commit.file_name = tx->draft_task.file_name;
                task_to_commit.conflict_policy = tx->draft_task.conflict_policy;
                return true;
            };
            auto sync_fn = [tx](TaskModel& task_to_commit) {
                std::lock_guard<std::mutex> tx_lk(tx->mu);
                if (tx->accepted) {
                    task_to_commit.save_dir = tx->draft_task.save_dir;
                    task_to_commit.file_name = tx->draft_task.file_name;
                    task_to_commit.conflict_policy = tx->draft_task.conflict_policy;
                }
            };

            bool first_byte_seen = false;
            Result<std::filesystem::path> res = Result<std::filesystem::path>::Err("ERR_NOT_STARTED", "Download not started");

            if (is_stream_eligible) {
                stream::StreamAdapterConfig scfg{nm3u8dl_bin, ffmpeg_bin, temp_root, allow_loopback};
                stream::Nm3u8dlReAdapter adapter(std::move(scfg));
                stream::Nm3u8dlReAdapter::SpeculativeHooks shooks;
                shooks.speculative_mode = true;
                shooks.wait_for_acceptance = wait_fn;
                shooks.sync_before_commit = sync_fn;

                auto progress_cb = [this, tx, &first_byte_seen](const stream::StreamProgress& sp) {
                    bool is_accepted = false;
                    {
                        std::lock_guard<std::mutex> tx_lk(tx->mu);
                        if (!first_byte_seen && sp.downloaded_bytes > 0) {
                            first_byte_seen = true;
                            tx->metrics.t7_first_byte_us = QpcNowUs();
                        }
                        if (tx->cancelled || tx->state == SpeculativeTxState::kConflictRejected) return;
                        if (!((tx->draft_task.state == TaskState::kCompleted || tx->draft_task.state == TaskState::kFailed) &&
                              sp.phase != TaskState::kCompleted && sp.phase != TaskState::kFailed)) {
                            tx->draft_task.state = sp.phase;
                        }
                        tx->draft_task.downloaded_bytes = sp.downloaded_bytes;
                        if (sp.total_bytes > 0) tx->draft_task.total_bytes = sp.total_bytes;
                        tx->draft_task.speed_bps = sp.speed_bps;
                        tx->draft_task.stream_percent = sp.percent;
                        tx->draft_task.completed_segments = sp.completed_segments;
                        tx->draft_task.total_segments = sp.total_segments;
                        if (!sp.status_line.empty()) tx->draft_task.status_detail = sp.status_line;
                        is_accepted = tx->accepted;
                    }
                    if (is_accepted) {
                        std::lock_guard<std::mutex> lock(m_mutex);
                        auto it = m_tasks.find(tx->tx_id);
                        if (it != m_tasks.end() && !m_deleted_tasks.count(tx->tx_id)) {
                            auto& t = it->second;
                            if (t.state == TaskState::kCanceled || t.state == TaskState::kPaused) return;
                            if ((t.state == TaskState::kCompleted || t.state == TaskState::kFailed) &&
                                sp.phase != TaskState::kCompleted && sp.phase != TaskState::kFailed) {
                                return;
                            }
                            const bool state_changed = (t.state != sp.phase);
                            t.state = sp.phase;
                            t.downloaded_bytes = sp.downloaded_bytes;
                            if (sp.total_bytes > 0) t.total_bytes = sp.total_bytes;
                            t.speed_bps = sp.speed_bps;
                            t.stream_percent = sp.percent;
                            t.completed_segments = sp.completed_segments;
                            t.total_segments = sp.total_segments;
                            if (!sp.status_line.empty()) t.status_detail = sp.status_line;
                            m_dirty_progress_ids.insert(tx->tx_id);
                            m_progress_gen.fetch_add(1, std::memory_order_release);
                            if (state_changed) {
                                m_metadata_gen.fetch_add(1, std::memory_order_release);
                            }
                        }
                    }
                };

                bool is_yt = (local_task.url.find("googlevideo.com") != std::string::npos ||
                              local_task.url.find("youtube.com/watch") != std::string::npos ||
                              local_task.url.find("youtu.be/") != std::string::npos ||
                              local_task.url.find("youtube.com/shorts/") != std::string::npos ||
                              PathSanitizer::IsWebpageWatchUrl(local_task.url) ||
                              local_task.stream_options.cached_manifest_body.find("\"radiumType\":\"YOUTUBE_STREAM\"") != std::string::npos ||
                              local_task.stream_options.cached_manifest_body.find("\"fluxType\":\"YOUTUBE_STREAM\"") != std::string::npos ||
                              local_task.stream_options.cached_manifest_body.find("\"fluxType\": \"YOUTUBE_STREAM\"") != std::string::npos);
                if (is_yt) {
                    res = adapter.ExecuteYouTubeExtraction(
                        local_task,
                        tx->ctrl->pause_requested,
                        tx->ctrl->cancel_requested,
                        tx->ctrl->task_speed_limit_bps.load(),
                        progress_cb,
                        &shooks);
                } else {
                    res = adapter.ExecuteStreamDownload(
                        local_task,
                        tx->ctrl->pause_requested,
                        tx->ctrl->cancel_requested,
                        tx->ctrl->task_speed_limit_bps.load(),
                        progress_cb,
                        &shooks);
                }
            } else {
                brisk::EngineConfig ecfg;
                ecfg.stall_timeout_ms = settings_copy.stall_timeout_ms;
                ecfg.min_split_bytes = settings_copy.min_split_bytes;
                ecfg.allow_loopback_redirect = allow_loopback;

                brisk::HttpDownloadEngine::SpeculativeHooks hooks;
                hooks.use_explicit_part_path = true;
                hooks.wait_for_acceptance = wait_fn;
                hooks.sync_before_commit = sync_fn;

                brisk::HttpDownloadEngine engine(ecfg);
                res = engine.ExecuteDownload(
                    local_task,
                    tx->ctrl->pause_requested,
                    tx->ctrl->cancel_requested,
                    tx->ctrl->task_speed_limit_bps,
                    [this, tx, &first_byte_seen](const brisk::EngineProgress& ep) {
                        bool is_accepted = false;
                        {
                            std::lock_guard<std::mutex> tx_lk(tx->mu);
                            if (!first_byte_seen && ep.downloaded_bytes > 0) {
                                first_byte_seen = true;
                                tx->metrics.t7_first_byte_us = QpcNowUs();
                            }
                            if (tx->cancelled || tx->state == SpeculativeTxState::kConflictRejected) return;
                            if (!((tx->draft_task.state == TaskState::kCompleted || tx->draft_task.state == TaskState::kFailed) &&
                                  ep.state != TaskState::kCompleted && ep.state != TaskState::kFailed)) {
                                tx->draft_task.state = ep.state;
                            }
                            tx->draft_task.downloaded_bytes = ep.downloaded_bytes;
                            tx->draft_task.total_bytes = ep.total_bytes;
                            tx->draft_task.speed_bps = ep.speed_bps;
                            tx->draft_task.range_supported = ep.range_supported;
                            if (!ep.status_detail.empty()) tx->draft_task.status_detail = ep.status_detail;
                            if (!ep.resolved_filename.empty()) tx->draft_task.file_name = ep.resolved_filename;
                            if (!ep.etag.empty()) tx->draft_task.etag = ep.etag;
                            if (!ep.last_modified.empty()) tx->draft_task.last_modified = ep.last_modified;
                            tx->draft_task.segments = ep.segments;
                            is_accepted = tx->accepted;
                        }
                        if (is_accepted) {
                            std::lock_guard<std::mutex> lock(m_mutex);
                            auto it = m_tasks.find(tx->tx_id);
                            if (it != m_tasks.end() && !m_deleted_tasks.count(tx->tx_id)) {
                                auto& t = it->second;
                                if (t.state == TaskState::kCanceled || t.state == TaskState::kPaused) return;
                                if ((t.state == TaskState::kCompleted || t.state == TaskState::kFailed) &&
                                    ep.state != TaskState::kCompleted && ep.state != TaskState::kFailed) {
                                    return;
                                }
                                const bool state_changed = (t.state != ep.state) ||
                                    (!ep.resolved_filename.empty() && t.file_name != ep.resolved_filename);
                                t.state = ep.state;
                                t.downloaded_bytes = ep.downloaded_bytes;
                                t.total_bytes = ep.total_bytes;
                                t.speed_bps = ep.speed_bps;
                                t.range_supported = ep.range_supported;
                                if (!ep.status_detail.empty()) t.status_detail = ep.status_detail;
                                if (!ep.resolved_filename.empty()) t.file_name = ep.resolved_filename;
                                if (!ep.etag.empty()) t.etag = ep.etag;
                                if (!ep.last_modified.empty()) t.last_modified = ep.last_modified;
                                t.segments = ep.segments;
                                m_dirty_progress_ids.insert(tx->tx_id);
                                m_progress_gen.fetch_add(1, std::memory_order_release);
                                if (state_changed) {
                                    m_metadata_gen.fetch_add(1, std::memory_order_release);
                                }
                            }
                        }
                    },
                    m_global_limiter,
                    &m_global_speed_limit_bps,
                    &hooks);
            }

            if (!res.ok()) {
                if (tx->ctrl->cancel_requested.load()) {
                    local_task.state = TaskState::kCanceled;
                    local_task.status_detail = "Canceled";
                } else if (tx->ctrl->pause_requested.load()) {
                    local_task.state = TaskState::kPaused;
                    local_task.status_detail = "Paused";
                } else if (local_task.state != TaskState::kFailed) {
                    local_task.state = TaskState::kFailed;
                    if (res.error) {
                        local_task.error_code = res.error->code;
                        local_task.error_message = res.error->message;
                        local_task.status_detail = "Failed: " + res.error->message;
                    } else {
                        local_task.status_detail = "Failed";
                    }
                }
            }
            local_task.speed_bps = 0;
            local_task.updated_at_ms = NowEpochMs();

            bool was_accepted = false;
            {
                std::unique_lock<std::mutex> tx_lk(tx->mu);
                if (tx->accepted && !tx->registered_in_tasks) {
                    tx->cv.wait(tx_lk, [&]() {
                        return tx->registered_in_tasks || tx->cancelled;
                    });
                }
                tx->engine_finished = true;
                tx->engine_succeeded = res.ok();
                if (!res.ok()) {
                    tx->engine_error = res.error;
                } else {
                    tx->final_path = *res.value;
                }
                if (tx->cancelled || tx->state == SpeculativeTxState::kConflictRejected || tx->ctrl->cancel_requested.load()) {
                    tx->metrics.t13_bg_stopped_us = QpcNowUs();
                }
                was_accepted = tx->accepted;
                tx->draft_task.state = local_task.state;
                tx->draft_task.downloaded_bytes = local_task.downloaded_bytes;
                tx->draft_task.total_bytes = local_task.total_bytes;
                tx->draft_task.speed_bps = 0;
                tx->draft_task.stream_percent = local_task.stream_percent;
                tx->draft_task.completed_segments = local_task.completed_segments;
                tx->draft_task.total_segments = local_task.total_segments;
                tx->draft_task.segments = local_task.segments;
                tx->draft_task.part_path = local_task.part_path;
                tx->draft_task.etag = local_task.etag;
                tx->draft_task.last_modified = local_task.last_modified;
                tx->draft_task.updated_at_ms = local_task.updated_at_ms;
                tx->draft_task.completed_at_ms = local_task.completed_at_ms;
                tx->draft_task.status_detail = local_task.status_detail;
                tx->draft_task.error_code = local_task.error_code;
                tx->draft_task.error_message = local_task.error_message;
                if (res.ok()) {
                    tx->draft_task.file_name = local_task.file_name;
                    tx->state = SpeculativeTxState::kCompleted;
                }
            }

            if (!was_accepted) {
                if (!tx->staging_dir.empty()) {
                    std::error_code ec;
                    std::filesystem::remove_all(tx->staging_dir, ec);
                }
                tx->ctrl->finished.store(true);
                return;
            }

            // Accepted transaction finished: merge final state into m_tasks + m_store
            bool should_persist = false;
            TaskModel to_save;
            TaskNotificationCallback notify_cb;
            bool should_notify = false;
            {
                std::lock_guard<std::mutex> lock(m_mutex);
                m_active.erase(tx->tx_id);
                if (!m_deleted_tasks.count(tx->tx_id)) {
                    auto it = m_tasks.find(tx->tx_id);
                    if (it != m_tasks.end()) {
                        auto& t = it->second;
                        if (t.state == TaskState::kCanceled) {
                            local_task.state = TaskState::kCanceled;
                            local_task.status_detail = "Canceled";
                        } else if (t.state == TaskState::kPaused && tx->ctrl->pause_requested.load()) {
                            local_task.state = TaskState::kPaused;
                            local_task.status_detail = "Paused";
                        }
                        t.state = local_task.state;
                        t.file_name = local_task.file_name;
                        t.part_path = local_task.part_path;
                        t.total_bytes = local_task.total_bytes;
                        t.downloaded_bytes = local_task.downloaded_bytes;
                        t.speed_bps = 0;
                        t.stream_percent = (t.state == TaskState::kCompleted) ? 100.0 : local_task.stream_percent;
                        t.completed_segments = local_task.completed_segments;
                        t.total_segments = local_task.total_segments;
                        t.range_supported = local_task.range_supported;
                        t.status_detail = local_task.status_detail;
                        t.etag = local_task.etag;
                        t.last_modified = local_task.last_modified;
                        t.segments = local_task.segments;
                        t.error_code = local_task.error_code;
                        t.error_message = local_task.error_message;
                        t.updated_at_ms = NowEpochMs();
                        t.completed_at_ms = local_task.completed_at_ms;
                        if (t.state == TaskState::kCompleted || t.state == TaskState::kCanceled) {
                            t.auth_headers.clear();
                        }
                        if (t.state == TaskState::kCompleted && m_settings.show_completion_notification &&
                            m_notified_task_ids.insert(tx->tx_id).second) {
                            notify_cb = m_task_notification_callback;
                            should_notify = static_cast<bool>(notify_cb);
                        }
                        to_save = t;
                        m_dirty_progress_ids.erase(tx->tx_id);
                        m_progress_gen.fetch_add(1, std::memory_order_release);
                        m_metadata_gen.fetch_add(1, std::memory_order_release);
                        should_persist = true;
                    }
                }
                ProcessQueueLocked();
            }
            if (should_persist) {
                m_store.UpsertTask(to_save);
                if (to_save.state == TaskState::kCompleted && !tx->staging_dir.empty()) {
                    std::error_code ec;
                    std::filesystem::remove_all(tx->staging_dir, ec);
                }
            }
            if (should_notify) {
                notify_cb(TaskNotification{tx->tx_id, to_save.file_name, true, "Completed"});
            }
            tx->ctrl->finished.store(true);
            m_cv.notify_all();
        });
    } else {
        tx->engine_finished = true;
        tx->ctrl->finished.store(true);
    }

    // Task B: Run destination & duplicate check concurrently off the IPC/UI thread
    tx->metrics.t5_dest_check_queued_us = QpcNowUs();
    tx->dest_thread = std::thread([this, tx, settings_copy, on_decision = std::move(on_decision)]() {
        auto report = InspectIncomingDownload(tx->draft_task, tx->tx_id);
        const int64_t t8 = QpcNowUs();
        const bool is_conflict =
            (report.kind == IncomingConflictKind::kActiveOrQueuedSameDownload && report.matched_task.has_value()) ||
            (report.has_conflict() && settings_copy.conflict_policy == ConflictPolicy::kPrompt);

        TaskModel draft_snapshot;
        bool should_notify_ui = false;
        {
            std::lock_guard<std::mutex> tx_lk(tx->mu);
            tx->dest_check_done = true;
            tx->conflict_report = report;
            tx->metrics.t8_dest_check_done_us = t8;
            if (tx->cancelled || tx->accepted) {
                return;
            }
            if (is_conflict) {
                tx->state = SpeculativeTxState::kConflictRejected;
                tx->cancelled = true;
                tx->ctrl->cancel_requested.store(true);
                tx->cv.notify_all();
            } else if (tx->state == SpeculativeTxState::kPreflighting) {
                tx->state = SpeculativeTxState::kWaitingForUser;
            }
            draft_snapshot = tx->draft_task;
            should_notify_ui = true;
        }
        if (should_notify_ui && on_decision) {
            on_decision(tx->tx_id, draft_snapshot, report);
        }
    });

    return Result<std::string>::Ok(tx_id);
}

std::optional<TaskModel> DownloadController::GetSpeculativeSnapshot(const std::string& tx_id) const {
    std::shared_ptr<SpeculativeTransaction> tx;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        auto it = m_pending_txs.find(tx_id);
        if (it == m_pending_txs.end()) return std::nullopt;
        tx = it->second;
    }
    std::lock_guard<std::mutex> tx_lk(tx->mu);
    return tx->draft_task;
}

std::optional<DownloadController::SpeculativeTxMetrics> DownloadController::GetSpeculativeMetrics(const std::string& tx_id) const {
    std::shared_ptr<SpeculativeTransaction> tx;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        auto it = m_pending_txs.find(tx_id);
        if (it == m_pending_txs.end()) return std::nullopt;
        tx = it->second;
    }
    std::lock_guard<std::mutex> tx_lk(tx->mu);
    return tx->metrics;
}

void DownloadController::RecordSpeculativeDialogVisible(const std::string& tx_id) {
    std::shared_ptr<SpeculativeTransaction> tx;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        auto it = m_pending_txs.find(tx_id);
        if (it == m_pending_txs.end()) return;
        tx = it->second;
    }
    std::lock_guard<std::mutex> tx_lk(tx->mu);
    if (tx->metrics.t9_dialog_visible_us == 0) {
        tx->metrics.t9_dialog_visible_us = QpcNowUs();
    }
}

Result<TaskModel> DownloadController::AcceptSpeculativeTransaction(
    const std::string& tx_id,
    const std::string& final_filename,
    const std::string& final_save_dir,
    bool start_immediately,
    bool scheduled,
    const std::string& schedule_time_local,
    ConflictPolicy conflict_policy) {
    std::shared_ptr<SpeculativeTransaction> tx;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        auto it = m_pending_txs.find(tx_id);
        if (it == m_pending_txs.end()) {
            return Result<TaskModel>::Err("ERR_NOT_FOUND", "Speculative transaction not found");
        }
        tx = it->second;
    }

    TaskModel accepted_task;
    bool need_fallback_start = false;
    bool is_engine_finished = false;
    {
        std::lock_guard<std::mutex> tx_lk(tx->mu);
        if (tx->cancelled || tx->state == SpeculativeTxState::kConflictRejected) {
            return Result<TaskModel>::Err("ERR_TX_CANCELLED", "Speculative transaction was already cancelled");
        }
        if (tx->accepted) {
            return Result<TaskModel>::Ok(tx->draft_task);
        }

        const bool was_completed = (tx->state == SpeculativeTxState::kCompleted);
        is_engine_finished = tx->engine_finished;
        tx->metrics.t10_user_download_us = QpcNowUs();
        tx->metrics.bytes_before_decision = tx->draft_task.downloaded_bytes;
        tx->accepted = true;
        tx->state = SpeculativeTxState::kAccepted;

        if (!final_filename.empty()) {
            tx->draft_task.file_name = PathSanitizer::SanitizeFileName(final_filename);
        }
        if (!final_save_dir.empty()) {
            tx->draft_task.save_dir = final_save_dir;
        }
        tx->draft_task.conflict_policy = conflict_policy;
        tx->draft_task.scheduled = scheduled;
        tx->draft_task.schedule_time_local = scheduled ? schedule_time_local : "";
        tx->draft_task.user_edited_filename = true;
        tx->draft_task.created_at_ms = NowEpochMs();
        tx->draft_task.updated_at_ms = tx->draft_task.created_at_ms;

        if (!tx->speculative_eligible || (tx->engine_finished && !tx->engine_succeeded)) {
            need_fallback_start = true;
            if (start_immediately) {
                tx->draft_task.error_code.clear();
                tx->draft_task.error_message.clear();
                tx->draft_task.speed_bps = 0;
            }
            tx->draft_task.state = start_immediately ? TaskState::kQueued : TaskState::kPaused;
            tx->draft_task.status_detail = start_immediately ? "Queued" : (scheduled ? "Scheduled" : "Paused");
        } else if (tx->engine_finished && tx->engine_succeeded && was_completed) {
            tx->draft_task.state = TaskState::kCompleted;
            tx->draft_task.speed_bps = 0;
            tx->draft_task.stream_percent = 100.0;
            if (tx->draft_task.completed_at_ms == 0) {
                tx->draft_task.completed_at_ms = NowEpochMs();
            }
            if (tx->draft_task.status_detail.empty()) {
                tx->draft_task.status_detail = "Completed";
            }
        } else if (!start_immediately || scheduled) {
            tx->ctrl->pause_requested.store(true);
            tx->draft_task.state = TaskState::kPaused;
            tx->draft_task.status_detail = scheduled ? "Scheduled" : "Paused";
        } else {
            const TaskState cur_s = tx->draft_task.state;
            if (cur_s != TaskState::kProbing && cur_s != TaskState::kDownloading &&
                cur_s != TaskState::kMuxing && cur_s != TaskState::kVerifying &&
                cur_s != TaskState::kFinalizing) {
                tx->draft_task.state = TaskState::kDownloading;
            }
            if (tx->draft_task.status_detail.empty()) {
                tx->draft_task.status_detail = "Downloading";
            }
        }

        accepted_task = tx->draft_task;
    }

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_deleted_tasks.erase(tx_id);
        m_tasks[tx_id] = accepted_task;
        if (!is_engine_finished) {
            m_active[tx_id] = tx->ctrl;
        }
        m_progress_gen.fetch_add(1, std::memory_order_release);
        m_metadata_gen.fetch_add(1, std::memory_order_release);
        if (need_fallback_start && start_immediately) {
            ProcessQueueLocked();
            m_cv.notify_all();
        }
    }
    m_store.UpsertTask(accepted_task);

    {
        std::lock_guard<std::mutex> tx_lk(tx->mu);
        tx->registered_in_tasks = true;
        tx->metrics.t11_progress_visible_us = QpcNowUs();
        tx->cv.notify_all();
    }
    return Result<TaskModel>::Ok(accepted_task);
}

Result<void> DownloadController::CancelSpeculativeTransaction(const std::string& tx_id) {
    std::shared_ptr<SpeculativeTransaction> tx;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        auto it = m_pending_txs.find(tx_id);
        if (it == m_pending_txs.end()) {
            return Result<void>::Ok();
        }
        tx = it->second;
    }

    std::lock_guard<std::mutex> tx_lk(tx->mu);
    if (tx->accepted) {
        return Result<void>::Err("ERR_ALREADY_ACCEPTED", "Transaction already accepted");
    }
    if (!tx->cancelled) {
        tx->metrics.t12_user_cancel_us = QpcNowUs();
        tx->cancelled = true;
        tx->state = SpeculativeTxState::kCancelled;
        tx->ctrl->cancel_requested.store(true);
        tx->cv.notify_all();
    }
    return Result<void>::Ok();
}

} // namespace radium
