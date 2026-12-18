// SPDX-License-Identifier: Apache-2.0
// Concurrent Multi-Mirror Pool for Radium Download Manager
#pragma once

#include <atomic>
#include <cstdint>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "brisk_engine/http_client.hpp"

namespace radium::brisk {

enum class MirrorState {
    kWaiting,
    kChecking,
    kInUse,
    kDropped,
};

struct MirrorSlot {
    std::string url;
    MirrorState state{MirrorState::kWaiting};
    uint64_t bytes{0};
    uint32_t failures{0};
    std::string drop_reason;
};

class MirrorPool {
public:
    static constexpr uint32_t kMaxConsecutiveFailures = 3;

    explicit MirrorPool(const std::vector<std::string>& alternate_urls);

    // Strips Cookie, Authorization, Referer, Origin, and site-specific headers;
    // keeps only User-Agent and Accept-Language.
    static std::map<std::string, std::string> BuildMirrorHeaders(
        const std::map<std::string, std::string>& own_headers);

    // Verifies candidate mirrors against primary_url (size, digest, and 64-byte head/tail samples).
    void VerifyCandidates(
        const std::string& primary_url,
        uint64_t total_bytes,
        const std::string& primary_digest_hex,
        const std::map<std::string, std::string>& own_headers,
        const HttpNetworkOptions& net_opts,
        bool allow_loopback,
        std::atomic<bool>& cancel_flag,
        int deadline_ms = 20000);

    // Returns std::nullopt for primary (always for worker 0), or an active mirror index.
    std::optional<size_t> SourceForWorker(uint32_t worker_idx) const;

    std::string UrlFor(size_t mirror_idx) const;
    void RecordSuccess(size_t mirror_idx, uint64_t bytes);
    void RecordFailure(size_t mirror_idx, const std::string& error_code, int http_status);
    size_t ActiveMirrorCount() const;
    std::vector<MirrorSlot> Snapshot() const;

private:
    mutable std::mutex m_mu;
    std::vector<MirrorSlot> m_slots;
};

} // namespace radium::brisk
