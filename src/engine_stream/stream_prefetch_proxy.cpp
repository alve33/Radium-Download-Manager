// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Loopback Range-Prefetch Proxy Helper
// Inspired by MDM's crates/tools/src/partserve.rs design.

#include "stream_prefetch_proxy.hpp"
#include "brisk_engine/http_client.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <limits>
#include <random>
#include <sstream>
#include <utility>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#endif

namespace radium::engine_stream {
namespace {

constexpr bool IsAsciiWhitespace(char ch) noexcept {
    return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n';
}

constexpr bool IsAsciiDigit(char ch) noexcept {
    return ch >= '0' && ch <= '9';
}

constexpr char ToAsciiLower(char ch) noexcept {
    if (ch >= 'A' && ch <= 'Z') {
        return static_cast<char>(ch - 'A' + 'a');
    }
    return ch;
}

std::string_view TrimAscii(std::string_view s) noexcept {
    while (!s.empty() && IsAsciiWhitespace(s.front())) {
        s.remove_prefix(1);
    }
    while (!s.empty() && IsAsciiWhitespace(s.back())) {
        s.remove_suffix(1);
    }
    return s;
}

bool EqualsIgnoreCaseAscii(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) {
        return false;
    }
    for (size_t i = 0; i < a.size(); ++i) {
        if (ToAsciiLower(a[i]) != ToAsciiLower(b[i])) {
            return false;
        }
    }
    return true;
}

std::optional<uint64_t> ParseStrictUint64(std::string_view s) noexcept {
    if (s.empty()) {
        return std::nullopt;
    }
    uint64_t value = 0;
    constexpr uint64_t kMax = std::numeric_limits<uint64_t>::max();
    for (char ch : s) {
        if (!IsAsciiDigit(ch)) {
            return std::nullopt;
        }
        const uint64_t digit = static_cast<uint64_t>(ch - '0');
        if (value > (kMax - digit) / 10ULL) {
            return std::nullopt;
        }
        value = value * 10ULL + digit;
    }
    return value;
}

bool ConstantTimeEqual(std::string_view a, std::string_view b) noexcept {
    const size_t max_len = std::max(a.size(), b.size());
    unsigned char diff = static_cast<unsigned char>((a.size() != b.size()) ? 1U : 0U);
    for (size_t i = 0; i < max_len; ++i) {
        const unsigned char ca = (i < a.size()) ? static_cast<unsigned char>(a[i]) : 0U;
        const unsigned char cb = (i < b.size()) ? static_cast<unsigned char>(b[i]) : 0U;
        diff |= static_cast<unsigned char>(ca ^ cb);
    }
    return diff == 0U;
}

}  // namespace

std::optional<PrefetchRangePlan> ParseSingleHttpRange(
    std::string_view range_header,
    std::optional<uint64_t> known_size) {
    const std::string_view trimmed = TrimAscii(range_header);
    constexpr std::string_view kPrefix = "bytes=";
    if (trimmed.size() <= kPrefix.size()) {
        return std::nullopt;
    }
    if (!EqualsIgnoreCaseAscii(trimmed.substr(0, kPrefix.size()), kPrefix)) {
        return std::nullopt;
    }

    const std::string_view spec = trimmed.substr(kPrefix.size());
    if (spec.find(',') != std::string_view::npos) {
        return std::nullopt;
    }

    const size_t dash_pos = spec.find('-');
    if (dash_pos == std::string_view::npos || spec.find('-', dash_pos + 1) != std::string_view::npos) {
        return std::nullopt;
    }

    const std::string_view start_str = spec.substr(0, dash_pos);
    const std::string_view end_str = spec.substr(dash_pos + 1);

    const auto start = ParseStrictUint64(start_str);
    if (!start.has_value()) {
        return std::nullopt;
    }

    if (known_size.has_value()) {
        if (*known_size == 0ULL || *start >= *known_size) {
            return std::nullopt;
        }
    }

    uint64_t end_inclusive = 0;
    if (end_str.empty()) {
        end_inclusive = known_size.has_value()
            ? (*known_size - 1ULL)
            : std::numeric_limits<uint64_t>::max();
    } else {
        const auto parsed_end = ParseStrictUint64(end_str);
        if (!parsed_end.has_value() || *parsed_end < *start) {
            return std::nullopt;
        }
        end_inclusive = known_size.has_value()
            ? std::min(*parsed_end, *known_size - 1ULL)
            : *parsed_end;
    }

    return PrefetchRangePlan{*start, end_inclusive};
}

