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

size_t DownloadController::CountActiveSlotsLocked() const {
    size_t count = 0;
    for (const auto& [id, ctrl] : m_active) {
        if (!ctrl || ctrl->finished.load() ||
            ctrl->pause_requested.load() || ctrl->cancel_requested.load()) {
            continue;
        }
        auto it = m_tasks.find(id);
        if (it == m_tasks.end()) {
            continue;
        }
        const TaskState s = it->second.state;
        if (s == TaskState::kQueued || s == TaskState::kProbing ||
            s == TaskState::kDownloading || s == TaskState::kMuxing ||
            s == TaskState::kVerifying || s == TaskState::kFinalizing) {
            ++count;
        }
    }
    return count;
}

void DownloadController::RebalanceActivePrioritiesLocked() {
    const uint64_t global_bps = m_global_speed_limit_bps.load(std::memory_order_relaxed);
    if (m_active.size() <= 1) {
        for (auto& [id, ctrl] : m_active) {
            if (ctrl) ctrl->priority_speed_limit_bps.store(0, std::memory_order_relaxed);
        }
        return;
    }

    uint64_t total_weight = 0;
    uint64_t aggregate_bps = 0;
    bool has_mixed_priorities = false;
    int first_prio = -1;
    int highest_prio = static_cast<int>(TaskPriority::kLow);
    for (const auto& [id, ctrl] : m_active) {
        if (!ctrl || ctrl->finished.load(std::memory_order_relaxed)) continue;
        const int prio_int = ctrl->task_priority.load(std::memory_order_relaxed);
        if (first_prio < 0) first_prio = prio_int;
        else if (prio_int != first_prio) has_mixed_priorities = true;
        if (prio_int > highest_prio) highest_prio = prio_int;
        total_weight += TaskPriorityWeight(static_cast<TaskPriority>(prio_int));
        auto tit = m_tasks.find(id);
        if (tit != m_tasks.end()) {
            aggregate_bps += tit->second.speed_bps;
        }
    }

    if (!has_mixed_priorities || total_weight == 0) {
        for (auto& [id, ctrl] : m_active) {
            if (ctrl) ctrl->priority_speed_limit_bps.store(0, std::memory_order_relaxed);
        }
        return;
    }

    for (auto& [id, ctrl] : m_active) {
        if (!ctrl || ctrl->finished.load(std::memory_order_relaxed)) continue;
        const int prio_int = ctrl->task_priority.load(std::memory_order_relaxed);
        const auto prio = static_cast<TaskPriority>(prio_int);
        if (prio_int == highest_prio) {
            // Never artificially cap the highest active priority tier; let it consume
            // full available link / global-limiter capacity.
            ctrl->priority_speed_limit_bps.store(0, std::memory_order_relaxed);
            continue;
        }

        uint64_t share_bps = 0;
        if (global_bps > 0) {
            const uint64_t w = TaskPriorityWeight(prio);
            share_bps = std::max<uint64_t>(16384ULL, (global_bps * w) / total_weight);
        } else if (prio == TaskPriority::kLow) {
            share_bps = (aggregate_bps > 0)
                ? std::max<uint64_t>(65536ULL, aggregate_bps / 4)
                : 262144ULL;
        } else {
            // Normal yielding to an active High task
            share_bps = (aggregate_bps > 0)
                ? std::max<uint64_t>(131072ULL, aggregate_bps / 2)
                : 524288ULL;
        }
        ctrl->priority_speed_limit_bps.store(share_bps, std::memory_order_relaxed);
    }
}

