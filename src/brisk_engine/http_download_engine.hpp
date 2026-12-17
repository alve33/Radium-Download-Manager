// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Brisk HTTP Segmented Download Engine
// Direct integration of Brisk's HttpDownloadEngine & HttpDownloadConnection mechanisms:
//   - Dynamic Connection Spawning (1 -> max_connections)
//   - Dynamic Connection Reuse (Work-Stealing Byte-Range Split)
//   - Automatic Stall Detection & Connection Reset
//   - Single-Stream Fallback for Non-Range Servers
//   - Token-Bucket Bandwidth Limiting
#pragma once

#include <atomic>
#include <filesystem>
#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "brisk_engine/segment_scheduler.hpp"
#include "brisk_engine/http_client.hpp"
#include "common/types.hpp"

namespace radium::brisk {

// Learned per-host connection caps (MDM hosts.rs port): after 2 refusals while other
// workers are receiving, caps concurrency for 10 minutes to avoid wasted retries / bans.
class HostLimits {
public:
    static HostLimits& Global();

    std::optional<uint32_t> GetCap(const std::string& host);
    std::optional<uint32_t> RecordRefusal(const std::string& host, uint32_t working);
    void RecordWorking(const std::string& host, uint32_t working);

private:
    struct Learned {
        uint32_t cap{1};
        uint32_t seen{0};
        std::chrono::steady_clock::time_point at{};
    };
    std::mutex m_mu;
    std::unordered_map<std::string, Learned> m_hosts;
};

struct EngineProgress {
    std::string task_id;
    TaskState state{TaskState::kDownloading};
    uint64_t downloaded_bytes{0};
    uint64_t total_bytes{0};
    uint64_t speed_bps{0};
    bool range_supported{false};
    std::string resolved_filename;
    std::string part_path;
    std::string etag;
    std::string last_modified;
    std::string status_detail;
    std::vector<Segment> segments;
};

struct EngineConfig {
    int stall_timeout_ms{3000};       // 3s default for fast stall reset; configurable up to 15000ms
    int max_retries_per_worker{6};
    uint64_t min_split_bytes{131072}; // 128 KiB minimum split remainder
    bool allow_loopback_redirect{false};
    HttpClient::HttpNetworkOptions net_opts{};
};

// Lock-free GCRA (Generic Cell Rate Algorithm) bandwidth limiter with bounded 250ms burst
// allowance (minimum 64 KiB) ported from Prism's limiter.rs.
class TokenBucketLimiter {
public:
    void Consume(size_t bytes, std::atomic<uint64_t>& limit_bps, std::atomic<bool>& stop_flag) {
        const uint64_t rate = limit_bps.load(std::memory_order_relaxed);
        if (rate == 0 || bytes == 0) {
            return;
        }

        // Clamped emission interval & burst window (250ms or at least 64 KiB burst).
        const double emission_sec = static_cast<double>(bytes) / static_cast<double>(rate);
        const int64_t emission_ns = std::max<int64_t>(
            1LL, static_cast<int64_t>(emission_sec * 1'000'000'000.0));
        const int64_t min_burst_ns = static_cast<int64_t>(
            (65536.0 / static_cast<double>(rate)) * 1'000'000'000.0);
        const int64_t tau_ns = std::max<int64_t>(250'000'000LL, min_burst_ns);

        while (!stop_flag.load(std::memory_order_acquire)) {
            const int64_t now_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
                std::chrono::steady_clock::now().time_since_epoch()).count();
            int64_t prev = m_tat_ns.load(std::memory_order_relaxed);
            const int64_t max_allowed_tat = now_ns + tau_ns;
            if (prev > max_allowed_tat) {
                const int64_t excess_ms = (prev - max_allowed_tat) / 1'000'000LL;
                const int sleep_ms = static_cast<int>(std::clamp<int64_t>(excess_ms, 1LL, 25LL));
                std::this_thread::sleep_for(std::chrono::milliseconds(sleep_ms));
                continue;
            }
            const int64_t base = (prev > now_ns) ? prev : now_ns;
            const int64_t next = base + emission_ns;
            if (m_tat_ns.compare_exchange_weak(
                    prev, next, std::memory_order_acq_rel, std::memory_order_relaxed)) {
                return;
            }
        }
    }

private:
    std::atomic<int64_t> m_tat_ns{0};
};

class HttpDownloadEngine {
public:
    explicit HttpDownloadEngine(EngineConfig cfg = {});
    ~HttpDownloadEngine();

    using ProgressCallback = std::function<void(const EngineProgress&)>;

    struct SpeculativeHooks {
        bool use_explicit_part_path{false};
        std::function<bool(std::atomic<bool>& cancel_flag, TaskModel& task_to_commit)> wait_for_acceptance;
        std::function<void(TaskModel& task_to_commit)> sync_before_commit;
    };

    // Executes a synchronous or background download for TaskModel, updating task in place
    // and firing on_progress periodically. Dual token-bucket rate limiting enforces both
    // per-task bandwidth limits and aggregate global bandwidth limits simultaneously.
    Result<std::filesystem::path> ExecuteDownload(
        TaskModel& task,
        std::atomic<bool>& pause_requested,
        std::atomic<bool>& cancel_requested,
        std::atomic<uint64_t>& task_speed_limit_bps,
        ProgressCallback on_progress,
        std::shared_ptr<TokenBucketLimiter> global_limiter = nullptr,
        std::atomic<uint64_t>* global_speed_limit_bps = nullptr,
        const SpeculativeHooks* speculative_hooks = nullptr,
        std::atomic<int>* task_priority = nullptr,
        std::atomic<uint64_t>* priority_speed_limit_bps = nullptr);

private:
    EngineConfig m_cfg;
};

} // namespace radium::brisk
