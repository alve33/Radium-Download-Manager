// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Damaged Byte-Range Repair Planner
#include "brisk_engine/range_repair.hpp"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <system_error>

namespace radium::brisk {

namespace {

int64_t FileTimeToEpochSeconds(const std::filesystem::file_time_type& ftime) noexcept {
    using namespace std::chrono;
    const auto sctp = time_point_cast<seconds>(
        ftime - std::filesystem::file_time_type::clock::now() + system_clock::now());
    return static_cast<int64_t>(sctp.time_since_epoch().count());
}

} // namespace

std::optional<std::vector<RepairSegment>> BuildRepairSegments(
    uint64_t total_size,
    const std::vector<ByteRange>& bad_ranges,
    uint64_t overlap) {
    if (total_size == 0 || bad_ranges.empty()) {
        return std::nullopt;
    }

    std::vector<ByteRange> clamped;
    clamped.reserve(bad_ranges.size());
    for (const auto& r : bad_ranges) {
        const uint64_t s = std::min(r.start, total_size);
        const uint64_t e = std::min(r.end, total_size);
        if (s < e) {
            clamped.push_back(ByteRange{s, e});
        }
    }
    if (clamped.empty()) {
        return std::nullopt;
    }

    std::sort(clamped.begin(), clamped.end(), [](const ByteRange& a, const ByteRange& b) {
        if (a.start != b.start) return a.start < b.start;
        return a.end < b.end;
    });

    std::vector<ByteRange> merged;
    merged.reserve(clamped.size());
    for (const auto& r : clamped) {
        if (!merged.empty() && r.start <= merged.back().end) {
            merged.back().end = std::max(merged.back().end, r.end);
        } else {
            merged.push_back(r);
        }
    }

    std::vector<RepairSegment> segments;
    segments.reserve(merged.size() * 2 + 1);
    uint64_t at = 0;

    for (const auto& r : merged) {
        const uint64_t overlap_start = (r.start > overlap) ? (r.start - overlap) : 0;
        const uint64_t seg_start = std::max(overlap_start, at);
        if (seg_start > at) {
            segments.push_back(RepairSegment{at, seg_start, seg_start});
        }
        segments.push_back(RepairSegment{seg_start, r.start, r.end});
        at = r.end;
    }
    if (at < total_size) {
        segments.push_back(RepairSegment{at, total_size, total_size});
    }
    return segments;
}

Result<RepairPlan> PrepareDamagedFileRepair(
    const std::filesystem::path& final_path,
    const std::filesystem::path& part_path,
    const std::filesystem::path& state_path,
    uint64_t expected_size,
    int64_t expected_mtime_epoch_s,
    const std::vector<ByteRange>& bad_ranges,
    uint64_t overlap) {
    std::error_code ec;
    if (!std::filesystem::exists(final_path, ec) || ec) {
        return Result<RepairPlan>::Err("ERR_REPAIR_MISSING_FILE", "Target file does not exist");
    }
    if (!std::filesystem::is_regular_file(final_path, ec) || ec) {
        return Result<RepairPlan>::Err("ERR_REPAIR_NOT_REGULAR", "Target path is not a regular file");
    }
    if (std::filesystem::exists(part_path, ec) || ec) {
        return Result<RepairPlan>::Err("ERR_REPAIR_PART_EXISTS", "Part file already exists at destination");
    }
    if (std::filesystem::exists(state_path, ec) || ec) {
        return Result<RepairPlan>::Err("ERR_REPAIR_STATE_EXISTS", "Resume state file already exists");
    }

    const uint64_t actual_size = std::filesystem::file_size(final_path, ec);
    if (ec || actual_size != expected_size) {
        return Result<RepairPlan>::Err("ERR_REPAIR_SIZE_MISMATCH", "File size changed since download completed");
    }

    if (expected_mtime_epoch_s > 0) {
        const auto ftime = std::filesystem::last_write_time(final_path, ec);
        if (ec) {
            return Result<RepairPlan>::Err("ERR_REPAIR_MTIME_READ", "Unable to read target file mtime");
        }
        const int64_t actual_mtime = FileTimeToEpochSeconds(ftime);
        // Allow 2-second filesystem granularity tolerance (e.g., FAT/NTFS rounding).
        if (actual_mtime < expected_mtime_epoch_s - 2 || actual_mtime > expected_mtime_epoch_s + 2) {
            return Result<RepairPlan>::Err("ERR_REPAIR_MTIME_MISMATCH", "File modification time changed");
        }
    }

    auto segments = BuildRepairSegments(expected_size, bad_ranges, overlap);
    if (!segments.has_value()) {
        return Result<RepairPlan>::Err("ERR_REPAIR_NO_BAD_RANGES", "No valid damaged byte ranges specified");
    }

    uint64_t bytes_to_refetch = 0;
    for (const auto& seg : *segments) {
        if (seg.end > seg.cursor) {
            bytes_to_refetch += (seg.end - seg.cursor);
        }
    }

    RepairPlan plan;
    plan.final_path = final_path;
    plan.part_path = part_path;
    plan.state_path = state_path;
    plan.bytes_to_refetch = bytes_to_refetch;
    plan.segments = std::move(*segments);
    return Result<RepairPlan>::Ok(std::move(plan));
}

Result<void> CommitRepairStateBeforeRename(
    const RepairPlan& plan,
    const std::string& state_json_payload) {
    std::error_code ec;
    const auto state_parent = plan.state_path.parent_path();
    if (!state_parent.empty()) {
        std::filesystem::create_directories(state_parent, ec);
        if (ec) {
            return Result<void>::Err("ERR_REPAIR_MKDIR", "Failed to create state directory");
        }
    }

    // Write state file atomically BEFORE renaming final_path -> part_path.
    std::filesystem::path tmp_state = plan.state_path;
    tmp_state += ".tmp";

    {
        std::ofstream out(tmp_state, std::ios::binary | std::ios::trunc);
        if (!out.is_open()) {
            return Result<void>::Err("ERR_REPAIR_STATE_OPEN", "Failed to open temporary state file");
        }
        out.write(state_json_payload.data(), static_cast<std::streamsize>(state_json_payload.size()));
        out.flush();
        if (!out.good()) {
            out.close();
            std::filesystem::remove(tmp_state, ec);
            return Result<void>::Err("ERR_REPAIR_STATE_WRITE", "Failed to write temporary state file");
        }
    }

    std::filesystem::rename(tmp_state, plan.state_path, ec);
    if (ec) {
        std::error_code rm_ec;
        std::filesystem::remove(tmp_state, rm_ec);
        return Result<void>::Err("ERR_REPAIR_STATE_COMMIT", "Failed to commit state file");
    }

    std::filesystem::rename(plan.final_path, plan.part_path, ec);
    if (ec) {
        // Best-effort rollback of the state file so caller can retry cleanly.
        std::error_code rm_ec;
        std::filesystem::remove(plan.state_path, rm_ec);
        return Result<void>::Err("ERR_REPAIR_RENAME_PART", "Failed to rename completed file to part file");
    }

    return Result<void>::Ok();
}

} // namespace radium::brisk
