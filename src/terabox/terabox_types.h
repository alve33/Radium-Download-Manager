// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Isolated TeraBox Module Types
#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace radium::terabox {

enum class TeraBoxLinkType {
    kInvalid = 0,
    kShareLink,
    kShareFileInFolder
};

struct TeraBoxParsedUrl {
    TeraBoxLinkType type{TeraBoxLinkType::kInvalid};
    std::string host;               // e.g., "www.terabox.com", "1024tera.com"
    std::string surl;               // Canonical shorturl without leading '1' (for /share/list)
    std::string shorturl_param;     // With leading '1' (for /api/shorturlinfo?shorturl=1<surl>)
    std::string password;           // Optional password from URL query (?pwd=...)
    uint64_t target_fs_id{0};       // Optional specific file ID inside a shared folder
    std::string target_remote_path; // Optional specific remote path inside a shared folder
    std::string raw_url;

    bool is_valid() const { return type != TeraBoxLinkType::kInvalid && !surl.empty(); }
};

struct TeraBoxError {
    std::string code;
    std::string message;
    int api_errno{0};
    int http_status{0};
    bool retryable{false};
    bool user_action_resumable{false};
};

template <typename T>
struct TeraBoxResult {
    std::optional<T> value;
    std::optional<TeraBoxError> error;

    bool ok() const { return !error.has_value(); }
    static TeraBoxResult<T> Ok(T val) { return TeraBoxResult<T>{std::move(val), std::nullopt}; }
    static TeraBoxResult<T> Err(std::string code,
                                std::string msg,
                                int api_errno = 0,
                                int http_status = 0,
                                bool retryable = false,
                                bool user_action_resumable = false) {
        return TeraBoxResult<T>{
            std::nullopt,
            TeraBoxError{std::move(code), std::move(msg), api_errno, http_status, retryable, user_action_resumable}
        };
    }
};

template <>
struct TeraBoxResult<void> {
    std::optional<TeraBoxError> error;

    bool ok() const { return !error.has_value(); }
    static TeraBoxResult<void> Ok() { return TeraBoxResult<void>{std::nullopt}; }
    static TeraBoxResult<void> Err(std::string code,
                                   std::string msg,
                                   int api_errno = 0,
                                   int http_status = 0,
                                   bool retryable = false,
                                   bool user_action_resumable = false) {
        return TeraBoxResult<void>{
            TeraBoxError{std::move(code), std::move(msg), api_errno, http_status, retryable, user_action_resumable}
        };
    }
};

struct TeraBoxNode {
    uint64_t fs_id{0};
    std::string server_filename;
    std::string remote_path;    // Full remote path returned by TeraBox (e.g. "/Folder/file.mp4")
    std::string relative_path;  // Sanitized local relative path (e.g. "Folder/file.mp4")
    bool is_directory{false};
    uint64_t size{0};
    std::string md5;
    int64_t server_ctime{0};
    int64_t server_mtime{0};
    int category{0};
    std::string dlink;          // Direct download URL from /share/list or /api/filemetas
};

struct TeraBoxShareInfo {
    std::string title;
    uint64_t shareid{0};
    uint64_t uk{0};
    int fcount{0};
    bool has_more{false};
    bool requires_password{false};
    std::vector<TeraBoxNode> root_records;
};

struct TeraBoxProbeInfo {
    TeraBoxLinkType link_type{TeraBoxLinkType::kInvalid};
    std::string root_name;
    bool is_folder{false};
    bool requires_password{false};
    uint64_t total_size{0};
    size_t file_count{0};
    std::vector<TeraBoxNode> files;
};

struct TeraBoxProgress {
    uint64_t downloaded_bytes{0};
    uint64_t total_bytes{0};
    uint64_t speed_bps{0};
    std::string root_name;
    std::string current_file;
    size_t completed_files{0};
    size_t total_files{0};
    std::string status_detail;
};

using TeraBoxProgressCallback = std::function<void(const TeraBoxProgress&)>;

struct TeraBoxTransferOptions {
    uint32_t max_connections{4};
    uint64_t segment_size{4ULL * 1024ULL * 1024ULL}; // 4 MB segments when Range is supported
    uint32_t max_retries{6};
    uint32_t retry_base_delay_ms{1000};
    uint64_t speed_limit_bps{0};
    std::string password;           // Optional share extraction password
    std::string ndus_cookie;        // Optional authenticated ndus token or full cookie header
    std::string user_agent{"terabox;1.42.2.150;PC;PC-Windows;10.0.22631;WindowsTeraBox"};
    uint64_t target_fs_id{0};       // Optional specific fs_id inside a shared folder
    std::string target_file_name;   // Optional filename filter when selecting 1 file from a folder
    std::string target_remote_path; // Optional remote path filter
};

struct TeraBoxHttpResponse {
    int status_code{0};
    std::map<std::string, std::string> headers;     // Lowercase header names (single/last value)
    std::vector<std::string> set_cookies;           // Raw Set-Cookie header values
    std::string final_url;
    std::vector<uint8_t> body;

    std::string BodyAsString() const {
        return std::string(reinterpret_cast<const char*>(body.data()), body.size());
    }
};

class ITeraBoxHttpTransport {
public:
    virtual ~ITeraBoxHttpTransport() = default;

    virtual TeraBoxResult<TeraBoxHttpResponse> Request(
        const std::string& method,
        const std::string& url,
        const std::string& body,
        const std::map<std::string, std::string>& headers,
        bool follow_redirects,
        const std::atomic<bool>& cancel_flag,
        const std::atomic<bool>* pause_flag = nullptr) = 0;

    virtual TeraBoxResult<TeraBoxHttpResponse> DownloadRange(
        const std::string& url,
        uint64_t start_byte,
        std::optional<uint64_t> end_byte_inclusive,
        const std::map<std::string, std::string>& headers,
        const std::atomic<bool>& cancel_flag,
        const std::atomic<bool>& pause_flag,
        const std::function<bool(const uint8_t*, size_t)>& on_chunk) = 0;
};

} // namespace radium::terabox
