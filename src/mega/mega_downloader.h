// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Isolated MEGA File & Folder Downloader
#pragma once

#include "mega/mega_api.h"
#include "mega/mega_types.h"

#include <atomic>
#include <filesystem>

namespace radium::mega {

struct MegaDownloadOutcome {
    uint64_t total_downloaded_bytes{0};
    std::string final_name;
    std::vector<std::filesystem::path> saved_files;
};

class MegaDownloader {
public:
    static MegaResult<MegaProbeInfo> Probe(
        MegaApiClient& api,
        const std::string& url,
        const std::string& password,
        const std::atomic<bool>& cancel_flag);

    static MegaResult<MegaDownloadOutcome> Download(
        MegaApiClient& api,
        const std::string& url,
        const std::filesystem::path& save_dir,
        const std::string& override_file_name,
        const std::filesystem::path& part_root_path,
        const MegaTransferOptions& options,
        const std::atomic<bool>& pause_flag,
        const std::atomic<bool>& cancel_flag,
        const std::atomic<uint64_t>* dynamic_speed_limit_bps,
        const MegaProgressCallback& progress_cb);
};

} // namespace radium::mega
