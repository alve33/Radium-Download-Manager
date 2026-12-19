// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — DNS-over-HTTPS (DoH) Resolver & TTL Cache (Windows-only C++20)
// Supports Cloudflare / Google / Quad9 JSON DoH (application/dns-json) without extra dependencies.
#pragma once

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#endif

namespace radium::brisk::doh {

enum class DohProvider {
    kDisabled = 0,
    kCloudflare,
    kGoogle,
    kQuad9,
    kCustom
};

struct DohConfig {
    DohProvider provider{DohProvider::kDisabled};
    std::string custom_endpoint_url;
    uint32_t timeout_ms{5000};
    uint32_t max_ttl_sec{3600};
    uint32_t min_ttl_sec{30};
};

struct DohCacheEntry {
    std::vector<std::string> ips;
    std::chrono::steady_clock::time_point expires_at;
};

inline std::string EndpointForProvider(const DohConfig& cfg) {
    switch (cfg.provider) {
        case DohProvider::kCloudflare: return "https://cloudflare-dns.com/dns-query";
        case DohProvider::kGoogle:     return "https://dns.google/resolve";
        case DohProvider::kQuad9:      return "https://dns.quad9.net:5053/dns-query";
        case DohProvider::kCustom:     return cfg.custom_endpoint_url;
        default:                       return {};
    }
}

inline bool IsValidIpLiteral(std::string_view ip) {
    if (ip.empty() || ip.size() > 45) return false;
#ifdef _WIN32
    IN_ADDR v4{};
    IN6_ADDR v6{};
    const std::string s(ip);
    return inet_pton(AF_INET, s.c_str(), &v4) == 1 ||
           inet_pton(AF_INET6, s.c_str(), &v6) == 1;
#else
    return ip.find('.') != std::string_view::npos || ip.find(':') != std::string_view::npos;
#endif
}

// Builds RFC 8484 JSON DoH query URL: `<endpoint>?name=<host>&type=<A|AAAA>`.
inline std::string BuildDohQueryUrl(std::string_view endpoint, std::string_view host, std::string_view qtype = "A") {
    if (endpoint.empty() || host.empty()) return {};
    std::string out(endpoint);
    out += (out.find('?') == std::string::npos) ? "?name=" : "&name=";
    for (char c : host) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '.') {
            out.push_back(c);
        }
    }
    out += "&type=";
    out.append(qtype);
    return out;
}

// Strictly parses RFC 8484 JSON DoH Answer objects with type == 1 (A) or type == 28 (AAAA).
// Ignores Question/Authority/CNAME/TXT/MX records to prevent spoofed IP injection.
inline std::pair<std::vector<std::string>, uint32_t> ParseDohJsonAnswer(std::string_view json_body) {
    std::vector<std::string> ips;
    uint32_t min_ttl = 300;
    bool saw_ttl = false;

    const size_t ans_pos = json_body.find("\"Answer\"");
    if (ans_pos == std::string_view::npos) return {std::move(ips), min_ttl};
    const size_t arr_start = json_body.find('[', ans_pos + 8);
    if (arr_start == std::string_view::npos) return {std::move(ips), min_ttl};
    const size_t arr_end = json_body.find(']', arr_start + 1);
    if (arr_end == std::string_view::npos) return {std::move(ips), min_ttl};

    const std::string_view arr = json_body.substr(arr_start + 1, arr_end - arr_start - 1);
    size_t pos = 0;
    while (pos < arr.size() && ips.size() < 32) {
        const size_t obj_start = arr.find('{', pos);
        if (obj_start == std::string_view::npos) break;
        const size_t obj_end = arr.find('}', obj_start + 1);
        if (obj_end == std::string_view::npos) break;
        const std::string_view obj = arr.substr(obj_start + 1, obj_end - obj_start - 1);
        pos = obj_end + 1;

        auto read_uint = [&](std::string_view key, uint32_t& out_val) -> bool {
            const size_t kp = obj.find(key);
            if (kp == std::string_view::npos) return false;
            const size_t col = obj.find(':', kp + key.size());
            if (col == std::string_view::npos) return false;
            size_t i = col + 1;
            while (i < obj.size() && (obj[i] == ' ' || obj[i] == '\t')) ++i;
            uint32_t v = 0;
            bool any = false;
            while (i < obj.size() && obj[i] >= '0' && obj[i] <= '9') {
                any = true;
                if (v > 429496720U) return false;
                v = v * 10 + static_cast<uint32_t>(obj[i] - '0');
                ++i;
            }
            if (!any) return false;
            out_val = v;
            return true;
        };

        uint32_t rtype = 0;
        if (!read_uint("\"type\"", rtype) || (rtype != 1 && rtype != 28)) continue;

        const size_t dp = obj.find("\"data\"");
        if (dp == std::string_view::npos) continue;
        const size_t col = obj.find(':', dp + 6);
        if (col == std::string_view::npos) continue;
        const size_t q1 = obj.find('"', col + 1);
        if (q1 == std::string_view::npos) continue;
        const size_t q2 = obj.find('"', q1 + 1);
        if (q2 == std::string_view::npos) continue;

        const std::string_view candidate = obj.substr(q1 + 1, q2 - q1 - 1);
        if (IsValidIpLiteral(candidate)) {
            ips.emplace_back(candidate);
            uint32_t ttl_val = 0;
            if (read_uint("\"TTL\"", ttl_val)) {
                min_ttl = saw_ttl ? std::min(min_ttl, ttl_val) : ttl_val;
                saw_ttl = true;
            }
        }
    }
    return {std::move(ips), min_ttl};
}

class DohCache {
public:
    static constexpr size_t kMaxEntries = 512;

    std::optional<std::vector<std::string>> Lookup(const std::string& host) {
        std::lock_guard<std::mutex> lock(mu_);
        const auto it = entries_.find(host);
        if (it == entries_.end()) return std::nullopt;
        if (std::chrono::steady_clock::now() >= it->second.expires_at) {
            entries_.erase(it);
            return std::nullopt;
        }
        return it->second.ips;
    }

    void Store(const std::string& host, std::vector<std::string> ips, uint32_t ttl_sec, const DohConfig& cfg) {
        if (host.empty() || ips.empty()) return;
        const uint32_t clamped = std::clamp(ttl_sec, cfg.min_ttl_sec, cfg.max_ttl_sec);
        const auto now = std::chrono::steady_clock::now();
        std::lock_guard<std::mutex> lock(mu_);
        if (entries_.size() >= kMaxEntries && entries_.find(host) == entries_.end()) {
            // Evict expired entries first, then oldest-expiring entry
            for (auto it = entries_.begin(); it != entries_.end(); ) {
                if (now >= it->second.expires_at) it = entries_.erase(it);
                else ++it;
            }
            if (entries_.size() >= kMaxEntries) {
                auto oldest = entries_.begin();
                for (auto it = entries_.begin(); it != entries_.end(); ++it) {
                    if (it->second.expires_at < oldest->second.expires_at) oldest = it;
                }
                entries_.erase(oldest);
            }
        }
        entries_[host] = DohCacheEntry{
            std::move(ips),
            now + std::chrono::seconds(clamped)
        };
    }

    size_t Size() {
        std::lock_guard<std::mutex> lock(mu_);
        return entries_.size();
    }

    void Clear() {
        std::lock_guard<std::mutex> lock(mu_);
        entries_.clear();
    }

private:
    std::mutex mu_;
    std::map<std::string, DohCacheEntry> entries_;
};

} // namespace radium::brisk::doh
