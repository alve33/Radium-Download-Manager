// SPDX-License-Identifier: Apache-2.0
// Fuzz target for HTTP/1.1 ChunkedDecoder state machine.
#include <cstddef>
#include <cstdint>

#include "brisk_engine/http_client.hpp"

extern "C" int FuzzChunkedDecoderOneInput(const uint8_t* data, size_t size) {
    if (!data || size == 0) return 0;
    radium::brisk::ChunkedDecoder decoder;
    (void)decoder.Feed(reinterpret_cast<const char*>(data), size, [](const uint8_t*, size_t) { return true; });
    return 0;
}

#ifndef RADIUM_FUZZ_NO_MAIN
extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    return FuzzChunkedDecoderOneInput(data, size);
}
#endif
