// SPDX-License-Identifier: Apache-2.0
// Fuzz target for ZIP Central Directory / EOCD parser & Zip-Slip checks.
#include <cstddef>
#include <cstdint>
#include <string>

#include "archive/zip_preview.hpp"

extern "C" int FuzzZipEocdOneInput(const uint8_t* data, size_t size) {
    if (!data || size == 0) return 0;
    (void)radium::archive::ZipPreviewer::InspectBuffer(data, size);
    std::string path(reinterpret_cast<const char*>(data), size);
    (void)radium::archive::ZipPreviewer::IsZipSlipPath(path);
    return 0;
}

#ifndef RADIUM_FUZZ_NO_MAIN
extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    return FuzzZipEocdOneInput(data, size);
}
#endif
