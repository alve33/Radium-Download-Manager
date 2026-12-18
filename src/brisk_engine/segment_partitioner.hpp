// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Pure Segment Partitioning & Repair Range Builders
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

#include "common/types.hpp"

namespace radium::brisk::partition {

/// @brief Input descriptor for an open/incomplete byte range [current_offset, end_offset].
struct OpenRangeInput {
    size_t index{0};
    uint64_t current_offset{0};
    uint64_t end_offset{0}; // inclusive
};

/// @brief Result of splitting an open range into a shortened source range and new child ranges.
struct RangeSplitResult {
    size_t source_index{0};
    uint64_t new_source_end_offset{0}; // inclusive
    std::vector<std::pair<uint64_t, uint64_t>> child_ranges; // [start, end] inclusive
};

/// @brief Greedily allocates additional connection shares to open ranges proportional to
///        remaining bytes and computes aligned subrange splits.
/// @param open_ranges Currently active/incomplete ranges [current_offset, end_offset] (inclusive).
/// @param target_connections Desired total number of concurrent connections.
/// @param min_split_bytes Minimum average piece size required to justify an additional share.
/// @param align_bytes Alignment boundary (in bytes) for interior cut points.
/// @return Split descriptors for each open range that received >= 2 shares.
inline std::vector<RangeSplitResult> ComputeProportionalSplits(
    const std::vector<OpenRangeInput>& open_ranges,
    uint32_t target_connections,
    uint64_t min_split_bytes,
    uint64_t align_bytes = 4096ULL) {
    std::vector<RangeSplitResult> results;
    if (open_ranges.empty() || open_ranges.size() >= static_cast<size_t>(target_connections)) {
        return results;
    }

    const uint64_t effective_min = std::max<uint64_t>(min_split_bytes, 1ULL);
    const size_t n = open_ranges.size();

    std::vector<uint64_t> remaining(n, 0ULL);
    for (size_t i = 0; i < n; ++i) {
        const auto& r = open_ranges[i];
        if (r.current_offset <= r.end_offset) {
            remaining[i] = (r.end_offset - r.current_offset) + 1ULL;
        }
    }

    std::vector<uint32_t> shares(n, 1U);
    uint64_t total_shares = static_cast<uint64_t>(n);

    while (total_shares < static_cast<uint64_t>(target_connections)) {
        size_t best_idx = n;
        uint64_t best_piece = 0ULL;

        for (size_t i = 0; i < n; ++i) {
            const uint64_t next_shares = static_cast<uint64_t>(shares[i]) + 1ULL;
            const uint64_t candidate_piece = remaining[i] / next_shares;
            if (candidate_piece >= effective_min && candidate_piece > best_piece) {
                best_piece = candidate_piece;
                best_idx = i;
            }
        }

        if (best_idx == n) {
            break;
        }

        ++shares[best_idx];
        ++total_shares;
    }

    for (size_t i = 0; i < n; ++i) {
        const uint32_t k = shares[i];
        if (k < 2U || remaining[i] < k) {
            continue;
        }

        const uint64_t start = open_ranges[i].current_offset;
        const uint64_t limit = open_ranges[i].end_offset + 1ULL;
        const uint64_t base_piece_size = remaining[i] / static_cast<uint64_t>(k);
        if (base_piece_size == 0ULL) {
            continue;
        }

        std::vector<uint64_t> interior_cuts;
        interior_cuts.reserve(static_cast<size_t>(k) - 1U);

        for (uint32_t j = 1U; j < k; ++j) {
            const uint64_t min_allowed_cut = start + static_cast<uint64_t>(j - 1U) * base_piece_size;
            const uint64_t raw_cut = start + static_cast<uint64_t>(j) * base_piece_size;
            uint64_t chosen_cut = raw_cut;

            if (align_bytes > 1ULL) {
                const uint64_t snapped_cut = (raw_cut / align_bytes) * align_bytes;
                if (snapped_cut > min_allowed_cut) {
                    chosen_cut = snapped_cut;
                }
            }

            if (chosen_cut < limit &&
                (interior_cuts.empty() || chosen_cut > interior_cuts.back())) {
                interior_cuts.push_back(chosen_cut);
            }
        }

        if (interior_cuts.empty()) {
            continue;
        }

        RangeSplitResult split;
        split.source_index = open_ranges[i].index;
        split.new_source_end_offset = interior_cuts.front() - 1ULL;
        split.child_ranges.reserve(interior_cuts.size());

        for (size_t c = 0; c < interior_cuts.size(); ++c) {
            const uint64_t child_start = interior_cuts[c];
            const uint64_t child_end =
                (c + 1U < interior_cuts.size()) ? (interior_cuts[c + 1U] - 1ULL) : (limit - 1ULL);
            if (child_start <= child_end) {
                split.child_ranges.emplace_back(child_start, child_end);
            }
        }

        if (!split.child_ranges.empty()) {
            results.push_back(std::move(split));
        }
    }

    return results;
}

/// @brief Builds a complete, contiguous list of completed and repair segments covering [0, total_bytes)
///        from a set of half-open damaged byte ranges [raw_start, raw_end).
/// @param total_bytes Total file size in bytes.
/// @param damaged_ranges Half-open [start, end) ranges requiring re-download.
/// @param overlap_bytes Number of verified bytes preceding each damaged range to include as
///                      already-downloaded overlap prefix in the repair segment.
/// @return Ordered list of radium::Segment entries covering [0, total_bytes).
inline std::vector<radium::Segment> BuildRepairSegments(
    uint64_t total_bytes,
    const std::vector<std::pair<uint64_t, uint64_t>>& damaged_ranges,
    uint64_t overlap_bytes) {
    std::vector<radium::Segment> segments;
    if (total_bytes == 0ULL || damaged_ranges.empty()) {
        return segments;
    }

    std::vector<std::pair<uint64_t, uint64_t>> clamped;
    clamped.reserve(damaged_ranges.size());
    for (const auto& [raw_start, raw_end] : damaged_ranges) {
        const uint64_t s = std::min(raw_start, total_bytes);
        const uint64_t e = std::min(raw_end, total_bytes);
        if (s < e) {
            clamped.emplace_back(s, e);
        }
    }

    std::sort(clamped.begin(), clamped.end());

    std::vector<std::pair<uint64_t, uint64_t>> merged;
    merged.reserve(clamped.size());
    for (const auto& interval : clamped) {
        if (merged.empty() || interval.first > merged.back().second) {
            merged.push_back(interval);
        } else {
            merged.back().second = std::max(merged.back().second, interval.second);
        }
    }

    uint32_t id = 0U;
    uint64_t cursor = 0ULL;

    for (const auto& [s, e] : merged) {
        uint64_t overlap_start = (s > overlap_bytes) ? (s - overlap_bytes) : 0ULL;
        if (overlap_start < cursor) {
            overlap_start = cursor;
        }

        if (overlap_start > cursor) {
            segments.push_back(radium::Segment{
                id++,
                cursor,
                overlap_start,
                overlap_start - 1ULL,
                true
            });
        }

        segments.push_back(radium::Segment{
            id++,
            overlap_start,
            s,
            e - 1ULL,
            false
        });

        cursor = e;
    }

    if (cursor < total_bytes) {
        segments.push_back(radium::Segment{
            id++,
            cursor,
            total_bytes,
            total_bytes - 1ULL,
            true
        });
    }

    return segments;
}

} // namespace radium::brisk::partition
