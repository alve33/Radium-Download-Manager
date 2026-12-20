// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Expired-Link Relink Identity Verifier (Clean-room ISO C++20)
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace radium::brisk::relink {

struct ResourceIdentity {
    uint64_t total_bytes{0};
    std::string etag;
    std::string last_modified;
    std::vector<std::string> sample_range_sha256; // Optional hashes of sampled byte ranges
};

enum class IdentityVerdict {
    kMatch = 0,
    kSizeMismatch,
    kEtagMismatch,
    kLastModifiedMismatch,
    kSampleHashMismatch,
    kInsufficientMetadata
};

struct IdentityCheckResult {
    IdentityVerdict verdict{IdentityVerdict::kMatch};
    bool safe_to_resume{false};
    std::string reason;
};

// Compares a candidate refreshed URL's identity against the original partial download.
// Never silently approves a mismatch: any differing size, strong ETag, Last-Modified,
// or sampled range SHA-256 blocks resuming into the existing partial file.
inline IdentityCheckResult CheckRelinkIdentity(
    const ResourceIdentity& original,
    const ResourceIdentity& candidate) {
    auto is_strong_etag = [](const std::string& e) {
        return !e.empty() && e.rfind("W/", 0) != 0;
    };

    if (original.total_bytes > 0 && candidate.total_bytes > 0 &&
        original.total_bytes != candidate.total_bytes) {
        return IdentityCheckResult{
            IdentityVerdict::kSizeMismatch, false,
            "File size differs (" + std::to_string(candidate.total_bytes) +
                " vs original " + std::to_string(original.total_bytes) + " bytes)."};
    }

    if (is_strong_etag(original.etag) && is_strong_etag(candidate.etag) &&
        original.etag != candidate.etag) {
        return IdentityCheckResult{
            IdentityVerdict::kEtagMismatch, false,
            "ETag validator changed (server returned a different file revision)."};
    }

    if (!original.last_modified.empty() && !candidate.last_modified.empty() &&
        original.last_modified != candidate.last_modified &&
        !(is_strong_etag(original.etag) && original.etag == candidate.etag)) {
        return IdentityCheckResult{
            IdentityVerdict::kLastModifiedMismatch, false,
            "Last-Modified timestamp changed (" + candidate.last_modified +
                " vs " + original.last_modified + ")."};
    }

    const size_t n_samples = std::min(original.sample_range_sha256.size(),
                                      candidate.sample_range_sha256.size());
    for (size_t i = 0; i < n_samples; ++i) {
        if (!original.sample_range_sha256[i].empty() &&
            !candidate.sample_range_sha256[i].empty() &&
            original.sample_range_sha256[i] != candidate.sample_range_sha256[i]) {
            return IdentityCheckResult{
                IdentityVerdict::kSampleHashMismatch, false,
                "Sampled range hash mismatch at probe index " + std::to_string(i) + "."};
        }
    }

    const bool has_strong_match =
        (original.total_bytes > 0 && original.total_bytes == candidate.total_bytes) ||
        (is_strong_etag(original.etag) && original.etag == candidate.etag) ||
        (n_samples > 0);
    if (!has_strong_match) {
        return IdentityCheckResult{
            IdentityVerdict::kInsufficientMetadata, false,
            "Server did not provide size, strong ETag, or sample hashes to verify identity safely."};
    }

    return IdentityCheckResult{IdentityVerdict::kMatch, true, "Identity verified; safe to resume."};
}

// Heuristic check for whether a clipboard URL plausibly matches a waiting expired task.
inline bool ClipboardUrlMatchesWaitingTask(
    std::string_view clipboard_url,
    std::string_view task_url,
    std::string_view task_file_name) {
    if (clipboard_url.rfind("http://", 0) != 0 && clipboard_url.rfind("https://", 0) != 0) {
        return false;
    }
    auto extract_host = [](std::string_view u) -> std::string_view {
        const auto sp = u.find("://");
        if (sp == std::string_view::npos) return {};
        u = u.substr(sp + 3);
        const auto end = u.find_first_of("/?#:");
        return (end == std::string_view::npos) ? u : u.substr(0, end);
    };
    const auto clip_host = extract_host(clipboard_url);
    const auto task_host = extract_host(task_url);
    if (!clip_host.empty() && !task_host.empty() && clip_host == task_host) {
        return true;
    }
    if (!task_file_name.empty() && clipboard_url.find(task_file_name) != std::string_view::npos) {
        return true;
    }
    return false;
}

} // namespace radium::brisk::relink
