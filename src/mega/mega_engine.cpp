// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Isolated MEGA Download Engine

#include "mega/mega_engine.h"

#include "mega/mega_url_parser.h"

namespace radium::mega {

MegaDownloadEngine::MegaDownloadEngine(
    std::shared_ptr<IMegaHttpTransport> transport,
    std::string api_gateway)
    : m_transport(std::move(transport))
    , m_api_gateway(std::move(api_gateway)) {}

bool MegaDownloadEngine::IsMegaUrl(const std::string& url) {
    return MegaUrlParser::IsMegaUrl(url);
}

MegaResult<MegaProbeInfo> MegaDownloadEngine::Probe(
    const std::string& url,
    const std::string& password,
    const std::atomic<bool>* cancel_flag) {
    std::atomic<bool> default_cancel{false};
    const std::atomic<bool>& cancel_ref = cancel_flag ? *cancel_flag : default_cancel;
    MegaApiClient api(m_transport, m_api_gateway);
    return MegaDownloader::Probe(api, url, password, cancel_ref);
}

MegaResult<MegaDownloadOutcome> MegaDownloadEngine::Download(
    const std::string& url,
    const std::filesystem::path& save_dir,
    const std::string& override_file_name,
    const std::filesystem::path& part_path,
    const MegaTransferOptions& options,
    const std::atomic<bool>& pause_flag,
    const std::atomic<bool>& cancel_flag,
    const std::atomic<uint64_t>* dynamic_speed_limit_bps,
    const MegaProgressCallback& progress_cb) {
    std::string gateway = options.api_gateway.empty() ? m_api_gateway : options.api_gateway;
    MegaApiClient api(m_transport, gateway, options.max_retries, options.retry_base_delay_ms);
    return MegaDownloader::Download(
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

} // namespace radium::mega
