// SPDX-License-Identifier: GPL-3.0-or-later
#include "common/path_sanitizer.hpp"
#include <cstdlib>
#include <cstdint>
#include <cstddef>
#include <string>

extern "C" int FuzzPathSanitizerOneInput(const uint8_t* data, size_t size) {
    if (!data || size > 65536) return 0;
    std::string s(reinterpret_cast<const char*>(data), size);
    auto clean = radium::PathSanitizer::SanitizeFileName(s);
    if (clean.find('/') != std::string::npos ||
        clean.find('\\') != std::string::npos ||
        clean.find('\0') != std::string::npos) {
        std::abort();
    }
    auto cd = radium::PathSanitizer::ExtractFromContentDisposition(s);
    (void)cd;
    return 0;
}

#ifndef RADIUM_FUZZ_NO_MAIN
extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    return FuzzPathSanitizerOneInput(data, size);
}
#endif
