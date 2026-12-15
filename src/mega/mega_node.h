// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Isolated MEGA Node & Folder Tree Resolver
#pragma once

#include "common/json_mini.hpp"
#include "mega/mega_types.h"

#include <string>
#include <vector>

namespace radium::mega {

class MegaNodeResolver {
public:
    // Parse a public file response from {"a":"g","g":1,"p":handle}
    static MegaResult<MegaNode> ResolvePublicFile(
        const std::string& handle,
        const std::string& key_b64,
        const json::Value& api_response);

    // Parse a public folder response from {"a":"f","c":1,"ca":1,"r":1}
    // Returns all decrypted nodes, or if child_handle is non-empty, resolves that subtree.
    static MegaResult<MegaProbeInfo> ResolvePublicFolder(
        const std::string& folder_handle,
        const std::string& folder_key_b64,
        const std::string& child_handle,
        const json::Value& api_response);

    // Sanitize a single filename/folder segment (prevents path traversal, reserved DOS names, etc.)
    static std::string SanitizeSegment(const std::string& name);
};

} // namespace radium::mega
