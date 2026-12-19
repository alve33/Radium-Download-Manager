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

// O(log N) IPv4 blocklist supporting PeerGuardian P2P (`label:a.b.c.d-e.f.g.h`) and CIDR (`a.b.c.d/n`).
class IpBlocklist {
public:
    struct Range {
        uint32_t start{0};
        uint32_t end{0};
    };

    static bool ParseIpv4(std::string_view s, uint32_t& out) noexcept {
        uint32_t parts[4]{};
        int idx = 0;
        uint32_t cur = 0;
        bool has_digit = false;
        for (size_t i = 0; i <= s.size(); ++i) {
            const char c = (i < s.size()) ? s[i] : '.';
            if (c >= '0' && c <= '9') {
                cur = cur * 10 + static_cast<uint32_t>(c - '0');
                if (cur > 255) return false;
                has_digit = true;
            } else if (c == '.') {
                if (!has_digit || idx >= 4) return false;
                parts[idx++] = cur;
                cur = 0;
                has_digit = false;
            } else {
                return false;
            }
        }
        if (idx != 4) return false;
        out = (parts[0] << 24) | (parts[1] << 16) | (parts[2] << 8) | parts[3];
        return true;
    }

    size_t LoadFromText(std::string_view text) {
        std::vector<Range> added;
        std::istringstream iss{std::string(text)};
        std::string line;
        while (std::getline(iss, line)) {
            while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) line.pop_back();
            size_t st = 0;
            while (st < line.size() && (line[st] == ' ' || line[st] == '\t')) ++st;
            std::string_view sv = std::string_view(line).substr(st);
            if (sv.empty() || sv.front() == '#') continue;

            // PeerGuardian format: Description:1.2.3.0-1.2.3.255
            const auto colon = sv.rfind(':');
            if (colon != std::string_view::npos) {
                sv = sv.substr(colon + 1);
            }
            const auto dash = sv.find('-');
            if (dash != std::string_view::npos) {
                uint32_t a = 0, b = 0;
                if (ParseIpv4(sv.substr(0, dash), a) && ParseIpv4(sv.substr(dash + 1), b) && a <= b) {
                    added.push_back(Range{a, b});
                }
                continue;
            }
            // CIDR format: 10.0.0.0/8
            const auto slash = sv.find('/');
            if (slash != std::string_view::npos) {
                uint32_t base = 0;
                if (!ParseIpv4(sv.substr(0, slash), base)) continue;
                int prefix = 0;
                try { prefix = std::stoi(std::string(sv.substr(slash + 1))); } catch (...) { continue; }
                if (prefix < 0 || prefix > 32) continue;
                const uint32_t mask = (prefix == 0) ? 0U : (~0U << (32 - prefix));
                const uint32_t a = base & mask;
                const uint32_t b = a | (~mask);
                added.push_back(Range{a, b});
            }
        }
        if (added.empty()) return 0;
        ranges_.insert(ranges_.end(), added.begin(), added.end());
        Merge();
        return added.size();
    }

    bool IsBlocked(std::string_view ipv4) const noexcept {
        uint32_t ip = 0;
        if (!ParseIpv4(ipv4, ip)) return false;
        return IsBlocked(ip);
    }

    bool IsBlocked(uint32_t ip) const noexcept {
        auto it = std::upper_bound(ranges_.begin(), ranges_.end(), ip,
                                   [](uint32_t v, const Range& r) { return v < r.start; });
        if (it == ranges_.begin()) return false;
        --it;
        return ip >= it->start && ip <= it->end;
    }

    size_t Size() const noexcept { return ranges_.size(); }

private:
    void Merge() {
        std::sort(ranges_.begin(), ranges_.end(), [](const Range& a, const Range& b) {
            return (a.start != b.start) ? (a.start < b.start) : (a.end < b.end);
        });
        std::vector<Range> merged;
        for (const auto& r : ranges_) {
            if (merged.empty() || static_cast<uint64_t>(r.start) > static_cast<uint64_t>(merged.back().end) + 1ULL) {
                merged.push_back(r);
            } else {
                merged.back().end = std::max(merged.back().end, r.end);
            }
        }
        ranges_.swap(merged);
    }

    std::vector<Range> ranges_;
};

} // namespace radium::torrent
