// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Format Ranking, HDR/DV, Audio Language & Container Matrix
// Combines Mister resolve.rs (range_rank, plain_id), Prism choices.rs (container compat),
// and Ghost buildFormatPair (language/dubs, 1.1x bitrate bucket, DV demotion).
#pragma once

#include <algorithm>
#include <cctype>
#include <cmath>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

#include "engine_stream/video_extractor.hpp"

namespace radium::engine_stream::ranking {

inline std::string Lower(std::string_view sv) {
    std::string out(sv);
    std::transform(out.begin(), out.end(), out.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

// Mister resolve.rs:1122-1131 dynamic-range ranking (higher = richer).
// Optional demote_dv=true mirrors Ghost buildFormatPair (avoids wrong colors on SDR players).
inline int RangeRank(std::string_view dynamic_range, bool demote_dv = false) {
    const std::string dr = Lower(dynamic_range);
    if (dr.find("hdr12") != std::string::npos) return 6;
    if (dr.find("hdr10+") != std::string::npos || dr.find("hdr10plus") != std::string::npos) return 5;
    if (dr.find("hdr10") != std::string::npos || dr == "hdr") return 4;
    if (dr.find("hlg") != std::string::npos) return 3;
    if (dr == "dv" || dr.find("dolby") != std::string::npos) return demote_dv ? 0 : 2;
    return 1; // SDR
}

// Prism choices.rs:124-189 container compatibility matrix.
inline bool ContainerSupportsVideoCodec(std::string_view container, std::string_view vcodec) {
    const std::string ct = Lower(container);
    const std::string vc = Lower(vcodec);
    if (ct == "mkv" || ct == "webm" && (vc.rfind("vp8", 0) == 0 || vc.rfind("vp9", 0) == 0 || vc.rfind("av01", 0) == 0 || vc.rfind("av1", 0) == 0)) {
        return true;
    }
    if (ct == "mp4" || ct == "m4v" || ct == "mov") {
        // VP8 and Theora are not reliably supported inside MP4 containers.
        if (vc.rfind("vp8", 0) == 0 || vc.rfind("theora", 0) == 0) return false;
        return true;
    }
    return true;
}

inline bool ContainerSupportsAudioCodec(std::string_view container, std::string_view acodec) {
    const std::string ct = Lower(container);
    const std::string ac = Lower(acodec);
    if (ct == "mkv") return true;
    if (ct == "mp4" || ct == "m4a") {
        // Vorbis inside MP4 is rejected by most players (Prism falls back to MKV).
        if (ac.rfind("vorbis", 0) == 0) return false;
        return true;
    }
    if (ct == "webm") {
        return ac.rfind("opus", 0) == 0 || ac.rfind("vorbis", 0) == 0;
    }
    return true;
}

// Auto-fallback from MP4 -> MKV when selected video/audio codecs are incompatible.
inline std::string ResolveSafeContainer(std::string_view requested_container,
                                        std::string_view vcodec,
                                        std::string_view acodec) {
    std::string ct = Lower(requested_container);
    if (ct.empty()) ct = "mp4";
    if (!ContainerSupportsVideoCodec(ct, vcodec) || !ContainerSupportsAudioCodec(ct, acodec)) {
        return "mkv";
    }
    return ct;
}

// Mister resolve.rs:1144-1182 plain_id() guard against yt-dlp format selector keywords.
inline bool IsSafePlainFormatId(std::string_view format_id) {
    if (format_id.empty()) return false;
    const std::string id = Lower(format_id);
    static constexpr const char* kKeywords[] = {
        "best", "worst", "bestvideo", "worstvideo", "bestaudio", "worstaudio",
        "bv", "wv", "ba", "wa", "b", "w", "mp4", "webm", "m4a", "mkv", "mp3", "flv", "3gp"
    };
    for (const char* kw : kKeywords) {
        if (id == kw) return false;
    }
    for (unsigned char c : id) {
        if (!std::isalnum(c) && c != '-' && c != '_' && c != '.') return false;
    }
    return true;
}

struct FormatPairResult {
    std::optional<ExtractedFormat> video;
    std::optional<ExtractedFormat> audio;
    std::string recommended_container{"mp4"};
};

// Ghost buildFormatPair + Mister sounds() ranking:
// Selects best video (height cap, fps, HDR, codec, bitrate) + best audio matching
// preferred_language -> original (language_preference >= 10) -> all, bucketing audio
// bitrate by 32 kbps so codec preference (aac for h264, opus otherwise) breaks ties.
inline FormatPairResult SelectBestFormatPair(
    const std::vector<ExtractedFormat>& formats,
    int max_height = 0,
    std::string_view preferred_vcodec = "",
    std::string_view preferred_language = "",
    std::string_view requested_container = "mp4",
    bool demote_dv = true) {

    FormatPairResult out;
    const std::string pref_vc = Lower(preferred_vcodec);
    const std::string pref_lang = Lower(preferred_language);

    const ExtractedFormat* best_v = nullptr;
    for (const auto& f : formats) {
        if (!f.has_video || !f.is_downloadable || f.is_drm_protected) continue;
        if (best_v == nullptr) {
            best_v = &f;
            continue;
        }
        auto key = [&](const ExtractedFormat& x) {
            const bool within_cap = (max_height <= 0 || x.height == 0 || static_cast<int>(x.height) <= max_height);
            const bool codec_match = !pref_vc.empty() && Lower(x.vcodec).find(pref_vc) != std::string::npos;
            const int hdr = RangeRank(x.dynamic_range, demote_dv);
            const int vrank = VideoExtractionManager::PictureRank(x.vcodec);
            const int fps_bucket = static_cast<int>(std::llround(x.fps));
            return std::make_tuple(within_cap, codec_match, x.height, fps_bucket, hdr, vrank, x.tbr_kbps);
        };
        if (key(f) > key(*best_v)) {
            best_v = &f;
        }
    }

    const bool h264_video = best_v && Lower(best_v->vcodec).find("avc") != std::string::npos;
    auto pick_audio = [&](int pass) -> const ExtractedFormat* {
        const ExtractedFormat* best_a = nullptr;
        for (const auto& f : formats) {
            if (!f.has_audio || f.has_video || !f.is_downloadable || f.is_drm_protected) continue;
            const std::string flang = Lower(f.language);
            if (pass == 0) {
                if (pref_lang.empty() || flang != pref_lang) continue;
            } else if (pass == 1) {
                if (f.language_preference < 10) continue;
            }
            if (!best_a) {
                best_a = &f;
                continue;
            }
            auto akey = [&](const ExtractedFormat& x) {
                const uint64_t abr = x.abr_kbps > 0 ? x.abr_kbps : x.tbr_kbps;
                const uint64_t bucket = static_cast<uint64_t>(std::llround(static_cast<double>(abr) / 32.0)) * 32ULL;
                const int srank = VideoExtractionManager::SoundRank(x.acodec);
                const bool compat_codec = h264_video
                    ? (Lower(x.acodec).find("mp4a") != std::string::npos || Lower(x.acodec).find("aac") != std::string::npos)
                    : (Lower(x.acodec).find("opus") != std::string::npos);
                return std::make_tuple(x.language_preference, bucket, compat_codec, srank, abr);
            };
            if (akey(f) > akey(*best_a)) {
                best_a = &f;
            }
        }
        return best_a;
    };

    const ExtractedFormat* best_a = nullptr;
    for (int pass = 0; pass < 3 && !best_a; ++pass) {
        best_a = pick_audio(pass);
    }

    if (best_v) out.video = *best_v;
    if (best_a) out.audio = *best_a;
    out.recommended_container = ResolveSafeContainer(
        requested_container,
        best_v ? best_v->vcodec : "",
        best_a ? best_a->acodec : (best_v ? best_v->acodec : ""));
    return out;
}

} // namespace radium::engine_stream::ranking
