// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Isolated TeraBox Segmented & Resumable File Transfer
#pragma once

#include "terabox/terabox_api.h"
#include "terabox/terabox_types.h"

#include <atomic>
#include <filesystem>
#include <functional>

namespace radium::terabox {

class TeraBoxTransfer {
public:
    using BytesCallback = std::function<void(uint64_t file_downloaded_bytes, uint64_t speed_bps)>;
    using RefreshDlinkCallback = std::function<TeraBoxResult<std::string>()>;

    static TeraBoxResult<uint64_t> DownloadFile(
        TeraBoxApiClient& api,
        const TeraBoxNode& node,
        const std::filesystem::path& part_path,
        const TeraBoxTransferOptions& options,
        const std::atomic<bool>& pause_flag,
        const std::atomic<bool>& cancel_flag,
        const std::atomic<uint64_t>* dynamic_speed_limit_bps,
        const BytesCallback& progress_cb,
        const RefreshDlinkCallback& refresh_dlink_cb = nullptr);
};

} // namespace radium::terabox
