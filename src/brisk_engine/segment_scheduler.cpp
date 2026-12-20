// SPDX-License-Identifier: Apache-2.0
#include "brisk_engine/segment_scheduler.hpp"
#include "brisk_engine/segment_partitioner.hpp"
#include "brisk_engine/tail_policy.hpp"
#include "common/logger.hpp"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <mutex>

namespace radium::brisk {

namespace {

uint64_t SchedulerElapsedUs(std::chrono::steady_clock::time_point start,
                            std::chrono::steady_clock::time_point end) {
    return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(end - start).count());
}

static bool RangeTraceEnabled() {
    static const bool enabled = (std::getenv("RADIUM_HTTP_RANGE_TRACE") != nullptr);
    return enabled;
}

class SchedulerTimedLock {
public:
    SchedulerTimedLock(std::mutex& mutex, const char* lock_name, const char* operation)
        : m_lock(mutex, std::defer_lock), m_lock_name(lock_name), m_operation(operation),
          m_enabled(RangeTraceEnabled()) {
        const auto wait_start = m_enabled ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
        m_lock.lock();
        if (m_enabled) {
            m_acquired = std::chrono::steady_clock::now();
            m_wait_us = SchedulerElapsedUs(wait_start, m_acquired);
        }
    }

    ~SchedulerTimedLock() {
        if (!m_enabled) return;
        const auto released = std::chrono::steady_clock::now();
        const uint64_t hold_us = SchedulerElapsedUs(m_acquired, released);
        m_lock.unlock();
        const auto steady_tick_us = std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
        RADIUM_LOG_INFO("HttpRangeTrace", "HTTP_RUNTIME_TRACE {\"event\":\"lock_timing\",\"lock\":\"" +
            std::string(m_lock_name) + "\",\"operation\":\"" + m_operation +
            "\",\"wait_us\":" + std::to_string(m_wait_us) + ",\"hold_us\":" +
            std::to_string(hold_us) + ",\"steady_tick_us\":" + std::to_string(steady_tick_us) + "}");
    }

    SchedulerTimedLock(const SchedulerTimedLock&) = delete;
    SchedulerTimedLock& operator=(const SchedulerTimedLock&) = delete;

private:
    std::unique_lock<std::mutex> m_lock;
    const char* m_lock_name;
    const char* m_operation;
    bool m_enabled{false};
    uint64_t m_wait_us{0};
    std::chrono::steady_clock::time_point m_acquired{};
};

} // namespace

SegmentScheduler::SegmentScheduler(uint64_t total_bytes, uint32_t max_connections, uint64_t min_split_bytes)
    : m_total_bytes(total_bytes),
      m_max_connections(std::clamp(max_connections, 1u, 128u)),
      m_min_split_bytes(std::max<uint64_t>(4096, min_split_bytes)) {}

bool SegmentScheduler::ValidateSegmentPartition(const std::vector<Segment>& segments, uint64_t total_bytes) {
    if (segments.empty()) return false;
    if (total_bytes == 0) return false;

    // Check for duplicate segment IDs
    std::vector<uint32_t> ids;
    ids.reserve(segments.size());
    for (const auto& s : segments) ids.push_back(s.segment_id);
    std::sort(ids.begin(), ids.end());
    if (std::adjacent_find(ids.begin(), ids.end()) != ids.end()) {
        return false;
    }

    // Sort a copy by start_offset
    std::vector<Segment> sorted = segments;
    std::sort(sorted.begin(), sorted.end(), [](const Segment& a, const Segment& b) {
        return a.start_offset < b.start_offset;
    });

    if (sorted.front().start_offset != 0) {
        return false; // Does not start at byte 0
    }
    if (sorted.back().end_offset != total_bytes - 1) {
        return false; // Does not end at total_bytes - 1
    }

    for (size_t i = 0; i < sorted.size(); ++i) {
        const auto& s = sorted[i];
        if (s.start_offset > s.end_offset) return false;
        if (s.end_offset >= total_bytes) return false;

        // Cursor bounds: start_offset <= current_offset <= end_offset + 1
        if (s.current_offset < s.start_offset || s.current_offset > (s.end_offset + 1)) {
            return false;
        }

        // Completion flag consistency
        bool is_fully_read = (s.current_offset == s.end_offset + 1);
        if (s.completed && !is_fully_read) {
            return false; // Marked completed prematurely without full bytes
        }

        if (i > 0) {
            // Guard arithmetic against integer overflow
            if (sorted[i - 1].end_offset == UINT64_MAX) return false;
            // No gaps and no overlaps: start must be exactly end_offset + 1
            if (s.start_offset != sorted[i - 1].end_offset + 1) {
                return false;
            }
        }
    }

    return true;
}

