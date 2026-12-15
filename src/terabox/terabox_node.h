// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Isolated TeraBox Node & Path Sanitization Helpers
#pragma once

#include "terabox/terabox_types.h"
#include "common/json_mini.hpp"

#include <string>
#include <vector>

namespace radium::terabox {

class TeraBoxNodeParser {
public:
    static uint64_t JsonToUInt64(const json::Value& v, uint64_t def = 0);
    static int64_t JsonToInt64(const json::Value& v, int64_t def = 0);
    static bool JsonToBoolInt(const json::Value& v);

    static TeraBoxNode ParseItem(const json::Value& item, const std::string& root_prefix = "");
    static std::string BuildSafeRelativePath(const std::string& remote_path, const std::string& root_prefix, const std::string& fallback_name);
    static std::string SanitizeNodeName(const std::string& name);
};

} // namespace radium::terabox
