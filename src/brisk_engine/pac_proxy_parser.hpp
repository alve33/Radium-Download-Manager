// SPDX-License-Identifier: Apache-2.0
// Clean-room PAC URL sanitization and FindProxyForURL directive parser.
#pragma once

#include <algorithm>
#include <cctype>
#include <string>
#include <string_view>

namespace radium::brisk::pac {

namespace detail {

[[nodiscard]] inline char AsciiToLower(char ch) noexcept {
    return static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
}

[[nodiscard]] inline bool AsciiIsSpace(char ch) noexcept {
    return std::isspace(static_cast<unsigned char>(ch)) != 0;
}

[[nodiscard]] inline bool StartsWithIgnoreCase(std::string_view text,
                                               std::string_view prefix) noexcept {
    if (text.size() < prefix.size()) {
        return false;
    }
    for (size_t i = 0; i < prefix.size(); ++i) {
        if (AsciiToLower(text[i]) != AsciiToLower(prefix[i])) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] inline bool EqualsIgnoreCase(std::string_view a,
                                           std::string_view b) noexcept {
    if (a.size() != b.size()) {
        return false;
    }
    for (size_t i = 0; i < a.size(); ++i) {
        if (AsciiToLower(a[i]) != AsciiToLower(b[i])) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] inline std::string_view TrimAsciiWhitespace(std::string_view text) noexcept {
    while (!text.empty() && AsciiIsSpace(text.front())) {
        text.remove_prefix(1);
    }
    while (!text.empty() && AsciiIsSpace(text.back())) {
        text.remove_suffix(1);
    }
    return text;
}

}  // namespace detail

/// Strips userinfo, path, query, and fragment from HTTPS URLs before passing
/// them to a PAC script (Netscape/RFC PAC privacy best practice).
[[nodiscard]] inline std::string SanitizeHttpsUrlForPac(std::string_view url) {
    constexpr std::string_view kHttpsPrefix = "https://";
    if (!detail::StartsWithIgnoreCase(url, kHttpsPrefix)) {
        return std::string(url);
    }

    const std::string_view rest = url.substr(kHttpsPrefix.size());
    const size_t auth_end = rest.find_first_of("/?#");
    std::string_view authority =
        (auth_end == std::string_view::npos) ? rest : rest.substr(0, auth_end);

    if (const size_t at_pos = authority.rfind('@'); at_pos != std::string_view::npos) {
        authority.remove_prefix(at_pos + 1);
    }

    std::string sanitized;
    sanitized.reserve(kHttpsPrefix.size() + authority.size() + 1);
    sanitized.append(kHttpsPrefix);
    sanitized.append(authority);
    sanitized.push_back('/');
    return sanitized;
}

/// Parses the first valid directive from a semicolon-delimited PAC
/// FindProxyForURL result (or a single bare WinHTTP host:port token).
/// Returns "" for DIRECT or when no directive matches.
[[nodiscard]] inline std::string ParseFirstProxyDirective(std::string_view pac_answer) {
    size_t pos = 0;
    while (pos <= pac_answer.size()) {
        const size_t semi = pac_answer.find(';', pos);
        const std::string_view raw_entry =
            (semi == std::string_view::npos) ? pac_answer.substr(pos)
                                             : pac_answer.substr(pos, semi - pos);
        pos = (semi == std::string_view::npos) ? pac_answer.size() + 1 : semi + 1;

        const std::string_view entry = detail::TrimAsciiWhitespace(raw_entry);
        if (entry.empty()) {
            continue;
        }

        size_t split = 0;
        while (split < entry.size() && !detail::AsciiIsSpace(entry[split])) {
            ++split;
        }

        const std::string_view keyword = entry.substr(0, split);
        std::string_view rest = detail::TrimAsciiWhitespace(entry.substr(split));

        // Extract the host:port token if additional whitespace-separated tokens exist.
        size_t arg_end = 0;
        while (arg_end < rest.size() && !detail::AsciiIsSpace(rest[arg_end])) {
            ++arg_end;
        }
        const std::string_view host_port = rest.substr(0, arg_end);

        if (detail::EqualsIgnoreCase(keyword, "DIRECT")) {
            return {};
        }

        if (detail::EqualsIgnoreCase(keyword, "PROXY") ||
            detail::EqualsIgnoreCase(keyword, "HTTP")) {
            if (!host_port.empty()) {
                return "http://" + std::string(host_port);
            }
            continue;
        }

        if (detail::EqualsIgnoreCase(keyword, "HTTPS")) {
            if (!host_port.empty()) {
                return "https://" + std::string(host_port);
            }
            continue;
        }

        if (detail::EqualsIgnoreCase(keyword, "SOCKS") ||
            detail::EqualsIgnoreCase(keyword, "SOCKS5")) {
            if (!host_port.empty()) {
                return "socks5h://" + std::string(host_port);
            }
            continue;
        }

        if (detail::EqualsIgnoreCase(keyword, "SOCKS4")) {
            if (!host_port.empty()) {
                return "socks4://" + std::string(host_port);
            }
            continue;
        }

        // WinHTTP may return a single bare host:port token without a scheme keyword.
        if (rest.empty() && keyword.find(':') != std::string_view::npos) {
            return std::string(keyword);
        }
    }

    return {};
}

}  // namespace radium::brisk::pac
