// SPDX-License-Identifier: Apache-2.0
// Fuzz target for Repr-Digest / Content-Range / HttpClient::ParseUrl header & URL parsing.
#include <cstddef>
#include <cstdint>
#include <string>

#include "brisk_engine/http_client.hpp"

extern "C" int FuzzReprDigestOneInput(const uint8_t* data, size_t size) {
    if (!data || size == 0) return 0;
    std::string input(reinterpret_cast<const char*>(data), size);
    (void)radium::brisk::HttpClient::ParseUrl(input);
    (void)radium::brisk::ParseContentRangeExtended(input);
    radium::brisk::HttpResponseMeta meta;
    meta.status_code = 403;
    meta.raw_headers["repr-digest"] = input;
    meta.raw_headers["cf-mitigated"] = input;
    (void)radium::brisk::HttpClient::IsBotChallengeResponse(meta);
    return 0;
}

#ifndef RADIUM_FUZZ_NO_MAIN
extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    return FuzzReprDigestOneInput(data, size);
}
#endif