std::vector<PrefetchRangePlan> PlanPrefetchChunks(
    uint64_t offset,
    uint64_t requested_end_inclusive,
    std::optional<uint64_t> total_size,
    std::optional<uint64_t> ends_near,
    uint32_t max_ahead) {
    std::vector<PrefetchRangePlan> plans;
    if (max_ahead == 0U) {
        return plans;
    }

    uint64_t limit = requested_end_inclusive;
    if (total_size.has_value()) {
        if (*total_size == 0ULL) {
            return plans;
        }
        limit = std::min(limit, *total_size - 1ULL);
    }

    if (offset > limit) {
        return plans;
    }

    uint64_t cursor = offset;
    uint64_t chunk_size = kPrefetchFirstChunkBytes;
    bool issued_past_ends_near = false;

    while (plans.size() < static_cast<size_t>(max_ahead) && cursor <= limit) {
        const bool past_ends_near = ends_near.has_value() && cursor >= *ends_near;
        if (past_ends_near) {
            if (issued_past_ends_near) {
                break;
            }
            const uint64_t remaining = limit - cursor;
            const uint64_t span = std::min(kPrefetchFirstChunkBytes - 1ULL, remaining);
            plans.push_back(PrefetchRangePlan{cursor, cursor + span});
            issued_past_ends_near = true;
            break;
        }

        const uint64_t remaining = limit - cursor;
        uint64_t span = std::min(chunk_size - 1ULL, remaining);
        if (ends_near.has_value() && cursor < *ends_near) {
            const uint64_t until_ends_near = (*ends_near - cursor) - 1ULL;
            span = std::min(span, until_ends_near);
        }

        const uint64_t end = cursor + span;
        plans.push_back(PrefetchRangePlan{cursor, end});

        if (end == std::numeric_limits<uint64_t>::max()) {
            break;
        }
        cursor = end + 1ULL;
        chunk_size = std::min(chunk_size * 2ULL, kPrefetchMaxChunkBytes);
    }

    return plans;
}

bool IsRelinkableStatus(int http_status) noexcept {
    return http_status == 401 || http_status == 403 || http_status == 404 || http_status == 410;
}

bool IsAllowedUpstreamScheme(std::string_view url) noexcept {
    if (url.empty()) {
        return false;
    }
    constexpr std::string_view kHttp = "http://";
    constexpr std::string_view kHttps = "https://";

    size_t scheme_len = 0;
    if (url.size() > kHttp.size() && EqualsIgnoreCaseAscii(url.substr(0, kHttp.size()), kHttp)) {
        scheme_len = kHttp.size();
    } else if (url.size() > kHttps.size() && EqualsIgnoreCaseAscii(url.substr(0, kHttps.size()), kHttps)) {
        scheme_len = kHttps.size();
    } else {
        return false;
    }

    const std::string_view rest = url.substr(scheme_len);
    if (rest.empty() || IsAsciiWhitespace(rest.front()) || rest.front() == '/') {
        return false;
    }
    for (unsigned char ch : url) {
        if (ch < 0x20U || ch == 0x7FU) {
            return false;
        }
    }
    return true;
}

std::string GenerateSessionToken() {
    static constexpr char kHex[] = "0123456789abcdef";
    std::array<uint8_t, 16> bytes{};

    std::random_device rd;
    for (size_t i = 0; i < bytes.size(); i += 4) {
        const unsigned int v = rd();
        bytes[i] = static_cast<uint8_t>((v >> 24U) & 0xFFU);
        bytes[i + 1] = static_cast<uint8_t>((v >> 16U) & 0xFFU);
        bytes[i + 2] = static_cast<uint8_t>((v >> 8U) & 0xFFU);
        bytes[i + 3] = static_cast<uint8_t>(v & 0xFFU);
    }

    // Mix monotonic clock ticks in case an environment has a weak random_device.
    const auto now = static_cast<uint64_t>(
        std::chrono::steady_clock::now().time_since_epoch().count());
    for (size_t i = 0; i < 8; ++i) {
        bytes[i] ^= static_cast<uint8_t>((now >> (i * 8U)) & 0xFFU);
    }

    std::string hex;
    hex.reserve(bytes.size() * 2);
    for (uint8_t b : bytes) {
        hex.push_back(kHex[(b >> 4U) & 0x0FU]);
        hex.push_back(kHex[b & 0x0FU]);
    }
    return hex;
}

