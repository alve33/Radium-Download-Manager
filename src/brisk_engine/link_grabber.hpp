// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Multi-URL Link Grabber, Batch Classifier & Cloud Host Normalizer
// Pure Windows-only C++20, zero external dependencies.
#pragma once

#include <algorithm>
#include <cctype>
#include <map>
#include <optional>
#include <regex>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace radium::brisk::grabber {

enum class LinkCategory {
    kVideo = 0,
    kAudio,
    kArchive,
    kDocument,
    kImage,
    kInstaller,
    kTorrent,
    kCloudHost,
    kOther
};

inline std::string_view CategoryName(LinkCategory c) noexcept {
    switch (c) {
        case LinkCategory::kVideo:     return "Video";
        case LinkCategory::kAudio:     return "Audio";
        case LinkCategory::kArchive:   return "Archive";
        case LinkCategory::kDocument:  return "Document";
        case LinkCategory::kImage:     return "Image";
        case LinkCategory::kInstaller: return "Installer";
        case LinkCategory::kTorrent:   return "Torrent";
        case LinkCategory::kCloudHost: return "CloudHost";
        default:                       return "Other";
    }
}

struct GrabbedLink {
    std::string raw_url;
    std::string normalized_url;
    std::string host;
    std::string cloud_provider; // "gdrive", "gofile", "mediafire", "rapidgator", or ""
    LinkCategory category{LinkCategory::kOther};
};

