// SPDX-License-Identifier: Apache-2.0
// Fuzz target for Content-Disposition filename extraction & PathSanitizer::SanitizeFileName.
#include <cstddef>
#include <cstdint>
#include <string>

#include "common/path_sanitizer.hpp"

extern "C" int FuzzContentDispositionOneInput(const uint8_t* data, size_t size) {
    if (!data || size == 0) return 0;
    std::string input(reinterpret_cast<const char*>(data), size);
    auto cd = radium::PathSanitizer::ExtractFromContentDisposition(input);
    (void)radium::PathSanitizer::SanitizeFileName(cd.empty() ? input : cd);
    return 0;
}

#ifndef RADIUM_FUZZ_NO_MAIN
extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    return FuzzContentDispositionOneInput(data, size);
}
#endif
