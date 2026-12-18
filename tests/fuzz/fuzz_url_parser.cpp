// SPDX-License-Identifier: Apache-2.0
// Fuzz target for URL parser, redirect resolution, and SSRF IP checks.
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string>

#include "brisk_engine/http_client.hpp"

extern "C" int FuzzUrlParserOneInput(const uint8_t* data, size_t size) {
    if (!data || size == 0) return 0;
    std::string input(reinterpret_cast<const char*>(data), size);
    auto pu = radium::brisk::HttpClient::ParseUrl(input);
    if (pu.ok()) {
        if (pu.value->scheme.empty() || pu.value->host.empty() || pu.value->port == 0) {
            std::abort();
        }
        (void)radium::brisk::HttpClient::ResolveRedirectTarget(*pu.value, input);
    }
    if (size >= 4) {
        uint32_t ipv4 = (static_cast<uint32_t>(data[0]) << 24) |
                        (static_cast<uint32_t>(data[1]) << 16) |
                        (static_cast<uint32_t>(data[2]) << 8) |
                        static_cast<uint32_t>(data[3]);
        (void)radium::brisk::HttpClient::IsPrivateOrLoopbackIp(ipv4);
    }
    if (size >= 16) {
        (void)radium::brisk::HttpClient::IsPrivateOrLoopbackIpv6(data);
    }
    return 0;
}

#ifndef RADIUM_FUZZ_NO_MAIN
extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    return FuzzUrlParserOneInput(data, size);
}
#endif