inline std::string LowerAscii(std::string_view sv) {
    std::string out(sv);
    std::transform(out.begin(), out.end(), out.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

inline std::string ExtractHost(std::string_view url) {
    const auto sp = url.find("://");
    if (sp == std::string_view::npos) return {};
    const auto start = sp + 3;
    const auto end = url.find_first_of("/?#:", start);
    return LowerAscii(url.substr(start, end == std::string_view::npos ? std::string_view::npos : end - start));
}

// Extracts Google Drive file ID from `/file/d/<ID>`, `open?id=<ID>`, or `uc?id=<ID>`.
inline std::optional<std::string> ExtractGoogleDriveFileId(std::string_view url) {
    const std::string s(url);
    const std::string low = LowerAscii(s);
    if (low.find("drive.google.com") == std::string::npos &&
        low.find("drive.usercontent.google.com") == std::string::npos) {
        return std::nullopt;
    }
    static const std::regex kPathRe(R"(/file/d/([A-Za-z0-9_-]{10,}))");
    static const std::regex kQueryRe(R"([?&]id=([A-Za-z0-9_-]{10,}))");
    std::smatch m;
    if (std::regex_search(s, m, kPathRe)) return m[1].str();
    if (std::regex_search(s, m, kQueryRe)) return m[1].str();
    return std::nullopt;
}

// Builds direct Google Drive large-file download URL bypassing interstitial confirmation page.
inline std::string BuildGoogleDriveDirectUrl(std::string_view file_id) {
    return "https://drive.usercontent.google.com/download?id=" + std::string(file_id) + "&export=download&confirm=t";
}

// Extracts Gofile content ID from `https://gofile.io/d/<ID>`.
inline std::optional<std::string> ExtractGofileContentId(std::string_view url) {
    const std::string s(url);
    if (LowerAscii(s).find("gofile.io") == std::string::npos) return std::nullopt;
    static const std::regex kRe(R"(gofile\.io/d/([A-Za-z0-9]{4,32}))", std::regex::icase);
    std::smatch m;
    if (std::regex_search(s, m, kRe)) return m[1].str();
    return std::nullopt;
}

inline bool MatchesHostOrSubdomain(std::string_view host, std::string_view domain) noexcept {
    if (host == domain) return true;
    return host.size() > domain.size() &&
           host.compare(host.size() - domain.size(), domain.size(), domain) == 0 &&
           host[host.size() - domain.size() - 1] == '.';
}

inline std::string DetectCloudProvider(std::string_view url, std::string_view host) {
    if (ExtractGoogleDriveFileId(url).has_value()) return "gdrive";
    if (ExtractGofileContentId(url).has_value()) return "gofile";
    const std::string h = LowerAscii(host);
    if (MatchesHostOrSubdomain(h, "mediafire.com")) return "mediafire";
    if (MatchesHostOrSubdomain(h, "rapidgator.net") || h == "rg.to") return "rapidgator";
    if (MatchesHostOrSubdomain(h, "mega.nz") || MatchesHostOrSubdomain(h, "mega.co.nz")) return "mega";
    return {};
}

inline LinkCategory ClassifyUrlCategory(std::string_view url, std::string_view cloud_provider) {
    const std::string low = LowerAscii(url);
    if (low.rfind("magnet:?", 0) == 0 || low.find(".torrent") != std::string::npos) {
        return LinkCategory::kTorrent;
    }
    if (!cloud_provider.empty()) return LinkCategory::kCloudHost;

    // Strip query/fragment before checking file extension
    const auto q = low.find_first_of("?#");
    const std::string_view path = (q == std::string::npos) ? std::string_view(low) : std::string_view(low).substr(0, q);
    auto has_ext = [&](std::initializer_list<std::string_view> exts) {
        for (auto e : exts) {
            if (path.size() >= e.size() && path.substr(path.size() - e.size()) == e) return true;
        }
        return false;
    };

    if (has_ext({".mp4", ".mkv", ".webm", ".avi", ".mov", ".flv", ".m3u8", ".mpd"})) return LinkCategory::kVideo;
    if (has_ext({".mp3", ".flac", ".wav", ".m4a", ".opus", ".aac", ".ogg"})) return LinkCategory::kAudio;
    if (has_ext({".zip", ".rar", ".7z", ".tar", ".gz", ".xz", ".bz2", ".zst", ".iso"})) return LinkCategory::kArchive;
    if (has_ext({".pdf", ".docx", ".doc", ".xlsx", ".pptx", ".epub", ".txt", ".csv"})) return LinkCategory::kDocument;
    if (has_ext({".jpg", ".jpeg", ".png", ".webp", ".gif", ".bmp", ".svg", ".avif"})) return LinkCategory::kImage;
    if (has_ext({".exe", ".msi", ".msix", ".appx"})) return LinkCategory::kInstaller;
    return LinkCategory::kOther;
}

// Extracts, deduplicates, normalizes (incl. Google Drive direct link), and classifies
// all HTTP/HTTPS/magnet/ed2k links from arbitrary clipboard text or HTML.
inline std::vector<GrabbedLink> ExtractAndClassifyLinks(std::string_view text, size_t max_links = 5000) {
    static const std::regex kUrlRe(R"((?:https?://[^\s"'<>()\[\]{}]+|magnet:\?[^\s"'<>]+|ed2k://[^\s"'<>]+))", std::regex::icase);
    std::vector<GrabbedLink> out;
    std::unordered_set<std::string> seen;

    std::string input(text);
    auto it = std::sregex_iterator(input.begin(), input.end(), kUrlRe);
    auto end = std::sregex_iterator();
    for (; it != end && out.size() < max_links; ++it) {
        std::string raw = it->str();
        while (!raw.empty() && (raw.back() == '.' || raw.back() == ',' || raw.back() == ';' || raw.back() == ':')) {
            raw.pop_back();
        }
        if (raw.empty() || !seen.insert(raw).second) continue;

        GrabbedLink g;
        g.raw_url = raw;
        g.host = ExtractHost(raw);
        g.cloud_provider = DetectCloudProvider(raw, g.host);
        if (g.cloud_provider == "gdrive") {
            if (auto fid = ExtractGoogleDriveFileId(raw)) {
                g.normalized_url = BuildGoogleDriveDirectUrl(*fid);
            } else {
                g.normalized_url = raw;
            }
        } else {
            g.normalized_url = raw;
        }
        g.category = ClassifyUrlCategory(g.normalized_url, g.cloud_provider);
        out.push_back(std::move(g));
    }
    return out;
}

inline std::map<std::string, std::vector<GrabbedLink>> GroupByHost(const std::vector<GrabbedLink>& links) {
    std::map<std::string, std::vector<GrabbedLink>> grouped;
    for (const auto& l : links) {
        grouped[l.host.empty() ? "unknown" : l.host].push_back(l);
    }
    return grouped;
}

} // namespace radium::brisk::grabber
