// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Isolated MEGA API Client & WinHTTP Transport
#pragma once

#include "common/json_mini.hpp"
#include "mega/mega_types.h"

#include <atomic>
#include <memory>
#include <string>

namespace radium::mega {

class WinHttpMegaTransport final : public IMegaHttpTransport {
public:
    WinHttpMegaTransport() = default;
    ~WinHttpMegaTransport() override = default;

    MegaResult<MegaHttpResponse> PostJson(
        const std::string& url,
        const std::string& json_body,
        const std::map<std::string, std::string>& extra_headers,
        const std::atomic<bool>& cancel_flag) override;

    MegaResult<MegaHttpResponse> GetBytes(
        const std::string& url,
        const std::atomic<bool>& cancel_flag,
        const std::atomic<bool>& pause_flag) override;
};

class MegaApiClient {
public:
    explicit MegaApiClient(
        std::shared_ptr<IMegaHttpTransport> transport = nullptr,
        std::string gateway = "https://g.api.mega.co.nz/",
        uint32_t max_retries = 4,
        uint32_t retry_base_delay_ms = 1000);

    // Execute a single MEGA JSON-RPC command (auto-handles X-Hashcash and -3 EAGAIN retries)
    MegaResult<json::Value> Request(
        const json::Value& command,
        const std::map<std::string, std::string>& query_params,
        const std::atomic<bool>& cancel_flag);

    // Fetch public file metadata & download URL: {"a":"g","g":1,"p":handle}
    MegaResult<json::Value> GetPublicFileInfo(
        const std::string& handle,
        const std::atomic<bool>& cancel_flag);

    // Fetch public folder node list: ?n=<folder_handle> with {"a":"f","c":1,"ca":1,"r":1}
    MegaResult<json::Value> GetPublicFolderNodes(
        const std::string& folder_handle,
        const std::atomic<bool>& cancel_flag);

    // Fetch download URL for a file inside a public folder: ?n=<folder_handle> with {"a":"g","g":1,"n":node_handle}
    MegaResult<json::Value> GetFolderFileDownloadInfo(
        const std::string& folder_handle,
        const std::string& node_handle,
        const std::atomic<bool>& cancel_flag);

    // Download raw encrypted byte range from a MEGA g.dl URL (url + "/" + start + "-" + end)
    MegaResult<std::vector<uint8_t>> DownloadChunk(
        const std::string& base_dl_url,
        uint64_t start_byte,
        uint64_t end_byte_inclusive,
        const std::atomic<bool>& cancel_flag,
        const std::atomic<bool>& pause_flag);

    static std::string MapApiErrorCode(int code, std::string& out_error_code, bool& out_retryable);

private:
    std::shared_ptr<IMegaHttpTransport> m_transport;
    std::string m_gateway;
    uint32_t m_max_retries{4};
    uint32_t m_retry_base_delay_ms{1000};
    std::atomic<uint64_t> m_seq_id{1};
};

} // namespace radium::mega