StreamPrefetchRegistry::StreamPrefetchRegistry()
    : token_(GenerateSessionToken()) {}

std::optional<uint64_t> StreamPrefetchRegistry::ValidateAndParseIdLocked(
    std::string_view path_with_token) const {
    if (path_with_token.size() < 4 || path_with_token.front() != '/') {
        return std::nullopt;
    }
    if (path_with_token.find('\\') != std::string_view::npos ||
        path_with_token.find("..") != std::string_view::npos ||
        path_with_token.find('?') != std::string_view::npos ||
        path_with_token.find('#') != std::string_view::npos) {
        return std::nullopt;
    }

    const std::string_view without_leading = path_with_token.substr(1);
    const size_t slash = without_leading.find('/');
    if (slash == std::string_view::npos) {
        return std::nullopt;
    }

    const std::string_view supplied_token = without_leading.substr(0, slash);
    const std::string_view id_part = without_leading.substr(slash + 1);
    if (id_part.empty() || id_part.find('/') != std::string_view::npos) {
        return std::nullopt;
    }

    if (!ConstantTimeEqual(supplied_token, token_)) {
        return std::nullopt;
    }

    return ParseStrictUint64(id_part);
}

std::string StreamPrefetchRegistry::RegisterSource(PrefetchSource source) {
    if (!IsAllowedUpstreamScheme(source.url)) {
        return {};
    }

    std::lock_guard<std::mutex> lock(mutex_);
    const uint64_t id = next_id_++;
    entries_.emplace(id, Entry{std::move(source), false});
    return "/" + token_ + "/" + std::to_string(id);
}

std::optional<PrefetchSource> StreamPrefetchRegistry::Lookup(
    std::string_view path_with_token) const {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto id = ValidateAndParseIdLocked(path_with_token);
    if (!id.has_value()) {
        return std::nullopt;
    }
    const auto it = entries_.find(*id);
    if (it == entries_.end()) {
        return std::nullopt;
    }
    return it->second.source;
}

void StreamPrefetchRegistry::SetRelinkCallback(RelinkCallback cb) {
    std::lock_guard<std::mutex> lock(mutex_);
    relink_cb_ = std::move(cb);
}

bool StreamPrefetchRegistry::TryRelinkOnce(std::string_view path_with_token,
                                           int http_status,
                                           std::string& out_new_url) {
    out_new_url.clear();
    if (!IsRelinkableStatus(http_status)) {
        return false;
    }

    uint64_t target_id = 0;
    std::string format_id;
    std::string failed_url;
    RelinkCallback cb;

    {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto id = ValidateAndParseIdLocked(path_with_token);
        if (!id.has_value() || !relink_cb_) {
            return false;
        }
        const auto it = entries_.find(*id);
        if (it == entries_.end() || it->second.relinked) {
            return false;
        }
        it->second.relinked = true;
        target_id = *id;
        format_id = it->second.source.format_id;
        failed_url = it->second.source.url;
        cb = relink_cb_;
    }

    const auto new_url = cb(format_id, failed_url);
    if (!new_url.has_value() || !IsAllowedUpstreamScheme(*new_url)) {
        return false;
    }

    {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto it = entries_.find(target_id);
        if (it == entries_.end()) {
            return false;
        }
        it->second.source.url = *new_url;
    }

    out_new_url = *new_url;
    return true;
}

void StreamPrefetchRegistry::Clear() {
    std::lock_guard<std::mutex> lock(mutex_);
    entries_.clear();
}

size_t StreamPrefetchRegistry::Size() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return entries_.size();
}

// ============================================================================
// StreamPrefetchHttpServer (127.0.0.1:0 loopback HTTP range-prefetch server)
// ============================================================================

