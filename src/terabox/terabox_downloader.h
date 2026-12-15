// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Isolated TeraBox File & Folder Downloader
#pragma once

#include "terabox/terabox_api.h"
#include "terabox/terabox_types.h"

#include <atomic>
#include <filesystem>
#include <vector>

namespace radium::terabox {

struct TeraBoxDownloadOutcome {
    uint64_t total_downloaded_bytes{0};
    std::string final_name;
    std::vector<std::filesystem::path> saved_files;
};

class TeraBoxDownloader {
public:
    static TeraBoxResult<TeraBoxProbeInfo> Probe(
        TeraBoxApiClient& api,
        const std::string& url,
        const TeraBoxTransferOptions& options,
        const std::atomic<bool>& cancel_flag);

    static TeraBoxResult<TeraBoxDownloadOutcome> Download(
        TeraBoxApiClient& api,
        const std::string& url,
        const std::filesystem::path& save_dir,
        const std::string& override_file_name,
        const std::filesystem::path& part_root_path,
        const TeraBoxTransferOptions& options,
        const std::atomic<bool>& pause_flag,
        const std::atomic<bool>& cancel_flag,
        const std::atomic<uint64_t>* dynamic_speed_limit_bps,
        const TeraBoxProgressCallback& progress_cb);
};

} // namespace radium::terabox
