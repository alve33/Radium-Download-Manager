// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Safe In-Place Archive Extraction Planner (HatchZip parity, Windows-only C++20)
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>

#include "archive/external_archive_extractor.hpp"
#include "common/path_sanitizer.hpp"

namespace radium::archive::hatch {

struct InPlacePlan {
    std::filesystem::path archive_path;
    std::filesystem::path target_dir;
    bool delete_archive_on_success{false};
    bool collision_free{true};
    std::string error_reason;
};

inline InPlacePlan PlanInPlaceExtraction(const std::filesystem::path& archive_path,
                                         bool delete_archive_on_success = false,
                                         uint64_t required_free_bytes_multiplier = 2) {
    InPlacePlan plan;
    plan.archive_path = archive_path;
    plan.delete_archive_on_success = delete_archive_on_success;

    std::error_code ec;
    if (!std::filesystem::is_regular_file(archive_path, ec)) {
        plan.collision_free = false;
        plan.error_reason = "ERR_ARCHIVE_MISSING";
        return plan;
    }

    const uint64_t arch_size = std::filesystem::file_size(archive_path, ec);
    const auto parent = archive_path.parent_path();
    const auto stem = archive_path.stem().string();
    std::filesystem::path base_dir = parent / stem;
    std::filesystem::path chosen = base_dir;
    int suffix = 1;
    while (std::filesystem::exists(chosen, ec) && suffix <= 999) {
        chosen = parent / (stem + " (" + std::to_string(suffix++) + ")");
    }
    plan.target_dir = chosen;

    if (arch_size > 0 && required_free_bytes_multiplier > 0) {
        const uint64_t need = arch_size * required_free_bytes_multiplier;
        auto space = PathSanitizer::CheckAvailableDiskSpace(parent.empty() ? std::filesystem::path(".") : parent, need);
        if (!space.ok()) {
            plan.collision_free = false;
            plan.error_reason = space.error ? space.error->code : "ERR_LOW_DISK_SPACE";
        }
    }
    return plan;
}

} // namespace radium::archive::hatch
