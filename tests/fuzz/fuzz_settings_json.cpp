// SPDX-License-Identifier: Apache-2.0
// Fuzz target for settings JSON parser & Base64 decoder.
#include <cstddef>
#include <cstdint>
#include <string>

#include "common/crypto_utils.hpp"
#include "common/json_mini.hpp"

extern "C" int FuzzSettingsJsonOneInput(const uint8_t* data, size_t size) {
    if (!data || size == 0) return 0;
    std::string input(reinterpret_cast<const char*>(data), size);
    try {
        auto v = radium::json::Parse(input);
        (void)v.is_object();
    } catch (...) {
    }
    (void)radium::CryptoUtils::Base64Decode(input);
    return 0;
}

#ifndef RADIUM_FUZZ_NO_MAIN
extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    return FuzzSettingsJsonOneInput(data, size);
}
#endif
