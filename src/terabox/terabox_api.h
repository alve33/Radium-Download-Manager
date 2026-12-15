// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Isolated TeraBox API Client & WinHTTP Transport
#pragma once

#include "common/json_mini.hpp"
#include "terabox/terabox_auth.h"
#include "terabox/terabox_types.h"

#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace radium::terabox {

class WinHttpTeraBoxTransport final : public ITeraBoxHttpTransport {
public:
    WinHttpTeraBoxTransport();
    ~WinHttpTeraBoxTransport() override;

    WinHttpTeraBoxTransport(const WinHttpTeraBoxTransport&) = delete;
    WinHttpTeraBoxTransport& operator=(const WinHttpTeraBoxTransport&) = delete;

    TeraBoxResult<TeraBoxHttpResponse> Request(
        const std::string& method,
        const std::string& url,
        const std::string& body,
        const std::map<std::string, std::string>& headers,
        bool follow_redirects,
        const std::atomic<bool>& cancel_flag,
        const std::atomic<bool>* pause_flag = nullptr) override;

    TeraBoxResult<TeraBoxHttpResponse> DownloadRange(
        const std::string& url,
        uint64_t start_byte,
        std::optional<uint64_t> end_byte_inclusive,
        const std::map<std::string, std::string>& headers,
        const std::atomic<bool>& cancel_flag,
        const std::atomic<bool>& pause_flag,
        const std::function<bool(const uint8_t*, size_t)>& on_chunk) override;

private:
    void* m_session{nullptr}; // HINTERNET shared across requests and segments
    std::mutex m_session_mutex;
};

class TeraBoxApiClient {
public:
    explicit TeraBoxApiClient(
        std::shared_ptr<ITeraBoxHttpTransport> transport = nullptr,
        std::shared_ptr<TeraBoxAuthSession> auth = nullptr,
        uint32_t max_retries = 4,
        uint32_t retry_base_delay_ms = 1000);

    TeraBoxAuthSession& Auth() { return *m_auth; }
    const TeraBoxAuthSession& Auth() const { return *m_auth; }
    ITeraBoxHttpTransport& Transport() { return *m_transport; }

    // Fetch /main (or /) to refresh jsToken, bdstoken, cookies, and regional host redirect.
    TeraBoxResult<void> RefreshJsToken(const std::atomic<bool>& cancel_flag);

    // GET /api/shorturlinfo?shorturl=1<surl>&root=1
    TeraBoxResult<json::Value> GetShortUrlInfo(
        const std::string& shorturl_param,
        const std::atomic<bool>& cancel_flag);

    // POST /share/verify?surl=<surl>&... with pwd=<password>
    TeraBoxResult<void> VerifySharePassword(
        const std::string& surl,
        const std::string& password,
        const std::atomic<bool>& cancel_flag);

    // GET /share/list?shorturl=<surl>&dir=<dir>&page=<page>&num=<num>...
    TeraBoxResult<json::Value> ListShareDirectory(
        const std::string& surl,
        const std::string& remote_dir,
        int page,
        int num,
        const std::atomic<bool>& cancel_flag);

    // POST /api/filemetas?dlink=1&origin=dlna (requires ndus auth)
    TeraBoxResult<json::Value> GetFileMetas(
        const std::vector<std::string>& remote_paths,
        const std::atomic<bool>& cancel_flag);

    // GET /api/home/info + /api/download fallback for authenticated dlink extraction
    TeraBoxResult<std::string> GetSignedDownloadLink(
        uint64_t fs_id,
        const std::atomic<bool>& cancel_flag);

    static std::string UrlEncode(const std::string& value);
    static std::string RewriteShareDlink(const std::string& dlink);
    static std::string MapApiErrorCode(
        int api_errno,
        std::string& out_code,
        bool& out_retryable,
        bool& out_user_action);

private:
    TeraBoxResult<json::Value> ExecuteApiJson(
        const std::string& method,
        const std::string& path_and_query,
        const std::string& form_body,
        bool include_js_token,
        const std::atomic<bool>& cancel_flag);

    std::string BuildAppQueryParams(bool include_js_token) const;
    std::map<std::string, std::string> BuildApiHeaders(bool is_form_post) const;
    static std::string ExtractHostFromUrl(const std::string& url);

    std::shared_ptr<ITeraBoxHttpTransport> m_transport;
    std::shared_ptr<TeraBoxAuthSession> m_auth;
    uint32_t m_max_retries{4};
    uint32_t m_retry_base_delay_ms{1000};
};

} // namespace radium::terabox
