// SPDX-License-Identifier: Apache-2.0
// Unit tests for radium::engine_stream loopback Range-prefetch proxy helper.

#include "engine_stream/stream_prefetch_proxy.hpp"

#include <cstdlib>
#include <iostream>
#include <limits>
#include <string>

namespace {

int g_failures = 0;

void Expect(bool cond, const char* expr, int line) {
    if (!cond) {
        std::cerr << "FAIL at line " << line << ": " << expr << '\n';
        ++g_failures;
    }
}

#define EXPECT(expr) Expect((expr), #expr, __LINE__)

void TestParseSingleHttpRange() {
    using radium::engine_stream::ParseSingleHttpRange;

    // Closed range within known size.
    {
        const auto r = ParseSingleHttpRange("bytes=0-1023", 4096);
        EXPECT(r.has_value());
        EXPECT(r->start == 0ULL);
        EXPECT(r->end_inclusive == 1023ULL);
    }

    // Open-ended range with known size.
    {
        const auto r = ParseSingleHttpRange("bytes=100-", 500);
        EXPECT(r.has_value());
        EXPECT(r->start == 100ULL);
        EXPECT(r->end_inclusive == 499ULL);
    }

    // Open-ended range without known size.
    {
        const auto r = ParseSingleHttpRange("bytes=42-", std::nullopt);
        EXPECT(r.has_value());
        EXPECT(r->start == 42ULL);
        EXPECT(r->end_inclusive == std::numeric_limits<uint64_t>::max());
    }

    // Closed range clamped to known size.
    {
        const auto r = ParseSingleHttpRange("bytes=10-9999", 100);
        EXPECT(r.has_value());
        EXPECT(r->start == 10ULL);
        EXPECT(r->end_inclusive == 99ULL);
    }

    // Case-insensitive prefix and surrounding whitespace.
    {
        const auto r = ParseSingleHttpRange("  BYTES=5-15 \t", 100);
        EXPECT(r.has_value());
        EXPECT(r->start == 5ULL);
        EXPECT(r->end_inclusive == 15ULL);
    }

    // Rejected cases: malformed, multi-range, reversed, out-of-bounds, suffix, non-bytes.
    EXPECT(!ParseSingleHttpRange("", 100).has_value());
    EXPECT(!ParseSingleHttpRange("items=0-10", 100).has_value());
    EXPECT(!ParseSingleHttpRange("bytes=0-10, 20-30", 100).has_value());
    EXPECT(!ParseSingleHttpRange("bytes=50-10", 100).has_value());
    EXPECT(!ParseSingleHttpRange("bytes=-50", 100).has_value());
    EXPECT(!ParseSingleHttpRange("bytes=100-", 100).has_value());
    EXPECT(!ParseSingleHttpRange("bytes=0-", 0).has_value());
    EXPECT(!ParseSingleHttpRange("bytes=abc-def", 100).has_value());
    EXPECT(!ParseSingleHttpRange("bytes=0-1-2", 100).has_value());
}

void TestPlanPrefetchChunks() {
    using radium::engine_stream::kPrefetchFirstChunkBytes;
    using radium::engine_stream::kPrefetchMaxAhead;
    using radium::engine_stream::kPrefetchMaxChunkBytes;
    using radium::engine_stream::PlanPrefetchChunks;

    constexpr uint64_t kLargeSize = 20ULL * 1024ULL * 1024ULL;

    // First chunk is 256 KiB, ramps to 512 KiB, then 1 MiB, bounded by max_ahead.
    {
        const auto plans = PlanPrefetchChunks(0, kLargeSize - 1, kLargeSize, std::nullopt);
        EXPECT(plans.size() == kPrefetchMaxAhead);
        EXPECT(plans[0].start == 0ULL);
        EXPECT((plans[0].end_inclusive - plans[0].start + 1ULL) == kPrefetchFirstChunkBytes);
        EXPECT(plans[1].start == kPrefetchFirstChunkBytes);
        EXPECT((plans[1].end_inclusive - plans[1].start + 1ULL) == 2ULL * kPrefetchFirstChunkBytes);
        EXPECT((plans[2].end_inclusive - plans[2].start + 1ULL) == kPrefetchMaxChunkBytes);
        EXPECT((plans[3].end_inclusive - plans[3].start + 1ULL) == kPrefetchMaxChunkBytes);
    }

    // Custom max_ahead bound is respected.
    {
        const auto plans = PlanPrefetchChunks(0, kLargeSize - 1, kLargeSize, std::nullopt, 2U);
        EXPECT(plans.size() == 2U);
    }

    // ends_near prevents aggressive lookahead past the clip boundary.
    {
        const uint64_t ends_near = 400ULL * 1024ULL;
        const auto plans = PlanPrefetchChunks(0, kLargeSize - 1, kLargeSize, ends_near, 6U);
        // Chunk 0: [0, 256 KiB - 1]
        // Chunk 1: [256 KiB, 400 KiB - 1] (clamped to ends_near - 1)
        // Chunk 2: [400 KiB, 656 KiB - 1] (single small chunk past ends_near)
        EXPECT(plans.size() == 3U);
        EXPECT(plans[0].start == 0ULL && plans[0].end_inclusive == kPrefetchFirstChunkBytes - 1ULL);
        EXPECT(plans[1].start == kPrefetchFirstChunkBytes && plans[1].end_inclusive == ends_near - 1ULL);
        EXPECT(plans[2].start == ends_near);
        EXPECT((plans[2].end_inclusive - plans[2].start + 1ULL) == kPrefetchFirstChunkBytes);
    }

    // Starting at or past ends_near emits only one small chunk.
    {
        const uint64_t ends_near = 512ULL * 1024ULL;
        const auto plans = PlanPrefetchChunks(ends_near, kLargeSize - 1, kLargeSize, ends_near, 6U);
        EXPECT(plans.size() == 1U);
        EXPECT(plans[0].start == ends_near);
        EXPECT((plans[0].end_inclusive - plans[0].start + 1ULL) == kPrefetchFirstChunkBytes);
    }
}

void TestStatusAndSchemeHelpers() {
    using radium::engine_stream::GenerateSessionToken;
    using radium::engine_stream::IsAllowedUpstreamScheme;
    using radium::engine_stream::IsRelinkableStatus;

    EXPECT(IsRelinkableStatus(401));
    EXPECT(IsRelinkableStatus(403));
    EXPECT(IsRelinkableStatus(404));
    EXPECT(IsRelinkableStatus(410));
    EXPECT(!IsRelinkableStatus(200));
    EXPECT(!IsRelinkableStatus(206));
    EXPECT(!IsRelinkableStatus(429));
    EXPECT(!IsRelinkableStatus(500));

    EXPECT(IsAllowedUpstreamScheme("https://example.com/video.mp4"));
    EXPECT(IsAllowedUpstreamScheme("http://cdn.example.com:8080/a.m3u8"));
    EXPECT(IsAllowedUpstreamScheme("HTTPS://EXAMPLE.COM/x"));
    EXPECT(!IsAllowedUpstreamScheme("file:///etc/passwd"));
    EXPECT(!IsAllowedUpstreamScheme("ftp://example.com/file"));
    EXPECT(!IsAllowedUpstreamScheme("javascript:alert(1)"));
    EXPECT(!IsAllowedUpstreamScheme("https://"));
    EXPECT(!IsAllowedUpstreamScheme(""));

    const std::string t1 = GenerateSessionToken();
    const std::string t2 = GenerateSessionToken();
    EXPECT(t1.size() >= 32U);
    EXPECT(t2.size() >= 32U);
    EXPECT(t1 != t2);
}

void TestStreamPrefetchRegistry() {
    using radium::engine_stream::PrefetchSource;
    using radium::engine_stream::StreamPrefetchRegistry;

    StreamPrefetchRegistry reg;

    // Non-HTTP(S) registration rejected.
    {
        PrefetchSource bad;
        bad.url = "file:///C:/Windows/win.ini";
        EXPECT(reg.RegisterSource(bad).empty());
        EXPECT(reg.Size() == 0U);
    }

    PrefetchSource src;
    src.url = "https://cdn.example.com/stream.mp4";
    src.format_id = "22";
    src.headers["User-Agent"] = "RadiumTest/1.0";
    src.total_size = 1024ULL * 1024ULL;
    const std::string path = reg.RegisterSource(src);
    EXPECT(!path.empty());
    EXPECT(reg.Size() == 1U);

    // Valid token lookup succeeds.
    {
        const auto found = reg.Lookup(path);
        EXPECT(found.has_value());
        EXPECT(found->url == src.url);
        EXPECT(found->format_id == "22");
    }

    // Wrong token and traversal paths rejected.
    const size_t second_slash = path.find('/', 1);
    EXPECT(second_slash != std::string::npos);
    const std::string id_suffix = path.substr(second_slash);
    const std::string wrong_token_path =
        "/00000000000000000000000000000000" + id_suffix;
    EXPECT(!reg.Lookup(wrong_token_path).has_value());
    EXPECT(!reg.Lookup(path + "/../1").has_value());
    EXPECT(!reg.Lookup(path + "?x=1").has_value());
    EXPECT(!reg.Lookup("/nope").has_value());

    // Relink fires at most once per entry for relinkable status codes.
    int relink_calls = 0;
    reg.SetRelinkCallback([&](const std::string& format_id,
                              const std::string& failed_url) -> std::optional<std::string> {
        ++relink_calls;
        EXPECT(format_id == "22");
        EXPECT(failed_url == "https://cdn.example.com/stream.mp4");
        return std::string("https://cdn2.example.com/refreshed.mp4");
    });

    std::string new_url;
    EXPECT(!reg.TryRelinkOnce(path, 500, new_url));
    EXPECT(relink_calls == 0);

    EXPECT(reg.TryRelinkOnce(path, 403, new_url));
    EXPECT(relink_calls == 1);
    EXPECT(new_url == "https://cdn2.example.com/refreshed.mp4");

    const auto updated = reg.Lookup(path);
    EXPECT(updated.has_value());
    EXPECT(updated->url == "https://cdn2.example.com/refreshed.mp4");

    // Second relink attempt is refused.
    EXPECT(!reg.TryRelinkOnce(path, 403, new_url));
    EXPECT(relink_calls == 1);

    reg.Clear();
    EXPECT(reg.Size() == 0U);
    EXPECT(!reg.Lookup(path).has_value());
}

}  // namespace

int main() {
    TestParseSingleHttpRange();
    TestPlanPrefetchChunks();
    TestStatusAndSchemeHelpers();
    TestStreamPrefetchRegistry();

    if (g_failures != 0) {
        std::cerr << g_failures << " test assertion(s) failed.\n";
        return EXIT_FAILURE;
    }
    std::cout << "All stream_prefetch_proxy tests passed.\n";
    return EXIT_SUCCESS;
}
