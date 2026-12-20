// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Single-Use / Signed URL Heuristic Detector
// Clean-room ISO C++20 implementation.
#pragma once

#include <algorithm>
#include <cctype>
#include <string>
#include <string_view>

namespace radium::brisk {

// Detects URLs whose query parameters strongly indicate a signed or single-use
// download token so probe/HEAD requests do not burn the URL before GET.
inline bool IsLikelySingleUseSignedUrl(std::string_view url) noexcept {
    const size_t qpos = url.find('?');
    if (qpos == std::string_view::npos) return false;
    const size_t hash_pos = url.find('#', qpos);
    const std::string_view query = (hash_pos == std::string_view::npos)
                                       ? url.substr(qpos + 1)
                                       : url.substr(qpos + 1, hash_pos - qpos - 1);
    auto equals_icase = [](std::string_view a, std::string_view b) noexcept {
        if (a.size() != b.size()) return false;
        for (size_t i = 0; i < a.size(); ++i) {
            if (std::tolower(static_cast<unsigned char>(a[i])) !=
                std::tolower(static_cast<unsigned char>(b[i]))) {
                return false;
            }
        }
        return true;
    };
    auto starts_icase = [](std::string_view a, std::string_view prefix) noexcept {
        if (a.size() < prefix.size()) return false;
        for (size_t i = 0; i < prefix.size(); ++i) {
            if (std::tolower(static_cast<unsigned char>(a[i])) !=
                std::tolower(static_cast<unsigned char>(prefix[i]))) {
                return false;
            }
        }
        return true;
    };

    size_t pos = 0;
    while (pos <= query.size()) {
        const size_t amp = query.find('&', pos);
        const std::string_view pair = (amp == std::string_view::npos)
                                          ? query.substr(pos)
                                          : query.substr(pos, amp - pos);
        if (!pair.empty()) {
            const size_t eq = pair.find('=');
            const std::string_view key = (eq == std::string_view::npos) ? pair : pair.substr(0, eq);
            if (equals_icase(key, "sig") ||
                equals_icase(key, "signature") ||
                equals_icase(key, "token") ||
                equals_icase(key, "expires") ||
                equals_icase(key, "one_time") ||
                equals_icase(key, "nonce") ||
                equals_icase(key, "hdnea") ||
                starts_icase(key, "x-amz-signature") ||
                starts_icase(key, "x-goog-signature")) {
                return true;
            }
        }
        if (amp == std::string_view::npos) break;
        pos = amp + 1;
    }
    return false;
}

} // namespace radium::brisk
