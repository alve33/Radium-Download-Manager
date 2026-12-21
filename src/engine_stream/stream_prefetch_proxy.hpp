// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Loopback Range-Prefetch Proxy Helper
#pragma once

#include <cstddef>
#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <vector>

namespace radium::engine_stream {

inline constexpr uint64_t kPrefetchFirstChunkBytes = 256ULL * 1024ULL;
inline constexpr uint64_t kPrefetchMaxChunkBytes = 1024ULL * 1024ULL;
inline constexpr uint32_t kPrefetchMaxAhead = 6U;
inline constexpr size_t kPrefetchMaxHeadBytes = 16ULL * 1024ULL;
inline constexpr size_t kPrefetchMaxPlaylistBytes = 8ULL * 1024ULL * 1024ULL;

struct PrefetchSource {
    std::string url;
    std::map<std::string, std::string> headers;
    std::optional<uint64_t> total_size;
    bool is_playlist{false};
    std::string format_id;
    std::optional<uint64_t> ends_near;
    // Optional path to a live downloading .part file on disk. When set, byte ranges
    // already present locally are served directly from disk without hitting upstream.
    std::string local_part_path;
};

// Rewrites relative/absolute segment, EXT-X-KEY, EXT-X-MAP, and EXT-X-MEDIA URIs
// inside an HLS .m3u8 playlist using |uri_mapper(resolved_url) -> proxy_url|.
std::string RewriteM3u8PlaylistUris(
    std::string_view playlist_text,
    std::string_view base_url,
    const std::function<std::string(const std::string&)>& uri_mapper);

struct PrefetchRangePlan {
    uint64_t start{0};
    uint64_t end_inclusive{0};
};

// Parses a single HTTP byte range header ("bytes=start-end" or "bytes=start-").
// Rejects malformed headers, suffix ranges, non-byte units, and multi-range specs.
std::optional<PrefetchRangePlan> ParseSingleHttpRange(
    std::string_view range_header,
    std::optional<uint64_t> known_size);

// Plans bounded Range prefetch chunks starting at |offset|.
// The first chunk is up to kPrefetchFirstChunkBytes and subsequent chunks double
// up to kPrefetchMaxChunkBytes. When |ends_near| is set, at most one small
// request is planned at or past |ends_near| so partial clips do not over-fetch.
std::vector<PrefetchRangePlan> PlanPrefetchChunks(
    uint64_t offset,
    uint64_t requested_end_inclusive,
    std::optional<uint64_t> total_size,
    std::optional<uint64_t> ends_near,
    uint32_t max_ahead = kPrefetchMaxAhead);

// Returns true for expired/revoked upstream status codes that justify a single relink.
bool IsRelinkableStatus(int http_status) noexcept;

// Strictly permits only http:// and https:// upstream URLs.
bool IsAllowedUpstreamScheme(std::string_view url) noexcept;

// Generates a 32-character lowercase hexadecimal session token.
std::string GenerateSessionToken();

// Token-authenticated allowlist registry for loopback Range-prefetch proxy sources.
// Only registered http/https URLs can be looked up, preventing open-proxy SSRF.
class StreamPrefetchRegistry {
public:
    using RelinkCallback = std::function<std::optional<std::string>(
        const std::string& format_id,
        const std::string& failed_url)>;

    StreamPrefetchRegistry();

    // Registers an allowed upstream source and returns "/<token>/<id>".
    // Returns an empty string if the source URL scheme is not allowed.
    std::string RegisterSource(PrefetchSource source);

    // Validates the token in constant time and rejects malformed/traversal paths.
    std::optional<PrefetchSource> Lookup(std::string_view path_with_token) const;

    void SetRelinkCallback(RelinkCallback cb);

    // Invokes the relink callback at most once per registered entry when
    // IsRelinkableStatus(http_status) is true and updates the entry URL if the
    // returned URL uses an allowed scheme.
    bool TryRelinkOnce(std::string_view path_with_token,
                       int http_status,
                       std::string& out_new_url);

    void Clear();
    size_t Size() const;

private:
    struct Entry {
        PrefetchSource source;
        bool relinked{false};
    };

    std::optional<uint64_t> ValidateAndParseIdLocked(std::string_view path_with_token) const;

    std::string token_;
    mutable std::mutex mutex_;
    std::unordered_map<uint64_t, Entry> entries_;
    uint64_t next_id_{1};
    RelinkCallback relink_cb_;
};

// Lightweight loopback HTTP range-prefetch server on 127.0.0.1:0.
// Serves registered upstream sources to ffmpeg / media tools under constant-time
// token authentication, enforces single HTTP Range parsing, tracks downloaded/served
// bytes, and triggers one-shot relinking on 401/403/404/410 responses.
class StreamPrefetchHttpServer {
public:
    StreamPrefetchHttpServer();
    ~StreamPrefetchHttpServer();

    StreamPrefetchHttpServer(const StreamPrefetchHttpServer&) = delete;
    StreamPrefetchHttpServer& operator=(const StreamPrefetchHttpServer&) = delete;

    bool Start();
    void Stop();
    bool IsRunning() const noexcept { return running_.load(); }
    uint16_t Port() const noexcept { return port_; }

    std::string RegisterSourceUrl(PrefetchSource source);
    void SetRelinkCallback(StreamPrefetchRegistry::RelinkCallback cb);

    uint64_t BytesDownloaded() const noexcept { return bytes_downloaded_.load(); }
    uint64_t BytesServed() const noexcept { return bytes_served_.load(); }
    uint64_t CacheHits() const noexcept { return cache_hits_.load(); }
    uint64_t LocalPartHits() const noexcept { return local_part_hits_.load(); }

private:
    static constexpr size_t kMaxChunkCacheBytes = 32ULL * 1024ULL * 1024ULL;
    struct CachedChunk {
        std::string key;
        std::vector<uint8_t> data;
    };

    bool TryServeFromLocalPart(uintptr_t client_sock,
                               const PrefetchSource& src,
                               std::optional<uint64_t> req_start,
                               std::optional<uint64_t> req_end,
                               bool head_only);
    bool TryGetCachedChunk(const std::string& key, std::vector<uint8_t>& out);
    void PutCachedChunk(const std::string& key, std::vector<uint8_t> data);

    void AcceptLoop();
    void HandleClient(uintptr_t client_sock);

    StreamPrefetchRegistry registry_;
    std::atomic<bool> running_{false};
    uint16_t port_{0};
    uintptr_t listen_sock_{static_cast<uintptr_t>(-1)};
    std::thread accept_thread_;
    std::mutex clients_mutex_;
    std::vector<std::thread> client_threads_;
    std::atomic<uint64_t> bytes_downloaded_{0};
    std::atomic<uint64_t> bytes_served_{0};
    std::atomic<uint64_t> cache_hits_{0};
    std::atomic<uint64_t> local_part_hits_{0};
    std::mutex cache_mutex_;
    std::vector<CachedChunk> chunk_cache_;
    size_t chunk_cache_bytes_{0};
};

}  // namespace radium::engine_stream