#ifdef _WIN32
namespace {

void SendAll(SOCKET s, const char* data, size_t len) {
    size_t sent_total = 0;
    while (sent_total < len) {
        const int chunk = static_cast<int>(std::min<size_t>(len - sent_total, 65536));
        const int n = send(s, data + sent_total, chunk, 0);
        if (n <= 0) break;
        sent_total += static_cast<size_t>(n);
    }
}

void SendHttpStatus(SOCKET s, int code, const char* reason, std::string_view body = {}) {
    std::ostringstream oss;
    oss << "HTTP/1.1 " << code << " " << reason << "\r\n"
        << "Content-Type: text/plain\r\n"
        << "Content-Length: " << body.size() << "\r\n"
        << "Connection: close\r\n\r\n";
    if (!body.empty()) {
        oss << body;
    }
    const std::string resp = oss.str();
    SendAll(s, resp.data(), resp.size());
}

std::string FindHeaderCaseInsensitive(std::string_view headers_block, std::string_view target_lower) {
    size_t line_start = 0;
    while (line_start < headers_block.size()) {
        size_t line_end = headers_block.find("\r\n", line_start);
        if (line_end == std::string_view::npos) line_end = headers_block.size();
        const std::string_view line = headers_block.substr(line_start, line_end - line_start);
        const size_t colon = line.find(':');
        if (colon != std::string_view::npos) {
            std::string_view name = line.substr(0, colon);
            if (name.size() == target_lower.size()) {
                bool match = true;
                for (size_t i = 0; i < name.size(); ++i) {
                    if (ToAsciiLower(name[i]) != target_lower[i]) {
                        match = false;
                        break;
                    }
                }
                if (match) {
                    std::string_view val = line.substr(colon + 1);
                    while (!val.empty() && IsAsciiWhitespace(val.front())) val.remove_prefix(1);
                    while (!val.empty() && IsAsciiWhitespace(val.back())) val.remove_suffix(1);
                    return std::string(val);
                }
            }
        }
        if (line_end == headers_block.size()) break;
        line_start = line_end + 2;
    }
    return {};
}

} // namespace
#endif

StreamPrefetchHttpServer::StreamPrefetchHttpServer() = default;

StreamPrefetchHttpServer::~StreamPrefetchHttpServer() {
    Stop();
}

std::string StreamPrefetchHttpServer::RegisterSourceUrl(PrefetchSource source) {
    const std::string path = registry_.RegisterSource(std::move(source));
    if (path.empty() || port_ == 0) {
        return {};
    }
    return "http://127.0.0.1:" + std::to_string(port_) + path;
}

void StreamPrefetchHttpServer::SetRelinkCallback(StreamPrefetchRegistry::RelinkCallback cb) {
    registry_.SetRelinkCallback(std::move(cb));
}

