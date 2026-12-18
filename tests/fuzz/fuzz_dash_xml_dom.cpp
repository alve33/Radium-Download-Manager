// SPDX-License-Identifier: Apache-2.0
// Fuzz target for DASH MPD manifest validation & Content-Range parsing.
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string>

#include "brisk_engine/http_client.hpp"
#include "engine_stream/nm3u8dl_re_adapter.hpp"

extern "C" int FuzzDashXmlDomOneInput(const uint8_t* data, size_t size) {
    if (!data || size == 0) return 0;
    static const radium::stream::Nm3u8dlReAdapter adapter(radium::stream::StreamAdapterConfig{});
    std::string input(reinterpret_cast<const char*>(data), size);
    (void)adapter.ValidateManifestSafety("https://example.com/manifest.mpd", input);
    auto cr = radium::brisk::ParseContentRangeExtended(input);
    if (cr.is_valid && !cr.is_unsatisfied) {
        if (cr.range_start > cr.range_end) std::abort();
        if (cr.has_total && cr.range_end >= cr.range_total) std::abort();
    }
    return 0;
}

#ifndef RADIUM_FUZZ_NO_MAIN
extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    return FuzzDashXmlDomOneInput(data, size);
}
#endif
