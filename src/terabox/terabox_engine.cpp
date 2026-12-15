// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Isolated TeraBox Download Engine
#include "terabox/terabox_engine.h"

#include "terabox/terabox_url_parser.h"

namespace radium::terabox {

TeraBoxDownloadEngine::TeraBoxDownloadEngine(std::shared_ptr<ITeraBoxHttpTransport> transport)
    : m_transport(std::move(transport)) {}

bool TeraBoxDownloadEngine::IsTeraBoxUrl(const std::string& url) {
    return TeraBoxUrlParser::IsTeraBoxUrl(url);
}

TeraBoxResult<TeraBoxProbeInfo> TeraBoxDownloadEngine::Probe(
    const std::string& url,
    const TeraBoxTransferOptions& options,
    const std::atomic<bool>* cancel_flag) {
    std::atomic<bool> local_cancel{false};
    const std::atomic<bool>& effective_cancel = cancel_flag ? *cancel_flag : local_cancel;
    TeraBoxApiClient api(m_transport);
    return TeraBoxDownloader::Probe(api, url, options, effective_cancel);
}

TeraBoxResult<TeraBoxDownloadOutcome> TeraBoxDownloadEngine::Download(
    const std::string& url,
    const std::filesystem::path& save_dir,
    const std::string& override_file_name,
    const std::filesystem::path& part_path,
    const TeraBoxTransferOptions& options,
    const std::atomic<bool>& pause_flag,
    const std::atomic<bool>& cancel_flag,
    const std::atomic<uint64_t>* dynamic_speed_limit_bps,
    const TeraBoxProgressCallback& progress_cb) {
    TeraBoxApiClient api(m_transport, nullptr, options.max_retries, options.retry_base_delay_ms);
    return TeraBoxDownloader::Download(
        api,
        url,
        save_dir,
        override_file_name,
        part_path,
        options,
        pause_flag,
        cancel_flag,
        dynamic_speed_limit_bps,
        progress_cb);
}

} // namespace radium::terabox
