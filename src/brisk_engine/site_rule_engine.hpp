// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Per-Site Rules Engine (longest-pattern-wins, non-sensitive headers only)
// Clean-room ISO C++20 implementation.
#pragma once

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace radium::brisk {

enum class BrowserLikePolicy {
    kInherit = 0,
    kForce,
    kForbid
};

struct SiteRule {
    std::string pattern;              // "example.com", "*.example.com", or "example.com/path/*"
    std::optional<uint32_t> connections;
    std::optional<std::string> proxy; // "direct" | "system" | "http://host:port" | "socks5://..."
    std::map<std::string, std::string> headers; // non-sensitive only (Cookie/Authorization rejected)
    std::optional<std::string> user_agent;
    BrowserLikePolicy browser_like{BrowserLikePolicy::kInherit};
    std::optional<uint64_t> speed_limit_bps;
    bool single_use_url{false};

    bool operator==(const SiteRule&) const = default;
};

namespace site_rule_detail {

inline std::string LowerAscii(std::string_view sv) {
    std::string out(sv);
    std::transform(out.begin(), out.end(), out.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

inline void SplitHostAndPath(std::string_view url_or_pattern, std::string& out_host, std::string& out_path) {
    std::string_view s = url_or_pattern;
    if (auto sp = s.find("://"); sp != std::string_view::npos) {
        s = s.substr(sp + 3);
    }
    const auto q = s.find_first_of("?#");
    if (q != std::string_view::npos) s = s.substr(0, q);
    const auto slash = s.find('/');
    std::string_view host = (slash == std::string_view::npos) ? s : s.substr(0, slash);
    if (auto colon = host.find(':'); colon != std::string_view::npos) {
        host = host.substr(0, colon);
    }
    out_host = LowerAscii(host);
    out_path = (slash == std::string_view::npos) ? std::string{} : std::string(s.substr(slash));
}

} // namespace site_rule_detail

// Rejects credential-bearing header keys (defense in depth; credentials come from capture/auth).
inline bool IsSensitiveRuleHeader(std::string_view key) noexcept {
    const std::string low = site_rule_detail::LowerAscii(key);
    return low == "cookie" || low == "set-cookie" || low == "authorization" ||
           low == "proxy-authorization";
}

// Filters out sensitive header keys from a SiteRule copy.
inline SiteRule SanitizeSiteRuleHeaders(SiteRule rule) {
    for (auto it = rule.headers.begin(); it != rule.headers.end(); ) {
        if (IsSensitiveRuleHeader(it->first)) {
            it = rule.headers.erase(it);
        } else {
            ++it;
        }
    }
    return rule;
}

// Matches host pattern ("example.com" or "*.example.com") and optional path prefix ("/path/*").
// Returns a specificity score (>0 on match, 0 on no match); higher wins.
inline size_t ScoreSiteRuleMatch(const SiteRule& rule, std::string_view url) {
    if (rule.pattern.empty() || url.empty()) return 0;

    std::string rule_host, rule_path;
    std::string url_host, url_path;
    site_rule_detail::SplitHostAndPath(rule.pattern, rule_host, rule_path);
    site_rule_detail::SplitHostAndPath(url, url_host, url_path);
    if (rule_host.empty() || url_host.empty()) return 0;

    bool host_ok = false;
    size_t host_score = 0;
    if (rule_host.rfind("*.", 0) == 0) {
        const std::string_view suffix = std::string_view(rule_host).substr(2);
        if (!suffix.empty() && url_host.size() > suffix.size() &&
            url_host.compare(url_host.size() - suffix.size(), suffix.size(), suffix) == 0 &&
            url_host[url_host.size() - suffix.size() - 1] == '.') {
            host_ok = true;
            host_score = suffix.size();
        } else if (url_host == suffix) {
            host_ok = true;
            host_score = suffix.size();
        }
    } else if (url_host == rule_host) {
        host_ok = true;
        host_score = rule_host.size() + 1000; // Exact host beats wildcard of equal suffix length
    }
    if (!host_ok) return 0;

    if (rule_path.empty() || rule_path == "/" || rule_path == "/*") {
        return host_score;
    }

    const bool prefix_wild = (rule_path.back() == '*');
    const std::string_view prefix = prefix_wild
                                        ? std::string_view(rule_path).substr(0, rule_path.size() - 1)
                                        : std::string_view(rule_path);
    if (url_path.size() < prefix.size()) return 0;
    if (url_path.compare(0, prefix.size(), prefix) != 0) return 0;
    if (!prefix_wild && url_path.size() != prefix.size()) return 0;
    return host_score + 10000 + prefix.size(); // Host+path beats host-only
}

// Returns the most specific matching SiteRule, or nullptr if none matches.
inline const SiteRule* MatchSiteRule(const std::vector<SiteRule>& rules, std::string_view url) {
    const SiteRule* best = nullptr;
    size_t best_score = 0;
    for (const auto& rule : rules) {
        const size_t score = ScoreSiteRuleMatch(rule, url);
        if (score > best_score) {
            best_score = score;
            best = &rule;
        }
    }
    return best;
}

} // namespace radium::brisk