void DownloadController::ProcessQueueLocked() {
    if (m_stopping) {
        return;
    }
    const uint32_t max_conc = m_max_concurrent.load();
    size_t active_slots = CountActiveSlotsLocked();

    // Preempt a lower-priority active task if a higher-priority task is waiting in kQueued
    // and all concurrency slots are currently occupied.
    if (active_slots >= max_conc) {
        int highest_queued_prio = -1;
        for (const auto& [id, t] : m_tasks) {
            if (t.state == TaskState::kQueued && !m_deleted_tasks.count(id) && m_active.find(id) == m_active.end()) {
                highest_queued_prio = std::max(highest_queued_prio, static_cast<int>(t.priority));
            }
        }
        if (highest_queued_prio > static_cast<int>(TaskPriority::kLow)) {
            std::string victim_id;
            int lowest_active_prio = highest_queued_prio;
            for (const auto& [id, ctrl] : m_active) {
                if (!ctrl || ctrl->finished.load(std::memory_order_relaxed) || ctrl->pause_requested.load(std::memory_order_relaxed)) {
                    continue;
                }
                const int aprio = ctrl->task_priority.load(std::memory_order_relaxed);
                if (aprio < lowest_active_prio) {
                    lowest_active_prio = aprio;
                    victim_id = id;
                }
            }
            if (!victim_id.empty()) {
                auto act_it = m_active.find(victim_id);
                auto task_it = m_tasks.find(victim_id);
                if (act_it != m_active.end() && task_it != m_tasks.end()) {
                    act_it->second->pause_requested.store(true, std::memory_order_relaxed);
                    task_it->second.state = TaskState::kQueued;
                    task_it->second.status_detail = "Queued (Preempted by higher priority)";
                    m_metadata_gen.fetch_add(1, std::memory_order_release);
                }
            }
        }
    }
    bool dispatched = false;
    while (active_slots < max_conc) {
        std::string next_id;
        int best_priority = -1;
        int32_t min_order = INT32_MAX;
        int64_t oldest_ts = INT64_MAX;
        for (const auto& [id, t] : m_tasks) {
            if (t.state == TaskState::kQueued &&
                !m_deleted_tasks.count(id) &&
                m_active.find(id) == m_active.end()) {
                const int prio = static_cast<int>(t.priority);
                if (prio > best_priority ||
                    (prio == best_priority &&
                     (t.queue_order < min_order ||
                      (t.queue_order == min_order &&
                       (t.created_at_ms < oldest_ts ||
                        (t.created_at_ms == oldest_ts && id < next_id)))))) {
                    best_priority = prio;
                    min_order = t.queue_order;
                    oldest_ts = t.created_at_ms;
                    next_id = id;
                }
            }
        }
        if (next_id.empty()) {
            break;
        }

        m_tasks[next_id].state = TaskState::kProbing;
        m_tasks[next_id].status_detail = "Connecting...";
        m_metadata_gen.fetch_add(1, std::memory_order_release);
        auto ctrl = std::make_shared<ActiveTaskControl>();
        ctrl->task_speed_limit_bps.store(m_tasks[next_id].speed_limit_bps);
        ctrl->task_priority.store(static_cast<int>(m_tasks[next_id].priority));
        m_active[next_id] = ctrl;
        ctrl->worker_thread = std::thread(&DownloadController::RunTaskWorker, this, next_id, ctrl);
        ++active_slots;
        dispatched = true;
    }
    if (dispatched) {
        RebalanceActivePrioritiesLocked();
    }
}

