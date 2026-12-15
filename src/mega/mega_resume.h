// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Isolated MEGA Resume State Persistence
#pragma once

#include "mega/mega_types.h"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>

namespace radium::mega {

struct MegaResumeState {
    std::string url;
    std::string handle;
    std::string node_handle;
    uint64_t file_size{0};
    uint64_t verified_offset{0}; // Contiguous decrypted bytes flushed to .part
};

class MegaResumeStore {
public:
    static std::filesystem::path GetResumeSidecarPath(const std::filesystem::path& part_path);

    static MegaResult<void> Save(const std::filesystem::path& part_path, const MegaResumeState& state);

    // Loads resume state and validates against actual .part file size on disk.
    // Returns nullopt if no valid resume state exists.
    static std::optional<MegaResumeState> LoadAndValidate(
        const std::filesystem::path& part_path,
        const std::string& handle,
        uint64_t expected_file_size);

    static void Remove(const std::filesystem::path& part_path);
};

} // namespace radium::mega