void SegmentScheduler::Initialize(const std::vector<Segment>& existing_segments) {
    SchedulerTimedLock lock(m_mutex, "scheduler_state", "Initialize");
    m_segments.clear();
    m_next_segment_id = 0;

    if (!existing_segments.empty() && ValidateSegmentPartition(existing_segments, m_total_bytes)) {
        for (const auto& s : existing_segments) {
            // XDM normalizeRestoredChunks: a crash or pause right after writing the last byte
            // of a chunk persists current_offset == end_offset + 1 but completed == false.
            // Normalize it to completed = true so resume never leaves it in an incomplete state.
            bool is_complete = s.completed || (s.current_offset > s.end_offset);
            auto live = std::make_shared<LiveSegment>(
                s.segment_id, s.start_offset, s.current_offset, s.end_offset, is_complete);
            m_segments.push_back(live);
            if (s.segment_id >= m_next_segment_id) {
                m_next_segment_id = s.segment_id + 1;
            }
        }
        return;
    }

    // Brisk Dynamic Connection Spawn: start with a single segment covering [0, total_bytes - 1]
    uint64_t end = (m_total_bytes > 0) ? (m_total_bytes - 1) : 0;
    m_segments.push_back(std::make_shared<LiveSegment>(m_next_segment_id++, 0, 0, end, false));
}

void SegmentScheduler::InitializeEquipartition(uint32_t initial_connections) {
    SchedulerTimedLock lock(m_mutex, "scheduler_state", "InitializeEquipartition");
    m_segments.clear();
    m_next_segment_id = 0;

    if (m_total_bytes == 0) {
        m_segments.push_back(std::make_shared<LiveSegment>(m_next_segment_id++, 0, 0, 0, false));
        return;
    }

    uint32_t conns = std::clamp(initial_connections, 1u, m_max_connections);
    // Ensure each partition is at least min_split_bytes (or total_bytes if smaller)
    if (m_min_split_bytes > 0 && conns > 1) {
        while (conns > 1 && (m_total_bytes / conns) < m_min_split_bytes) {
            --conns;
        }
    }

    uint64_t base_chunk = m_total_bytes / conns;
    uint64_t remainder = m_total_bytes % conns;
    uint64_t current_offset = 0;

    for (uint32_t i = 0; i < conns; ++i) {
        uint64_t chunk_len = base_chunk + (i < remainder ? 1ULL : 0ULL);
        uint64_t seg_start = current_offset;
        uint64_t seg_end = (i == conns - 1) ? (m_total_bytes - 1) : (seg_start + chunk_len - 1);
        current_offset = seg_end + 1;

        m_segments.push_back(std::make_shared<LiveSegment>(
            m_next_segment_id++, seg_start, seg_start, seg_end, false));
    }
}

