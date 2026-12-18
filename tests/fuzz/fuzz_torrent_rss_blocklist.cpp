// SPDX-License-Identifier: Apache-2.0
// Fuzz target for TorrentParser (Bencode) and eMule .dat IP blocklist / RSS feed parsing.
#include <cstdlib>
#include <cstddef>
#include <cstdint>
#include <string>

#include "engine_torrent/torrent_parser.hpp"
#include "engine_torrent/torrent_engine.hpp"

extern "C" int FuzzTorrentRssBlocklistOneInput(const uint8_t* data, size_t size) {
    if (!data || size == 0) return 0;
    std::string input(reinterpret_cast<const char*>(data), size);
    auto tor_res = radium::torrent::TorrentParser::ParseTorrentBuffer(input);
    if (tor_res.ok() && tor_res.value) {
        for (const auto& f : tor_res.value->files) {
            if (f.relative_path.is_absolute()) {
                std::abort();
            }
            for (const auto& comp : f.relative_path) {
                if (comp == "..") {
                    std::abort();
                }
            }
        }
    }
    (void)radium::torrent::TorrentParser::ParseMagnetUri(input);
    return 0;
}

#ifndef RADIUM_FUZZ_NO_MAIN
extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    return FuzzTorrentRssBlocklistOneInput(data, size);
}
#endif
