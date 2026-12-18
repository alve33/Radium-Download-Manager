// SPDX-License-Identifier: Apache-2.0
// Standalone deterministic smoke runner executing all 10 fuzz targets under CTest.
#include <cstdint>
#include <iostream>
#include <random>
#include <string>
#include <vector>

extern "C" int FuzzReprDigestOneInput(const uint8_t* data, size_t size);
extern "C" int FuzzIpcFramingOneInput(const uint8_t* data, size_t size);
extern "C" int FuzzTorrentRssBlocklistOneInput(const uint8_t* data, size_t size);
extern "C" int FuzzDashXmlDomOneInput(const uint8_t* data, size_t size);
extern "C" int FuzzHlsM3u8OneInput(const uint8_t* data, size_t size);
extern "C" int FuzzContentDispositionOneInput(const uint8_t* data, size_t size);
extern "C" int FuzzUrlParserOneInput(const uint8_t* data, size_t size);
extern "C" int FuzzChunkedDecoderOneInput(const uint8_t* data, size_t size);
extern "C" int FuzzZipEocdOneInput(const uint8_t* data, size_t size);
extern "C" int FuzzSettingsJsonOneInput(const uint8_t* data, size_t size);
extern "C" int FuzzBencodeOneInput(const uint8_t* data, size_t size);
extern "C" int FuzzManifestParserOneInput(const uint8_t* data, size_t size);
extern "C" int FuzzPathSanitizerOneInput(const uint8_t* data, size_t size);
extern "C" int FuzzJsonMiniOneInput(const uint8_t* data, size_t size);

int main() {
    const std::vector<std::string> seeds = {
        "",
        "sha-256=:47DEQpj8HBSa+/TImW+5JCeuQeRkm5NMpJWZG3hSuFU=:",
        "bytes 0-1023/2048",
        "http://[::1]:8080/test",
        "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"ping\",\"params\":{}}",
        "d8:announce25:http://127.0.0.1/announce4:infod4:name4:test12:piece lengthi16384e6:pieces20:12345678901234567890ee",
        "magnet:?xt=urn:btih:0123456789abcdef0123456789abcdef01234567&dn=sample",
        "<?xml version='1.0'?><mpd:MPD><!-- c --></mpd:MPD>",
        "#EXTM3U\n#EXT-X-TARGETDURATION:6\n#EXTINF:6.0,\nseg0.ts\n#EXT-X-ENDLIST\n",
        "attachment; filename*=UTF-8''hello%20world.bin",
        "4\r\nWiki\r\n5\r\npedia\r\n0\r\n\r\n",
        "PK\x05\x06\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00",
    };

    auto run_all = [&](const uint8_t* p, size_t len) {
        FuzzReprDigestOneInput(p, len);
        FuzzIpcFramingOneInput(p, len);
        FuzzTorrentRssBlocklistOneInput(p, len);
        FuzzDashXmlDomOneInput(p, len);
        FuzzHlsM3u8OneInput(p, len);
        FuzzContentDispositionOneInput(p, len);
        FuzzUrlParserOneInput(p, len);
        FuzzChunkedDecoderOneInput(p, len);
        FuzzZipEocdOneInput(p, len);
        FuzzSettingsJsonOneInput(p, len);
        FuzzBencodeOneInput(p, len);
        FuzzManifestParserOneInput(p, len);
        FuzzPathSanitizerOneInput(p, len);
        FuzzJsonMiniOneInput(p, len);
    };

    for (const auto& s : seeds) {
        run_all(reinterpret_cast<const uint8_t*>(s.data()), s.size());
    }

    std::mt19937 rng(0x52414449u);
    std::vector<uint8_t> buf(256);
    for (int iter = 0; iter < 1000; ++iter) {
        size_t len = static_cast<size_t>(rng() % buf.size());
        for (size_t i = 0; i < len; ++i) {
            buf[i] = static_cast<uint8_t>(rng() & 0xFFu);
        }
        run_all(buf.data(), len);
    }

    std::cout << "FuzzSmokeTests: 1000+ mutated inputs across 14 targets PASSED\n";
    return 0;
}
