// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Repo-Pinned Managed Helper Tool Release Manifest
// Provides pinned release version metadata and optional SHA-256 verification lookup
// for managed helper binaries (yt-dlp, ffmpeg, gallery-dl).
#pragma once

#include <array>
#include <string_view>

namespace radium::engine_stream::pinned_tools {

struct PinnedToolEntry {
    const char* name;
    const char* release_channel;
    const char* min_version;
    const char* official_url;
    const char* sha256_hex; // Empty when local user-supplied binary is verified via sidecar .sha256
};

inline constexpr std::array<PinnedToolEntry, 3> kPinnedTools{{
    {"yt-dlp",     "stable", "2026.08.19", "https://github.com/yt-dlp/yt-dlp/releases/tag/2026.08.19", "66674953fe251b89f4d08c5f0e35e0728679bd67ab3d7d05c0562af101dd3e7a"},
    {"ffmpeg",     "stable", "7.0",        "https://www.gyan.dev/ffmpeg/builds/",                        ""}, // verified via companion .sha256 sidecar
    {"gallery-dl", "stable", "1.28.0",     "https://github.com/mikf/gallery-dl/releases/latest",         ""}, // verified via companion .sha256 sidecar
}};

inline const PinnedToolEntry* FindPinnedTool(std::string_view name) noexcept {
    for (const auto& entry : kPinnedTools) {
        if (name == entry.name) return &entry;
    }
    return nullptr;
}

} // namespace radium::engine_stream::pinned_tools
