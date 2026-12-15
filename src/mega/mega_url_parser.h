// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Isolated MEGA URL Parser & Protected Link Decoder
#pragma once

#include "mega/mega_types.h"

#include <string>

namespace radium::mega {

class MegaUrlParser {
public:
    // Fast, strict check for whether a URL is a recognized MEGA link.
    // Ordinary HTTP/HTTPS URLs return false immediately.
    static bool IsMegaUrl(const std::string& url);

    // Parses all supported MEGA public file, folder, legacy, and #P! password-protected URLs.
    static MegaResult<MegaParsedUrl> ParseUrl(const std::string& url);

    // Decrypts a #P! password-protected MEGA link into a standard file/folder MegaParsedUrl.
    static MegaResult<MegaParsedUrl> DecryptProtectedUrl(
        const MegaParsedUrl& protected_url,
        const std::string& password);
};

} // namespace radium::mega
