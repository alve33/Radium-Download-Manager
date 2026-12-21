// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Isolated MEGA Module Types
#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace radium::mega {

enum class MegaLinkType {
    kInvalid = 0,
    kFile,
    kFolder,
    kProtectedFile,
    kProtectedFolder
};

struct MegaParsedUrl {
    MegaLinkType type{MegaLinkType::kInvalid};
    std::string handle;
    std::string key_b64;
    std::string child_handle;       // Optional /file/<id> inside a folder link
    std::string protected_payload;  // Base64url payload for #P! links
    std::string raw_url;

    bool is_valid() const { return type != MegaLinkType::kInvalid; }
    bool is_folder() const {
        return type == MegaLinkType::kFolder || type == MegaLinkType::kProtectedFolder;
    }
    bool is_protected() const {
        return type == MegaLinkType::kProtectedFile || type == MegaLinkType::kProtectedFolder;
    }
};

struct MegaError {
    std::string code;
    std::string message;
    int api_code{0};
    int http_status{0};
    bool retryable{false};
};

template <typename T>
struct MegaResult {
    std::optional<T> value;
    std::optional<MegaError> error;

    bool ok() const { return !error.has_value(); }
    static MegaResult<T> Ok(T val) { return MegaResult<T>{std::move(val), std::nullopt}; }
    static MegaResult<T> Err(std::string code, std::string msg, int api_code = 0, int http_status = 0, bool retryable = false) {
        return MegaResult<T>{std::nullopt, MegaError{std::move(code), std::move(msg), api_code, http_status, retryable}};
    }
};

template <>
struct MegaResult<void> {
    std::optional<MegaError> error;

    bool ok() const { return !error.has_value(); }
    static MegaResult<void> Ok() { return MegaResult<void>{std::nullopt}; }
    static MegaResult<void> Err(std::string code, std::string msg, int api_code = 0, int http_status = 0, bool retryable = false) {
        return MegaResult<void>{MegaError{std::move(code), std::move(msg), api_code, http_status, retryable}};
    }
};

struct MegaNode {
    std::string handle;
    std::string parent_handle;
    std::string name;
    std::string relative_path; // Sanitized relative path within folder (e.g. "SubDir/file.bin")
    bool is_directory{false};
    uint64_t size{0};
    int64_t timestamp{0};
    std::vector<uint8_t> key;  // 16 bytes for folder, 32 bytes for file
    std::string download_url;
};

struct MegaProbeInfo {
    MegaLinkType link_type{MegaLinkType::kInvalid};
    std::string root_name;
    uint64_t total_size{0};
    size_t file_count{0};
    std::vector<MegaNode> files;
};

struct MegaProgress {
    uint64_t downloaded_bytes{0};
    uint64_t total_bytes{0};
    uint64_t speed_bps{0};
    std::string root_name;
    std::string current_file;
    size_t completed_files{0};
    size_t total_files{0};
    std::string status_detail;
};

using MegaProgressCallback = std::function<void(const MegaProgress&)>;

struct MegaTransferOptions {
    uint32_t max_connections{6};
    uint64_t initial_chunk_size{262144};    // 256 KB
    uint64_t chunk_size_increment{262144};  // 256 KB
    uint64_t max_chunk_size{2097152};       // 2 MB
    uint32_t max_retries{6};
    uint32_t retry_base_delay_ms{1000};
    uint64_t speed_limit_bps{0};
    bool verify_mac{true};
    std::string password;                   // Optional password for #P! protected links
    std::string target_file_name;           // Optional relative path/filename filter when downloading 1 file from a folder
    std::string target_node_handle;         // Optional exact MEGA node handle (preferred over filename to avoid duplicate-name collisions)
    std::string api_gateway{"https://g.api.mega.co.nz/"};
};

struct MegaHttpResponse {
    int status_code{0};
    std::map<std::string, std::string> headers; // Lowercase header names
    std::vector<uint8_t> body;
};

class IMegaHttpTransport {
public:
    virtual ~IMegaHttpTransport() = default;
    virtual MegaResult<MegaHttpResponse> PostJson(
        const std::string& url,
        const std::string& json_body,
        const std::map<std::string, std::string>& extra_headers,
        const std::atomic<bool>& cancel_flag) = 0;

    virtual MegaResult<MegaHttpResponse> GetBytes(
        const std::string& url,
        const std::atomic<bool>& cancel_flag,
        const std::atomic<bool>& pause_flag) = 0;
};

} // namespace radium::mega
