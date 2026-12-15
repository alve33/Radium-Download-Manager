// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Isolated MEGA Download Engine
#pragma once

#include "mega/mega_api.h"
#include "mega/mega_downloader.h"
#include "mega/mega_types.h"

#include <atomic>
#include <filesystem>
#include <memory>
#include <string>

namespace radium::mega {

class MegaDownloadEngine {
public:
    explicit MegaDownloadEngine(
        std::shared_ptr<IMegaHttpTransport> transport = nullptr,
        std::string api_gateway = "https://g.api.mega.co.nz/");

    static bool IsMegaUrl(const std::string& url);

    MegaResult<MegaProbeInfo> Probe(
        const std::string& url,
        const std::string& password = "",
        const std::atomic<bool>* cancel_flag = nullptr);

    MegaResult<MegaDownloadOutcome> Download(
        const std::string& url,
        const std::filesystem::path& save_dir,
        const std::string& override_file_name,
        const std::filesystem::path& part_path,
        const MegaTransferOptions& options,
        const std::atomic<bool>& pause_flag,
        const std::atomic<bool>& cancel_flag,
        const std::atomic<uint64_t>* dynamic_speed_limit_bps,
        const MegaProgressCallback& progress_cb);

private:
    std::shared_ptr<IMegaHttpTransport> m_transport;
    std::string m_api_gateway;
};

} // namespace radium::mega
