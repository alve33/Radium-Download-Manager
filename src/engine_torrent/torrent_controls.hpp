// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — BitTorrent Seeding Limits, WebSeeds (BEP 19), Trackers & IP Blocklist
#pragma once

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace radium::torrent {

// Per-torrent share-ratio & seed-time stop policy (matches MDM / qBittorrent controls).
struct SeedPolicy {
    double max_share_ratio{0.0};     // 0 = unlimited
    uint32_t max_seed_minutes{0};    // 0 = unlimited
    bool pause_on_limit{true};

    bool ShouldStopSeeding(uint64_t downloaded_bytes,
                           uint64_t uploaded_bytes,
                           double seed_elapsed_minutes) const noexcept {
        if (max_seed_minutes > 0 && seed_elapsed_minutes >= static_cast<double>(max_seed_minutes)) {
            return true;
        }
        if (max_share_ratio > 0.0 && downloaded_bytes > 0) {
            const double ratio = static_cast<double>(uploaded_bytes) / static_cast<double>(downloaded_bytes);
            if (ratio >= max_share_ratio) return true;
        }
        return false;
    }
};

// Validates and deduplicates editable tracker URLs (http://, https://, udp://).
inline std::vector<std::string> NormalizeTrackerList(const std::vector<std::string>& raw_trackers) {
    std::vector<std::string> out;
    std::unordered_set<std::string> seen;
    for (const auto& t : raw_trackers) {
        std::string s = t;
        while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.erase(s.begin());
        while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.pop_back();
        if (s.empty()) continue;
        std::string low = s;
        std::transform(low.begin(), low.end(), low.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (low.rfind("http://", 0) != 0 && low.rfind("https://", 0) != 0 && low.rfind("udp://", 0) != 0) {
            continue;
        }
        if (seen.insert(s).second) {
            out.push_back(std::move(s));
        }
    }
    return out;
}

// Validates BEP 19 WebSeed URLs (http:// / https:// only, deduplicated).
inline std::vector<std::string> NormalizeWebSeeds(const std::vector<std::string>& raw_urls) {
    std::vector<std::string> out;
    std::unordered_set<std::string> seen;
    for (const auto& u : raw_urls) {
        std::string s = u;
        while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.erase(s.begin());
        while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.pop_back();
        if (s.empty()) continue;
        std::string low = s;
        std::transform(low.begin(), low.end(), low.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (low.rfind("http://", 0) != 0 && low.rfind("https://", 0) != 0) continue;
        if (seen.insert(s).second) out.push_back(std::move(s));
    }
    return out;
}

// Note: IP blocklist parsing (PeerGuardian P2P, eMule .dat, and CIDR) is consolidated
// in radium::torrent::TorrentIpBlocklist (see engine_torrent/torrent_engine.hpp).

} // namespace radium::torrent
