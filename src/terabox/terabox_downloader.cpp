// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Isolated TeraBox File & Folder Downloader
#include "terabox/terabox_downloader.h"

#include "common/path_sanitizer.hpp"
#include "terabox/terabox_node.h"
#include "terabox/terabox_share.h"
#include "terabox/terabox_transfer.h"
#include "terabox/terabox_url_parser.h"

#include <algorithm>
#include <system_error>

namespace radium::terabox {

namespace {

bool IsPathStrictlyInside(const std::filesystem::path& base_dir, const std::filesystem::path& candidate) {
    std::error_code ec;
    auto base_norm = std::filesystem::weakly_canonical(base_dir, ec);
    if (ec) base_norm = base_dir.lexically_normal();
    ec.clear();
    auto cand_norm = std::filesystem::weakly_canonical(candidate, ec);
    if (ec) cand_norm = candidate.lexically_normal();

    auto b_it = base_norm.begin();
    auto c_it = cand_norm.begin();
    for (; b_it != base_norm.end() && c_it != cand_norm.end(); ++b_it, ++c_it) {
        if (*b_it != *c_it) return false;
    }
    return b_it == base_norm.end();
}

} // namespace

TeraBoxResult<TeraBoxProbeInfo> TeraBoxDownloader::Probe(
    TeraBoxApiClient& api,
    const std::string& url,
    const TeraBoxTransferOptions& options,
    const std::atomic<bool>& cancel_flag) {
    auto parsed = TeraBoxUrlParser::ParseUrl(url);
    if (!parsed.ok()) {
        return TeraBoxResult<TeraBoxProbeInfo>::Err(parsed.error->code, parsed.error->message);
    }
    api.Auth().SetBaseHost(parsed.value->host);
    return TeraBoxShareResolver::ResolveShare(api, *parsed.value, options, cancel_flag);
}

TeraBoxResult<TeraBoxDownloadOutcome> TeraBoxDownloader::Download(
    TeraBoxApiClient& api,
    const std::string& url,
    const std::filesystem::path& save_dir,
    const std::string& override_file_name,
    const std::filesystem::path& part_root_path,
    const TeraBoxTransferOptions& options,
    const std::atomic<bool>& pause_flag,
    const std::atomic<bool>& cancel_flag,
    const std::atomic<uint64_t>* dynamic_speed_limit_bps,
    const TeraBoxProgressCallback& progress_cb) {
    auto parsed_res = TeraBoxUrlParser::ParseUrl(url);
    if (!parsed_res.ok()) {
        return TeraBoxResult<TeraBoxDownloadOutcome>::Err(parsed_res.error->code, parsed_res.error->message);
    }
    api.Auth().SetBaseHost(parsed_res.value->host);

    auto probe_res = TeraBoxShareResolver::ResolveShare(api, *parsed_res.value, options, cancel_flag);
    if (!probe_res.ok()) {
        return TeraBoxResult<TeraBoxDownloadOutcome>::Err(
            probe_res.error->code,
            probe_res.error->message,
            probe_res.error->api_errno,
            probe_res.error->http_status,
            probe_res.error->retryable,
            probe_res.error->user_action_resumable);
    }

    const TeraBoxProbeInfo& probe = *probe_res.value;
    TeraBoxDownloadOutcome outcome;
    outcome.final_name = !override_file_name.empty()
        ? TeraBoxNodeParser::SanitizeNodeName(override_file_name)
        : probe.root_name;

    if (progress_cb) {
        TeraBoxProgress init_p;
        init_p.total_bytes = probe.total_size;
        init_p.root_name = outcome.final_name;
        init_p.total_files = probe.files.size();
        init_p.status_detail = probe.files.size() > 1
            ? ("Downloading TeraBox folder (" + std::to_string(probe.files.size()) + " files)...")
            : ("Downloading " + outcome.final_name + "...");
        progress_cb(init_p);
    }

    if (probe.files.size() == 1) {
        const TeraBoxNode& file = probe.files[0];
        auto refresh_cb = [&]() -> TeraBoxResult<std::string> {
            auto re_probe = TeraBoxShareResolver::ResolveShare(api, *parsed_res.value, options, cancel_flag);
            if (!re_probe.ok()) {
                return TeraBoxResult<std::string>::Err(re_probe.error->code, re_probe.error->message);
            }
            for (const auto& f : re_probe.value->files) {
                if (f.fs_id == file.fs_id && !f.dlink.empty()) {
                    return TeraBoxResult<std::string>::Ok(f.dlink);
                }
            }
            return TeraBoxResult<std::string>::Err("ERR_TERABOX_NO_DLINK", "Failed refreshing TeraBox download URL");
        };

        auto dl_res = TeraBoxTransfer::DownloadFile(
            api,
            file,
            part_root_path,
            options,
            pause_flag,
            cancel_flag,
            dynamic_speed_limit_bps,
            [&](uint64_t bytes, uint64_t speed_bps) {
                if (!progress_cb) return;
                TeraBoxProgress p;
                p.downloaded_bytes = bytes;
                p.total_bytes = probe.total_size;
                p.speed_bps = speed_bps;
                p.root_name = outcome.final_name;
                p.current_file = outcome.final_name;
                p.completed_files = (bytes >= file.size) ? 1 : 0;
                p.total_files = 1;
                p.status_detail = "Downloading " + outcome.final_name + "...";
                progress_cb(p);
            },
            refresh_cb);

        if (!dl_res.ok()) {
            return TeraBoxResult<TeraBoxDownloadOutcome>::Err(
                dl_res.error->code, dl_res.error->message, dl_res.error->api_errno,
                dl_res.error->http_status, dl_res.error->retryable, dl_res.error->user_action_resumable);
        }

        outcome.total_downloaded_bytes = *dl_res.value;
        outcome.saved_files.push_back(part_root_path);
        return TeraBoxResult<TeraBoxDownloadOutcome>::Ok(std::move(outcome));
    }

    // Multi-file folder download: preserve directory hierarchy under save_dir/<root_name>
    std::filesystem::path folder_root = save_dir / outcome.final_name;
    std::error_code ec;
    std::filesystem::create_directories(folder_root, ec);
    if (ec) {
        return TeraBoxResult<TeraBoxDownloadOutcome>::Err(
            "ERR_TERABOX_DISK_WRITE", "Failed creating target folder: " + ec.message());
    }

    uint64_t completed_bytes_so_far = 0;
    size_t completed_files = 0;

    for (const auto& file : probe.files) {
        if (cancel_flag.load()) {
            return TeraBoxResult<TeraBoxDownloadOutcome>::Err("ERR_TERABOX_CANCELED", "Canceled");
        }
        if (pause_flag.load()) {
            return TeraBoxResult<TeraBoxDownloadOutcome>::Err("ERR_TERABOX_PAUSED", "Paused");
        }

        std::filesystem::path target_file = folder_root / PathSanitizer::Utf8ToPath(file.relative_path);
        if (!IsPathStrictlyInside(save_dir, target_file)) {
            return TeraBoxResult<TeraBoxDownloadOutcome>::Err(
                "ERR_TERABOX_PATH_TRAVERSAL",
                "Blocked unsafe path outside destination directory: " + file.relative_path);
        }

        // Skip already-completed file on resume
        if (std::filesystem::exists(target_file, ec) &&
            std::filesystem::file_size(target_file, ec) == file.size) {
            completed_bytes_so_far += file.size;
            ++completed_files;
            outcome.saved_files.push_back(target_file);
            continue;
        }

        std::filesystem::path file_part = target_file;
        file_part += ".tbpart";

        auto refresh_cb = [&]() -> TeraBoxResult<std::string> {
            auto re_probe = TeraBoxShareResolver::ResolveShare(api, *parsed_res.value, options, cancel_flag);
            if (!re_probe.ok()) {
                return TeraBoxResult<std::string>::Err(re_probe.error->code, re_probe.error->message);
            }
            for (const auto& f : re_probe.value->files) {
                if (f.fs_id == file.fs_id && !f.dlink.empty()) {
                    return TeraBoxResult<std::string>::Ok(f.dlink);
                }
            }
            return TeraBoxResult<std::string>::Err("ERR_TERABOX_NO_DLINK", "Failed refreshing TeraBox download URL");
        };

        auto dl_res = TeraBoxTransfer::DownloadFile(
            api,
            file,
            file_part,
            options,
            pause_flag,
            cancel_flag,
            dynamic_speed_limit_bps,
            [&](uint64_t file_bytes, uint64_t speed_bps) {
                if (!progress_cb) return;
                TeraBoxProgress p;
                p.downloaded_bytes = completed_bytes_so_far + file_bytes;
                p.total_bytes = probe.total_size;
                p.speed_bps = speed_bps;
                p.root_name = outcome.final_name;
                p.current_file = file.server_filename;
                p.completed_files = completed_files;
                p.total_files = probe.files.size();
                p.status_detail = "Downloading (" + std::to_string(completed_files + 1) + "/" +
                                  std::to_string(probe.files.size()) + "): " + file.server_filename;
                progress_cb(p);
            },
            refresh_cb);

        if (!dl_res.ok()) {
            return TeraBoxResult<TeraBoxDownloadOutcome>::Err(
                dl_res.error->code, dl_res.error->message, dl_res.error->api_errno,
                dl_res.error->http_status, dl_res.error->retryable, dl_res.error->user_action_resumable);
        }

        std::filesystem::rename(file_part, target_file, ec);
        if (ec) {
            std::filesystem::remove(target_file, ec);
            ec.clear();
            std::filesystem::rename(file_part, target_file, ec);
            if (ec) {
                return TeraBoxResult<TeraBoxDownloadOutcome>::Err(
                    "ERR_TERABOX_DISK_WRITE", "Failed finalizing file: " + ec.message());
            }
        }

        completed_bytes_so_far += *dl_res.value;
        ++completed_files;
        outcome.saved_files.push_back(target_file);
    }

    outcome.total_downloaded_bytes = completed_bytes_so_far;
    return TeraBoxResult<TeraBoxDownloadOutcome>::Ok(std::move(outcome));
}

} // namespace radium::terabox
