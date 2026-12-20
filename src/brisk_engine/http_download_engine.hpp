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

#include "application/interfaces.hpp"
#include "brisk_engine/host_concurrency_policy.hpp"
#include "brisk_engine/segment_planner.hpp"
#include "brisk_engine/segment_scheduler.hpp"
#include "brisk_engine/http_client.hpp"
#include "common/types.hpp"

namespace radium::brisk {

// Learned per-host connection caps: after repeated refusals while other
// workers are receiving, caps concurrency for 10 minutes to avoid wasted retries / bans.
class HostLimits {
public:
    static HostLimits& Global();

    /// Returns the learned concurrency ceiling for `host`, if active and not expired.
    std::optional<uint32_t> GetCap(const std::string& host);

    /// Records a transient connection refusal while `working` transfers are active;
    /// returns the enforced cap once the refusal threshold is reached.
    std::optional<uint32_t> RecordRefusal(const std::string& host, uint32_t working);

    /// Updates the peak observed concurrent active transfers for `host`.
    void RecordWorking(const std::string& host, uint32_t working);

private:
    policy::EndpointConcurrencyLimiter m_policy;
};

// Cross-download per-server receiving connection tracker.
class OwnConnection {
public:
    explicit OwnConnection(const std::string& server);
    ~OwnConnection();
    OwnConnection(const OwnConnection&) = delete;
    OwnConnection& operator=(const OwnConnection&) = delete;
    OwnConnection(OwnConnection&& other) noexcept;
    OwnConnection& operator=(OwnConnection&&) = delete;

    /// Returns the current number of active transfers to `server` across all tasks.
    static uint32_t OpenCount(const std::string& server);

    /// Blocks until an active transfer to `server` finishes or `timeout_ms` elapses.
    static bool WaitForEnd(const std::string& server, int timeout_ms);

private:
    std::optional<policy::ActiveEndpointRegistry::TransferLease> m_lease;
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
    std::vector<Segment> durable_segments;
};

struct EngineConfig {
    int stall_timeout_ms{3000};       // 3s default for fast stall reset; configurable up to 15000ms
    int max_retries_per_worker{6};
    uint64_t min_split_bytes{131072}; // 128 KiB minimum split remainder
    bool allow_loopback_redirect{false};
    bool tail_race_enabled{true};
    bool single_use_url_auto_detect{true};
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

    // Re-fetches only damaged byte intervals (e.g. corrupt ZIP blocks) via Range requests.
    Result<size_t> RepairDamagedZipRanges(
        const std::string& url,
        const std::filesystem::path& target_path,
        uint64_t total_bytes,
        const std::vector<std::pair<uint64_t, uint64_t>>& damaged_ranges);

    // Automatic block-hash scan -> find damaged ranges without user input -> re-download only those
    // -> splice -> re-verify every repaired block on disk (A1).
    Result<size_t> VerifyAndAutoRepairByBlockHashes(
        const std::string& url,
        const std::filesystem::path& target_path,
        uint64_t total_bytes,
        const std::vector<std::string>& expected_block_sha256s,
        uint64_t block_size,
        std::atomic<bool>& cancel_flag,
        uint64_t& bytes_repaired_out);

private:
    EngineConfig m_cfg;
};

// Concrete application::IDownloadEngine adapter backed by HttpDownloadEngine & HttpClient
class HttpDownloadEngineAdapter final : public application::IDownloadEngine {
public:
    explicit HttpDownloadEngineAdapter(EngineConfig cfg = {})
        : m_cfg(std::move(cfg)) {}

    std::string_view Name() const noexcept override { return "BriskHttpDownloadEngine"; }
    Result<application::DownloadMetadata> Inspect(const application::DownloadRequest& request) override;
    Result<void> Start(const application::DownloadId&) override { return Result<void>::Ok(); }
    Result<void> Pause(const application::DownloadId&) override { return Result<void>::Ok(); }
    Result<void> Resume(const application::DownloadId&) override { return Result<void>::Ok(); }
    Result<void> Cancel(const application::DownloadId&) override { return Result<void>::Ok(); }

private:
    EngineConfig m_cfg;
};

} // namespace radium::brisk