void DownloadController::ScheduleLoop() {
    std::map<std::string, std::chrono::steady_clock::time_point> retry_schedule;
    bool had_active = false;
    std::string last_queue_hh_mm;
    std::vector<QueueConfig> cached_queues;
    auto last_rebalance_tp = std::chrono::steady_clock::now();
    std::optional<bool> last_keep_alive;

    while (true) {
        std::unique_lock<std::mutex> lock(m_mutex);
        const int wait_ms = m_active.empty() ? 500 : 250;
        m_cv.wait_for(lock, std::chrono::milliseconds(wait_ms), [&]() {
            if (m_stopping) return true;
            if (CountActiveSlotsLocked() < m_max_concurrent.load()) {
                for (const auto& [id, t] : m_tasks) {
                    if (t.state == TaskState::kQueued &&
                        !m_deleted_tasks.count(id) &&
                        m_active.find(id) == m_active.end()) {
                        return true;
                    }
                }
            }
            for (const auto& [id, ctrl] : m_active) {
                if (ctrl->finished.load()) return true;
            }
            return false;
        });
        if (m_stopping) break;

        std::vector<TaskModel> dirty_sched_tasks;
        auto mark_sched_dirty = [&](const TaskModel& tm) {
            for (auto& existing : dirty_sched_tasks) {
                if (existing.task_id == tm.task_id) {
                    existing = tm;
                    return;
                }
            }
            dirty_sched_tasks.push_back(tm);
            m_metadata_gen.fetch_add(1, std::memory_order_release);
        };

        std::vector<std::thread> finished_workers;
        for (auto it = m_active.begin(); it != m_active.end();) {
            if (it->second->finished.load()) {
                if (it->second->worker_thread.joinable()) {
                    finished_workers.emplace_back(std::move(it->second->worker_thread));
                }
                it = m_active.erase(it);
            } else {
                ++it;
            }
        }

        // Workers merge their final state under m_mutex. Joining while holding
        // this lock deadlocks the scheduler when a worker is finishing a pause.
        lock.unlock();
        for (auto& worker : finished_workers) {
            if (worker.joinable()) worker.join();
        }
        lock.lock();

        if (!finished_workers.empty()) {
            RebalanceActivePrioritiesLocked();
        } else if (m_active.size() > 1) {
            auto now_rb = std::chrono::steady_clock::now();
            if (std::chrono::duration_cast<std::chrono::milliseconds>(now_rb - last_rebalance_tp).count() >= 500) {
                last_rebalance_tp = now_rb;
                RebalanceActivePrioritiesLocked();
            }
        }
        if (!m_active.empty()) {
            had_active = true;
        }

        // Fast-path task dispatch: dispatch eligible queued tasks immediately to worker threads
        ProcessQueueLocked();

        // 1. Check for scheduled tasks that reached their local schedule time
        std::string cur_hh_mm;
        if (m_cfg.local_time_override) {
            cur_hh_mm = m_cfg.local_time_override();
        } else {
            auto now_time_t = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
            std::tm local_tm{};
#ifdef _WIN32
            localtime_s(&local_tm, &now_time_t);
#else
            localtime_r(&now_time_t, &local_tm);
#endif
            char time_str[16] = {0};
            std::strftime(time_str, sizeof(time_str), "%H:%M", &local_tm);
            cur_hh_mm = time_str;
        }

        for (auto& [id, t] : m_tasks) {
            // Check scheduled start & stop time strictly on scheduled tasks
            if (t.scheduled) {
                bool in_window = IsTimeInScheduledWindow(cur_hh_mm, t.schedule_time_local, t.schedule_stop_time_local);
                if (t.state == TaskState::kPaused && t.pause_reason != PauseReason::kUser && t.pause_reason != PauseReason::kSystemSuspend && in_window) {
                    t.state = TaskState::kQueued;
                    t.status_detail = "Queued (Schedule Started)";
                    if (t.schedule_stop_time_local.empty()) {
                        // One-shot start schedule has fired
                        t.scheduled = false;
                        t.schedule_time_local.clear();
                    }
                    mark_sched_dirty(t);
                } else if (!in_window && !t.schedule_stop_time_local.empty()) {
                    if (t.state == TaskState::kDownloading || t.state == TaskState::kProbing || t.state == TaskState::kQueued) {
                        auto ait = m_active.find(id);
                        if (ait != m_active.end()) {
                            ait->second->pause_requested.store(true);
                        }
                        t.state = TaskState::kPaused;
                        t.pause_reason = PauseReason::kQueueSchedule;
                        t.status_detail = "Paused (Scheduled Stop " + t.schedule_stop_time_local + ")";
                        // Cleanly expire the schedule once stop time has arrived so it never blocks manual Resume or Retry!
                        t.scheduled = false;
                        t.schedule_time_local.clear();
                        t.schedule_stop_time_local.clear();
                        mark_sched_dirty(t);
                    }
                }
            }
        }

        // 2. Check multi-queue schedules (cached per minute to eliminate redundant repetitive SQLite queries)
        // An empty queue list is a valid cached result. Retrying ListQueues on
        // every 50 ms scheduler pass kept SQLite work inside m_mutex forever
        // for the common no-custom-queues case, blocking AddTask/StartTask from
        // acquiring the controller lock and delaying worker dispatch.
        if (cur_hh_mm != last_queue_hh_mm) {
            lock.unlock();
            auto queues_res = m_store.ListQueues();
            lock.lock();
            if (m_stopping) break;
            if (queues_res.ok()) {
                cached_queues = *queues_res.value;
                last_queue_hh_mm = cur_hh_mm;
            }
        }
        for (const auto& q : cached_queues) {
            if (q.schedule_enabled) {
                bool in_queue_window = IsTimeInScheduledWindow(cur_hh_mm, q.start_time_local, q.stop_time_local);
                if (in_queue_window) {
                    for (auto& [id, t] : m_tasks) {
                        if (t.queue_id == q.queue_id && t.state == TaskState::kPaused &&
                            t.pause_reason != PauseReason::kUser && t.pause_reason != PauseReason::kSystemSuspend && !t.scheduled) {
                            t.state = TaskState::kQueued;
                            t.status_detail = "Queued (Queue Schedule Started)";
                            mark_sched_dirty(t);
                        }
                    }
                } else if (!q.stop_time_local.empty() && cur_hh_mm == q.stop_time_local) {
                    for (auto& [id, t] : m_tasks) {
                        if (t.queue_id == q.queue_id && !t.scheduled &&
                            (t.state == TaskState::kDownloading || t.state == TaskState::kProbing || t.state == TaskState::kQueued)) {
                            auto ait = m_active.find(id);
                            if (ait != m_active.end()) {
                                ait->second->pause_requested.store(true);
                            }
                            t.state = TaskState::kPaused;
                            t.status_detail = "Paused (Queue Scheduled Stop " + q.stop_time_local + ")";
                            mark_sched_dirty(t);
                        }
                    }
                }
            }
        }

        // 3. Exponential backoff auto-retry for transient network errors
        auto now_steady = std::chrono::steady_clock::now();

        const bool want_keep_alive = !m_active.empty() && m_settings.prevent_sleep;
        if (m_settings.quota_max_mb > 0) {
            std::vector<std::pair<std::string, uint64_t>> progress;
            progress.reserve(m_tasks.size());
            for (const auto& [tid, task_ref] : m_tasks) {
                progress.emplace_back(tid, task_ref.downloaded_bytes);
            }
            m_quota.Record(now_steady, progress);
            const uint64_t limit_bytes = m_settings.quota_max_mb * 1024ULL * 1024ULL;
            const auto window = std::chrono::hours(std::max<uint32_t>(1u, m_settings.quota_window_hours));
            if (auto state_chg = m_quota.Check(now_steady, limit_bytes, window)) {
                if (*state_chg) {
                    for (auto& [tid, t] : m_tasks) {
                        if (t.state == TaskState::kDownloading || t.state == TaskState::kProbing || t.state == TaskState::kQueued) {
                            if (auto act = m_active.find(tid); act != m_active.end()) {
                                act->second->pause_requested.store(true);
                            }
                            t.pause_reason = PauseReason::kQuota;
                            t.state = TaskState::kPaused;
                            t.status_detail = "Paused (Quota limit reached)";
                            mark_sched_dirty(t);
                            m_quota.held_task_ids.push_back(tid);
                        }
                    }
                } else {
                    for (const auto& tid : m_quota.held_task_ids) {
                        auto it = m_tasks.find(tid);
                        if (it != m_tasks.end() && it->second.state == TaskState::kPaused && it->second.pause_reason == PauseReason::kQuota) {
                            it->second.pause_reason = PauseReason::kNone;
                            it->second.state = TaskState::kQueued;
                            it->second.status_detail = "Queued (Quota window available)";
                            mark_sched_dirty(it->second);
                        }
                    }
                    m_quota.held_task_ids.clear();
                }
            }
        }
        for (auto& [id, t] : m_tasks) {
            if (t.state == TaskState::kFailed && t.retry_count < m_settings.max_auto_retries) {
                if (IsTransientRetryableError(t.error_code)) {
                    auto rit = retry_schedule.find(id);
                    if (rit == retry_schedule.end()) {
                        uint32_t delay_sec = m_settings.retry_interval_sec * (1u << std::min<uint32_t>(t.retry_count, 6u));
                        retry_schedule[id] = now_steady + std::chrono::seconds(delay_sec);
                        t.status_detail = "Retrying in " + std::to_string(delay_sec) + "s (Attempt " +
                                          std::to_string(t.retry_count + 1) + "/" + std::to_string(m_settings.max_auto_retries) + ")";
                        mark_sched_dirty(t);
                    } else if (now_steady >= rit->second && t.pause_reason != PauseReason::kUser) {
                        retry_schedule.erase(rit);
                        ++t.retry_count;
                        t.state = TaskState::kQueued;
                        t.status_detail = "Queued (Auto-Retry #" + std::to_string(t.retry_count) + ")";
                        t.error_code.clear();
                        t.error_message.clear();
                        mark_sched_dirty(t);
                    }
                }
            } else if (t.state != TaskState::kFailed) {
                retry_schedule.erase(id);
            }
        }

        // 4. Queue / Global Post-Completion Action
        bool do_post_sleep = false;
        bool do_post_shutdown = false;
        if (m_active.empty() && had_active) {
            bool has_pending = false;
            for (const auto& [id, t] : m_tasks) {
                if (t.state == TaskState::kQueued || t.state == TaskState::kProbing ||
                    t.state == TaskState::kDownloading || t.state == TaskState::kMuxing ||
                    t.state == TaskState::kVerifying) {
                    has_pending = true;
                    break;
                }
            }
            if (!has_pending) {
                had_active = false;
                std::string action = m_settings.queue_completion_action;
                if (action == "SLEEP" || action == "SHUTDOWN") {
                    m_settings.queue_completion_action = "NONE";
                    SaveSettingsLocked();
                    RADIUM_LOG_INFO("Controller", "All downloads completed. Executing post-completion action: " + action);
                    do_post_sleep = (action == "SLEEP");
                    do_post_shutdown = (action == "SHUTDOWN");
                }
            }
        }

        ProcessQueueLocked();
        lock.unlock();

        if (!last_keep_alive.has_value() || *last_keep_alive != want_keep_alive) {
            last_keep_alive = want_keep_alive;
            platform::WindowsIntegrations::SetDownloadKeepAlive(want_keep_alive);
        }
        if (!dirty_sched_tasks.empty()) {
            m_store.UpsertTasksBatch(dirty_sched_tasks);
        }
#ifdef _WIN32
        if (do_post_sleep) {
            TriggerSystemSleep();
        } else if (do_post_shutdown) {
            TriggerSystemShutdown();
        }
#else
        (void)do_post_sleep;
        (void)do_post_shutdown;
#endif
    }
}


