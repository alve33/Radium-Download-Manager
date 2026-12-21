// SPDX-License-Identifier: Apache-2.0
// Radium Stream Engine — Format selection, codec ranking, and display naming.
#include "engine_stream/video_extractor.hpp"

#include <algorithm>
#include <cctype>
#include <initializer_list>
#include <regex>
#include <string>
#include <string_view>

namespace radium::engine_stream {

namespace {

std::string ToLowerFmt(std::string_view sv) {
    std::string out(sv);
    std::transform(out.begin(), out.end(), out.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

} // namespace

Result<ExtractedFormat> VideoExtractionManager::SelectBestFormat(
    const ExtractionMetadata& metadata,
    const std::string& preferred_quality_or_id) const {
    if (metadata.formats.empty()) {
        return Result<ExtractedFormat>::Err(
            "ERR_EXTRACTOR_NO_VIDEO_FOUND",
            "No downloadable formats available to select.");
    }

    std::string pref = ToLowerFmt(preferred_quality_or_id);
    if (pref.empty() || pref == "best" || pref == "auto" || pref == "highest") {
        for (const auto& f : metadata.formats) {
            if (f.has_video && f.is_downloadable && !f.is_drm_protected) {
                return Result<ExtractedFormat>::Ok(f);
            }
        }
        return Result<ExtractedFormat>::Ok(metadata.formats.front());
    }

    if (pref.find("audio") != std::string::npos || pref == "m4a" || pref == "mp3") {
        for (const auto& f : metadata.formats) {
            if (!f.has_video && f.has_audio && f.is_downloadable) {
                return Result<ExtractedFormat>::Ok(f);
            }
        }
        if (!metadata.raw_audio_streams.empty()) {
            return Result<ExtractedFormat>::Ok(metadata.raw_audio_streams.front());
        }
    }

    for (const auto& f : metadata.formats) {
        if (!f.is_downloadable || f.is_drm_protected) continue;
        if (ToLowerFmt(f.format_id) == pref || ToLowerFmt(f.quality_label) == pref) {
            return Result<ExtractedFormat>::Ok(f);
        }
    }

    uint32_t target_h = 0;
    if (pref.find("4k") != std::string::npos || pref.find("2160") != std::string::npos) target_h = 2160;
    else if (pref.find("2k") != std::string::npos || pref.find("1440") != std::string::npos) target_h = 1440;
    else {
        static const std::regex h_re(R"((\d{3,4})p?)");
        std::smatch m;
        if (std::regex_search(pref, m, h_re) && m.size() > 1) {
            target_h = static_cast<uint32_t>(std::stoul(m[1].str()));
        }
    }

    if (target_h > 0) {
        for (const auto& f : metadata.formats) {
            if (f.has_video && f.is_downloadable && !f.is_drm_protected && f.height == target_h) {
                return Result<ExtractedFormat>::Ok(f);
            }
        }
        for (const auto& f : metadata.formats) {
            if (f.has_video && f.is_downloadable && !f.is_drm_protected && f.height > 0 && f.height <= target_h) {
                return Result<ExtractedFormat>::Ok(f);
            }
        }
    }

    return Result<ExtractedFormat>::Ok(metadata.formats.front());
}

uint8_t VideoExtractionManager::PictureRank(std::string_view vcodec) noexcept {
    if (vcodec.empty()) return 1;
    std::string c = ToLowerFmt(vcodec);
    if (c == "none") return 0;
    auto starts = [&](std::initializer_list<const char*> prefixes) {
        for (const char* p : prefixes) {
            if (c.rfind(p, 0) == 0) return true;
        }
        return false;
    };
    if (starts({"av01", "av1"})) return 10;
    if (starts({"vp9.2", "vp09.02", "vp9.02", "vp09.2"})) return 9;
    if (starts({"vp9", "vp09"})) return 8;
    if (starts({"h265", "x265", "hv", "hev"})) return 7;
    if (starts({"h264", "x264", "avc"})) return 6;
    if (starts({"vp8", "vp08"})) return 5;
    if (starts({"mp4v", "h263"})) return 4;
    if (starts({"theora"})) return 3;
    return 2;
}

uint8_t VideoExtractionManager::SoundRank(std::string_view acodec) noexcept {
    if (acodec.empty()) return 1;
    std::string c = ToLowerFmt(acodec);
    if (c == "none") return 0;
    auto starts = [&](std::initializer_list<const char*> prefixes) {
        for (const char* p : prefixes) {
            if (c.rfind(p, 0) == 0) return true;
        }
        return false;
    };
    if (starts({"flac", "alac"})) return 13;
    if (starts({"wav", "aiff"})) return 12;
    if (starts({"opus"})) return 11;
    if (starts({"vorbis", "ogg"})) return 10;
    if (starts({"aac"})) return 9;
    if (starts({"m4", "mp4"})) return 8;
    if (starts({"mp3"})) return 7;
    if (starts({"ac4", "ac-4"})) return 6;
    if (starts({"ec3", "eac3", "ec-3", "eac-3", "e-ac-3", "e-ac3"})) return 5;
    if (starts({"ac3", "ac-3"})) return 4;
    if (starts({"dts"})) return 3;
    return 2;
}

std::string VideoExtractionManager::CodecDisplayName(std::string_view vcodec) {
    if (vcodec.empty()) return {};
    std::string c(vcodec);
    while (!c.empty() && std::isspace(static_cast<unsigned char>(c.front()))) c.erase(c.begin());
    while (!c.empty() && std::isspace(static_cast<unsigned char>(c.back()))) c.pop_back();
    c = ToLowerFmt(c);
    if (c.rfind("dvh", 0) == 0) return "H.265";
    if (c.rfind("dav1", 0) == 0) return "AV1";
    if (c.rfind("dva", 0) == 0) return "H.264";
    switch (PictureRank(c)) {
        case 10: return "AV1";
        case 8:
        case 9: return "VP9";
        case 7: return "H.265";
        case 6: return "H.264";
        case 5: return "VP8";
        case 4: return (c.rfind("mp4v", 0) == 0) ? "MPEG-4" : "H.263";
        case 3: return "Theora";
        default: return {};
    }
}

} // namespace radium::engine_stream
