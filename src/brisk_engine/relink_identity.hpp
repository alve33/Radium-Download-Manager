// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Expired-Link Relink Identity Verifier (Clean-room ISO C++20)
#pragma once

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#include <bcrypt.h>
#pragma comment(lib, "bcrypt.lib")
#endif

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

// Computes SHA-256 hashes of up to 3 sampled byte ranges (start, middle, end) from an existing
// partial or completed file on disk for strong relink identity verification (A2).
inline std::vector<std::string> ComputeSampledRangeHashes(
    const std::filesystem::path& file_path,
    uint64_t sample_len = 4096) {
    std::vector<std::string> hashes;
#ifdef _WIN32
    std::error_code ec;
    if (file_path.empty() || !std::filesystem::exists(file_path, ec) || sample_len == 0) {
        return hashes;
    }
    const uint64_t fsz = std::filesystem::file_size(file_path, ec);
    if (ec || fsz == 0) return hashes;

    std::vector<std::pair<uint64_t, uint64_t>> offsets;
    const uint64_t len0 = std::min<uint64_t>(sample_len, fsz);
    offsets.push_back({0, len0});
    if (fsz >= sample_len * 3) {
        offsets.push_back({(fsz / 2) - (sample_len / 2), sample_len});
        offsets.push_back({fsz - sample_len, sample_len});
    } else if (fsz > sample_len) {
        offsets.push_back({fsz - std::min<uint64_t>(sample_len, fsz - sample_len),
                           std::min<uint64_t>(sample_len, fsz - sample_len)});
    }

    std::ifstream ifs(file_path, std::ios::binary);
    if (!ifs.is_open()) return hashes;

    auto sha256_bytes = [](const char* data, size_t n) -> std::string {
        BCRYPT_ALG_HANDLE hAlg = nullptr;
        BCRYPT_HASH_HANDLE hHash = nullptr;
        if (BCryptOpenAlgorithmProvider(&hAlg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0) return {};
        if (BCryptCreateHash(hAlg, &hHash, nullptr, 0, nullptr, 0, 0) != 0) {
            BCryptCloseAlgorithmProvider(hAlg, 0);
            return {};
        }
        unsigned char digest[32]{};
        const bool ok =
            BCryptHashData(hHash, reinterpret_cast<PUCHAR>(const_cast<char*>(data)),
                           static_cast<ULONG>(n), 0) == 0 &&
            BCryptFinishHash(hHash, digest, sizeof(digest), 0) == 0;
        BCryptDestroyHash(hHash);
        BCryptCloseAlgorithmProvider(hAlg, 0);
        if (!ok) return {};
        std::ostringstream oss;
        for (unsigned char b : digest) {
            oss << std::hex << std::setw(2) << std::setfill('0') << static_cast<int>(b);
        }
        return oss.str();
    };

    std::vector<char> buf;
    for (const auto& [off, len] : offsets) {
        buf.resize(static_cast<size_t>(len));
        ifs.clear();
        ifs.seekg(static_cast<std::streamoff>(off), std::ios::beg);
        ifs.read(buf.data(), static_cast<std::streamsize>(len));
        if (static_cast<uint64_t>(ifs.gcount()) != len) break;
        std::string h = sha256_bytes(buf.data(), buf.size());
        if (h.empty()) break;
        hashes.push_back(std::move(h));
    }
#else
    (void)file_path;
    (void)sample_len;
#endif
    return hashes;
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
