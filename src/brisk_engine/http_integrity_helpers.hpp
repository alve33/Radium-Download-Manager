// SPDX-License-Identifier: Apache-2.0
// Clean-room HTTP integrity digest selection, resume overlap windowing, and sync headroom helpers.
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace radium::brisk::integrity {

/// Parsed digest candidate extracted from an HTTP integrity header.
struct DigestCandidate {
    std::string algorithm; ///< Canonical lowercase algorithm name (e.g., "sha-512", "sha-256", "sha-1", "md5", "crc32").
    std::string raw_value; ///< Base64-encoded digest value with optional RFC 9530 ':' delimiters stripped.
};

/// Best selected digest for an HTTP response representation.
struct DigestSelection {
    std::string algorithm; // e.g., "sha-512", "sha-256", "sha-1", "md5", "crc32"
    std::string hex_value;
};

namespace detail {

inline constexpr std::string_view TrimAsciiWhitespace(std::string_view sv) noexcept {
    while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t' || sv.front() == '\r' || sv.front() == '\n')) {
        sv.remove_prefix(1);
    }
    while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t' || sv.back() == '\r' || sv.back() == '\n')) {
        sv.remove_suffix(1);
    }
    return sv;
}

inline std::string AsciiToLower(std::string_view sv) {
    std::string out;
    out.reserve(sv.size());
    for (const char ch : sv) {
        if (ch >= 'A' && ch <= 'Z') {
            out.push_back(static_cast<char>(ch - 'A' + 'a'));
        } else {
            out.push_back(ch);
        }
    }
    return out;
}

inline std::string CanonicalizeAlgorithm(std::string_view algo_raw) {
    std::string lower = AsciiToLower(algo_raw);
    if (lower == "sha") {
        return "sha-1";
    }
    return lower;
}

inline int AlgorithmRank(std::string_view algo) noexcept {
    if (algo == "sha-512") {
        return 5;
    }
    if (algo == "sha-256") {
        return 4;
    }
    if (algo == "sha-1" || algo == "sha") {
        return 3;
    }
    if (algo == "md5") {
        return 2;
    }
    if (algo == "crc32" || algo == "crc32c") {
        return 1;
    }
    return 0;
}

inline std::size_t ExpectedDigestBytes(std::string_view algo) noexcept {
    if (algo == "sha-512") {
        return 64;
    }
    if (algo == "sha-256") {
        return 32;
    }
    if (algo == "sha-1" || algo == "sha") {
        return 20;
    }
    if (algo == "md5") {
        return 16;
    }
    if (algo == "crc32" || algo == "crc32c") {
        return 4;
    }
    return 0;
}

inline std::string BytesToLowerHex(const std::vector<uint8_t>& bytes) {
    static constexpr char kHexDigits[] = "0123456789abcdef";
    std::string hex;
    hex.reserve(bytes.size() * 2);
    for (const uint8_t b : bytes) {
        hex.push_back(kHexDigits[(b >> 4) & 0x0F]);
        hex.push_back(kHexDigits[b & 0x0F]);
    }
    return hex;
}

} // namespace detail

/// Parses `repr-digest`, `digest`, `content-md5`, or `x-goog-hash` header values
/// into normalized `DigestCandidate` entries without performing base64 decoding.
inline std::vector<DigestCandidate> ParseResponseDigestHeader(
    std::string_view header_name_lower,
    std::string_view header_value) {
    std::vector<DigestCandidate> candidates;

    if (header_name_lower == "content-md5") {
        const std::string_view trimmed = detail::TrimAsciiWhitespace(header_value);
        if (!trimmed.empty()) {
            candidates.push_back(DigestCandidate{"md5", std::string(trimmed)});
        }
        return candidates;
    }

    const bool is_goog_hash = (header_name_lower == "x-goog-hash");
    const bool is_rfc_digest = (header_name_lower == "repr-digest" || header_name_lower == "digest");
    if (!is_goog_hash && !is_rfc_digest) {
        return candidates;
    }

    std::size_t pos = 0;
    while (pos < header_value.size()) {
        const std::size_t comma = header_value.find(',', pos);
        const std::string_view item = detail::TrimAsciiWhitespace(
            comma == std::string_view::npos ? header_value.substr(pos) : header_value.substr(pos, comma - pos));
        pos = (comma == std::string_view::npos) ? header_value.size() : (comma + 1);

        if (item.empty()) {
            continue;
        }

        const std::size_t eq = item.find('=');
        if (eq == std::string_view::npos) {
            continue;
        }

        const std::string_view raw_key = detail::TrimAsciiWhitespace(item.substr(0, eq));
        std::string_view raw_val = detail::TrimAsciiWhitespace(item.substr(eq + 1));

        if (is_goog_hash) {
            if (detail::AsciiToLower(raw_key) == "md5" && !raw_val.empty()) {
                candidates.push_back(DigestCandidate{"md5", std::string(raw_val)});
            }
            continue;
        }

        // Strip optional RFC 8941 Structured Fields parameters if present.
        if (const std::size_t semi = raw_val.find(';'); semi != std::string_view::npos) {
            raw_val = detail::TrimAsciiWhitespace(raw_val.substr(0, semi));
        }

        // Strip optional ':' delimiters per RFC 9530 Structured Fields byte sequence.
        if (raw_val.size() >= 2 && raw_val.front() == ':' && raw_val.back() == ':') {
            raw_val = raw_val.substr(1, raw_val.size() - 2);
        }

        std::string algo = detail::CanonicalizeAlgorithm(raw_key);
        if (!algo.empty() && !raw_val.empty()) {
            candidates.push_back(DigestCandidate{std::move(algo), std::string(raw_val)});
        }
    }

    return candidates;
}

