// SPDX-License-Identifier: Apache-2.0
#include "brisk_engine/mirror_pool.hpp"
#include "brisk_engine/mirror_selection_policy.hpp"

#include <algorithm>
#include <cctype>
#include <thread>

namespace radium::brisk {

namespace {

std::string ToLowerAscii(std::string_view sv) {
    std::string out(sv);
    for (char& c : out) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return out;
}

bool ShouldDropImmediately(const std::string& code, int http_status) {
    if (http_status >= 400 && http_status <= 499 && http_status != 429) {
        return true;
    }
    return code == "ERR_HTTP_FILE_CHANGED" ||
           code == "ERR_HTTP_RANGE_PROTOCOL" ||
           code == "ERR_NET_TLS_FAILED" ||
           code == "ERR_NET_UNSAFE_HOST" ||
           code == "ERR_NET_UNSAFE_REDIRECT";
}

bool FetchRangeSample(
    const std::string& url,
    const std::map<std::string, std::string>& headers,
    uint64_t start,
    uint64_t end,
    const HttpNetworkOptions& net_opts,
    bool allow_loopback,
    std::atomic<bool>& cancel_flag,
    HttpResponseMeta& out_meta,
    std::vector<uint8_t>& out_bytes) {
    out_bytes.clear();
    auto res = HttpClient::PerformGet(
        url, headers, start, end, 5000, allow_loopback, cancel_flag,
        [&](const HttpResponseMeta& meta) -> HeaderAction {
            out_meta = meta;
            if (meta.status_code != 206) {
                return HeaderAction::kAbort;
            }
            return HeaderAction::kContinue;
        },
        [&](const uint8_t* data, size_t len) -> bool {
            out_bytes.insert(out_bytes.end(), data, data + len);
            return out_bytes.size() <= static_cast<size_t>(end - start + 1) + 64;
        },
        net_opts);
    return res.ok() && out_meta.status_code == 206;
}

} // namespace

MirrorPool::MirrorPool(const std::vector<std::string>& alternate_urls) {
    for (const auto& u : alternate_urls) {
        if (u.empty()) continue;
        bool dup = false;
        for (const auto& s : m_slots) {
            if (s.url == u) { dup = true; break; }
        }
        if (!dup) {
            MirrorSlot slot;
            slot.url = u;
            m_slots.push_back(std::move(slot));
        }
    }
}

std::map<std::string, std::string> MirrorPool::BuildMirrorHeaders(
    const std::map<std::string, std::string>& own_headers) {
    return mirrors::SanitizeHeadersForMirror(own_headers);
}

void MirrorPool::VerifyCandidates(
    const std::string& primary_url,
    uint64_t total_bytes,
    const std::string& primary_digest_hex,
    const std::map<std::string, std::string>& own_headers,
    const HttpNetworkOptions& net_opts,
    bool allow_loopback,
    std::atomic<bool>& cancel_flag,
    int deadline_ms) {
    if (m_slots.empty() || total_bytes == 0 || cancel_flag.load()) {
        return;
    }
    const auto deadline_tp = (deadline_ms > 0)
        ? (std::chrono::steady_clock::now() + std::chrono::milliseconds(deadline_ms))
        : (std::chrono::steady_clock::time_point::max)();
    auto past_deadline = [&]() {
        return cancel_flag.load() || (deadline_ms > 0 && std::chrono::steady_clock::now() >= deadline_tp);
    };

    const uint64_t sample_len = std::min<uint64_t>(16384ULL, total_bytes);
    HttpResponseMeta p_head_meta;
    std::vector<uint8_t> p_head_bytes;
    if (!FetchRangeSample(primary_url, own_headers, 0, sample_len - 1,
                          net_opts, allow_loopback, cancel_flag, p_head_meta, p_head_bytes) ||
        p_head_bytes.size() != sample_len) {
        return;
    }

    const bool check_mid = total_bytes > (3ULL * 16384ULL);
    const uint64_t mid_start = check_mid ? ((total_bytes / 2ULL) - 8192ULL) : 0ULL;
    HttpResponseMeta p_mid_meta;
    std::vector<uint8_t> p_mid_bytes;
    if (check_mid) {
        if (!FetchRangeSample(primary_url, own_headers, mid_start, mid_start + 16384ULL - 1ULL,
                              net_opts, allow_loopback, cancel_flag, p_mid_meta, p_mid_bytes) ||
            p_mid_bytes.size() != 16384ULL) {
            return;
        }
    }

    const bool check_tail = total_bytes > (2ULL * 16384ULL);
    const uint64_t tail_start = check_tail ? (total_bytes - 16384ULL) : 0ULL;
    HttpResponseMeta p_tail_meta;
    std::vector<uint8_t> p_tail_bytes;
    if (check_tail) {
        if (!FetchRangeSample(primary_url, own_headers, tail_start, total_bytes - 1,
                              net_opts, allow_loopback, cancel_flag, p_tail_meta, p_tail_bytes) ||
            p_tail_bytes.size() != 16384ULL) {
            return;
        }
    }

    const auto mirror_hdrs = BuildMirrorHeaders(own_headers);
    const size_t n = m_slots.size();
    std::vector<std::thread> verifiers;
    verifiers.reserve(n);
    for (size_t i = 0; i < n; ++i) {
        verifiers.emplace_back([&, i]() {
            std::string url;
            {
                std::lock_guard<std::mutex> lk(m_mu);
                m_slots[i].state = MirrorState::kChecking;
                url = m_slots[i].url;
            }
            if (past_deadline()) {
                std::lock_guard<std::mutex> lk(m_mu);
                m_slots[i].state = MirrorState::kDropped;
                m_slots[i].drop_reason = "Mirror verification deadline exceeded";
                return;
            }
            if (url == primary_url) {
                std::lock_guard<std::mutex> lk(m_mu);
                m_slots[i].state = MirrorState::kDropped;
                m_slots[i].drop_reason = "Duplicate of primary URL";
                return;
            }

            HttpResponseMeta m_head_meta;
            std::vector<uint8_t> m_head_bytes;
            if (!FetchRangeSample(url, mirror_hdrs, 0, sample_len - 1,
                                  net_opts, allow_loopback, cancel_flag, m_head_meta, m_head_bytes)) {
                std::lock_guard<std::mutex> lk(m_mu);
                m_slots[i].state = MirrorState::kDropped;
                m_slots[i].drop_reason = "Mirror does not support 206 byte ranges";
                return;
            }
            if (m_head_meta.range_total != total_bytes || m_head_bytes != p_head_bytes) {
                std::lock_guard<std::mutex> lk(m_mu);
                m_slots[i].state = MirrorState::kDropped;
                m_slots[i].drop_reason = "Mirror size or head sample mismatch";
                return;
            }
            if (!primary_digest_hex.empty() && !m_head_meta.server_digest_hex.empty() &&
                m_head_meta.server_digest_hex != primary_digest_hex) {
                std::lock_guard<std::mutex> lk(m_mu);
                m_slots[i].state = MirrorState::kDropped;
                m_slots[i].drop_reason = "Mirror digest mismatch";
                return;
            }
            if (check_mid && !past_deadline()) {
                HttpResponseMeta m_mid_meta;
                std::vector<uint8_t> m_mid_bytes;
                if (!FetchRangeSample(url, mirror_hdrs, mid_start, mid_start + 16384ULL - 1ULL,
                                      net_opts, allow_loopback, cancel_flag, m_mid_meta, m_mid_bytes) ||
                    m_mid_bytes != p_mid_bytes) {
                    std::lock_guard<std::mutex> lk(m_mu);
                    m_slots[i].state = MirrorState::kDropped;
                    m_slots[i].drop_reason = "Mirror mid sample mismatch";
                    return;
                }
            }
            if (check_tail && !past_deadline()) {
                HttpResponseMeta m_tail_meta;
                std::vector<uint8_t> m_tail_bytes;
                if (!FetchRangeSample(url, mirror_hdrs, tail_start, total_bytes - 1,
                                      net_opts, allow_loopback, cancel_flag, m_tail_meta, m_tail_bytes) ||
                    m_tail_bytes != p_tail_bytes) {
                    std::lock_guard<std::mutex> lk(m_mu);
                    m_slots[i].state = MirrorState::kDropped;
                    m_slots[i].drop_reason = "Mirror tail sample mismatch";
                    return;
                }
            }

            std::lock_guard<std::mutex> lk(m_mu);
            m_slots[i].state = MirrorState::kInUse;
        });
    }
    for (auto& t : verifiers) {
        if (t.joinable()) t.join();
    }
}

std::optional<size_t> MirrorPool::SourceForWorker(uint32_t worker_idx) const {
    if (worker_idx == 0) return std::nullopt;
    std::lock_guard<std::mutex> lk(m_mu);
    std::vector<size_t> in_use;
    for (size_t i = 0; i < m_slots.size(); ++i) {
        if (m_slots[i].state == MirrorState::kInUse) {
            in_use.push_back(i);
        }
    }
    if (in_use.empty()) return std::nullopt;
    const size_t slot = static_cast<size_t>(worker_idx) % (in_use.size() + 1);
    return (slot == 0) ? std::nullopt : std::optional<size_t>(in_use[slot - 1]);
}

std::string MirrorPool::UrlFor(size_t mirror_idx) const {
    std::lock_guard<std::mutex> lk(m_mu);
    return (mirror_idx < m_slots.size()) ? m_slots[mirror_idx].url : std::string{};
}

void MirrorPool::RecordSuccess(size_t mirror_idx, uint64_t bytes) {
    std::lock_guard<std::mutex> lk(m_mu);
    if (mirror_idx >= m_slots.size()) return;
    m_slots[mirror_idx].failures = 0;
    m_slots[mirror_idx].bytes += bytes;
}

void MirrorPool::RecordFailure(size_t mirror_idx, const std::string& error_code, int http_status) {
    std::lock_guard<std::mutex> lk(m_mu);
    if (mirror_idx >= m_slots.size()) return;
    auto& s = m_slots[mirror_idx];
    if (s.state == MirrorState::kDropped) return;
    ++s.failures;
    if (ShouldDropImmediately(error_code, http_status) || s.failures >= kMaxConsecutiveFailures) {
        s.state = MirrorState::kDropped;
        s.drop_reason = error_code;
    }
}

size_t MirrorPool::ActiveMirrorCount() const {
    std::lock_guard<std::mutex> lk(m_mu);
    size_t count = 0;
    for (const auto& s : m_slots) {
        if (s.state == MirrorState::kInUse) ++count;
    }
    return count;
}

std::vector<MirrorSlot> MirrorPool::Snapshot() const {
    std::lock_guard<std::mutex> lk(m_mu);
    return m_slots;
}

} // namespace radium::brisk
