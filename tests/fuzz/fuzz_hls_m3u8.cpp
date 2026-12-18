// SPDX-License-Identifier: Apache-2.0
// Fuzz target for HLS #EXTM3U manifest validation.
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string>

#include "engine_stream/nm3u8dl_re_adapter.hpp"
#include "engine_stream/video_extractor.hpp"

extern "C" int FuzzHlsM3u8OneInput(const uint8_t* data, size_t size) {
    if (!data || size == 0) return 0;
    static const radium::stream::Nm3u8dlReAdapter adapter(radium::stream::StreamAdapterConfig{});
    std::string input(reinterpret_cast<const char*>(data), size);
    (void)adapter.ValidateManifestSafety("https://example.com/master.m3u8", input);
    auto parsed = radium::engine_stream::VideoExtractionManager::ParseHlsMasterPlaylist(
        input, "https://example.com/master.m3u8");
    if (parsed.ok()) {
        if (parsed.value->formats.size() > 10000) std::abort();
    }
    return 0;
}

#ifndef RADIUM_FUZZ_NO_MAIN
extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    return FuzzHlsM3u8OneInput(data, size);
}
#endif
