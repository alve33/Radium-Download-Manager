// SPDX-License-Identifier: Apache-2.0
// Clean-room mirror header sanitization and mirror health/selection policy.
#pragma once

#include <cctype>
#include <cstddef>
#include <cstdint>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace radium::brisk::mirrors {

namespace detail {

[[nodiscard]] inline bool AsciiEqualsIgnoreCase(std::string_view a,
                                                std::string_view b) noexcept {
    if (a.size() != b.size()) {
        return false;
    }
    for (size_t i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) !=
            std::tolower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

}  // namespace detail

/// Returns a sanitized copy of request headers containing only safe,
/// non-credential headers (`User-Agent` and `Accept-Language`, matched
/// case-insensitively), stripping `Cookie`, `Authorization`, `Referer`,
/// `Origin`, and all other request-specific headers.
[[nodiscard]] inline std::map<std::string, std::string> SanitizeHeadersForMirror(
    const std::map<std::string, std::string>& own_headers) {
    std::map<std::string, std::string> sanitized;
    for (const auto& [name, value] : own_headers) {
        if (detail::AsciiEqualsIgnoreCase(name, "User-Agent") ||
            detail::AsciiEqualsIgnoreCase(name, "Accept-Language")) {
            sanitized.emplace(name, value);
        }
    }
    return sanitized;
}

struct MirrorEntry {
    std::string url;
    int status = 0;  // 0=Waiting, 1=Checking, 2=InUse, 3=Dropped
    uint64_t bytes_delivered = 0;
    uint32_t consecutive_failures = 0;
    std::string drop_reason;
};

/// Thread-safe mirror pool health tracker and worker source selector.
class MirrorHealthPolicy {
public:
    static constexpr int kStatusWaiting = 0;
    static constexpr int kStatusChecking = 1;
    static constexpr int kStatusInUse = 2;
    static constexpr int kStatusDropped = 3;

    MirrorHealthPolicy() = default;

    explicit MirrorHealthPolicy(std::vector<MirrorEntry> entries)
        : m_entries(std::move(entries)) {}

    size_t AddMirror(std::string url, int initial_status = kStatusWaiting) {
        std::lock_guard<std::mutex> lock(m_mutex);
        const size_t idx = m_entries.size();
        m_entries.push_back(MirrorEntry{
            .url = std::move(url),
            .status = initial_status,
        });
        return idx;
    }

    void SetStatus(size_t idx, int status) {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (idx < m_entries.size()) {
            m_entries[idx].status = status;
        }
    }

    /// Selects a source for the given worker:
    /// - `worker_idx == 0` always returns `std::nullopt` (primary source).
    /// - `worker_idx > 0` returns a round-robin active (`InUse`) mirror index,
    ///   or `std::nullopt` (primary) if no active mirrors are available.
    [[nodiscard]] std::optional<size_t> SelectWorkerSource(uint32_t worker_idx) {
        if (worker_idx == 0) {
            return std::nullopt;
        }

        std::lock_guard<std::mutex> lock(m_mutex);
        std::vector<size_t> active_indices;
        active_indices.reserve(m_entries.size());
        for (size_t i = 0; i < m_entries.size(); ++i) {
            if (m_entries[i].status == kStatusInUse) {
                active_indices.push_back(i);
            }
        }

        if (active_indices.empty()) {
            return std::nullopt;
        }

        const size_t chosen = active_indices[m_rr_cursor % active_indices.size()];
        m_rr_cursor = (m_rr_cursor + 1) % active_indices.size();
        return chosen;
    }

    /// Resets `consecutive_failures` to 0 and adds `bytes` to `bytes_delivered`.
    void RecordTransferSuccess(size_t idx, uint64_t bytes) {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (idx >= m_entries.size()) {
            return;
        }
        m_entries[idx].consecutive_failures = 0;
        m_entries[idx].bytes_delivered += bytes;
    }

    /// Records a transfer failure for mirror `idx`. Drops immediately on
    /// permanent 4xx (`401`, `403`, `404`, `410`) or when
    /// `++consecutive_failures >= max_failures`, recording `drop_reason`.
    void RecordTransferFailure(size_t idx,
                               const std::string& error_code,
                               int http_status,
                               uint32_t max_failures = 3) {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (idx >= m_entries.size()) {
            return;
        }

        MirrorEntry& entry = m_entries[idx];
        if (entry.status == kStatusDropped) {
            return;
        }

        if (IsPermanentHttpFailure(http_status)) {
            ++entry.consecutive_failures;
            entry.status = kStatusDropped;
            entry.drop_reason = FormatDropReason(
                error_code, http_status, true, entry.consecutive_failures);
            return;
        }

        ++entry.consecutive_failures;
        if (entry.consecutive_failures >= max_failures) {
            entry.status = kStatusDropped;
            entry.drop_reason = FormatDropReason(
                error_code, http_status, false, entry.consecutive_failures);
        }
    }

    [[nodiscard]] std::optional<MirrorEntry> GetEntry(size_t idx) const {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (idx >= m_entries.size()) {
            return std::nullopt;
        }
        return m_entries[idx];
    }

    [[nodiscard]] std::vector<MirrorEntry> Snapshot() const {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_entries;
    }

    [[nodiscard]] size_t Size() const {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_entries.size();
    }

    [[nodiscard]] size_t ActiveCount() const {
        std::lock_guard<std::mutex> lock(m_mutex);
        size_t count = 0;
        for (const auto& entry : m_entries) {
            if (entry.status == kStatusInUse) {
                ++count;
            }
        }
        return count;
    }

private:
    [[nodiscard]] static constexpr bool IsPermanentHttpFailure(
        int http_status) noexcept {
        return http_status == 401 || http_status == 403 ||
               http_status == 404 || http_status == 410;
    }

    [[nodiscard]] static std::string FormatDropReason(
        const std::string& error_code,
        int http_status,
        bool permanent_http,
        uint32_t failures) {
        if (permanent_http) {
            std::string reason = "permanent HTTP " + std::to_string(http_status);
            if (!error_code.empty()) {
                reason += " (" + error_code + ")";
            }
            return reason;
        }
        std::string reason =
            "consecutive failures (" + std::to_string(failures) + ")";
        if (!error_code.empty()) {
            reason += ": " + error_code;
        }
        if (http_status > 0) {
            reason += " [HTTP " + std::to_string(http_status) + "]";
        }
        return reason;
    }

    mutable std::mutex m_mutex;
    std::vector<MirrorEntry> m_entries;
    size_t m_rr_cursor = 0;
};

}  // namespace radium::brisk::mirrors