/// Evaluates an HTTP response integrity header against RFC 9530 and GCS `x-goog-hash`
/// applicability rules, updating `current_best` when a stronger valid digest is found.
inline void ApplyResponseDigestHeader(
    std::string_view header_name_lower,
    std::string_view header_value,
    int status_code,
    bool body_transformed,
    bool goog_stored_encoded,
    DigestSelection& current_best,
    const std::function<std::vector<uint8_t>(std::string_view)>& base64_decode) {
    const bool is_supported =
        (header_name_lower == "repr-digest" ||
         header_name_lower == "digest" ||
         header_name_lower == "content-md5" ||
         header_name_lower == "x-goog-hash");
    if (!is_supported || !base64_decode) {
        return;
    }

    // For 206 Partial Content, only Repr-Digest describes the full representation.
    if (status_code == 206 && header_name_lower != "repr-digest") {
        return;
    }

    // Wire-encoded bodies invalidate legacy Digest and Content-MD5 headers.
    if (body_transformed && (header_name_lower == "digest" || header_name_lower == "content-md5")) {
        return;
    }

    // GCS x-goog-hash reflects stored object MD5; skip if stored-encoded unless wire-transformed.
    if (header_name_lower == "x-goog-hash" && goog_stored_encoded && !body_transformed) {
        return;
    }

    const std::vector<DigestCandidate> candidates = ParseResponseDigestHeader(header_name_lower, header_value);
    int best_rank = detail::AlgorithmRank(current_best.algorithm);

    for (const DigestCandidate& candidate : candidates) {
        const int rank = detail::AlgorithmRank(candidate.algorithm);
        const std::size_t expected_bytes = detail::ExpectedDigestBytes(candidate.algorithm);
        if (rank <= best_rank || expected_bytes == 0) {
            continue;
        }

        const std::vector<uint8_t> decoded = base64_decode(candidate.raw_value);
        if (decoded.size() != expected_bytes) {
            continue;
        }

        current_best.algorithm = candidate.algorithm;
        current_best.hex_value = detail::BytesToLowerHex(decoded);
        best_rank = rank;
    }
}

/// Computes the byte overlap window to re-fetch when resuming a segment,
/// returning 0 if fewer than `min_written_for_overlap` bytes have been written.
inline uint64_t ComputeResumeOverlapWindow(
    uint64_t current_offset,
    uint64_t segment_start_offset,
    uint64_t min_written_for_overlap = 64ULL,
    uint64_t max_overlap_bytes = 512ULL) {
    if (current_offset <= segment_start_offset) {
        return 0ULL;
    }
    const uint64_t written = current_offset - segment_start_offset;
    if (written < min_written_for_overlap) {
        return 0ULL;
    }
    return std::min(written, max_overlap_bytes);
}

/// Estimates whether enough memory headroom remains before an async disk sync completes
/// at the current write rate, using a 0.75 safety factor.
inline bool HasMemoryHeadroomForSync(
    uint64_t available_room_bytes,
    uint64_t bytes_since_sync,
    int64_t elapsed_ms,
    int64_t last_sync_ms,
    uint64_t bytes_covered_last_sync) {
    if (available_room_bytes == 0ULL || bytes_since_sync == 0ULL || elapsed_ms <= 0) {
        return false;
    }

    constexpr double kFallbackSyncBytesPerSec = 64.0 * 1024.0 * 1024.0;
    const double bytes_since_sync_d = static_cast<double>(bytes_since_sync);

    double expected_sync_sec = 0.0;
    if (last_sync_ms <= 0 || bytes_covered_last_sync == 0ULL) {
        expected_sync_sec = (static_cast<double>(last_sync_ms) / 1000.0) +
                            (bytes_since_sync_d / kFallbackSyncBytesPerSec);
    } else {
        expected_sync_sec = (static_cast<double>(last_sync_ms) / 1000.0) *
                            (bytes_since_sync_d / static_cast<double>(bytes_covered_last_sync));
    }

    const double headroom_duration_sec =
        (static_cast<double>(available_room_bytes) * (static_cast<double>(elapsed_ms) / 1000.0)) /
        bytes_since_sync_d;

    return expected_sync_sec <= (headroom_duration_sec * 0.75);
}

} // namespace radium::brisk::integrity