std::shared_ptr<LiveSegment> SegmentScheduler::AcquireNextOrStealSegment(bool allow_split) {
    SchedulerTimedLock lock(m_mutex, "scheduler_state", "AcquireNextOrStealSegment");

    // 1. First check if there is any existing incomplete segment with no active worker (e.g. on start or resume)
    for (auto& seg : m_segments) {
        if (!seg->completed.load() && !seg->active_worker.load()) {
            uint64_t curr = seg->current_offset.load();
            uint64_t end = seg->end_offset.load();
            if (curr <= end) {
                seg->active_worker.store(true);
                seg->receiving.store(false);
                seg->assigned_at = std::chrono::steady_clock::now();
                seg->owner_generation.fetch_add(1, std::memory_order_acq_rel);
                RefreshActiveWorkerCountApprox();
                return seg;
            } else {
                seg->completed.store(true);
            }
        }
    }

    // 1b. TTFB Preemption: if an active segment has not received any bytes after m_preempt_after_ms,
    //     a free worker takes it over.
    if (m_preempt_after_ms > 0) {
        const auto now_tp = std::chrono::steady_clock::now();
        for (auto& seg : m_segments) {
            if (!seg->completed.load() && seg->active_worker.load() && !seg->receiving.load() &&
                seg->assigned_at.time_since_epoch().count() > 0) {
                const auto waited_ms = std::chrono::duration_cast<std::chrono::milliseconds>(now_tp - seg->assigned_at).count();
                if (waited_ms >= m_preempt_after_ms && seg->current_offset.load() <= seg->end_offset.load()) {
                    SchedulerTimedLock write_lock(seg->write_mu, "segment_write", "preempt");
                    if (!seg->completed.load() && seg->active_worker.load() && !seg->receiving.load() &&
                        seg->current_offset.load() <= seg->end_offset.load()) {
                        seg->ClearRequestEndHint();
                        seg->split_pending.store(false, std::memory_order_release);
                        seg->assigned_at = now_tp;
                        seg->owner_generation.fetch_add(1, std::memory_order_acq_rel);
                        seg->SignalPreemptCancel();
                        return seg;
                    }
                }
            }
        }
    }

    // 1c. Tail Takeover (zero duplicate bytes): when a quiet or adaptive-stalled segment
    //     is holding up completion while other segments received recently, take it over
    //     from written_offset without losing progress.
    {
        const int64_t now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
        std::vector<TailCandidate> candidates;
        bool peer_recent = false;
        uint32_t active_segs = 0;
        for (const auto& seg : m_segments) {
            if (seg->completed.load()) continue;
            if (seg->active_worker.load()) ++active_segs;
            const uint64_t w = seg->written_offset.load(std::memory_order_acquire);
            const uint64_t e = seg->end_offset.load(std::memory_order_acquire);
            if (w > e) continue;
            const int64_t last = seg->last_data_steady_ms.load(std::memory_order_acquire);
            const int64_t silent = (last > 0 && now_ms > last) ? (now_ms - last) : 0;
            if (last > 0 && silent < 500) peer_recent = true;
            TailCandidate tc;
            tc.segment_id = seg->segment_id;
            tc.remaining_bytes = (e - w) + 1ULL;
            tc.silent_ms = silent;
            tc.receiving = seg->receiving.load(std::memory_order_acquire);
            tc.adaptive_stalled = seg->IsAdaptiveStalled(now_ms, 2000);
            tc.written_offset = w;
            tc.end_offset = e;
            candidates.push_back(tc);
        }
        const uint32_t free_workers = (m_max_connections > active_segs) ? (m_max_connections - active_segs) : 0;
        const uint64_t dup_budget = m_tail_race_enabled.load(std::memory_order_acquire)
                                        ? ComputeTailRaceBudgetBytes(m_total_bytes)
                                        : 0ULL;
        const TailDecision td = DecideTailAction(
            candidates, free_workers, active_segs,
            /*duplicate_budget_left=*/dup_budget, peer_recent,
            /*takeover_enabled=*/true,
            /*race_enabled=*/m_tail_race_enabled.load(std::memory_order_acquire));
        if (td.action == TailAction::kTakeover) {
            for (auto& seg : m_segments) {
                if (seg->segment_id != td.segment_id || seg->completed.load()) continue;
                SchedulerTimedLock write_lock(seg->write_mu, "segment_write", "tail_takeover");
                const uint64_t w = seg->written_offset.load(std::memory_order_acquire);
                const uint64_t e = seg->end_offset.load(std::memory_order_acquire);
                if (!seg->completed.load() && w <= e) {
                    seg->ClearRequestEndHint();
                    seg->split_pending.store(false, std::memory_order_release);
                    seg->current_offset.store(w, std::memory_order_release);
                    seg->assigned_at = std::chrono::steady_clock::now();
                    seg->owner_generation.fetch_add(1, std::memory_order_acq_rel);
                    seg->SignalPreemptCancel();
                    return seg;
                }
            }
        }
    }

    if (!allow_split || m_total_bytes == 0) {
        return nullptr;
    }

    // Count active workers
    uint32_t active_count = 0;
    for (const auto& seg : m_segments) {
        if (seg->active_worker.load() && !seg->completed.load()) {
            ++active_count;
        }
    }
    if (active_count >= m_max_connections) {
        return nullptr;
    }

    // 2. Brisk Work-Stealing / Dynamic Connection Reuse:
    //    Find the active segment with the largest remaining byte range >= 2 * min_separation.
    //    Prefer segments that do NOT have a pending split in flight.
    //    Only if no non-pending segment can be bisected, fall back to a pending segment
    //    that holds a massive remaining backlog (>= 8 * min_separation).
    std::shared_ptr<LiveSegment> best_victim = nullptr;
    uint64_t max_remaining = 0;

    // Dynamic Range Splitting (Adaptive High-Velocity Bisection):
    // Ramps up connections aggressively down to 64 KiB so all workers immediately saturate available bandwidth.
    // In steady state, allows bisecting down to 128 KiB to eradicate the straggler problem near completion.
    uint64_t floor_bytes = 16384ULL;
    uint64_t min_separation = (std::max<uint64_t>)(m_min_split_bytes, floor_bytes);

    auto worth_splitting = [&](const std::shared_ptr<LiveSegment>& seg, uint64_t rem) -> bool {
        if (active_count == 0) return true;
        const uint64_t spd = seg->last_speed_bps.load(std::memory_order_relaxed);
        if (spd == 0) return true;
        const uint64_t left_ms = (rem * 1000ULL) / spd;
        const uint64_t min_worth_ms = static_cast<uint64_t>(std::max<int64_t>(40, m_preempt_after_ms * 2));
        return left_ms >= min_worth_ms;
    };

    // Pass 1: candidate segments without split_pending.
    // Pick the segment that would finish LAST (longest ETA = remaining / speed),
    // falling back to largest remaining bytes when speed is not yet measured.
    uint64_t best_eta_ms = 0;
    auto estimated_eta_ms = [](const std::shared_ptr<LiveSegment>& seg, uint64_t rem) -> uint64_t {
        const uint64_t spd = seg->last_speed_bps.load(std::memory_order_relaxed);
        if (spd == 0) return 0; // unknown speed: compare by remaining bytes
        return (rem * 1000ULL) / spd;
    };
    auto is_better_victim = [&](const std::shared_ptr<LiveSegment>& seg, uint64_t rem) -> bool {
        if (!best_victim) return true;
        const uint64_t eta = estimated_eta_ms(seg, rem);
        if (eta > 0 && best_eta_ms > 0) {
            return (eta != best_eta_ms) ? (eta > best_eta_ms) : (rem > max_remaining);
        }
        if (eta > 0 && best_eta_ms == 0) return true;
        if (eta == 0 && best_eta_ms > 0) return false;
        return rem > max_remaining;
    };

    for (auto& seg : m_segments) {
        if (seg->completed.load() || seg->split_pending.load()) continue;
        uint64_t curr = seg->current_offset.load();
        uint64_t end = seg->end_offset.load();
        if (end > curr) {
            uint64_t rem = end - curr + 1;
            if (rem >= 2 * min_separation && worth_splitting(seg, rem) && is_better_victim(seg, rem)) {
                max_remaining = rem;
                best_eta_ms = estimated_eta_ms(seg, rem);
                best_victim = seg;
            }
        }
    }

    // Pass 2: fall back to segments with split_pending.
    // During initial concurrency ramp-up (active_count + 1 < m_max_connections), allow bisecting
    // an in-flight pending segment if its remaining backlog is larger than any un-pending candidate
    // (rem >= 2 * min_separation and rem > max_remaining) so concurrency scales across a balanced
    // bisection tree rather than a severely skewed tail-splitting cascade.
    // During steady-state (all connections already spawned), require a massive backlog (>= 8 * min_separation)
    // to strictly prevent repeated resplits and connection churn near completion.
    const uint64_t pending_threshold = (active_count + 1 < m_max_connections)
        ? (2 * min_separation)
        : (8 * min_separation);

    for (auto& seg : m_segments) {
        if (seg->completed.load()) continue;
        if (!seg->split_pending.load()) continue; // already evaluated in Pass 1
        uint64_t curr = seg->current_offset.load();
        uint64_t end = seg->end_offset.load();
        if (end > curr) {
            uint64_t rem = end - curr + 1;
            if (rem >= pending_threshold && rem > max_remaining && worth_splitting(seg, rem)) {
                max_remaining = rem;
                best_victim = seg;
            }
        }
    }

    if (!best_victim) {
        return nullptr;
    }

    SchedulerTimedLock write_lock(best_victim->write_mu, "segment_write", "split");
    uint64_t curr = best_victim->current_offset.load();
    uint64_t old_end = best_victim->end_offset.load();
    if (old_end <= curr) {
        return nullptr;
    }
    uint64_t rem = old_end - curr + 1;
    if (rem < 2 * min_separation) {
        return nullptr;
    }

    uint64_t split_start = 0;
    bool aligned_to_request_hint = false;
    const uint64_t hint_end = best_victim->request_end_hint.load(std::memory_order_acquire);
    constexpr uint64_t kNoHint = (std::numeric_limits<uint64_t>::max)();
    if (hint_end != kNoHint && hint_end >= curr && hint_end < old_end) {
        const uint64_t candidate = hint_end + 1ULL;
        const uint64_t right_rem = (old_end >= candidate) ? (old_end - candidate + 1ULL) : 0ULL;
        if (candidate > curr && right_rem >= min_separation) {
            split_start = candidate;
            aligned_to_request_hint = true;
        }
    }

    if (!aligned_to_request_hint) {
        uint64_t raw_mid = curr + (rem / 2);
        // Align split point to 4096-byte page boundary if possible
        split_start = (raw_mid + 4095ULL) & ~4095ULL;
        if (split_start <= curr + min_separation || split_start + min_separation > old_end + 1) {
            split_start = raw_mid;
        }
        if (split_start <= curr + min_separation || split_start >= old_end) {
            return nullptr;
        }
    }

    // Atomically shrink victim's end_offset to split_start - 1 while holding write_mu
    best_victim->end_offset.store(split_start - 1);

    // Double check that victim has not concurrently advanced past split_start
    if (best_victim->current_offset.load() >= split_start) {
        best_victim->end_offset.store(old_end);
        return nullptr;
    }

    // Mark split_pending only when an active unwindowed request still needs to observe the shrink
    best_victim->split_pending.store(!aligned_to_request_hint);

    auto stolen = std::make_shared<LiveSegment>(
        m_next_segment_id++, split_start, split_start, old_end, false);
    stolen->active_worker.store(true);
    stolen->receiving.store(false);
    stolen->assigned_at = std::chrono::steady_clock::now();
    stolen->owner_generation.store(1, std::memory_order_relaxed);
    m_segments.push_back(stolen);
    RefreshActiveWorkerCountApprox();
    if (RangeTraceEnabled()) {
        const auto event_tick_us = std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
        RADIUM_LOG_INFO("HttpRangeTrace", "HTTP_RUNTIME_TRACE {\"event\":\"range_split\",\"parent_segment\":" +
            std::to_string(best_victim->segment_id) + ",\"child_segment\":" + std::to_string(stolen->segment_id) +
            ",\"parent_start\":" + std::to_string(curr) + ",\"parent_old_end\":" + std::to_string(old_end) +
            ",\"parent_new_end\":" + std::to_string(split_start - 1) + ",\"child_start\":" +
            std::to_string(split_start) + ",\"child_end\":" + std::to_string(old_end) +
            ",\"steady_tick_us\":" + std::to_string(event_tick_us) + "}");
    }
    return stolen;
}