bool StreamPrefetchHttpServer::Start() {
#ifndef _WIN32
    return false;
#else
    if (running_.load()) return true;

    WSADATA wsa{};
    const bool wsa_ok = (WSAStartup(MAKEWORD(2, 2), &wsa) == 0);
    if (!wsa_ok) return false;

    SOCKET ls = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (ls == INVALID_SOCKET) {
        WSACleanup();
        return false;
    }

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = 0;
    if (bind(ls, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0 ||
        listen(ls, SOMAXCONN) != 0) {
        closesocket(ls);
        WSACleanup();
        return false;
    }

    int addr_len = sizeof(addr);
    if (getsockname(ls, reinterpret_cast<sockaddr*>(&addr), &addr_len) != 0) {
        closesocket(ls);
        WSACleanup();
        return false;
    }

    port_ = ntohs(addr.sin_port);
    listen_sock_ = static_cast<uintptr_t>(ls);
    running_.store(true);
    accept_thread_ = std::thread(&StreamPrefetchHttpServer::AcceptLoop, this);
    return true;
#endif
}

void StreamPrefetchHttpServer::Stop() {
#ifdef _WIN32
    const bool was_running = running_.exchange(false);
    const SOCKET ls = static_cast<SOCKET>(listen_sock_);
    listen_sock_ = static_cast<uintptr_t>(INVALID_SOCKET);
    if (ls != INVALID_SOCKET) {
        closesocket(ls);
    }
    if (was_running && accept_thread_.joinable()) {
        accept_thread_.join();
    }
    std::vector<std::thread> to_join;
    {
        std::lock_guard<std::mutex> lk(clients_mutex_);
        to_join.swap(client_threads_);
    }
    for (auto& t : to_join) {
        if (t.joinable()) t.join();
    }
    if (was_running) {
        WSACleanup();
    }
#endif
    port_ = 0;
}

void StreamPrefetchHttpServer::AcceptLoop() {
#ifdef _WIN32
    while (running_.load()) {
        SOCKET ls = static_cast<SOCKET>(listen_sock_);
        if (ls == INVALID_SOCKET) break;
        sockaddr_in client_addr{};
        int client_len = sizeof(client_addr);
        SOCKET cs = accept(ls, reinterpret_cast<sockaddr*>(&client_addr), &client_len);
        if (cs == INVALID_SOCKET) {
            if (!running_.load()) break;
            continue;
        }
        std::lock_guard<std::mutex> lk(clients_mutex_);
        client_threads_.emplace_back(&StreamPrefetchHttpServer::HandleClient, this, static_cast<uintptr_t>(cs));
        if (client_threads_.size() >= 64) {
            for (auto& t : client_threads_) {
                if (t.joinable()) t.join();
            }
            client_threads_.clear();
        }
    }
#endif
}

void StreamPrefetchHttpServer::HandleClient(uintptr_t client_sock) {
#ifdef _WIN32
    SOCKET cs = static_cast<SOCKET>(client_sock);
    DWORD timeout_ms = 5000;
    setsockopt(cs, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeout_ms), sizeof(timeout_ms));

    std::string req;
    req.reserve(1024);
    char buf[2048];
    size_t header_end = std::string::npos;
    while (req.size() < kPrefetchMaxHeadBytes) {
        const int n = recv(cs, buf, sizeof(buf), 0);
        if (n <= 0) break;
        req.append(buf, static_cast<size_t>(n));
        header_end = req.find("\r\n\r\n");
        if (header_end != std::string::npos) break;
    }

    if (header_end == std::string::npos) {
        SendHttpStatus(cs, 400, "Bad Request");
        closesocket(cs);
        return;
    }

    const size_t first_crlf = req.find("\r\n");
    const std::string_view req_line(req.data(), first_crlf == std::string::npos ? header_end : first_crlf);
    const size_t sp1 = req_line.find(' ');
    if (sp1 == std::string_view::npos) {
        SendHttpStatus(cs, 400, "Bad Request");
        closesocket(cs);
        return;
    }
    const size_t sp2 = req_line.find(' ', sp1 + 1);
    if (sp2 == std::string_view::npos) {
        SendHttpStatus(cs, 400, "Bad Request");
        closesocket(cs);
        return;
    }

    const std::string_view method = req_line.substr(0, sp1);
    const std::string_view path = req_line.substr(sp1 + 1, sp2 - sp1 - 1);
    if (method != "GET" && method != "HEAD") {
        SendHttpStatus(cs, 405, "Method Not Allowed");
        closesocket(cs);
        return;
    }

    auto src_opt = registry_.Lookup(path);
    if (!src_opt.has_value()) {
        SendHttpStatus(cs, 403, "Forbidden", "Invalid token or unknown stream entry");
        closesocket(cs);
        return;
    }

    const std::string_view headers_block(req.data(), header_end);
    const std::string range_hdr = FindHeaderCaseInsensitive(headers_block, "range");
    std::optional<uint64_t> req_start;
    std::optional<uint64_t> req_end;
    if (!range_hdr.empty()) {
        auto parsed = ParseSingleHttpRange(range_hdr, src_opt->total_size);
        if (!parsed.has_value()) {
            SendHttpStatus(cs, 416, "Range Not Satisfiable");
            closesocket(cs);
            return;
        }
        req_start = parsed->start;
        req_end = parsed->end_inclusive;
    }

    const bool head_only = (method == "HEAD");
    // Surpass partserve.rs: if a live .part file already holds the requested range locally,
    // serve directly from disk for zero-latency preview scrubbing without redundant upstream traffic.
    if (!src_opt->local_part_path.empty() &&
        TryServeFromLocalPart(cs, *src_opt, req_start, req_end, head_only)) {
        closesocket(cs);
        return;
    }

    // Check bounded in-memory chunk cache for exact range requests (instant replay/scrub).
    std::string cache_key;
    if (!head_only && !src_opt->is_playlist && req_start.has_value() && req_end.has_value()) {
        const uint64_t span = (*req_end >= *req_start) ? (*req_end - *req_start + 1) : 0;
        if (span > 0 && span <= kPrefetchMaxChunkBytes) {
            cache_key = src_opt->url + "#" + std::to_string(*req_start) + "-" + std::to_string(*req_end);
            std::vector<uint8_t> cached;
            if (TryGetCachedChunk(cache_key, cached)) {
                std::ostringstream oss;
                oss << "HTTP/1.1 206 Partial Content\r\n"
                    << "Content-Length: " << cached.size() << "\r\n";
                if (src_opt->total_size.has_value()) {
                    oss << "Content-Range: bytes " << *req_start << "-" << *req_end
                        << "/" << *src_opt->total_size << "\r\n";
                }
                oss << "Accept-Ranges: bytes\r\nConnection: close\r\n\r\n";
                const std::string hdr = oss.str();
                SendAll(cs, hdr.data(), hdr.size());
                SendAll(cs, reinterpret_cast<const char*>(cached.data()), cached.size());
                bytes_served_.fetch_add(cached.size(), std::memory_order_relaxed);
                cache_hits_.fetch_add(1, std::memory_order_relaxed);
                closesocket(cs);
                return;
            }
        }
    }

    std::atomic<bool> cancel_flag{false};
    std::string active_url = src_opt->url;
    bool headers_sent = false;
    bool relink_attempted = false;
    std::vector<uint8_t> cache_accum;
    const bool should_cache = !cache_key.empty();
    if (should_cache) {
        cache_accum.reserve(static_cast<size_t>(std::min<uint64_t>(*req_end - *req_start + 1, kPrefetchMaxChunkBytes)));
    }

    for (int attempt = 0; attempt < 2; ++attempt) {
        auto res = radium::brisk::HttpClient::PerformGet(
            active_url,
            src_opt->headers,
            req_start,
            req_end,
            15000,
            true,
            cancel_flag,
            [&](const radium::brisk::HttpResponseMeta& meta) -> radium::brisk::HeaderAction {
                if (IsRelinkableStatus(meta.status_code) && !relink_attempted) {
                    return radium::brisk::HeaderAction::kAbort;
                }
                if (meta.status_code >= 400) {
                    return radium::brisk::HeaderAction::kAbort;
                }
                std::ostringstream oss;
                const int out_code = meta.is_partial_content ? 206 : 200;
                oss << "HTTP/1.1 " << out_code << (out_code == 206 ? " Partial Content" : " OK") << "\r\n";
                if (!meta.content_type.empty()) {
                    oss << "Content-Type: " << meta.content_type << "\r\n";
                }
                if (meta.has_content_length) {
                    oss << "Content-Length: " << meta.content_length << "\r\n";
                }
                if (meta.is_partial_content && meta.has_range_total) {
                    oss << "Content-Range: bytes " << meta.range_start << "-" << meta.range_end
                        << "/" << meta.range_total << "\r\n";
                }
                oss << "Accept-Ranges: bytes\r\nConnection: close\r\n\r\n";
                const std::string hdr_str = oss.str();
                SendAll(cs, hdr_str.data(), hdr_str.size());
                headers_sent = true;
                return head_only ? radium::brisk::HeaderAction::kStopSuccess
                                 : radium::brisk::HeaderAction::kContinue;
            },
            [&](const uint8_t* data, size_t len) -> bool {
                bytes_downloaded_.fetch_add(len, std::memory_order_relaxed);
                if (should_cache && cache_accum.size() + len <= kPrefetchMaxChunkBytes) {
                    cache_accum.insert(cache_accum.end(), data, data + len);
                }
                SendAll(cs, reinterpret_cast<const char*>(data), len);
                bytes_served_.fetch_add(len, std::memory_order_relaxed);
                return running_.load();
            });

        if (res.ok() && should_cache && !cache_accum.empty()) {
            PutCachedChunk(cache_key, std::move(cache_accum));
        }

        if (res.ok() || headers_sent) {
            break;
        }
        int status_hint = 0;
        if (res.error.has_value()) {
            const auto& code = res.error->code;
            if (code == "ERR_HTTP_401") status_hint = 401;
            else if (code == "ERR_HTTP_403") status_hint = 403;
            else if (code == "ERR_HTTP_404") status_hint = 404;
            else if (code == "ERR_HTTP_410") status_hint = 410;
        }
        std::string new_url;
        if (!relink_attempted && status_hint != 0 && registry_.TryRelinkOnce(path, status_hint, new_url)) {
            relink_attempted = true;
            active_url = std::move(new_url);
            continue;
        }
        SendHttpStatus(cs, 502, "Bad Gateway", "Upstream fetch failed");
        break;
    }

    closesocket(cs);
#else
    (void)client_sock;
#endif
}

