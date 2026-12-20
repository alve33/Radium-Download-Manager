// SPDX-License-Identifier: Apache-2.0
// Dynamic Connection Spawning & Work-Stealing Range Splitter
#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <utility>
#include <vector>
#include "common/types.hpp"

namespace radium::brisk {

struct LiveSegment {
    uint32_t segment_id{0};
    uint64_t start_offset{0};
    std::atomic<uint64_t> current_offset{0};
    std::atomic<uint64_t> end_offset{0};
    std::atomic<bool> completed{false};
    std::atomic<bool> active_worker{false};
    std::atomic<bool> receiving{false};
    std::atomic<uint64_t> owner_generation{0};
    std::chrono::steady_clock::time_point assigned_at{};
    std::atomic<uint64_t> written_offset{0};
    // Optional active HTTP Range upper bound ([req_start, request_end_hint]) so splits align
    // to keep-alive boundaries without cancelling healthy HTTP streams (UINT64_MAX = unset).
    std::atomic<uint64_t> request_end_hint{(std::numeric_limits<uint64_t>::max)()};
    std::atomic<int64_t> last_data_steady_ms{0};
    // MDM STALL_GAPS adaptive stall detector & per-segment disk_wait pause accounting:
    std::atomic<int64_t> longest_gap_ms{0};
    std::atomic<int64_t> disk_wait_started_ms{0};
    std::atomic<int64_t> disk_wait_accum_ms{0};
    std::atomic<uint64_t> last_speed_bps{0};
    // True while the current HTTP request still uses the pre-split end offset.
    // Prevents repeatedly shrinking one in-flight response before it observes
    // the first split and exits.
    std::atomic<bool> split_pending{false};
    std::atomic<std::atomic<bool>*> active_cancel_flag{nullptr};
    mutable std::mutex write_mu;
    std::vector<std::pair<uint64_t, uint64_t>> extra_written_ranges;

    LiveSegment(uint32_t id, uint64_t start, uint64_t curr, uint64_t end, bool comp = false)
        : segment_id(id),
          start_offset(start),
          current_offset(curr),
          end_offset(end),
          completed(comp),
          written_offset(curr) {}

    void SetRequestEndHint(uint64_t req_end) noexcept {
        request_end_hint.store(req_end, std::memory_order_release);
    }

    void AttachCancelFlag(std::atomic<bool>* flag) noexcept {
        active_cancel_flag.store(flag, std::memory_order_release);
    }

    void DetachCancelFlag() noexcept {
        active_cancel_flag.store(nullptr, std::memory_order_release);
    }

    void SignalPreemptCancel() noexcept {
        if (auto* f = active_cancel_flag.load(std::memory_order_acquire)) {
            f->store(true, std::memory_order_release);
        }
    }

    void ClearRequestEndHint() noexcept {
        request_end_hint.store((std::numeric_limits<uint64_t>::max)(), std::memory_order_release);
    }

    void TouchDataActivity(std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now()) noexcept {
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count();
        const int64_t prev = last_data_steady_ms.exchange(ms, std::memory_order_acq_rel);
        const int64_t dw = disk_wait_accum_ms.exchange(0, std::memory_order_acq_rel);
        if (prev > 0 && ms > prev) {
            const int64_t net_gap = (ms - prev) > dw ? ((ms - prev) - dw) : 0;
            int64_t cur_longest = longest_gap_ms.load(std::memory_order_relaxed);
            while (net_gap > cur_longest &&
                   !longest_gap_ms.compare_exchange_weak(cur_longest, net_gap, std::memory_order_relaxed)) {}
        }
    }

    void PauseForDiskWait(int64_t now_ms) noexcept {
        int64_t expected = 0;
        disk_wait_started_ms.compare_exchange_strong(expected, now_ms, std::memory_order_acq_rel);
    }

    void ResumeFromDiskWait(int64_t now_ms) noexcept {
        const int64_t started = disk_wait_started_ms.exchange(0, std::memory_order_acq_rel);
        if (started > 0 && now_ms > started) {
            disk_wait_accum_ms.fetch_add(now_ms - started, std::memory_order_acq_rel);
        }
    }

    // MDM STALL_GAPS rule: silent for max(min_stall_ms, 4 * longest_gap_ms) excluding disk waits.
    bool IsAdaptiveStalled(int64_t now_ms, int64_t min_stall_ms = 2000) const noexcept {
        const int64_t last = last_data_steady_ms.load(std::memory_order_acquire);
        if (last <= 0 || now_ms <= last) return false;
        int64_t paused = disk_wait_accum_ms.load(std::memory_order_acquire);
        const int64_t ongoing_dw = disk_wait_started_ms.load(std::memory_order_acquire);
        if (ongoing_dw > 0 && now_ms > ongoing_dw) {
            paused += (now_ms - ongoing_dw);
        }
        const int64_t silent = (now_ms - last) > paused ? ((now_ms - last) - paused) : 0;
        const int64_t threshold = std::max<int64_t>(min_stall_ms, 4LL * longest_gap_ms.load(std::memory_order_relaxed));
        return silent >= threshold;
    }

