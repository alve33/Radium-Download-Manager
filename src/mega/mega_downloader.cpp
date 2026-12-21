// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Isolated MEGA File & Folder Downloader

#include "mega/mega_downloader.h"

#include "mega/mega_node.h"
#include "mega/mega_resume.h"
#include "mega/mega_transfer.h"
#include "mega/mega_url_parser.h"

#include <algorithm>
#include <system_error>

namespace radium::mega {

namespace {

bool IsPathInsideDirectory(const std::filesystem::path& target, const std::filesystem::path& base_dir) {
    std::error_code ec;
    auto norm_base = std::filesystem::weakly_canonical(base_dir, ec);
    if (ec) norm_base = base_dir.lexically_normal();
    ec.clear();
    auto norm_target = std::filesystem::weakly_canonical(target, ec);
    if (ec) norm_target = target.lexically_normal();

    auto base_it = norm_base.begin();
    auto target_it = norm_target.begin();
    for (; base_it != norm_base.end(); ++base_it, ++target_it) {
        if (target_it == norm_target.end() || *base_it != *target_it) {
            return false;
        }
    }
    return true;
}

std::filesystem::path BuildSafeFolderTarget(
    const std::filesystem::path& folder_root,
    const std::string& relative_path) {
    std::filesystem::path rel;
    size_t pos = 0;
    while (pos <= relative_path.size()) {
        size_t slash = relative_path.find('/', pos);
        std::string seg = (slash == std::string::npos)
            ? relative_path.substr(pos)
            : relative_path.substr(pos, slash - pos);
        if (!seg.empty()) {
            rel /= MegaNodeResolver::SanitizeSegment(seg);
        }
        if (slash == std::string::npos) break;
        pos = slash + 1;
    }
    if (rel.empty()) {
        rel = "unnamed";
    }
    return folder_root / rel;
}

} // namespace

MegaResult<MegaProbeInfo> MegaDownloader::Probe(
    MegaApiClient& api,
    const std::string& url,
    const std::string& password,
    const std::atomic<bool>& cancel_flag) {
    auto parse_res = MegaUrlParser::ParseUrl(url);
    if (!parse_res.ok()) {
        return MegaResult<MegaProbeInfo>::Err(parse_res.error->code, parse_res.error->message);
    }

    MegaParsedUrl resolved = *parse_res.value;
    if (resolved.is_protected()) {
        auto dec_res = MegaUrlParser::DecryptProtectedUrl(resolved, password);
        if (!dec_res.ok()) {
            return MegaResult<MegaProbeInfo>::Err(dec_res.error->code, dec_res.error->message);
        }
        resolved = *dec_res.value;
    }

    if (!resolved.is_folder()) {
        auto api_res = api.GetPublicFileInfo(resolved.handle, cancel_flag);
        if (!api_res.ok()) {
            return MegaResult<MegaProbeInfo>::Err(
                api_res.error->code, api_res.error->message,
                api_res.error->api_code, api_res.error->http_status, api_res.error->retryable);
        }
        auto node_res = MegaNodeResolver::ResolvePublicFile(resolved.handle, resolved.key_b64, *api_res.value);
        if (!node_res.ok()) {
            return MegaResult<MegaProbeInfo>::Err(node_res.error->code, node_res.error->message);
        }
        MegaProbeInfo info;
        info.link_type = MegaLinkType::kFile;
        info.root_name = node_res.value->name;
        info.total_size = node_res.value->size;
        info.file_count = 1;
        info.files.push_back(std::move(*node_res.value));
        return MegaResult<MegaProbeInfo>::Ok(std::move(info));
    }

    auto folder_res = api.GetPublicFolderNodes(resolved.handle, cancel_flag);
    if (!folder_res.ok()) {
        return MegaResult<MegaProbeInfo>::Err(
            folder_res.error->code, folder_res.error->message,
            folder_res.error->api_code, folder_res.error->http_status, folder_res.error->retryable);
    }

    auto resolved_folder = MegaNodeResolver::ResolvePublicFolder(
        resolved.handle, resolved.key_b64, resolved.child_handle, *folder_res.value);
    if (!resolved_folder.ok()) {
        return resolved_folder;
    }

    // If a single child file inside a folder was targeted, fetch its download URL now
    if (resolved_folder.value->link_type == MegaLinkType::kFile && resolved_folder.value->files.size() == 1) {
        auto& f = resolved_folder.value->files[0];
        auto dl_info = api.GetFolderFileDownloadInfo(resolved.handle, f.handle, cancel_flag);
        if (!dl_info.ok()) {
            return MegaResult<MegaProbeInfo>::Err(
                dl_info.error->code, dl_info.error->message,
                dl_info.error->api_code, dl_info.error->http_status, dl_info.error->retryable);
        }
        if (!dl_info.value->contains("g")) {
            return MegaResult<MegaProbeInfo>::Err("ERR_MEGA_INVALID_RESPONSE", "Missing folder file download URL");
        }
        f.download_url = (*dl_info.value)["g"].as_string();
    }

    return resolved_folder;
}

MegaResult<MegaDownloadOutcome> MegaDownloader::Download(
    MegaApiClient& api,
    const std::string& url,
    const std::filesystem::path& save_dir,
    const std::string& override_file_name,
    const std::filesystem::path& part_root_path,
    const MegaTransferOptions& options,
    const std::atomic<bool>& pause_flag,
    const std::atomic<bool>& cancel_flag,
    const std::atomic<uint64_t>* dynamic_speed_limit_bps,
    const MegaProgressCallback& progress_cb) {
    auto parse_res = MegaUrlParser::ParseUrl(url);
    if (!parse_res.ok()) {
        return MegaResult<MegaDownloadOutcome>::Err(parse_res.error->code, parse_res.error->message);
    }
    MegaParsedUrl parsed = *parse_res.value;
    if (parsed.is_protected()) {
        auto dec_res = MegaUrlParser::DecryptProtectedUrl(parsed, options.password);
        if (!dec_res.ok()) {
            return MegaResult<MegaDownloadOutcome>::Err(dec_res.error->code, dec_res.error->message);
        }
        parsed = *dec_res.value;
    }

    auto probe_res = Probe(api, url, options.password, cancel_flag);
    if (!probe_res.ok()) {
        return MegaResult<MegaDownloadOutcome>::Err(
            probe_res.error->code, probe_res.error->message,
            probe_res.error->api_code, probe_res.error->http_status, probe_res.error->retryable);
    }

    auto info = *probe_res.value;
    if ((!options.target_node_handle.empty() || !options.target_file_name.empty()) && info.files.size() > 1) {
        const std::string target_sanitized = MegaNodeResolver::SanitizeSegment(options.target_file_name);
        bool matched_target = false;
        size_t name_match_count = 0;
        const MegaNode* name_match_ptr = nullptr;
        const MegaNode* chosen_ptr = nullptr;
        for (const auto& f : info.files) {
            if (!options.target_node_handle.empty() && f.handle == options.target_node_handle) {
                chosen_ptr = &f;
                break;
            }
            if (!options.target_file_name.empty() && f.relative_path == options.target_file_name) {
                chosen_ptr = &f;
                break;
            }
            if (!options.target_file_name.empty() &&
                (f.name == options.target_file_name || f.name == target_sanitized)) {
                ++name_match_count;
                name_match_ptr = &f;
            }
        }
        if (!chosen_ptr && name_match_count == 1) {
            chosen_ptr = name_match_ptr;
        }
        if (!chosen_ptr) {
            return MegaResult<MegaDownloadOutcome>::Err(
                "ERR_MEGA_TARGET_NOT_FOUND",
                "Selected file was not found (or filename is ambiguous) inside MEGA folder; refusing to download entire folder.");
        }
        MegaNode chosen = *chosen_ptr;
        if (chosen.download_url.empty()) {
            auto dl_info = api.GetFolderFileDownloadInfo(parsed.handle, chosen.handle, cancel_flag);
            if (!dl_info.ok()) {
                return MegaResult<MegaDownloadOutcome>::Err(
                    dl_info.error->code, dl_info.error->message,
                    dl_info.error->api_code, dl_info.error->http_status, dl_info.error->retryable);
            }
            if (!dl_info.value->contains("g")) {
                return MegaResult<MegaDownloadOutcome>::Err("ERR_MEGA_INVALID_RESPONSE", "Missing download URL for selected folder file");
            }
            chosen.download_url = (*dl_info.value)["g"].as_string();
        }
        info.link_type = MegaLinkType::kFile;
        info.root_name = chosen.name;
        info.total_size = chosen.size;
        info.file_count = 1;
        info.files.clear();
        info.files.push_back(std::move(chosen));
        matched_target = true;
        (void)matched_target;
    }

    MegaDownloadOutcome outcome;

    // Single file download (direct link or /folder/.../file/... link)
    if (info.link_type == MegaLinkType::kFile && info.files.size() == 1) {
        const auto& file_node = info.files[0];
        std::string final_name = override_file_name.empty()
            ? file_node.name
            : MegaNodeResolver::SanitizeSegment(override_file_name);

        if (progress_cb) {
            MegaProgress p;
            p.downloaded_bytes = 0;
            p.total_bytes = file_node.size;
            p.root_name = final_name;
            p.current_file = final_name;
            p.completed_files = 0;
            p.total_files = 1;
            p.status_detail = "Starting MEGA download (" + final_name + ")";
            progress_cb(p);
        }

        auto dl_res = MegaTransfer::DownloadSingleFile(
            api,
            file_node,
            url,
            part_root_path,
            options,
            pause_flag,
            cancel_flag,
            dynamic_speed_limit_bps,
            0,
            file_node.size,
            0,
            1,
            progress_cb);

        if (!dl_res.ok()) {
            return MegaResult<MegaDownloadOutcome>::Err(
                dl_res.error->code, dl_res.error->message,
                dl_res.error->api_code, dl_res.error->http_status, dl_res.error->retryable);
        }

        outcome.total_downloaded_bytes = *dl_res.value;
        outcome.final_name = final_name;
        outcome.saved_files.push_back(part_root_path);
        return MegaResult<MegaDownloadOutcome>::Ok(std::move(outcome));
    }

    // Public folder download (preserves directory structure under save_dir/<folder_name>)
    std::string folder_name = override_file_name.empty()
        ? info.root_name
        : MegaNodeResolver::SanitizeSegment(override_file_name);
    if (progress_cb) {
        MegaProgress p;
        p.downloaded_bytes = 0;
        p.total_bytes = info.total_size;
        p.root_name = folder_name;
        p.current_file = folder_name;
        p.completed_files = 0;
        p.total_files = info.files.size();
        p.status_detail = "Downloading MEGA folder (" + folder_name + ")";
        progress_cb(p);
    }
    std::filesystem::path folder_dest = save_dir / folder_name;
    if (!IsPathInsideDirectory(folder_dest, save_dir)) {
        return MegaResult<MegaDownloadOutcome>::Err("ERR_MEGA_PATH_TRAVERSAL", "Invalid MEGA folder destination path");
    }

    std::error_code ec;
    std::filesystem::create_directories(folder_dest, ec);
    if (ec) {
        return MegaResult<MegaDownloadOutcome>::Err("ERR_MEGA_IO", "Failed to create MEGA folder destination");
    }

    // First account for already-completed files on disk when resuming a folder download
    uint64_t completed_bytes = 0;
    size_t completed_files = 0;
    std::vector<bool> already_done(info.files.size(), false);
    for (size_t i = 0; i < info.files.size(); ++i) {
        std::filesystem::path target = BuildSafeFolderTarget(folder_dest, info.files[i].relative_path);
        if (!IsPathInsideDirectory(target, folder_dest)) {
            return MegaResult<MegaDownloadOutcome>::Err("ERR_MEGA_PATH_TRAVERSAL", "Blocked path traversal in MEGA folder entry");
        }
        std::filesystem::path part_file = target;
        part_file += ".part";
        if (std::filesystem::exists(target, ec) && !std::filesystem::exists(part_file, ec)) {
            uint64_t sz = std::filesystem::file_size(target, ec);
            if (!ec && sz == info.files[i].size) {
                already_done[i] = true;
                completed_bytes += sz;
                ++completed_files;
            }
        }
    }

    for (size_t i = 0; i < info.files.size(); ++i) {
        if (cancel_flag.load()) {
            return MegaResult<MegaDownloadOutcome>::Err("ERR_MEGA_CANCELED", "Download canceled");
        }
        if (pause_flag.load()) {
            return MegaResult<MegaDownloadOutcome>::Err("ERR_MEGA_PAUSED", "Download paused");
        }
        if (already_done[i]) {
            outcome.saved_files.push_back(BuildSafeFolderTarget(folder_dest, info.files[i].relative_path));
            continue;
        }

        MegaNode file_node = info.files[i];
        auto dl_info = api.GetFolderFileDownloadInfo(parsed.handle, file_node.handle, cancel_flag);
        if (!dl_info.ok()) {
            return MegaResult<MegaDownloadOutcome>::Err(
                dl_info.error->code, dl_info.error->message,
                dl_info.error->api_code, dl_info.error->http_status, dl_info.error->retryable);
        }
        if (!dl_info.value->contains("g")) {
            return MegaResult<MegaDownloadOutcome>::Err("ERR_MEGA_INVALID_RESPONSE", "Missing download URL for folder file");
        }
        file_node.download_url = (*dl_info.value)["g"].as_string();

        std::filesystem::path target = BuildSafeFolderTarget(folder_dest, file_node.relative_path);
        if (!IsPathInsideDirectory(target, folder_dest)) {
            return MegaResult<MegaDownloadOutcome>::Err("ERR_MEGA_PATH_TRAVERSAL", "Blocked path traversal in MEGA folder entry");
        }
        std::filesystem::create_directories(target.parent_path(), ec);
        std::filesystem::path part_file = target;
        part_file += ".part";

        auto dl_res = MegaTransfer::DownloadSingleFile(
            api,
            file_node,
            url,
            part_file,
            options,
            pause_flag,
            cancel_flag,
            dynamic_speed_limit_bps,
            completed_bytes,
            info.total_size,
            completed_files,
            info.files.size(),
            progress_cb);

        if (!dl_res.ok()) {
            return MegaResult<MegaDownloadOutcome>::Err(
                dl_res.error->code, dl_res.error->message,
                dl_res.error->api_code, dl_res.error->http_status, dl_res.error->retryable);
        }

        // Atomically commit completed folder file
        std::filesystem::rename(part_file, target, ec);
        if (ec) {
            std::filesystem::remove(target, ec);
            ec.clear();
            std::filesystem::rename(part_file, target, ec);
            if (ec) {
                return MegaResult<MegaDownloadOutcome>::Err("ERR_MEGA_IO", "Failed to finalize MEGA folder file");
            }
        }

        completed_bytes += *dl_res.value;
        ++completed_files;
        outcome.saved_files.push_back(target);
    }

    outcome.total_downloaded_bytes = completed_bytes;
    outcome.final_name = folder_name;
    return MegaResult<MegaDownloadOutcome>::Ok(std::move(outcome));
}

} // namespace radium::mega