bool StreamPrefetchHttpServer::TryServeFromLocalPart(
    uintptr_t client_sock,
    const PrefetchSource& src,
    std::optional<uint64_t> req_start,
    std::optional<uint64_t> req_end,
    bool head_only) {
#ifdef _WIN32
    std::error_code ec;
    const std::filesystem::path part_path(src.local_part_path);
    if (!std::filesystem::exists(part_path, ec)) return false;
    const uint64_t local_size = std::filesystem::file_size(part_path, ec);
    if (ec || local_size == 0) return false;

    const uint64_t start = req_start.value_or(0);
    if (start >= local_size) return false;
    const uint64_t desired_end = req_end.has_value() ? *req_end : (local_size - 1);
    // Only serve locally when the entire requested range is already flushed to disk
    // (or when no explicit end was given, serve up to local_size - 1).
    if (req_end.has_value() && desired_end >= local_size) return false;
    const uint64_t end = std::min<uint64_t>(desired_end, local_size - 1);
    const uint64_t len = end - start + 1;

    std::ifstream ifs(part_path, std::ios::binary);
    if (!ifs.is_open()) return false;
    ifs.seekg(static_cast<std::streamoff>(start), std::ios::beg);
    if (!ifs) return false;

    const SOCKET cs = static_cast<SOCKET>(client_sock);
    std::ostringstream oss;
    const bool partial = req_start.has_value() || req_end.has_value();
    const uint64_t total_display = src.total_size.value_or(local_size);
    oss << "HTTP/1.1 " << (partial ? "206 Partial Content" : "200 OK") << "\r\n"
        << "Content-Length: " << len << "\r\n";
    if (partial) {
        oss << "Content-Range: bytes " << start << "-" << end << "/" << total_display << "\r\n";
    }
    oss << "Accept-Ranges: bytes\r\nX-Radium-Source: local-part\r\nConnection: close\r\n\r\n";
    const std::string hdr = oss.str();
    SendAll(cs, hdr.data(), hdr.size());

    if (!head_only) {
        char buf[65536];
        uint64_t rem = len;
        while (rem > 0 && ifs) {
            const std::streamsize to_read = static_cast<std::streamsize>(std::min<uint64_t>(rem, sizeof(buf)));
            ifs.read(buf, to_read);
            const std::streamsize got = ifs.gcount();
            if (got <= 0) break;
            SendAll(cs, buf, static_cast<size_t>(got));
            bytes_served_.fetch_add(static_cast<uint64_t>(got), std::memory_order_relaxed);
            rem -= static_cast<uint64_t>(got);
        }
    }
    local_part_hits_.fetch_add(1, std::memory_order_relaxed);
    return true;
#else
    (void)client_sock; (void)src; (void)req_start; (void)req_end; (void)head_only;
    return false;
#endif
}

