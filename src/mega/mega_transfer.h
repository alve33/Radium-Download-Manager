// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Isolated MEGA Chunked Transfer & Integrity Verifier
#pragma once

#include "mega/mega_api.h"
#include "mega/mega_types.h"

#include <atomic>
#include <filesystem>

namespace radium::mega {

class MegaTransfer {
public:
    static MegaResult<uint64_t> DownloadSingleFile(
        MegaApiClient& api,
        const MegaNode& node,
        const std::string& source_url,
        const std::filesystem::path& part_path,
        const MegaTransferOptions& options,
        const std::atomic<bool>& pause_flag,
        const std::atomic<bool>& cancel_flag,
        const std::atomic<uint64_t>* dynamic_speed_limit_bps,
        uint64_t base_completed_bytes,
        uint64_t overall_total_bytes,
        size_t completed_files_count,
        size_t total_files_count,
        const MegaProgressCallback& progress_cb);

    static MegaResult<void> VerifyFileMetaMac(
        const std::filesystem::path& file_path,
        const std::vector<uint8_t>& raw_file_key);
};

} // namespace radium::mega
