// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Image Gallery Adapter (`gallery-dl.exe`, Windows-only C++20)
// Gives Radium parity with MDM's gallery-dl integration under Windows Job Object supervision.
#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "common/path_sanitizer.hpp"

namespace radium::engine_stream::gallery_dl {

struct GalleryRequest {
    std::string url;
    std::filesystem::path destination_dir;
    std::optional<std::filesystem::path> cookies_file;
    std::optional<uint32_t> max_items;
    bool write_metadata_json{false};
    bool probe_only{false};
};

inline std::filesystem::path FindGalleryDlBinary(const std::filesystem::path& exe_dir = {}) {
    return PathSanitizer::FindWorkerBinary(
        "gallery-dl", exe_dir.empty() ? PathSanitizer::GetExecutableDir() : exe_dir);
}

inline bool IsAllowedGalleryUrl(const std::string& url) {
    return url.rfind("https://", 0) == 0 || url.rfind("http://", 0) == 0;
}

inline std::vector<std::string> BuildGalleryDlArgs(const GalleryRequest& req) {
    std::vector<std::string> args;
    if (!IsAllowedGalleryUrl(req.url)) return args;

    args.push_back("--no-mtime");
    if (req.probe_only) {
        args.push_back("--dump-json");
    } else {
        args.push_back("--destination");
        args.push_back(req.destination_dir.string());
    }
    if (req.write_metadata_json && !req.probe_only) {
        args.push_back("--write-metadata");
    }
    if (req.max_items.has_value() && *req.max_items > 0) {
        args.push_back("--range");
        args.push_back("1-" + std::to_string(*req.max_items));
    }
    if (req.cookies_file.has_value() && !req.cookies_file->empty()) {
        args.push_back("--cookies");
        args.push_back(req.cookies_file->string());
    }
    // Always terminate option parsing before untrusted URL (prevents flag injection)
    args.push_back("--");
    args.push_back(req.url);
    return args;
}

} // namespace radium::engine_stream::gallery_dl
