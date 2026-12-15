// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Isolated TeraBox Resume State Persistence
#pragma once

#include "terabox/terabox_types.h"

#include <cstdint>
#include <filesystem>
#include <set>
#include <string>

namespace radium::terabox {

struct TeraBoxResumeState {
    std::string url;
    uint64_t fs_id{0};
    std::string file_name;
    uint64_t total_bytes{0};
    uint64_t segment_size{0};
    std::set<uint32_t> completed_segments;
    uint64_t single_stream_offset{0};

    static std::filesystem::path SidecarPath(const std::filesystem::path& part_path);
    static TeraBoxResult<TeraBoxResumeState> Load(const std::filesystem::path& part_path);
    TeraBoxResult<void> Save(const std::filesystem::path& part_path) const;
    static void Remove(const std::filesystem::path& part_path);
};

} // namespace radium::terabox