    Segment Snapshot() const {
        return Segment{
            segment_id,
            start_offset,
            current_offset.load(std::memory_order_relaxed),
            end_offset.load(std::memory_order_relaxed),
            completed.load(std::memory_order_relaxed)
        };
    }

    Segment DurableSnapshot() const {
        const uint64_t w = written_offset.load(std::memory_order_acquire);
        const uint64_t e = end_offset.load(std::memory_order_acquire);
        const bool comp = completed.load(std::memory_order_acquire) && (e < start_offset || w > e);
        return Segment{segment_id, start_offset, w, e, comp};
    }
};

class SegmentScheduler {
public:
    SegmentScheduler(uint64_t total_bytes, uint32_t max_connections, uint64_t min_split_bytes = 262144);

    // Initialize either from fresh start (1 initial segment [0, total_bytes-1]) or saved resume segments
    void Initialize(const std::vector<Segment>& existing_segments = {});

    // Pre-calculates balanced contiguous, non-overlapping partitions across initial_connections before workers launch
    void InitializeEquipartition(uint32_t initial_connections);

    // Proportionally spreads existing open/resumed segments across target_connections
    void SpreadOpenSegments(uint32_t target_connections);

    // Converts damaged [start, end) byte intervals into a complete Segment partition with overlap prefix
    static std::vector<Segment> SegmentsForDamagedRanges(
        uint64_t total_bytes,
        std::vector<std::pair<uint64_t, uint64_t>> bad_ranges,
        uint64_t overlap_bytes = 64);

    // Validates that existing_segments forms a complete, non-overlapping partition of [0, total_bytes - 1]
    // with valid cursors, no gaps, no overlaps, and consistent completion flags (FDM-002, TG-01).
    static bool ValidateSegmentPartition(const std::vector<Segment>& segments, uint64_t total_bytes);

    // Claims an existing unassigned incomplete segment, OR dynamically splits the largest active segment
    // (Brisk's Dynamic Connection Spawn & Dynamic Connection Reuse / Work-Stealing).
    std::shared_ptr<LiveSegment> AcquireNextOrStealSegment(bool allow_split);

    // If a secondary worker's Range request is rejected by the server (e.g. 200 OK instead of 206)
    // before any bytes are written, merges the stolen range back into the preceding contiguous segment
    // so the primary worker can complete the transfer without leaving an orphaned segment (BUG-008).
    bool RollbackUnstartedStolenSegment(uint32_t segment_id);

    std::vector<Segment> GetSnapshots() const;
    std::vector<Segment> GetDurableSnapshots() const;
    void MarkWritten(uint32_t segment_id, uint64_t offset, uint64_t length);
    void RewindToWrittenOffsets();
    uint64_t TotalDownloadedBytes() const;
    uint64_t TotalWrittenBytes() const;
    bool AllCompleted() const;
    bool AllWrittenAndCompleted() const;
    size_t ActiveWorkerCount() const;
    size_t ActiveWorkerCountFast() const noexcept { return m_active_workers_approx.load(std::memory_order_relaxed); }
    void RefreshActiveWorkerCountApprox() noexcept;
    bool CanSplitAnySegment() const;
    bool HasIncompleteUnassignedSegment() const;

    // Event-driven worker wakeup & TTFB preemption
    void NotifyAll();
    void CancelAllActiveSegments() const;
    void WaitForWork(int timeout_ms, const std::function<bool()>& stop_pred) const;
    void WaitForCompletionOrTick(int timeout_ms, const std::function<bool()>& stop_pred) const;
    void SetPreemptAfterMs(int64_t ms);
    void SetTailRaceEnabled(bool enabled) noexcept { m_tail_race_enabled.store(enabled, std::memory_order_release); }
    bool IsTailRaceEnabled() const noexcept { return m_tail_race_enabled.load(std::memory_order_acquire); }

    // Concurrency and rate limiting management
    uint32_t GetMaxConnections() const;
    void SetMaxConnections(uint32_t conns);
    void ReduceConnectionsByHalf();
    void ReduceConnectionsStepped();
    void TryRampUpConnections(uint32_t ceiling_conns);
    void ResetConsecutiveFailures();
    void RecordSuccess();
    uint32_t IncrementConsecutiveFailures();
    uint32_t GetConsecutiveFailures() const;

private:
    mutable std::mutex m_mutex;
    mutable std::condition_variable m_cv;
    uint64_t m_total_bytes{0};
    uint32_t m_max_connections{8};
    uint64_t m_min_split_bytes{262144}; // Default 256 KiB min split remainder
    int64_t m_preempt_after_ms{0};
    uint32_t m_next_segment_id{0};
    uint32_t m_consecutive_failures{0};
    uint32_t m_consecutive_successes{0};
    std::atomic<uint32_t> m_active_workers_approx{0};
    std::atomic<bool> m_tail_race_enabled{true};
    std::vector<std::shared_ptr<LiveSegment>> m_segments;
};

} // namespace radium::brisk
