// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Isolated TeraBox Share Resolver
#include "terabox/terabox_share.h"

#include "terabox/terabox_node.h"

#include <algorithm>
#include <cctype>
#include <queue>
#include <set>

namespace radium::terabox {

namespace {

std::string CommonParentPrefix(const std::string& remote_path) {
    size_t slash = remote_path.rfind('/');
    if (slash == std::string::npos || slash == 0) return "/";
    return remote_path.substr(0, slash);
}

bool EqualsIgnoreCase(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) !=
            std::tolower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

} // namespace

TeraBoxResult<TeraBoxProbeInfo> TeraBoxShareResolver::ResolveShare(
    TeraBoxApiClient& api,
    const TeraBoxParsedUrl& parsed,
    const TeraBoxTransferOptions& options,
    const std::atomic<bool>& cancel_flag) {
    if (!parsed.is_valid()) {
        return TeraBoxResult<TeraBoxProbeInfo>::Err("ERR_TERABOX_INVALID_URL", "Invalid TeraBox share URL");
    }

    if (!options.user_agent.empty()) {
        api.Auth().SetUserAgent(options.user_agent);
    }
    if (!options.ndus_cookie.empty()) {
        api.Auth().SetNdusOrCookieHeader(options.ndus_cookie);
    }

    std::string effective_password = !options.password.empty() ? options.password : parsed.password;

    // Step 1: Query /api/shorturlinfo
    auto info_res = api.GetShortUrlInfo(parsed.shorturl_param, cancel_flag);
    bool verified_password = false;
    if (!info_res.ok()) {
        // Password-protected shares may return -9 / -105 / 117 on shorturlinfo
        if ((info_res.error->api_errno == -105 || info_res.error->api_errno == 117 || info_res.error->api_errno == -9) &&
            !effective_password.empty()) {
            auto ver_res = api.VerifySharePassword(parsed.surl, effective_password, cancel_flag);
            if (!ver_res.ok()) {
                return TeraBoxResult<TeraBoxProbeInfo>::Err(
                    ver_res.error->code, ver_res.error->message, ver_res.error->api_errno,
                    ver_res.error->http_status, ver_res.error->retryable, ver_res.error->user_action_resumable);
            }
            verified_password = true;
            info_res = api.GetShortUrlInfo(parsed.shorturl_param, cancel_flag);
        }
    }

    if (!info_res.ok()) {
        return TeraBoxResult<TeraBoxProbeInfo>::Err(
            info_res.error->code, info_res.error->message, info_res.error->api_errno,
            info_res.error->http_status, info_res.error->retryable, info_res.error->user_action_resumable);
    }

    const auto& info_json = *info_res.value;
    int pwd_flag = static_cast<int>(TeraBoxNodeParser::JsonToInt64(info_json["pwd"]));
    if ((pwd_flag != 0 || info_json["title"].as_string().empty()) && !verified_password && !effective_password.empty()) {
        auto ver_res = api.VerifySharePassword(parsed.surl, effective_password, cancel_flag);
        if (!ver_res.ok()) {
            return TeraBoxResult<TeraBoxProbeInfo>::Err(
                ver_res.error->code, ver_res.error->message, ver_res.error->api_errno,
                ver_res.error->http_status, ver_res.error->retryable, ver_res.error->user_action_resumable);
        }
        verified_password = true;
    }

    // Step 2: Enumerate /share/list recursively with pagination
    std::vector<TeraBoxNode> all_files;
    std::vector<TeraBoxNode> root_items;
    std::string root_prefix;

    std::queue<std::string> dir_queue;
    std::set<std::string> visited_dirs;
    dir_queue.push(""); // "" triggers root=1

    constexpr int kPageSize = 100;
    while (!dir_queue.empty()) {
        if (cancel_flag.load()) {
            return TeraBoxResult<TeraBoxProbeInfo>::Err("ERR_TERABOX_CANCELED", "Canceled");
        }

        std::string current_dir = dir_queue.front();
        dir_queue.pop();
        if (visited_dirs.count(current_dir)) continue;
        visited_dirs.insert(current_dir);

        for (int page = 1;; ++page) {
            auto list_res = api.ListShareDirectory(parsed.surl, current_dir, page, kPageSize, cancel_flag);
            if (!list_res.ok()) {
                // Retry once after password verification if /share/list demands password
                if ((list_res.error->api_errno == -105 || list_res.error->api_errno == 117 || list_res.error->api_errno == -9) &&
                    !verified_password) {
                    if (effective_password.empty()) {
                        return TeraBoxResult<TeraBoxProbeInfo>::Err(
                            "ERR_TERABOX_PASSWORD_REQUIRED",
                            "This TeraBox share link requires an extraction password",
                            list_res.error->api_errno, list_res.error->http_status, false, true);
                    }
                    auto ver_res = api.VerifySharePassword(parsed.surl, effective_password, cancel_flag);
                    if (!ver_res.ok()) {
                        return TeraBoxResult<TeraBoxProbeInfo>::Err(
                            ver_res.error->code, ver_res.error->message, ver_res.error->api_errno,
                            ver_res.error->http_status, ver_res.error->retryable, ver_res.error->user_action_resumable);
                    }
                    verified_password = true;
                    list_res = api.ListShareDirectory(parsed.surl, current_dir, page, kPageSize, cancel_flag);
                }
                if (!list_res.ok()) {
                    return TeraBoxResult<TeraBoxProbeInfo>::Err(
                        list_res.error->code, list_res.error->message, list_res.error->api_errno,
                        list_res.error->http_status, list_res.error->retryable, list_res.error->user_action_resumable);
                }
            }

            const auto& arr = (*list_res.value)["list"].as_array();
            if (page == 1 && current_dir.empty() && !arr.empty()) {
                // Determine common parent prefix for clean relative paths
                std::string first_path = arr[0]["path"].as_string();
                root_prefix = CommonParentPrefix(first_path);
                if (root_prefix == "/") root_prefix.clear();
            }

            for (const auto& item : arr) {
                TeraBoxNode node = TeraBoxNodeParser::ParseItem(item, root_prefix);
                if (current_dir.empty()) {
                    root_items.push_back(node);
                }
                if (node.is_directory) {
                    if (!node.remote_path.empty()) {
                        dir_queue.push(node.remote_path);
                    }
                } else {
                    all_files.push_back(std::move(node));
                }
            }

            if (static_cast<int>(arr.size()) < kPageSize) {
                break;
            }
        }
    }

    if (all_files.empty()) {
        return TeraBoxResult<TeraBoxProbeInfo>::Err(
            "ERR_TERABOX_EMPTY_SHARE",
            "No downloadable files found in TeraBox share");
    }

    // Step 3: Filter for single-file selection if requested
    uint64_t target_fs_id = options.target_fs_id != 0 ? options.target_fs_id : parsed.target_fs_id;
    std::string target_remote_path = !options.target_remote_path.empty() ? options.target_remote_path : parsed.target_remote_path;
    std::string target_file_name = options.target_file_name;

    std::vector<TeraBoxNode> selected_files;
    if (target_fs_id != 0) {
        for (const auto& f : all_files) {
            if (f.fs_id == target_fs_id) {
                selected_files.push_back(f);
                break;
            }
        }
        if (selected_files.empty()) {
            return TeraBoxResult<TeraBoxProbeInfo>::Err(
                "ERR_TERABOX_TARGET_NOT_FOUND",
                "Selected file ID (" + std::to_string(target_fs_id) + ") was not found in the TeraBox share");
        }
    } else if (!target_remote_path.empty()) {
        for (const auto& f : all_files) {
            if (f.remote_path == target_remote_path || f.relative_path == target_remote_path) {
                selected_files.push_back(f);
                break;
            }
        }
        if (selected_files.empty()) {
            return TeraBoxResult<TeraBoxProbeInfo>::Err(
                "ERR_TERABOX_TARGET_NOT_FOUND",
                "Selected file path (" + target_remote_path + ") was not found in the TeraBox share");
        }
    } else if (!target_file_name.empty()) {
        for (const auto& f : all_files) {
            if (EqualsIgnoreCase(f.server_filename, target_file_name)) {
                selected_files.push_back(f);
                break;
            }
        }
        if (selected_files.empty()) {
            selected_files = std::move(all_files);
        }
    } else {
        selected_files = std::move(all_files);
    }

    TeraBoxProbeInfo probe;
    probe.link_type = parsed.type;
    probe.file_count = selected_files.size();
    probe.is_folder = (selected_files.size() > 1) ||
                      (root_items.size() == 1 && root_items[0].is_directory && target_fs_id == 0 && target_remote_path.empty());

    for (const auto& f : selected_files) {
        probe.total_size += f.size;
    }

    if (selected_files.size() == 1) {
        probe.root_name = selected_files[0].server_filename;
    } else if (root_items.size() == 1 && root_items[0].is_directory) {
        probe.root_name = root_items[0].server_filename;
    } else {
        std::string share_title = info_json["title"].as_string();
        probe.root_name = !share_title.empty()
            ? TeraBoxNodeParser::SanitizeNodeName(share_title)
            : ("terabox_" + parsed.surl);
    }

    probe.files = std::move(selected_files);
    return TeraBoxResult<TeraBoxProbeInfo>::Ok(std::move(probe));
}

} // namespace radium::terabox
