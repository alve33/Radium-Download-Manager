// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Portable `.radpart` Download Handoff Sidecar (Windows-only C++20)
// Equivalent to MDM's portable `.mdmpart` cross-machine/folder resume handoff.
#pragma once

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include "common/json_mini.hpp"

#ifdef _WIN32
#include <windows.h>
#endif

namespace radium::brisk::handoff {

inline constexpr int kRadPartSchemaVersion = 1;

struct ByteRange {
    uint64_t start{0};
    uint64_t end_inclusive{0};
};

struct PortablePartManifest {
    int schema_version{kRadPartSchemaVersion};
    std::string url;
    std::string file_name;
    uint64_t total_bytes{0};
    std::string etag;
    std::string sha256_hex;
    std::vector<ByteRange> completed_ranges;
};

// Merges overlapping/adjacent completed ranges in ascending order.
inline std::vector<ByteRange> MergeRanges(std::vector<ByteRange> ranges) {
    if (ranges.empty()) return {};
    ranges.erase(std::remove_if(ranges.begin(), ranges.end(),
                                [](const ByteRange& r) { return r.end_inclusive < r.start; }),
                 ranges.end());
    if (ranges.empty()) return {};
    std::sort(ranges.begin(), ranges.end(), [](const ByteRange& a, const ByteRange& b) {
        return (a.start != b.start) ? (a.start < b.start) : (a.end_inclusive < b.end_inclusive);
    });
    std::vector<ByteRange> out;
    for (const auto& r : ranges) {
        if (out.empty() || r.start > out.back().end_inclusive + 1ULL) {
            out.push_back(r);
        } else {
            out.back().end_inclusive = std::max(out.back().end_inclusive, r.end_inclusive);
        }
    }
    return out;
}

inline uint64_t TotalCompletedBytes(const std::vector<ByteRange>& ranges) {
    uint64_t total = 0;
    for (const auto& r : MergeRanges(ranges)) {
        total += (r.end_inclusive - r.start + 1ULL);
    }
    return total;
}

inline std::vector<ByteRange> ComputeMissingRanges(const PortablePartManifest& m) {
    if (m.total_bytes == 0) return {};
    const auto done = MergeRanges(m.completed_ranges);
    std::vector<ByteRange> missing;
    uint64_t cursor = 0;
    for (const auto& r : done) {
        if (r.start >= m.total_bytes) break;
        if (r.start > cursor) {
            missing.push_back(ByteRange{cursor, r.start - 1ULL});
        }
        if (r.end_inclusive + 1ULL > cursor) {
            cursor = r.end_inclusive + 1ULL;
        }
    }
    if (cursor < m.total_bytes) {
        missing.push_back(ByteRange{cursor, m.total_bytes - 1ULL});
    }
    return missing;
}

inline std::string SerializeManifest(const PortablePartManifest& m) {
    json::Object root;
    root["schemaVersion"] = static_cast<int64_t>(m.schema_version);
    root["url"] = m.url;
    root["fileName"] = m.file_name;
    root["totalBytes"] = static_cast<int64_t>(m.total_bytes);
    root["etag"] = m.etag;
    root["sha256"] = m.sha256_hex;
    json::Array arr;
    for (const auto& r : MergeRanges(m.completed_ranges)) {
        json::Object ro;
        ro["start"] = static_cast<int64_t>(r.start);
        ro["end"] = static_cast<int64_t>(r.end_inclusive);
        arr.push_back(json::Value(std::move(ro)));
    }
    root["completedRanges"] = std::move(arr);
    return json::Value(std::move(root)).dump();
}

inline std::optional<PortablePartManifest> DeserializeManifest(const std::string& json_text) {
    json::Value root = json::Parse(json_text);
    if (!root.is_object()) return std::nullopt;
    const int ver = static_cast<int>(root["schemaVersion"].as_int64(0));
    if (ver != kRadPartSchemaVersion) return std::nullopt;

    PortablePartManifest m;
    m.schema_version = ver;
    m.url = root["url"].as_string();
    m.file_name = root["fileName"].as_string();
    const int64_t tb = root["totalBytes"].as_int64(0);
    if (tb < 0) return std::nullopt;
    m.total_bytes = static_cast<uint64_t>(tb);
    m.etag = root["etag"].as_string();
    m.sha256_hex = root["sha256"].as_string();

    if (m.url.empty() || (m.url.rfind("http://", 0) != 0 && m.url.rfind("https://", 0) != 0)) {
        return std::nullopt;
    }

    if (root["completedRanges"].is_array()) {
        for (const auto& item : root["completedRanges"].as_array()) {
            if (!item.is_object()) continue;
            const int64_t s = item["start"].as_int64(-1);
            const int64_t e = item["end"].as_int64(-1);
            if (s >= 0 && e >= s) {
                m.completed_ranges.push_back(ByteRange{static_cast<uint64_t>(s), static_cast<uint64_t>(e)});
            }
        }
    }
    m.completed_ranges = MergeRanges(std::move(m.completed_ranges));
    return m;
}

inline bool SaveManifestAtomic(const std::filesystem::path& sidecar_path, const PortablePartManifest& m) {
    std::filesystem::path tmp = sidecar_path;
    tmp += ".tmp";
    {
        std::ofstream ofs(tmp, std::ios::binary | std::ios::trunc);
        if (!ofs.is_open()) return false;
        const std::string data = SerializeManifest(m);
        ofs.write(data.data(), static_cast<std::streamsize>(data.size()));
        ofs.flush();
        if (!ofs) return false;
    }
#ifdef _WIN32
    if (!MoveFileExW(tmp.wstring().c_str(), sidecar_path.wstring().c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        std::error_code ec;
        std::filesystem::remove(tmp, ec);
        return false;
    }
    return true;
#else
    std::error_code ec;
    std::filesystem::rename(tmp, sidecar_path, ec);
    return !ec;
#endif
}

inline std::optional<PortablePartManifest> LoadManifestFile(const std::filesystem::path& sidecar_path) {
    std::ifstream ifs(sidecar_path, std::ios::binary);
    if (!ifs.is_open()) return std::nullopt;
    std::ostringstream oss;
    oss << ifs.rdbuf();
    return DeserializeManifest(oss.str());
}

} // namespace radium::brisk::handoff
