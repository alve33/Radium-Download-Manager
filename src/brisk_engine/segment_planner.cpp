// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Pure-Logic Socket-Free Segment Planner

#include "brisk_engine/segment_planner.hpp"

#include <algorithm>

namespace radium::brisk {

uint32_t SegmentPlanner::ComputeAdaptiveConnectionCount(
    uint64_t total_bytes,
    bool range_supported,
    uint32_t requested_connections,
    uint32_t host_cap,
    uint64_t min_split_bytes) {
    if (!range_supported || total_bytes == 0 || total_bytes < min_split_bytes) {
        return 1;
    }
    uint32_t conns = std::clamp<uint32_t>(requested_connections, 1u, 32u);
    if (host_cap > 0) {
        conns = std::min(conns, host_cap);
    }
    if (min_split_bytes > 0) {
        const uint64_t max_by_size = std::max<uint64_t>(1ULL, total_bytes / min_split_bytes);
        if (max_by_size < conns) {
            conns = static_cast<uint32_t>(max_by_size);
        }
    }
    return std::max<uint32_t>(1u, conns);
}

SegmentPlan SegmentPlanner::PlanInitialSegments(const SegmentPlanInput& input) {
    SegmentPlan plan;
    plan.effective_connections = ComputeAdaptiveConnectionCount(
        input.total_bytes,
        input.range_supported,
        input.requested_connections,
        input.host_cap,
        input.min_split_bytes);
    plan.use_segmented_mode =
        !ShouldFallbackToSingleStream(input.range_supported, input.total_bytes, input.min_split_bytes) &&
        plan.effective_connections > 1;

    if (!input.existing_segments.empty()) {
        plan.initial_segments = input.existing_segments;
        return plan;
    }

    if (input.total_bytes == 0) {
        return plan;
    }

    SegmentScheduler sched(input.total_bytes, plan.effective_connections, input.min_split_bytes);
    sched.InitializeEquipartition(plan.effective_connections);
    plan.initial_segments = sched.GetSnapshots();
    return plan;
}

bool SegmentPlanner::ShouldFallbackToSingleStream(
    bool range_supported,
    uint64_t total_bytes,
    uint64_t min_split_bytes) {
    return !range_supported || total_bytes == 0 || total_bytes < min_split_bytes;
}

std::vector<Segment> SegmentPlanner::SelectSegmentsForDamagedRanges(
    uint64_t total_bytes,
    const std::vector<std::pair<uint64_t, uint64_t>>& damaged_ranges) {
    return SegmentScheduler::SegmentsForDamagedRanges(total_bytes, damaged_ranges);
}

} // namespace radium::brisk
