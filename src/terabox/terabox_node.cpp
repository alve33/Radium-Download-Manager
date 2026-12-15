// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Isolated TeraBox Node & Path Sanitization Helpers
#include "terabox/terabox_node.h"

#include "common/path_sanitizer.hpp"

#include <sstream>

namespace radium::terabox {

uint64_t TeraBoxNodeParser::JsonToUInt64(const json::Value& v, uint64_t def) {
    if (v.is_number()) {
        int64_t iv = v.as_int64(-1);
        return iv >= 0 ? static_cast<uint64_t>(iv) : def;
    }
    if (v.is_string()) {
        try {
            const std::string& s = v.as_string();
            if (!s.empty()) return std::stoull(s);
        } catch (...) {}
    }
    return def;
}

int64_t TeraBoxNodeParser::JsonToInt64(const json::Value& v, int64_t def) {
    if (v.is_number()) return v.as_int64(def);
    if (v.is_string()) {
        try {
            const std::string& s = v.as_string();
            if (!s.empty()) return std::stoll(s);
        } catch (...) {}
    }
    return def;
}

bool TeraBoxNodeParser::JsonToBoolInt(const json::Value& v) {
    if (v.is_bool()) return v.as_bool(false);
    if (v.is_number()) return v.as_int64(0) != 0;
    if (v.is_string()) {
        const std::string& s = v.as_string();
        return s == "1" || s == "true" || s == "TRUE";
    }
    return false;
}

std::string TeraBoxNodeParser::SanitizeNodeName(const std::string& name) {
    std::string cleaned = PathSanitizer::SanitizeFileName(name);
    if (cleaned.empty() || cleaned == "." || cleaned == "..") {
        return "terabox_item";
    }
    return cleaned;
}

std::string TeraBoxNodeParser::BuildSafeRelativePath(
    const std::string& remote_path,
    const std::string& root_prefix,
    const std::string& fallback_name) {
    std::string rel = remote_path;
    if (!root_prefix.empty() && rel.rfind(root_prefix, 0) == 0) {
        rel = rel.substr(root_prefix.size());
    }

    std::vector<std::string> segments;
    std::stringstream ss(rel);
    std::string seg;
    while (std::getline(ss, seg, '/')) {
        if (seg.empty() || seg == "." || seg == "..") continue;
        segments.push_back(SanitizeNodeName(seg));
    }

    if (segments.empty()) {
        return SanitizeNodeName(fallback_name);
    }

    std::string joined;
    for (size_t i = 0; i < segments.size(); ++i) {
        if (i > 0) joined += "/";
        joined += segments[i];
    }
    return joined;
}

TeraBoxNode TeraBoxNodeParser::ParseItem(const json::Value& item, const std::string& root_prefix) {
    TeraBoxNode node;
    if (!item.is_object()) return node;

    node.fs_id = JsonToUInt64(item["fs_id"]);
    node.server_filename = SanitizeNodeName(item["server_filename"].as_string());
    node.remote_path = item["path"].as_string();
    node.is_directory = JsonToBoolInt(item["isdir"]);
    node.size = JsonToUInt64(item["size"]);
    node.md5 = item["md5"].as_string();
    node.server_ctime = JsonToInt64(item["server_ctime"]);
    node.server_mtime = JsonToInt64(item["server_mtime"]);
    node.category = static_cast<int>(JsonToInt64(item["category"]));
    node.dlink = item["dlink"].as_string();
    node.relative_path = BuildSafeRelativePath(node.remote_path, root_prefix, node.server_filename);
    return node;
}

} // namespace radium::terabox