bool SegmentScheduler::RollbackUnstartedStolenSegment(uint32_t segment_id) {
    SchedulerTimedLock lock(m_mutex, "scheduler_state", "RollbackUnstartedStolenSegment");
    auto it = std::find_if(m_segments.begin(), m_segments.end(), [&](const std::shared_ptr<LiveSegment>& s) {
        return s->segment_id == segment_id;
    });
    if (it == m_segments.end()) return false;

    auto victim = *it;
    uint64_t start = victim->start_offset;
    uint64_t curr = victim->current_offset.load();
    uint64_t end = victim->end_offset.load();

    // Can only merge back into predecessor if no bytes were written in this stolen segment
    if (curr != start || start == 0) {
        victim->active_worker.store(false);
        return false;
    }

    for (auto& pred : m_segments) {
        if (pred->segment_id != segment_id && pred->end_offset.load() + 1 == start && !pred->completed.load()) {
            SchedulerTimedLock pred_lock(pred->write_mu, "segment_write", "rollback");
            pred->end_offset.store(end);
            pred->split_pending.store(false);
            m_segments.erase(it);
            RefreshActiveWorkerCountApprox();
            m_cv.notify_all();
            return true;
        }
    }
    victim->active_worker.store(false);
    return false;
}

std::vector<Segment> SegmentScheduler::GetSnapshots() const {
    SchedulerTimedLock lock(m_mutex, "scheduler_state", "GetSnapshots");
    std::vector<Segment> out;
    out.reserve(m_segments.size());
    for (const auto& s : m_segments) {
        out.push_back(s->Snapshot());
    }
    std::sort(out.begin(), out.end(), [](const Segment& a, const Segment& b) {
        return a.start_offset < b.start_offset;
    });
    return out;
}