bool StreamPrefetchHttpServer::TryGetCachedChunk(const std::string& key, std::vector<uint8_t>& out) {
    std::lock_guard<std::mutex> lock(cache_mutex_);
    for (auto it = chunk_cache_.begin(); it != chunk_cache_.end(); ++it) {
        if (it->key == key) {
            out = it->data;
            // Move to back (LRU)
            CachedChunk entry = std::move(*it);
            chunk_cache_.erase(it);
            chunk_cache_.push_back(std::move(entry));
            return true;
        }
    }
    return false;
}

void StreamPrefetchHttpServer::PutCachedChunk(const std::string& key, std::vector<uint8_t> data) {
    if (data.empty() || data.size() > kMaxChunkCacheBytes) return;
    std::lock_guard<std::mutex> lock(cache_mutex_);
    for (auto it = chunk_cache_.begin(); it != chunk_cache_.end(); ++it) {
        if (it->key == key) {
            chunk_cache_bytes_ -= it->data.size();
            chunk_cache_.erase(it);
            break;
        }
    }
    while (!chunk_cache_.empty() && chunk_cache_bytes_ + data.size() > kMaxChunkCacheBytes) {
        chunk_cache_bytes_ -= chunk_cache_.front().data.size();
        chunk_cache_.erase(chunk_cache_.begin());
    }
    chunk_cache_bytes_ += data.size();
    chunk_cache_.push_back(CachedChunk{key, std::move(data)});
}

