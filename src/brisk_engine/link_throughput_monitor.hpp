// SPDX-License-Identifier: Apache-2.0
// Thread-safe aggregate throughput tracker and slow-worker recycling predicate.
#pragma once

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <mutex>

namespace radium::brisk::throughput {

/// Tracks peak aggregate download throughput over 1-second windows with
/// exponential decay (7/8 of prior peak) so transient initial bursts decay.
class AggregateThroughputTracker {
public:
    AggregateThroughputTracker() = default;

    void RecordSample(uint64_t cumulative_bytes, bool disk_stalled_recently) {
        const auto now = std::chrono::steady_clock::now();
        std::lock_guard<std::mutex> lock(m_mutex);

        if (!m_initialized) {
            m_initialized = true;
            m_window_start = now;
            m_window_start_bytes = cumulative_bytes;
            return;
        }

        if (cumulative_bytes < m_window_start_bytes) {
            m_window_start = now;
            m_window_start_bytes = cumulative_bytes;
            return;
        }

        const auto elapsed_ms =
            std::chrono::duration_cast<std::chrono::milliseconds>(now - m_window_start)
                .count();
        if (elapsed_ms < 1000) {
            return;
        }

        if (!disk_stalled_recently) {
            const uint64_t delta_bytes = cumulative_bytes - m_window_start_bytes;
            const uint64_t window_bps =
                (delta_bytes * 1000ULL) / static_cast<uint64_t>(elapsed_ms);
            const uint64_t decayed_peak = (m_peak_bps * 7ULL) / 8ULL;
            m_peak_bps = std::max(decayed_peak, window_bps);
        }

        m_window_start = now;
        m_window_start_bytes = cumulative_bytes;
    }

    [[nodiscard]] uint64_t PeakBps() const {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_peak_bps;
    }

private:
    mutable std::mutex m_mutex;
    std::chrono::steady_clock::time_point m_window_start{};
    uint64_t m_window_start_bytes = 0;
    uint64_t m_peak_bps = 0;
    bool m_initialized = false;
};

struct WorkerHealthInput {
    int64_t active_net_ms = 0;
    uint64_t bytes_received = 0;
    uint64_t remaining_bytes = 0;
    uint64_t single_worker_best_bps = 0;
    uint64_t aggregate_best_bps = 0;
    uint32_t active_workers = 0;
    uint32_t consecutive_failures = 0;
    bool rate_limited = false;
    bool disk_stalled_recently = false;
};

/// Returns true if an active worker is significantly underperforming relative
/// to expected per-connection throughput and has at least 2 seconds of work left.
[[nodiscard]] inline bool ShouldRecycleSlowWorker(const WorkerHealthInput& in) noexcept {
    if (in.rate_limited || in.disk_stalled_recently || in.active_net_ms < 2000 ||
        in.active_workers <= 1 || in.consecutive_failures != 0) {
        return false;
    }

    const uint64_t net_bps =
        (in.bytes_received * 1000ULL) / static_cast<uint64_t>(in.active_net_ms);
    if (net_bps == 0) {
        return false;
    }

    const uint64_t expected_per_conn =
        (in.aggregate_best_bps == 0)
            ? in.single_worker_best_bps
            : std::min(in.single_worker_best_bps,
                       std::max(in.aggregate_best_bps, in.single_worker_best_bps) /
                           static_cast<uint64_t>(in.active_workers));

    const uint64_t min_acceptable_bps =
        std::max<uint64_t>(8192ULL, expected_per_conn / 4ULL);

    return net_bps < min_acceptable_bps && (in.remaining_bytes / net_bps) >= 2ULL;
}

}  // namespace radium::brisk::throughput
