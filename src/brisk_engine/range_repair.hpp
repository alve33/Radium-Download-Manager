// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Damaged Byte-Range Repair Planner
// Inspired by MDM's crates/engine/src/repair.rs (reopen finished file to re-fetch only bad ranges).
#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "common/types.hpp"

namespace radium::brisk {

static constexpr uint64_t kDefaultRepairOverlapBytes = 64;

struct ByteRange {
    uint64_t start{0};
    uint64_t end{0};
};

struct RepairSegment {
    uint64_t start{0};
    uint64_t cursor{0};
    uint64_t end{0};
};

struct RepairPlan {
    std::filesystem::path final_path;
    std::filesystem::path part_path;
    std::filesystem::path state_path;
    uint64_t bytes_to_refetch{0};
    std::vector<RepairSegment> segments;
};

// Builds full-file resume segments where intact regions have cursor == end and
// damaged regions start up to `overlap` bytes early so resume can verify bytes
// already on disk against the server response.
std::optional<std::vector<RepairSegment>> BuildRepairSegments(
    uint64_t total_size,
    const std::vector<ByteRange>& bad_ranges,
    uint64_t overlap = kDefaultRepairOverlapBytes);

// Validates that the target file matches expected size/mtime and that neither
// the part file nor state file already exist before producing a RepairPlan.
Result<RepairPlan> PrepareDamagedFileRepair(
    const std::filesystem::path& final_path,
    const std::filesystem::path& part_path,
    const std::filesystem::path& state_path,
    uint64_t expected_size,
    int64_t expected_mtime_epoch_s,
    const std::vector<ByteRange>& bad_ranges,
    uint64_t overlap = kDefaultRepairOverlapBytes);

// Atomically writes the resume state file (temp + rename) BEFORE renaming
// `plan.final_path` to `plan.part_path`, so an interrupted transition leaves
// the original file intact.
Result<void> CommitRepairStateBeforeRename(
    const RepairPlan& plan,
    const std::string& state_json_payload);

} // namespace radium::brisk