namespace {

std::string ResolveRelativeHlsUri(std::string_view base_url, std::string_view ref) {
    if (ref.rfind("http://", 0) == 0 || ref.rfind("https://", 0) == 0 ||
        ref.rfind("data:", 0) == 0 || ref.rfind("skd://", 0) == 0) {
        return std::string(ref);
    }
    const auto scheme_end = base_url.find("://");
    if (scheme_end == std::string_view::npos) return std::string(ref);
    const auto authority_end = base_url.find('/', scheme_end + 3);
    const std::string_view origin = (authority_end == std::string_view::npos)
        ? base_url
        : base_url.substr(0, authority_end);
    if (!ref.empty() && ref.front() == '/') {
        return std::string(origin) + std::string(ref);
    }
    const auto last_slash = base_url.rfind('/');
    if (last_slash == std::string_view::npos || last_slash < scheme_end + 3) {
        return std::string(origin) + "/" + std::string(ref);
    }
    return std::string(base_url.substr(0, last_slash + 1)) + std::string(ref);
}

std::string RewriteUriAttribute(
    std::string_view line,
    std::string_view base_url,
    const std::function<std::string(const std::string&)>& uri_mapper) {
    constexpr std::string_view kKey = "URI=\"";
    const auto pos = line.find(kKey);
    if (pos == std::string_view::npos) return std::string(line);
    const auto val_start = pos + kKey.size();
    const auto val_end = line.find('"', val_start);
    if (val_end == std::string_view::npos) return std::string(line);
    const std::string orig = std::string(line.substr(val_start, val_end - val_start));
    const std::string resolved = ResolveRelativeHlsUri(base_url, orig);
    const std::string mapped = uri_mapper(resolved);
    std::string out;
    out.reserve(line.size() + mapped.size());
    out.append(line.substr(0, val_start));
    out.append(mapped);
    out.append(line.substr(val_end));
    return out;
}

}  // namespace

std::string RewriteM3u8PlaylistUris(
    std::string_view playlist_text,
    std::string_view base_url,
    const std::function<std::string(const std::string&)>& uri_mapper) {
    if (!uri_mapper) return std::string(playlist_text);
    std::string out;
    out.reserve(playlist_text.size() + 256);
    size_t pos = 0;
    while (pos <= playlist_text.size()) {
        const size_t nl = playlist_text.find('\n', pos);
        const bool has_nl = (nl != std::string_view::npos);
        std::string_view raw_line = has_nl ? playlist_text.substr(pos, nl - pos) : playlist_text.substr(pos);
        const bool had_cr = (!raw_line.empty() && raw_line.back() == '\r');
        if (had_cr) raw_line.remove_suffix(1);

        if (!raw_line.empty()) {
            if (raw_line.front() == '#') {
                if (raw_line.rfind("#EXT-X-KEY:", 0) == 0 ||
                    raw_line.rfind("#EXT-X-MAP:", 0) == 0 ||
                    raw_line.rfind("#EXT-X-MEDIA:", 0) == 0) {
                    out += RewriteUriAttribute(raw_line, base_url, uri_mapper);
                } else {
                    out.append(raw_line);
                }
            } else {
                const std::string resolved = ResolveRelativeHlsUri(base_url, raw_line);
                out += uri_mapper(resolved);
            }
        }
        if (!has_nl) break;
        if (had_cr) out.push_back('\r');
        out.push_back('\n');
        pos = nl + 1;
    }
    return out;
}

}  // namespace radium::engine_stream
