// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Atomic Versioned Browser Capture Record & Validator
// Clean-room ISO C++20 implementation.
#pragma once

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_set>

#include "common/json_mini.hpp"

namespace radium::ipc::capture {

inline constexpr int kCurrentProtocolVersion = 2;
inline constexpr size_t kMaxUrlBytes = 16384;
inline constexpr size_t kMaxHeaderBytes = 65536;
inline constexpr size_t kMaxFilenameBytes = 1024;
inline constexpr size_t kMaxTitleBytes = 1024;
inline constexpr size_t kMaxDedupeCache = 4096;

struct CaptureRecord {
    std::string capture_id;
    std::string url;
    std::string referrer;
    std::string cookies;
    std::string user_agent;
    std::string filename;
    uint64_t size_bytes{0};
    std::string page_url;
    std::string page_title;
    std::string media_type;
    int64_t timestamp_ms{0};
    std::string extension_version;
    int protocol_version{1};
    bool is_legacy_extension{false};
};

struct CaptureValidationResult {
    bool ok{false};
    std::string error_code;
    std::string error_message;
    CaptureRecord record;
};

inline bool IsAllowedCaptureScheme(std::string_view url) noexcept {
    if (url.empty() || url.size() > kMaxUrlBytes) return false;
    auto starts_icase = [&](std::string_view prefix) {
        if (url.size() < prefix.size()) return false;
        for (size_t i = 0; i < prefix.size(); ++i) {
            if (std::tolower(static_cast<unsigned char>(url[i])) !=
                std::tolower(static_cast<unsigned char>(prefix[i]))) {
                return false;
            }
        }
        return true;
    };
    return starts_icase("https://") || starts_icase("http://") ||
           starts_icase("ftp://") || starts_icase("magnet:?") ||
           starts_icase("blob:");
}

// Strips CR/LF/NUL characters from header values to prevent header injection.
inline std::string SanitizeHeaderValue(std::string_view raw, size_t max_len = kMaxHeaderBytes) {
    std::string out;
    out.reserve(std::min(raw.size(), max_len));
    for (char c : raw) {
        if (c == '\r' || c == '\n' || c == '\0') continue;
        out.push_back(c);
        if (out.size() >= max_len) break;
    }
    return out;
}

// Parses and validates a versioned capture JSON object.
// Gracefully defaults missing v2 fields for older v1 extensions.
inline CaptureValidationResult ParseAndValidateCaptureRecord(const json::Value& params) {
    CaptureValidationResult res;
    if (!params.is_object()) {
        res.error_code = "ERR_CAPTURE_MALFORMED";
        res.error_message = "Capture payload must be a JSON object";
        return res;
    }

    const std::string url = params["url"].as_string();
    if (!IsAllowedCaptureScheme(url)) {
        res.error_code = "ERR_CAPTURE_SCHEME";
        res.error_message = "Disallowed or oversized capture URL scheme";
        return res;
    }

    CaptureRecord rec;
    rec.url = url;
    rec.protocol_version = static_cast<int>(params["protocol_version"].as_int64(1));
    if (rec.protocol_version < 1) rec.protocol_version = 1;
    rec.is_legacy_extension = (rec.protocol_version < kCurrentProtocolVersion);

    rec.capture_id = SanitizeHeaderValue(params["capture_id"].as_string(), 128);
    rec.referrer = SanitizeHeaderValue(params["referrer"].as_string(), kMaxUrlBytes);
    rec.cookies = SanitizeHeaderValue(params["cookies"].as_string(), kMaxHeaderBytes);
    rec.user_agent = SanitizeHeaderValue(params["user_agent"].as_string(), 1024);
    rec.filename = SanitizeHeaderValue(params["filename"].as_string(), kMaxFilenameBytes);
    const int64_t sz = params["fileSize"].as_int64(params["size"].as_int64(0));
    if (sz > 0) rec.size_bytes = static_cast<uint64_t>(sz);
    rec.page_url = SanitizeHeaderValue(params["page_url"].as_string(), kMaxUrlBytes);
    rec.page_title = SanitizeHeaderValue(params["page_title"].as_string(), kMaxTitleBytes);
    rec.media_type = SanitizeHeaderValue(params["media_type"].as_string(), 128);
    rec.timestamp_ms = params["timestamp"].as_int64(0);
    rec.extension_version = SanitizeHeaderValue(params["extension_version"].as_string(), 64);

    res.ok = true;
    res.record = std::move(rec);
    return res;
}

class CaptureDeduplicator {
public:
    // Returns true if capture_id is new (and records it), false if duplicate.
    bool MarkIfNew(const std::string& capture_id) {
        if (capture_id.empty()) return true;
        if (m_seen.count(capture_id)) return false;
        if (m_seen.size() >= kMaxDedupeCache) {
            m_seen.clear();
        }
        m_seen.insert(capture_id);
        return true;
    }

    size_t Size() const noexcept { return m_seen.size(); }

private:
    std::unordered_set<std::string> m_seen;
};

} // namespace radium::ipc::capture