std::vector<Segment> SegmentScheduler::GetDurableSnapshots() const {
    SchedulerTimedLock lock(m_mutex, "scheduler_state", "GetDurableSnapshots");
    std::vector<Segment> out;
    out.reserve(m_segments.size());
    for (const auto& s : m_segments) {
        out.push_back(s->DurableSnapshot());
    }
    std::sort(out.begin(), out.end(), [](const Segment& a, const Segment& b) {
        return a.start_offset < b.start_offset;
    });
    return out;
}

void SegmentScheduler::MarkWritten(uint32_t segment_id, uint64_t offset, uint64_t length) {
    if (length == 0) {
        return;
    }
    std::shared_ptr<LiveSegment> target;
    {
        SchedulerTimedLock lock(m_mutex, "scheduler_state", "MarkWritten");
        for (const auto& s : m_segments) {
            if (s->segment_id == segment_id) {
                target = s;
                break;
            }
        }
        if (!target) {
            for (const auto& s : m_segments) {
                if (offset >= s->start_offset && offset <= s->end_offset.load(std::memory_order_relaxed)) {
                    target = s;
                    break;
                }
            }
        }
    }
    if (!target) {
        return;
    }
    std::lock_guard<std::mutex> write_lock(target->write_mu);
    uint64_t w = target->written_offset.load(std::memory_order_relaxed);
    const uint64_t write_end_excl = offset + length;
    if (write_end_excl <= w) {
        return;
    }
    if (offset <= w) {
        w = write_end_excl;
    } else {
        target->extra_written_ranges.emplace_back(offset, write_end_excl);
        std::sort(target->extra_written_ranges.begin(), target->extra_written_ranges.end());
    }
    if (!target->extra_written_ranges.empty()) {
        std::vector<std::pair<uint64_t, uint64_t>> remaining;
        remaining.reserve(target->extra_written_ranges.size());
        for (const auto& [rs, re] : target->extra_written_ranges) {
            if (re <= w) {
                continue;
            }
            if (rs <= w) {
                w = re;
            } else if (!remaining.empty() && rs <= remaining.back().second) {
                remaining.back().second = (std::max)(remaining.back().second, re);
            } else {
                remaining.emplace_back(rs, re);
            }
        }
        target->extra_written_ranges = std::move(remaining);
    }
    target->written_offset.store(w, std::memory_order_release);
}

