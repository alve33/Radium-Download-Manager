// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Tail Takeover & Budgeted Hedged Tail Racing Policy
// Clean-room ISO C++20 implementation.
#pragma once

#include <algorithm>
#include <cstdint>
#include <vector>

namespace radium::brisk {

inline constexpr uint64_t kDefaultTailRaceMaxBytes = 8ULL * 1024ULL * 1024ULL;
inline constexpr uint64_t kDefaultTailRaceWindowBytes = 2ULL * 1024ULL * 1024ULL;
inline constexpr uint64_t kDefaultTailRaceMaxBudgetBytes = 4ULL * 1024ULL * 1024ULL;
inline constexpr int64_t kDefaultTailTakeoverSilentMs = 1500;
inline constexpr int64_t kDefaultTailRaceMinEtaMs = 3000;

struct TailCandidate {
    uint32_t segment_id{0};
    uint64_t remaining_bytes{0};
    int64_t silent_ms{0};
    uint64_t speed_bps{0};
    bool receiving{false};
    bool adaptive_stalled{false};
    uint64_t written_offset{0};
    uint64_t end_offset{0};
};

enum class TailAction {
    kNone = 0,
    kTakeover,
    kRace
};

struct TailDecision {
    TailAction action{TailAction::kNone};
    uint32_t segment_id{0};
    uint64_t race_start{0};
    uint64_t race_budget_bytes{0};
};

// Computes per-task duplicate-byte budget: min(4 MiB, total_bytes / 50).
inline uint64_t ComputeTailRaceBudgetBytes(uint64_t total_bytes,
                                           uint32_t ratio_ppm = 20000) noexcept {
    if (total_bytes == 0 || ratio_ppm == 0) return 0;
    const uint64_t q = total_bytes / 1000000ULL;
    const uint64_t r = total_bytes % 1000000ULL;
    const uint64_t ratio_bytes = (q * static_cast<uint64_t>(ratio_ppm)) +
                                 ((r * static_cast<uint64_t>(ratio_ppm)) / 1000000ULL);
    return std::min<uint64_t>(kDefaultTailRaceMaxBudgetBytes, ratio_bytes);
}

// Pure decision function for tail-phase acceleration.
// 1. Takeover (zero duplicate bytes): when free workers exist, active segments <= free_workers + 1,
//    and a segment is adaptive-stalled or silent >= 1500ms while peers received recently.
// 2. Race (strictly budgeted duplicate bytes): only when exactly one incomplete segment remains,
//    remaining <= max_race_bytes, implied ETA >= 3s, and budget remains.
inline TailDecision DecideTailAction(
    const std::vector<TailCandidate>& segs,
    uint32_t free_workers,
    uint32_t active_workers,
    uint64_t duplicate_budget_left,
    bool peer_received_recently,
    bool takeover_enabled = true,
    bool race_enabled = true,
    uint64_t max_race_bytes = kDefaultTailRaceMaxBytes) noexcept {
    TailDecision none;
    if (free_workers == 0 || segs.empty()) return none;
    (void)active_workers;

    // Step 1: Takeover (zero duplicate bytes)
    if (takeover_enabled && segs.size() <= static_cast<size_t>(free_workers) + 1u) {
        const TailCandidate* best = nullptr;
        for (const auto& c : segs) {
            if (c.remaining_bytes == 0 || c.written_offset > c.end_offset) continue;
            const bool quiet = c.adaptive_stalled ||
                               (peer_received_recently && c.silent_ms >= kDefaultTailTakeoverSilentMs);
            if (!quiet) continue;
            if (!best || c.silent_ms > best->silent_ms ||
                (c.silent_ms == best->silent_ms && c.remaining_bytes > best->remaining_bytes)) {
                best = &c;
            }
        }
        if (best) {
            return TailDecision{TailAction::kTakeover, best->segment_id, best->written_offset, 0};
        }
    }

    // Step 2: Budgeted hedged race on the single final straggler segment
    if (race_enabled && segs.size() == 1 && duplicate_budget_left > 0) {
        const auto& c = segs.front();
        if (c.remaining_bytes > 0 &&
            c.remaining_bytes <= max_race_bytes &&
            c.written_offset <= c.end_offset) {
            const uint64_t eta_ms = (c.speed_bps > 0)
                                        ? ((c.remaining_bytes * 1000ULL) / c.speed_bps)
                                        : static_cast<uint64_t>(std::max<int64_t>(0, c.silent_ms) + kDefaultTailRaceMinEtaMs);
            if (eta_ms >= static_cast<uint64_t>(kDefaultTailRaceMinEtaMs)) {
                const uint64_t window = std::min({c.remaining_bytes, kDefaultTailRaceWindowBytes, duplicate_budget_left});
                if (window > 0) {
                    const uint64_t end_plus_one = c.end_offset + 1ULL;
                    const uint64_t proposed_start = (end_plus_one > window) ? (end_plus_one - window) : c.written_offset;
                    const uint64_t race_start = std::max(c.written_offset, proposed_start);
                    const uint64_t actual_bytes = (c.end_offset >= race_start) ? (c.end_offset - race_start + 1ULL) : 0;
                    if (actual_bytes > 0 && actual_bytes <= duplicate_budget_left) {
                        return TailDecision{TailAction::kRace, c.segment_id, race_start, actual_bytes};
                    }
                }
            }
        }
    }

    return none;
}

} // namespace radium::brisk
