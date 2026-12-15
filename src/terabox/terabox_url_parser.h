// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Isolated TeraBox URL Parser
#pragma once

#include "terabox/terabox_types.h"

#include <string>

namespace radium::terabox {

class TeraBoxUrlParser {
public:
    static bool IsTeraBoxHost(const std::string& host);
    static bool IsTeraBoxUrl(const std::string& url);
    static TeraBoxResult<TeraBoxParsedUrl> ParseUrl(const std::string& url);
};

} // namespace radium::terabox