void SegmentScheduler::RewindToWrittenOffsets() {
    SchedulerTimedLock lock(m_mutex, "scheduler_state", "RewindToWrittenOffsets");
    for (const auto& s : m_segments) {
        std::lock_guard<std::mutex> write_lock(s->write_mu);
        const uint64_t w = s->written_offset.load(std::memory_order_acquire);
        const uint64_t end = s->end_offset.load(std::memory_order_acquire);
        s->current_offset.store(w, std::memory_order_release);
        s->completed.store((end < s->start_offset) || (w > end), std::memory_order_release);
        s->active_worker.store(false, std::memory_order_release);
        s->receiving.store(false, std::memory_order_release);
        s->split_pending.store(false, std::memory_order_release);
        s->ClearRequestEndHint();
    }
}

uint64_t SegmentScheduler::TotalDownloadedBytes() const {
    SchedulerTimedLock lock(m_mutex, "scheduler_state", "TotalDownloadedBytes");
    uint64_t sum = 0;
    for (const auto& s : m_segments) {
        uint64_t start = s->start_offset;
        uint64_t curr = s->current_offset.load(std::memory_order_relaxed);
        uint64_t end = s->end_offset.load(std::memory_order_relaxed);
        if (s->completed.load(std::memory_order_relaxed) || curr > end) {
            if (end >= start) sum += (end - start + 1);
        } else if (curr > start) {
            sum += (curr - start);
        }
    }
    return sum;
}

uint64_t SegmentScheduler::TotalWrittenBytes() const {
    SchedulerTimedLock lock(m_mutex, "scheduler_state", "TotalWrittenBytes");
    uint64_t sum = 0;
    for (const auto& s : m_segments) {
        const uint64_t start = s->start_offset;
        const uint64_t written = s->written_offset.load(std::memory_order_acquire);
        const uint64_t end = s->end_offset.load(std::memory_order_acquire);
        if (written > end) {
            if (end >= start) sum += (end - start + 1);
        } else if (written > start) {
            sum += (written - start);
        }
    }
    return sum;
}

bool SegmentScheduler::AllCompleted() const {
    SchedulerTimedLock lock(m_mutex, "scheduler_state", "AllCompleted");
    if (m_segments.empty()) return false;
    for (const auto& s : m_segments) {
        if (!s->completed.load(std::memory_order_relaxed)) return false;
    }
    return true;
}

bool SegmentScheduler::AllWrittenAndCompleted() const {
    SchedulerTimedLock lock(m_mutex, "scheduler_state", "AllWrittenAndCompleted");
    if (m_segments.empty()) return false;
    for (const auto& s : m_segments) {
        const uint64_t w = s->written_offset.load(std::memory_order_acquire);
        const uint64_t e = s->end_offset.load(std::memory_order_acquire);
        if (!s->completed.load(std::memory_order_acquire) || (e >= s->start_offset && w <= e)) {
            return false;
        }
    }
    return true;
}

size_t SegmentScheduler::ActiveWorkerCount() const {
    return m_active_workers_approx.load(std::memory_order_relaxed);
}

void SegmentScheduler::RefreshActiveWorkerCountApprox() noexcept {
    uint32_t count = 0;
    for (const auto& s : m_segments) {
        if (s->active_worker.load(std::memory_order_relaxed) && !s->completed.load(std::memory_order_relaxed)) {
            ++count;
        }
    }
    m_active_workers_approx.store(count, std::memory_order_relaxed);
}

bool SegmentScheduler::HasIncompleteUnassignedSegment() const {
    SchedulerTimedLock lock(m_mutex, "scheduler_state", "HasIncompleteUnassignedSegment");
    for (const auto& seg : m_segments) {
        if (!seg->completed.load() && !seg->active_worker.load()) {
            if (seg->current_offset.load() <= seg->end_offset.load()) {
                return true;
            }
        }
    }
    return false;
}

