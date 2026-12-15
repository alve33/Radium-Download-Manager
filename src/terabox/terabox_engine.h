// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Isolated TeraBox Download Engine
#pragma once

#include "terabox/terabox_api.h"
#include "terabox/terabox_downloader.h"
#include "terabox/terabox_types.h"

#include <atomic>
#include <filesystem>
#include <memory>
#include <string>

namespace radium::terabox {

class TeraBoxDownloadEngine {
public:
    explicit TeraBoxDownloadEngine(
        std::shared_ptr<ITeraBoxHttpTransport> transport = nullptr);

    static bool IsTeraBoxUrl(const std::string& url);

    TeraBoxResult<TeraBoxProbeInfo> Probe(
        const std::string& url,
        const TeraBoxTransferOptions& options = {},
        const std::atomic<bool>* cancel_flag = nullptr);

    TeraBoxResult<TeraBoxDownloadOutcome> Download(
        const std::string& url,
        const std::filesystem::path& save_dir,
        const std::string& override_file_name,
        const std::filesystem::path& part_path,
        const TeraBoxTransferOptions& options,
        const std::atomic<bool>& pause_flag,
        const std::atomic<bool>& cancel_flag,
        const std::atomic<uint64_t>* dynamic_speed_limit_bps,
        const TeraBoxProgressCallback& progress_cb);

private:
    std::shared_ptr<ITeraBoxHttpTransport> m_transport;
};

} // namespace radium::terabox