void SlidingWindowQuota::Record(
    std::chrono::steady_clock::time_point now,
    const std::vector<std::pair<std::string, uint64_t>>& progress) {
    uint64_t total_delta = 0;
    for (const auto& [task_id, current_bytes] : progress) {
        auto it = m_last_bytes.find(task_id);
        uint64_t prev = (it == m_last_bytes.end()) ? current_bytes : it->second;
        m_last_bytes[task_id] = current_bytes;
        if (current_bytes > prev) {
            total_delta += (current_bytes - prev);
        }
    }
    if (total_delta == 0) {
        return;
    }
    if (!m_samples.empty() &&
        now >= m_samples.back().first &&
        (now - m_samples.back().first) < std::chrono::seconds(1)) {
        m_samples.back().second += total_delta;
    } else {
        m_samples.emplace_back(now, total_delta);
    }
}

uint64_t SlidingWindowQuota::Used(
    std::chrono::steady_clock::time_point now,
    std::chrono::steady_clock::duration window) {
    while (!m_samples.empty() && (now - m_samples.front().first) >= window) {
        m_samples.pop_front();
    }
    uint64_t total = 0;
    for (const auto& [ts, bytes] : m_samples) {
        (void)ts;
        total += bytes;
    }
    return total;
}

std::optional<bool> SlidingWindowQuota::Check(
    std::chrono::steady_clock::time_point now,
    uint64_t limit_bytes,
    std::chrono::steady_clock::duration window) {
    const uint64_t used = Used(now, window);
    if (!blocked && used >= limit_bytes) {
        blocked = true;
        return true;
    }
    if (blocked && used < limit_bytes) {
        blocked = false;
        return false;
    }
    return std::nullopt;
}

std::chrono::steady_clock::duration SlidingWindowQuota::RoomIn(
    std::chrono::steady_clock::time_point now,
    uint64_t limit_bytes,
    std::chrono::steady_clock::duration window) {
    uint64_t used = Used(now, window);
    if (used < limit_bytes) {
        return std::chrono::steady_clock::duration::zero();
    }
    for (const auto& [ts, bytes] : m_samples) {
        used = (bytes >= used) ? 0 : (used - bytes);
        if (used < limit_bytes) {
            const auto expiry = ts + window;
            return (expiry > now) ? (expiry - now) : std::chrono::steady_clock::duration::zero();
        }
    }
    return std::chrono::steady_clock::duration::zero();
}


} // namespace radium