bool SegmentScheduler::CanSplitAnySegment() const {
    SchedulerTimedLock lock(m_mutex, "scheduler_state", "CanSplitAnySegment");
    uint32_t active_count = 0;
    for (const auto& s : m_segments) {
        if (s->active_worker.load(std::memory_order_relaxed) && !s->completed.load(std::memory_order_relaxed)) {
            ++active_count;
        }
    }
    if (active_count >= m_max_connections) {
        return false;
    }
    uint64_t floor_bytes = 16384ULL;
    uint64_t min_separation = (std::max<uint64_t>)(m_min_split_bytes, floor_bytes);
    const uint64_t pending_threshold = (active_count + 1 < m_max_connections)
        ? (2 * min_separation)
        : (8 * min_separation);

    for (const auto& s : m_segments) {
        if (s->completed.load(std::memory_order_relaxed)) continue;
        uint64_t curr = s->current_offset.load(std::memory_order_relaxed);
        uint64_t end = s->end_offset.load(std::memory_order_relaxed);
        if (end > curr) {
            uint64_t rem = end - curr + 1;
            uint64_t needed = s->split_pending.load(std::memory_order_relaxed)
                ? pending_threshold
                : (2 * min_separation);
            if (rem >= needed) {
                return true;
            }
        }
    }
    return false;
}

void SegmentScheduler::NotifyAll() {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_cv.notify_all();
}

void SegmentScheduler::CancelAllActiveSegments() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    for (const auto& s : m_segments) {
        if (s) {
            s->SignalPreemptCancel();
        }
    }
}

void SegmentScheduler::WaitForCompletionOrTick(int timeout_ms, const std::function<bool()>& stop_pred) const {
    std::unique_lock<std::mutex> lock(m_mutex);
    m_cv.wait_for(lock, std::chrono::milliseconds(timeout_ms), [&]() {
        if (stop_pred && stop_pred()) {
            return true;
        }
        if (m_segments.empty()) {
            return false;
        }
        for (const auto& s : m_segments) {
            if (!s->completed.load(std::memory_order_relaxed)) {
                return false;
            }
        }
        return true;
    });
}

void SegmentScheduler::WaitForWork(int timeout_ms, const std::function<bool()>& stop_pred) const {
    std::unique_lock<std::mutex> lk(m_mutex);
    m_cv.wait_for(lk, std::chrono::milliseconds(timeout_ms), [&]() {
        if (stop_pred && stop_pred()) return true;
        if (m_segments.empty()) return false;
        bool all_done = true;
        uint32_t active_count = 0;
        for (const auto& s : m_segments) {
            bool done = s->completed.load(std::memory_order_relaxed);
            if (!done) {
                all_done = false;
                if (!s->active_worker.load(std::memory_order_relaxed)) {
                    if (s->current_offset.load(std::memory_order_relaxed) <= s->end_offset.load(std::memory_order_relaxed)) {
                        return true;
                    }
                } else {
                    ++active_count;
                }
            }
        }
        if (all_done) return true;
        if (active_count < m_max_connections && m_total_bytes > 0) {
            uint64_t floor_bytes = 16384ULL;
            uint64_t min_separation = (std::max<uint64_t>)(m_min_split_bytes, floor_bytes);
            const uint64_t pending_threshold = (active_count + 1 < m_max_connections)
                ? (2 * min_separation)
                : (8 * min_separation);
            for (const auto& s : m_segments) {
                if (s->completed.load(std::memory_order_relaxed)) continue;
                uint64_t curr = s->current_offset.load(std::memory_order_relaxed);
                uint64_t end = s->end_offset.load(std::memory_order_relaxed);
                if (end > curr) {
                    uint64_t rem = end - curr + 1;
                    uint64_t needed = s->split_pending.load(std::memory_order_relaxed)
                        ? pending_threshold
                        : (2 * min_separation);
                    if (rem >= needed) {
                        return true;
                    }
                }
            }
        }
        return false;
    });
}

void SegmentScheduler::SetPreemptAfterMs(int64_t ms) {
    SchedulerTimedLock lock(m_mutex, "scheduler_state", "SetPreemptAfterMs");
    m_preempt_after_ms = ms;
}

uint32_t SegmentScheduler::GetMaxConnections() const {
    SchedulerTimedLock lock(m_mutex, "scheduler_state", "GetMaxConnections");
    return m_max_connections;
}

void SegmentScheduler::SetMaxConnections(uint32_t conns) {
    SchedulerTimedLock lock(m_mutex, "scheduler_state", "SetMaxConnections");
    m_max_connections = std::clamp(conns, 1u, 128u);
}

void SegmentScheduler::ReduceConnectionsByHalf() {
    SchedulerTimedLock lock(m_mutex, "scheduler_state", "ReduceConnectionsByHalf");
    m_max_connections = std::max(1u, m_max_connections / 2u);
    m_consecutive_successes = 0;
}

void SegmentScheduler::ReduceConnectionsStepped() {
    SchedulerTimedLock lock(m_mutex, "scheduler_state", "ReduceConnectionsStepped");
    // Conservative multi-tier backdown: 32 -> 16 -> 8 -> 4 -> 3 -> 2 -> 1
    // Rather than immediately halving from 3 to 1 or 4 to 2 to 1, gracefully descend
    if (m_max_connections > 8) {
        m_max_connections /= 2u;
    } else if (m_max_connections > 3) {
        m_max_connections -= 1u;
    } else if (m_max_connections > 1) {
        m_max_connections -= 1u;
    }
    m_consecutive_successes = 0;
}

