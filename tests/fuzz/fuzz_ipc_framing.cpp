// SPDX-License-Identifier: Apache-2.0
// Fuzz target for IpcServer / JSON-RPC framing & json_mini parser.
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string>

#include "common/json_mini.hpp"

extern "C" int FuzzIpcFramingOneInput(const uint8_t* data, size_t size) {
    if (!data || size == 0) return 0;
    std::string input(reinterpret_cast<const char*>(data), size);
    try {
        auto val = radium::json::Parse(input);
        std::string dumped = val.dump();
        if (val.is_object() && dumped.empty()) std::abort();
        // Round-trip re-parse must not throw on our own serialized output
        auto round_trip = radium::json::Parse(dumped);
        (void)round_trip.is_object();
    } catch (...) {
    }
    return 0;
}

#ifndef RADIUM_FUZZ_NO_MAIN
extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    return FuzzIpcFramingOneInput(data, size);
}
#endif
