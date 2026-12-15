// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Isolated MEGA Node & Folder Tree Resolver

#include "mega/mega_node.h"

#include "mega/mega_crypto.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstring>
#include <map>
#include <set>

namespace radium::mega {

namespace {

bool IsReservedDosName(const std::string& upper_base) {
    static const char* kReserved[] = {
        "CON", "PRN", "AUX", "NUL",
        "COM1", "COM2", "COM3", "COM4", "COM5", "COM6", "COM7", "COM8", "COM9",
        "LPT1", "LPT2", "LPT3", "LPT4", "LPT5", "LPT6", "LPT7", "LPT8", "LPT9"
    };
    for (const char* r : kReserved) {
        if (upper_base == r) return true;
    }
    return false;
}

std::vector<std::string> SplitString(const std::string& s, char delim) {
    std::vector<std::string> out;
    size_t pos = 0;
    while (pos <= s.size()) {
        size_t next = s.find(delim, pos);
        if (next == std::string::npos) {
            out.push_back(s.substr(pos));
            break;
        }
        out.push_back(s.substr(pos, next - pos));
        pos = next + 1;
    }
    return out;
}

MegaResult<std::vector<uint8_t>> DecryptFolderChildKey(
    const std::string& k_field,
    const std::array<uint8_t, 16>& folder_key,
    const std::string& attrs_b64,
    std::string& out_name) {
    if (k_field.empty()) {
        std::vector<uint8_t> key_vec(folder_key.begin(), folder_key.end());
        auto name_res = MegaCrypto::DecryptNodeName(key_vec, attrs_b64);
        if (!name_res.ok()) {
            return MegaResult<std::vector<uint8_t>>::Err(name_res.error->code, name_res.error->message);
        }
        out_name = *name_res.value;
        return MegaResult<std::vector<uint8_t>>::Ok(std::move(key_vec));
    }

    auto alternatives = SplitString(k_field, '/');
    for (const auto& alt : alternatives) {
        auto parts = SplitString(alt, ':');
        if (parts.empty()) continue;
        const std::string& enc_key_b64 = parts.back();
        if (enc_key_b64.empty()) continue;

        auto enc_res = MegaCrypto::Base64UrlDecode(enc_key_b64);
        if (!enc_res.ok()) continue;
        if (enc_res.value->size() != 16 && enc_res.value->size() != 32) continue;

        auto dec_res = MegaCrypto::Aes128EcbDecrypt(folder_key, enc_res.value->data(), enc_res.value->size());
        if (!dec_res.ok()) continue;

        auto name_res = MegaCrypto::DecryptNodeName(*dec_res.value, attrs_b64);
        if (name_res.ok()) {
            out_name = *name_res.value;
            return MegaResult<std::vector<uint8_t>>::Ok(std::move(*dec_res.value));
        }
    }

    return MegaResult<std::vector<uint8_t>>::Err("ERR_MEGA_BAD_KEY", "Could not decrypt folder node key");
}

} // namespace

std::string MegaNodeResolver::SanitizeSegment(const std::string& name) {
    std::string out;
    out.reserve(name.size());
    for (unsigned char c : name) {
        if (c < 0x20 || c == '<' || c == '>' || c == ':' || c == '"' ||
            c == '/' || c == '\\' || c == '|' || c == '?' || c == '*') {
            out.push_back('_');
        } else {
            out.push_back(static_cast<char>(c));
        }
    }
    while (!out.empty() && (out.back() == '.' || out.back() == ' ')) {
        out.pop_back();
    }
    while (!out.empty() && out.front() == ' ') {
        out.erase(out.begin());
    }
    if (out.empty() || out == "." || out == "..") {
        return "unnamed";
    }
    size_t dot = out.find('.');
    std::string base = (dot == std::string::npos) ? out : out.substr(0, dot);
    std::string upper_base = base;
    for (char& ch : upper_base) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    if (IsReservedDosName(upper_base)) {
        out = "_" + out;
    }
    return out;
}

MegaResult<MegaNode> MegaNodeResolver::ResolvePublicFile(
    const std::string& handle,
    const std::string& key_b64,
    const json::Value& api_response) {
    auto key_res = MegaCrypto::Base64UrlDecode(key_b64);
    if (!key_res.ok()) {
        return MegaResult<MegaNode>::Err(key_res.error->code, key_res.error->message);
    }
    if (key_res.value->size() != 32) {
        return MegaResult<MegaNode>::Err(
            "ERR_MEGA_INVALID_KEY",
            "Expected 32-byte file key, got " + std::to_string(key_res.value->size()));
    }

    if (!api_response.contains("g") || !api_response.contains("s") || !api_response.contains("at")) {
        return MegaResult<MegaNode>::Err("ERR_MEGA_INVALID_RESPONSE", "File metadata response missing required fields (g, s, at)");
    }

    std::string dl_url = api_response["g"].as_string();
    if (dl_url.rfind("http", 0) != 0) {
        return MegaResult<MegaNode>::Err("ERR_MEGA_INVALID_RESPONSE", "MEGA returned invalid download URL");
    }

    uint64_t size = static_cast<uint64_t>(api_response["s"].as_int64());
    std::string attrs_b64 = api_response["at"].as_string();

    auto name_res = MegaCrypto::DecryptNodeName(*key_res.value, attrs_b64);
    if (!name_res.ok()) {
        return MegaResult<MegaNode>::Err(name_res.error->code, name_res.error->message);
    }

    MegaNode node;
    node.handle = handle;
    node.name = SanitizeSegment(*name_res.value);
    node.relative_path = node.name;
    node.is_directory = false;
    node.size = size;
    node.key = *key_res.value;
    node.download_url = std::move(dl_url);
    return MegaResult<MegaNode>::Ok(std::move(node));
}

MegaResult<MegaProbeInfo> MegaNodeResolver::ResolvePublicFolder(
    const std::string& folder_handle,
    const std::string& folder_key_b64,
    const std::string& child_handle,
    const json::Value& api_response) {
    (void)folder_handle;
    auto key_res = MegaCrypto::Base64UrlDecode(folder_key_b64);
    if (!key_res.ok()) {
        return MegaResult<MegaProbeInfo>::Err(key_res.error->code, key_res.error->message);
    }
    if (key_res.value->size() != 16) {
        return MegaResult<MegaProbeInfo>::Err(
            "ERR_MEGA_INVALID_KEY",
            "Expected 16-byte folder key, got " + std::to_string(key_res.value->size()));
    }

    std::array<uint8_t, 16> folder_key{};
    std::memcpy(folder_key.data(), key_res.value->data(), 16);

    if (!api_response.contains("f") || !api_response["f"].is_array()) {
        return MegaResult<MegaProbeInfo>::Err("ERR_MEGA_INVALID_RESPONSE", "Folder response missing node array 'f'");
    }

    const auto& raw_nodes = api_response["f"].as_array();
    if (raw_nodes.empty()) {
        return MegaResult<MegaProbeInfo>::Err("ERR_MEGA_EMPTY_FOLDER", "MEGA folder contains no nodes");
    }

    // Identify root node (where h == first part of k, or first node in array)
    size_t root_idx = 0;
    for (size_t i = 0; i < raw_nodes.size(); ++i) {
        const auto& n = raw_nodes[i];
        std::string h = n.contains("h") ? n["h"].as_string() : "";
        std::string k = n.contains("k") ? n["k"].as_string() : "";
        if (!h.empty() && !k.empty()) {
            for (const auto& alt : SplitString(k, '/')) {
                auto parts = SplitString(alt, ':');
                if (!parts.empty() && parts[0] == h) {
                    root_idx = i;
                    break;
                }
            }
        }
    }

    std::map<std::string, MegaNode> node_map;
    std::string root_handle;
    std::string root_name = "MEGA_Folder";

    for (size_t i = 0; i < raw_nodes.size(); ++i) {
        const auto& jn = raw_nodes[i];
        if (!jn.is_object() || !jn.contains("h") || !jn.contains("t")) continue;

        MegaNode node;
        node.handle = jn["h"].as_string();
        node.parent_handle = jn.contains("p") ? jn["p"].as_string() : "";
        int t = static_cast<int>(jn["t"].as_int64());
        node.is_directory = (t != 0);
        node.size = jn.contains("s") ? static_cast<uint64_t>(jn["s"].as_int64()) : 0;
        node.timestamp = jn.contains("ts") ? jn["ts"].as_int64() : 0;

        std::string attrs_b64 = jn.contains("a") ? jn["a"].as_string() : "";
        std::string k_field = jn.contains("k") ? jn["k"].as_string() : "";

        if (i == root_idx) {
            root_handle = node.handle;
            node.parent_handle.clear();
            if (!k_field.empty()) {
                std::string decrypted_name;
                auto k_res = DecryptFolderChildKey(k_field, folder_key, attrs_b64, decrypted_name);
                if (k_res.ok()) {
                    node.key = std::move(*k_res.value);
                    node.name = SanitizeSegment(decrypted_name);
                } else {
                    node.key.assign(folder_key.begin(), folder_key.end());
                    if (!attrs_b64.empty()) {
                        auto name_res = MegaCrypto::DecryptNodeName(node.key, attrs_b64);
                        if (!name_res.ok()) {
                            return MegaResult<MegaProbeInfo>::Err(name_res.error->code, name_res.error->message);
                        }
                        node.name = SanitizeSegment(*name_res.value);
                    } else {
                        node.name = "MEGA_Folder";
                    }
                }
            } else {
                node.key.assign(folder_key.begin(), folder_key.end());
                if (!attrs_b64.empty()) {
                    auto name_res = MegaCrypto::DecryptNodeName(node.key, attrs_b64);
                    if (!name_res.ok()) {
                        return MegaResult<MegaProbeInfo>::Err(name_res.error->code, name_res.error->message);
                    }
                    node.name = SanitizeSegment(*name_res.value);
                } else {
                    node.name = "MEGA_Folder";
                }
            }
            root_name = node.name;
        } else {
            std::string decrypted_name;
            auto k_res = DecryptFolderChildKey(k_field, folder_key, attrs_b64, decrypted_name);
            if (!k_res.ok()) {
                return MegaResult<MegaProbeInfo>::Err(k_res.error->code, k_res.error->message);
            }
            node.key = std::move(*k_res.value);
            node.name = SanitizeSegment(decrypted_name);
        }

        node_map[node.handle] = std::move(node);
    }

    // Build relative paths from root (guarded against cycles)
    auto build_rel_path = [&](const std::string& start_handle) -> std::string {
        std::vector<std::string> segments;
        std::set<std::string> visited;
        std::string cur = start_handle;
        while (!cur.empty() && visited.insert(cur).second) {
            auto it = node_map.find(cur);
            if (it == node_map.end()) break;
            segments.push_back(it->second.name);
            if (cur == root_handle || it->second.parent_handle.empty()) break;
            cur = it->second.parent_handle;
        }
        std::reverse(segments.begin(), segments.end());
        std::string path;
        for (size_t i = 0; i < segments.size(); ++i) {
            if (i > 0) path.push_back('/');
            path += segments[i];
        }
        return path;
    };

    for (auto& [h, node] : node_map) {
        node.relative_path = build_rel_path(h);
    }

    MegaProbeInfo info;
    info.link_type = MegaLinkType::kFolder;
    info.root_name = root_name;

    if (!child_handle.empty()) {
        auto it = node_map.find(child_handle);
        if (it == node_map.end()) {
            return MegaResult<MegaProbeInfo>::Err(
                "ERR_MEGA_ENOENT",
                "Requested file/folder handle not found inside MEGA shared folder");
        }
        if (!it->second.is_directory) {
            info.link_type = MegaLinkType::kFile;
            info.root_name = it->second.name;
            info.total_size = it->second.size;
            info.file_count = 1;
            info.files.push_back(it->second);
            return MegaResult<MegaProbeInfo>::Ok(std::move(info));
        }

        // Subfolder selected: include all descendant files
        std::string prefix = it->second.relative_path + "/";
        info.root_name = it->second.name;
        for (const auto& [h, node] : node_map) {
            if (!node.is_directory && node.relative_path.rfind(prefix, 0) == 0) {
                MegaNode copy = node;
                copy.relative_path = node.relative_path.substr(prefix.size());
                info.total_size += copy.size;
                info.files.push_back(std::move(copy));
            }
        }
        info.file_count = info.files.size();
        return MegaResult<MegaProbeInfo>::Ok(std::move(info));
    }

    std::string root_prefix = root_name + "/";
    for (const auto& [h, node] : node_map) {
        if (!node.is_directory) {
            MegaNode copy = node;
            if (copy.relative_path.rfind(root_prefix, 0) == 0) {
                copy.relative_path = copy.relative_path.substr(root_prefix.size());
            }
            info.total_size += copy.size;
            info.files.push_back(std::move(copy));
        }
    }
    info.file_count = info.files.size();
    return MegaResult<MegaProbeInfo>::Ok(std::move(info));
}

} // namespace radium::mega