void SegmentScheduler::TryRampUpConnections(uint32_t ceiling_conns) {
    SchedulerTimedLock lock(m_mutex, "scheduler_state", "TryRampUpConnections");
    if (m_max_connections < ceiling_conns) {
        ++m_max_connections;
    }
    m_consecutive_successes = 0;
}

void SegmentScheduler::ResetConsecutiveFailures() {
    SchedulerTimedLock lock(m_mutex, "scheduler_state", "ResetConsecutiveFailures");
    m_consecutive_failures = 0;
}

void SegmentScheduler::RecordSuccess() {
    SchedulerTimedLock lock(m_mutex, "scheduler_state", "RecordSuccess");
    m_consecutive_failures = 0;
    ++m_consecutive_successes;
}

uint32_t SegmentScheduler::IncrementConsecutiveFailures() {
    SchedulerTimedLock lock(m_mutex, "scheduler_state", "IncrementConsecutiveFailures");
    return ++m_consecutive_failures;
}

uint32_t SegmentScheduler::GetConsecutiveFailures() const {
    SchedulerTimedLock lock(m_mutex, "scheduler_state", "GetConsecutiveFailures");
    return m_consecutive_failures;
}

void SegmentScheduler::SpreadOpenSegments(uint32_t target_connections) {
    SchedulerTimedLock lock(m_mutex, "scheduler_state", "SpreadOpenSegments");
    if (m_total_bytes == 0 || m_segments.empty()) {
        return;
    }

    // Only redistribute open segments when at most one worker is actively downloading,
    // avoiding mid-transfer churn once multiple connections are already running.
    size_t active_cnt = 0;
    std::vector<partition::OpenRangeInput> open_ranges;
    open_ranges.reserve(m_segments.size());
    for (size_t i = 0; i < m_segments.size(); ++i) {
        const auto& s = m_segments[i];
        if (!s->completed.load()) {
            if (s->active_worker.load()) {
                ++active_cnt;
            }
            const uint64_t c = s->current_offset.load();
            const uint64_t e = s->end_offset.load();
            if (c <= e) {
                open_ranges.push_back(partition::OpenRangeInput{i, c, e});
            }
        }
    }
    if (active_cnt > 1 || open_ranges.empty()) {
        return;
    }

    // Compute proportional 4096-byte-aligned splits via clean-room SegmentPartitioner.
    const uint32_t target = std::clamp(target_connections, 1u, m_max_connections);
    auto splits = partition::ComputeProportionalSplits(open_ranges, target, m_min_split_bytes, 4096ULL);
    if (splits.empty()) {
        return;
    }

    std::vector<const partition::RangeSplitResult*> split_by_idx(m_segments.size(), nullptr);
    for (const auto& sp : splits) {
        if (sp.source_index < split_by_idx.size()) {
            split_by_idx[sp.source_index] = &sp;
        }
    }

    // Rebuild the segment list while preserving the original segment_id and write_mu
    // synchronization for each split source segment, then append new child segments.
    std::vector<std::shared_ptr<LiveSegment>> rebuilt;
    rebuilt.reserve(m_segments.size() + target);
    for (size_t i = 0; i < m_segments.size(); ++i) {
        const auto& s = m_segments[i];
        const auto* sp = split_by_idx[i];
        if (!sp) {
            rebuilt.push_back(s);
            continue;
        }
        {
            SchedulerTimedLock write_lock(s->write_mu, "segment_write", "spread");
            s->end_offset.store(sp->new_source_end_offset, std::memory_order_release);
        }
        rebuilt.push_back(s);
        for (const auto& [seg_start, seg_end] : sp->child_ranges) {
            if (seg_start <= seg_end) {
                rebuilt.push_back(std::make_shared<LiveSegment>(
                    m_next_segment_id++, seg_start, seg_start, seg_end, false));
            }
        }
    }
    m_segments = std::move(rebuilt);
}

std::vector<Segment> SegmentScheduler::SegmentsForDamagedRanges(
    uint64_t total_bytes,
    std::vector<std::pair<uint64_t, uint64_t>> bad_ranges,
    uint64_t overlap_bytes) {
    // Delegate interval clamping, coalescing, and overlap-prefix partitioning to
    // clean-room partition::BuildRepairSegments.
    if (total_bytes == 0 || bad_ranges.empty()) {
        return {};
    }
    auto segments = partition::BuildRepairSegments(total_bytes, bad_ranges, overlap_bytes);
    if (!segments.empty() && !ValidateSegmentPartition(segments, total_bytes)) {
        return {};
    }
    return segments;
}

} // namespace radium::brisk
