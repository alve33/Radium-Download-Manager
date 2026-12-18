// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Pure-Logic Socket-Free Segment Planner
// Separates segment planning, adaptive connection sizing, and damaged-range repair
// calculation from HTTP socket I/O in HttpDownloadEngine.
#pragma once

#include <cstdint>
#include <vector>

#include "brisk_engine/segment_scheduler.hpp"

namespace radium::brisk {

struct SegmentPlanInput {
    uint64_t total_bytes{0};
    bool range_supported{false};
    uint32_t requested_connections{8};
    uint32_t host_cap{0};           // 0 = no learned cap
    uint64_t min_split_bytes{131072};
    std::vector<Segment> existing_segments;
};

struct SegmentPlan {
    uint32_t effective_connections{1};
    bool use_segmented_mode{false};
    std::vector<Segment> initial_segments;
};

class SegmentPlanner {
public:
    // Pure calculation of effective connection count respecting host caps,
    // file size, and min_split_bytes threshold.
    static uint32_t ComputeAdaptiveConnectionCount(
        uint64_t total_bytes,
        bool range_supported,
        uint32_t requested_connections,
        uint32_t host_cap,
        uint64_t min_split_bytes);

    // Pure segment planning: produces initial equipartition or resumes existing segments.
    static SegmentPlan PlanInitialSegments(const SegmentPlanInput& input);

    // Returns true when segmented download should fall back to single-stream download.
    static bool ShouldFallbackToSingleStream(
        bool range_supported,
        uint64_t total_bytes,
        uint64_t min_split_bytes);

    // Computes minimal byte-range segments covering damaged byte intervals (for ZIP/file repair).
    static std::vector<Segment> SelectSegmentsForDamagedRanges(
        uint64_t total_bytes,
        const std::vector<std::pair<uint64_t, uint64_t>>& damaged_ranges);
};

} // namespace radium::brisk
