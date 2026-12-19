// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Privacy-Preserving SponsorBlock Chapter Merger (Windows-only C++20)
// Ported from prism-download-manager/crates/prism-video/src/sponsorblock.rs
#pragma once

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#include <bcrypt.h>
#pragma comment(lib, "bcrypt.lib")
#endif

namespace radium::engine_stream::sponsorblock {

struct ChapterRange {
    double start_sec{0.0};
    double end_sec{0.0};
    std::string title;
};

struct SkipSegment {
    double start_sec{0.0};
    double end_sec{0.0};
    std::string category; // e.g. "sponsor", "intro", "outro", "selfpromo"
};

// Returns first 4 hex characters of SHA-256(video_id) for SponsorBlock's k-anonymous API:
// GET https://sponsor.ajay.app/api/skipSegments/<prefix4>?categories=[...]
inline std::string Sha256Prefix4Hex(std::string_view video_id) {
#ifdef _WIN32
    BCRYPT_ALG_HANDLE hAlg = nullptr;
    BCRYPT_HASH_HANDLE hHash = nullptr;
    if (BCryptOpenAlgorithmProvider(&hAlg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0) return {};
    if (BCryptCreateHash(hAlg, &hHash, nullptr, 0, nullptr, 0, 0) != 0) {
        BCryptCloseAlgorithmProvider(hAlg, 0);
        return {};
    }
    unsigned char digest[32]{};
    const bool ok =
        BCryptHashData(hHash, reinterpret_cast<PUCHAR>(const_cast<char*>(video_id.data())),
                       static_cast<ULONG>(video_id.size()), 0) == 0 &&
        BCryptFinishHash(hHash, digest, sizeof(digest), 0) == 0;
    BCryptDestroyHash(hHash);
    BCryptCloseAlgorithmProvider(hAlg, 0);
    if (!ok) return {};
    std::ostringstream oss;
    oss << std::hex << std::setw(2) << std::setfill('0') << static_cast<int>(digest[0])
        << std::setw(2) << std::setfill('0') << static_cast<int>(digest[1]);
    return oss.str();
#else
    (void)video_id;
    return {};
#endif
}

// Sweep-line interval merger ported directly from Prism sponsorblock.rs:127-190.
// Classifies each elementary interval by midpoint as SponsorBlock, existing chapter, or gap,
// and coalesces adjacent intervals with the same title.
inline std::vector<ChapterRange> MergeIntoChapters(
    double total_duration_sec,
    const std::vector<ChapterRange>& chapters,
    const std::vector<SkipSegment>& segments) {

    std::vector<double> bounds;
    bounds.reserve(2 + chapters.size() * 2 + segments.size() * 2);
    bounds.push_back(0.0);
    if (total_duration_sec > 0.0) bounds.push_back(total_duration_sec);
    for (const auto& ch : chapters) {
        bounds.push_back(ch.start_sec);
        bounds.push_back(ch.end_sec);
    }
    for (const auto& seg : segments) {
        bounds.push_back(seg.start_sec);
        bounds.push_back(seg.end_sec);
    }
    std::sort(bounds.begin(), bounds.end());
    std::vector<double> uniq;
    for (double t : bounds) {
        if (t < 0.0) continue;
        if (uniq.empty() || std::fabs(t - uniq.back()) > 1e-3) {
            uniq.push_back(t);
        }
    }

    std::vector<ChapterRange> merged;
    for (size_t i = 0; i + 1 < uniq.size(); ++i) {
        const double a = uniq[i];
        const double b = uniq[i + 1];
        const double mid = (a + b) * 0.5;

        std::string sb_cats;
        for (const auto& seg : segments) {
            if (mid >= seg.start_sec && mid < seg.end_sec) {
                if (!sb_cats.empty()) sb_cats += ", ";
                sb_cats += seg.category;
            }
        }

        std::string title;
        if (!sb_cats.empty()) {
            title = "[SponsorBlock]: " + sb_cats;
        } else {
            for (const auto& ch : chapters) {
                if (mid >= ch.start_sec && mid < ch.end_sec) {
                    title = ch.title;
                    break;
                }
            }
        }

        if (!merged.empty() && merged.back().title == title) {
            merged.back().end_sec = b;
        } else {
            merged.push_back(ChapterRange{a, b, std::move(title)});
        }
    }
    return merged;
}

inline std::string EscapeFfmetadataValue(std::string_view sv) {
    std::string out;
    out.reserve(sv.size());
    for (char c : sv) {
        if (c == '=' || c == ';' || c == '#' || c == '\\' || c == '\n') {
            out.push_back('\\');
        }
        if (c != '\r') {
            out.push_back(c);
        }
    }
    return out;
}

inline std::string ToFfmetadata(const std::vector<ChapterRange>& chapters) {
    std::ostringstream oss;
    oss << ";FFMETADATA1\n";
    for (const auto& ch : chapters) {
        if (ch.end_sec <= ch.start_sec) continue;
        oss << "[CHAPTER]\n"
            << "TIMEBASE=1/1000\n"
            << "START=" << static_cast<int64_t>(std::llround(ch.start_sec * 1000.0)) << "\n"
            << "END=" << static_cast<int64_t>(std::llround(ch.end_sec * 1000.0)) << "\n"
            << "title=" << EscapeFfmetadataValue(ch.title.empty() ? "Chapter" : ch.title) << "\n";
    }
    return oss.str();
}

} // namespace radium::engine_stream::sponsorblock
