// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Isolated MEGA API Client & WinHTTP Transport

#include "mega/mega_api.h"

#include "mega/mega_crypto.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winhttp.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <mutex>
#include <random>
#include <thread>

namespace radium::mega {

namespace {

struct UniqueInternetHandle {
    HINTERNET h{nullptr};
    ~UniqueInternetHandle() {
        if (h) WinHttpCloseHandle(h);
    }
    UniqueInternetHandle() = default;
    UniqueInternetHandle(const UniqueInternetHandle&) = delete;
    UniqueInternetHandle& operator=(const UniqueInternetHandle&) = delete;
};

std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return {};
    int needed = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (needed <= 0) return {};
    std::wstring out(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), needed);
    return out;
}

std::string WideToUtf8(const std::wstring& s) {
    if (s.empty()) return {};
    int needed = WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0, nullptr, nullptr);
    if (needed <= 0) return {};
    std::string out(static_cast<size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), needed, nullptr, nullptr);
    return out;
}

std::string ToLowerAscii(std::string s) {
    for (char& c : s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

void ParseResponseHeaders(HINTERNET hRequest, std::map<std::string, std::string>& out_headers) {
    DWORD size = 0;
    WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_RAW_HEADERS_CRLF, WINHTTP_HEADER_NAME_BY_INDEX, nullptr, &size, WINHTTP_NO_HEADER_INDEX);
    if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || size == 0) return;

    std::wstring raw(size / sizeof(wchar_t), L'\0');
    if (!WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_RAW_HEADERS_CRLF, WINHTTP_HEADER_NAME_BY_INDEX, raw.data(), &size, WINHTTP_NO_HEADER_INDEX)) {
        return;
    }

    std::string utf8 = WideToUtf8(raw);
    size_t pos = 0;
    while (pos < utf8.size()) {
        size_t eol = utf8.find("\r\n", pos);
        if (eol == std::string::npos) eol = utf8.size();
        std::string line = utf8.substr(pos, eol - pos);
        size_t colon = line.find(':');
        if (colon != std::string::npos) {
            std::string key = ToLowerAscii(line.substr(0, colon));
            std::string val = line.substr(colon + 1);
            size_t vs = 0;
            while (vs < val.size() && (val[vs] == ' ' || val[vs] == '\t')) ++vs;
            out_headers[key] = val.substr(vs);
        }
        pos = eol + 2;
    }
}

MegaResult<MegaHttpResponse> ExecuteWinHttp(
    const std::string& url,
    const wchar_t* method,
    const std::string* body,
    const std::map<std::string, std::string>& extra_headers,
    const std::atomic<bool>& cancel_flag,
    const std::atomic<bool>* pause_flag) {
    if (cancel_flag.load()) {
        return MegaResult<MegaHttpResponse>::Err("ERR_MEGA_CANCELED", "Download canceled");
    }
    if (pause_flag && pause_flag->load()) {
        return MegaResult<MegaHttpResponse>::Err("ERR_MEGA_PAUSED", "Download paused");
    }

    std::wstring wurl = Utf8ToWide(url);
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    uc.dwSchemeLength = static_cast<DWORD>(-1);
    uc.dwHostNameLength = static_cast<DWORD>(-1);
    uc.dwUrlPathLength = static_cast<DWORD>(-1);
    uc.dwExtraInfoLength = static_cast<DWORD>(-1);

    if (!WinHttpCrackUrl(wurl.c_str(), static_cast<DWORD>(wurl.size()), 0, &uc)) {
        return MegaResult<MegaHttpResponse>::Err("ERR_MEGA_INVALID_URL", "WinHttpCrackUrl failed", 0, 0, false);
    }

    std::wstring host(uc.lpszHostName, uc.dwHostNameLength);
    std::wstring path(uc.lpszUrlPath, uc.dwUrlPathLength);
    if (uc.dwExtraInfoLength > 0) {
        path.append(uc.lpszExtraInfo, uc.dwExtraInfoLength);
    }
    if (path.empty()) path = L"/";

    static UniqueInternetHandle s_session;
    static std::once_flag s_session_once;
    std::call_once(s_session_once, []() {
        s_session.h = WinHttpOpen(L"RadiumDownloadManager-MEGA/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
        if (s_session.h) {
            WinHttpSetTimeouts(s_session.h, 15000, 15000, 30000, 60000);
            DWORD max_conns = 16;
            WinHttpSetOption(s_session.h, WINHTTP_OPTION_MAX_CONNS_PER_SERVER, &max_conns, sizeof(max_conns));
            WinHttpSetOption(s_session.h, WINHTTP_OPTION_MAX_CONNS_PER_1_0_SERVER, &max_conns, sizeof(max_conns));
        }
    });

    HINTERNET session_h = s_session.h;
    if (!session_h) {
        return MegaResult<MegaHttpResponse>::Err("ERR_MEGA_HTTP", "WinHttpOpen failed", 0, 0, true);
    }

    UniqueInternetHandle connect;
    connect.h = WinHttpConnect(session_h, host.c_str(), uc.nPort, 0);
    if (!connect.h) {
        return MegaResult<MegaHttpResponse>::Err("ERR_MEGA_HTTP", "WinHttpConnect failed", 0, 0, true);
    }

    DWORD flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
    UniqueInternetHandle request;
    request.h = WinHttpOpenRequest(connect.h, method, path.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
    if (!request.h) {
        return MegaResult<MegaHttpResponse>::Err("ERR_MEGA_HTTP", "WinHttpOpenRequest failed", 0, 0, true);
    }

    std::wstring hdr_str;
    for (const auto& [k, v] : extra_headers) {
        hdr_str += Utf8ToWide(k) + L": " + Utf8ToWide(v) + L"\r\n";
    }
    if (!hdr_str.empty()) {
        WinHttpAddRequestHeaders(request.h, hdr_str.c_str(), static_cast<DWORD>(hdr_str.size()), WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE);
    }

    LPVOID body_ptr = body && !body->empty() ? const_cast<char*>(body->data()) : WINHTTP_NO_REQUEST_DATA;
    DWORD body_len = body ? static_cast<DWORD>(body->size()) : 0;

    if (!WinHttpSendRequest(request.h, WINHTTP_NO_ADDITIONAL_HEADERS, 0, body_ptr, body_len, body_len, 0)) {
        return MegaResult<MegaHttpResponse>::Err("ERR_MEGA_NETWORK", "WinHttpSendRequest failed", 0, 0, true);
    }

    if (!WinHttpReceiveResponse(request.h, nullptr)) {
        return MegaResult<MegaHttpResponse>::Err("ERR_MEGA_NETWORK", "WinHttpReceiveResponse failed", 0, 0, true);
    }

    DWORD status_code = 0;
    DWORD status_size = sizeof(status_code);
    WinHttpQueryHeaders(request.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status_code, &status_size, WINHTTP_NO_HEADER_INDEX);

    MegaHttpResponse resp;
    resp.status_code = static_cast<int>(status_code);
    ParseResponseHeaders(request.h, resp.headers);

    DWORD avail = 0;
    while (WinHttpQueryDataAvailable(request.h, &avail)) {
        if (cancel_flag.load()) {
            return MegaResult<MegaHttpResponse>::Err("ERR_MEGA_CANCELED", "Download canceled");
        }
        if (pause_flag && pause_flag->load()) {
            return MegaResult<MegaHttpResponse>::Err("ERR_MEGA_PAUSED", "Download paused");
        }
        if (avail == 0) break;

        size_t cur_size = resp.body.size();
        resp.body.resize(cur_size + avail);
        DWORD read = 0;
        if (!WinHttpReadData(request.h, resp.body.data() + cur_size, avail, &read)) {
            return MegaResult<MegaHttpResponse>::Err("ERR_MEGA_NETWORK", "WinHttpReadData failed", 0, resp.status_code, true);
        }
        resp.body.resize(cur_size + read);
        if (read == 0) break;
    }

    return MegaResult<MegaHttpResponse>::Ok(std::move(resp));
}

bool SleepWithCancel(uint32_t ms, const std::atomic<bool>& cancel_flag, const std::atomic<bool>* pause_flag = nullptr) {
    uint32_t elapsed = 0;
    while (elapsed < ms) {
        if (cancel_flag.load()) return false;
        if (pause_flag && pause_flag->load()) return false;
        uint32_t step = std::min<uint32_t>(50, ms - elapsed);
        std::this_thread::sleep_for(std::chrono::milliseconds(step));
        elapsed += step;
    }
    return true;
}

} // namespace

MegaResult<MegaHttpResponse> WinHttpMegaTransport::PostJson(
    const std::string& url,
    const std::string& json_body,
    const std::map<std::string, std::string>& extra_headers,
    const std::atomic<bool>& cancel_flag) {
    std::map<std::string, std::string> headers = extra_headers;
    headers["Content-Type"] = "application/json";
    return ExecuteWinHttp(url, L"POST", &json_body, headers, cancel_flag, nullptr);
}

MegaResult<MegaHttpResponse> WinHttpMegaTransport::GetBytes(
    const std::string& url,
    const std::atomic<bool>& cancel_flag,
    const std::atomic<bool>& pause_flag) {
    return ExecuteWinHttp(url, L"GET", nullptr, {}, cancel_flag, &pause_flag);
}

MegaApiClient::MegaApiClient(
    std::shared_ptr<IMegaHttpTransport> transport,
    std::string gateway,
    uint32_t max_retries,
    uint32_t retry_base_delay_ms)
    : m_transport(transport ? std::move(transport) : std::make_shared<WinHttpMegaTransport>())
    , m_gateway(std::move(gateway))
    , m_max_retries(max_retries)
    , m_retry_base_delay_ms(retry_base_delay_ms) {
    if (!m_gateway.empty() && m_gateway.back() != '/') {
        m_gateway.push_back('/');
    }
    std::random_device rd;
    m_seq_id.store((static_cast<uint64_t>(rd()) & 0x3FFFFFFFULL) + 1);
}

std::string MegaApiClient::MapApiErrorCode(int code, std::string& out_error_code, bool& out_retryable) {
    out_retryable = false;
    switch (code) {
        case -1:  out_error_code = "ERR_MEGA_EINTERNAL"; return "MEGA internal server error (-1)";
        case -2:  out_error_code = "ERR_MEGA_EARGS"; return "Invalid MEGA API arguments (-2)";
        case -3:  out_error_code = "ERR_MEGA_EAGAIN"; out_retryable = true; return "MEGA server busy / temporary congestion (-3)";
        case -4:  out_error_code = "ERR_MEGA_ERATELIMIT"; out_retryable = true; return "MEGA API rate limit exceeded (-4)";
        case -5:  out_error_code = "ERR_MEGA_EFAILED"; return "MEGA transfer failed (-5)";
        case -6:  out_error_code = "ERR_MEGA_ETOOMANY"; out_retryable = true; return "Too many concurrent IP addresses (-6)";
        case -7:  out_error_code = "ERR_MEGA_ERANGE"; return "MEGA byte range out of bounds (-7)";
        case -8:  out_error_code = "ERR_MEGA_EEXPIRED"; return "MEGA download URL expired (-8)";
        case -9:  out_error_code = "ERR_MEGA_ENOENT"; return "MEGA file or folder not found / link removed (-9)";
        case -10: out_error_code = "ERR_MEGA_ECIRCULAR"; return "MEGA circular linkage (-10)";
        case -11: out_error_code = "ERR_MEGA_EACCESS"; return "MEGA access denied (-11)";
        case -12: out_error_code = "ERR_MEGA_EEXIST"; return "MEGA object already exists (-12)";
        case -13: out_error_code = "ERR_MEGA_EINCOMPLETE"; return "MEGA incomplete resource (-13)";
        case -14: out_error_code = "ERR_MEGA_EKEY"; return "MEGA decryption key error (-14)";
        case -15: out_error_code = "ERR_MEGA_ESID"; return "MEGA invalid or expired session (-15)";
        case -16: out_error_code = "ERR_MEGA_EBLOCKED"; return "MEGA resource or user blocked (-16)";
        case -17: out_error_code = "ERR_MEGA_EOVERQUOTA"; out_retryable = true; return "MEGA quota exceeded (-17)";
        case -18: out_error_code = "ERR_MEGA_ETEMPUNAVAIL"; out_retryable = true; return "MEGA resource temporarily unavailable (-18)";
        case -19: out_error_code = "ERR_MEGA_ETOOMANYCONNECTIONS"; out_retryable = true; return "Too many connections to MEGA (-19)";
        case -401: out_error_code = "ERR_MEGA_ESHAREROVERQUOTA"; out_retryable = true; return "MEGA sharer bandwidth quota exceeded (-401)";
        default:  out_error_code = "ERR_MEGA_API_" + std::to_string(code); return "MEGA API error (" + std::to_string(code) + ")";
    }
}

MegaResult<json::Value> MegaApiClient::Request(
    const json::Value& command,
    const std::map<std::string, std::string>& query_params,
    const std::atomic<bool>& cancel_flag) {
    json::Value arr(json::Array{});
    arr.mutable_array().push_back(command);
    std::string body = arr.dump();

    std::string hashcash_token;
    uint64_t req_id = m_seq_id.fetch_add(1);

    for (uint32_t attempt = 0; attempt <= m_max_retries; ++attempt) {
        if (cancel_flag.load()) {
            return MegaResult<json::Value>::Err("ERR_MEGA_CANCELED", "Download canceled");
        }

        std::string url = m_gateway + "cs?id=" + std::to_string(req_id);
        for (const auto& [k, v] : query_params) {
            url += "&" + k + "=" + v;
        }

        std::map<std::string, std::string> headers;
        if (!hashcash_token.empty()) {
            headers["X-Hashcash"] = hashcash_token;
        }

        auto http_res = m_transport->PostJson(url, body, headers, cancel_flag);
        if (!http_res.ok()) {
            if (http_res.error->retryable && attempt < m_max_retries) {
                uint32_t delay = m_retry_base_delay_ms * (1u << std::min<uint32_t>(attempt, 4));
                if (!SleepWithCancel(delay, cancel_flag)) {
                    return MegaResult<json::Value>::Err("ERR_MEGA_CANCELED", "Download canceled");
                }
                continue;
            }
            return MegaResult<json::Value>::Err(
                http_res.error->code, http_res.error->message, 0, http_res.error->http_status, http_res.error->retryable);
        }

        const auto& resp = *http_res.value;
        auto hc_it = resp.headers.find("x-hashcash");
        if (hc_it != resp.headers.end() && !hc_it->second.empty()) {
            auto hc_res = MegaCrypto::GenerateHashcashToken(hc_it->second);
            if (!hc_res.ok()) {
                return MegaResult<json::Value>::Err(hc_res.error->code, hc_res.error->message);
            }
            hashcash_token = *hc_res.value;
            // Re-submit with the same req_id and X-Hashcash header
            continue;
        }

        if (resp.status_code < 200 || resp.status_code >= 300) {
            bool retryable = (resp.status_code == 429 || resp.status_code >= 500);
            if (retryable && attempt < m_max_retries) {
                uint32_t delay = m_retry_base_delay_ms * (1u << std::min<uint32_t>(attempt, 4));
                if (!SleepWithCancel(delay, cancel_flag)) {
                    return MegaResult<json::Value>::Err("ERR_MEGA_CANCELED", "Download canceled");
                }
                continue;
            }
            return MegaResult<json::Value>::Err(
                "ERR_MEGA_HTTP_" + std::to_string(resp.status_code),
                "MEGA API returned HTTP " + std::to_string(resp.status_code),
                0,
                resp.status_code,
                retryable);
        }

        std::string resp_str(reinterpret_cast<const char*>(resp.body.data()), resp.body.size());
        json::Value parsed;
        try {
            parsed = json::Parse(resp_str);
        } catch (const std::exception&) {
            return MegaResult<json::Value>::Err("ERR_MEGA_INVALID_RESPONSE", "MEGA API returned invalid JSON");
        }

        json::Value first = parsed;
        if (parsed.is_array()) {
            if (parsed.as_array().empty()) {
                return MegaResult<json::Value>::Err("ERR_MEGA_EMPTY_RESPONSE", "MEGA API returned empty array");
            }
            first = parsed.as_array()[0];
        }

        if (first.is_number()) {
            int err_code = static_cast<int>(first.as_int64());
            if (err_code < 0) {
                std::string mapped_code;
                bool retryable = false;
                std::string msg = MapApiErrorCode(err_code, mapped_code, retryable);
                if (retryable && attempt < m_max_retries) {
                    uint32_t delay = m_retry_base_delay_ms * (1u << std::min<uint32_t>(attempt, 4));
                    if (!SleepWithCancel(delay, cancel_flag)) {
                        return MegaResult<json::Value>::Err("ERR_MEGA_CANCELED", "Download canceled");
                    }
                    req_id = m_seq_id.fetch_add(1);
                    continue;
                }
                return MegaResult<json::Value>::Err(mapped_code, msg, err_code, resp.status_code, retryable);
            }
        }

        if (!first.is_object()) {
            return MegaResult<json::Value>::Err("ERR_MEGA_INVALID_RESPONSE", "Unexpected MEGA API response format");
        }

        return MegaResult<json::Value>::Ok(std::move(first));
    }

    return MegaResult<json::Value>::Err("ERR_MEGA_MAX_RETRIES", "MEGA API request exceeded max retries", 0, 0, true);
}

MegaResult<json::Value> MegaApiClient::GetPublicFileInfo(
    const std::string& handle,
    const std::atomic<bool>& cancel_flag) {
    json::Value cmd(json::Object{});
    cmd["a"] = "g";
    cmd["g"] = 1;
    cmd["ssl"] = 2;
    cmd["p"] = handle;
    return Request(cmd, {}, cancel_flag);
}

MegaResult<json::Value> MegaApiClient::GetPublicFolderNodes(
    const std::string& folder_handle,
    const std::atomic<bool>& cancel_flag) {
    json::Value cmd(json::Object{});
    cmd["a"] = "f";
    cmd["c"] = 1;
    cmd["ca"] = 1;
    cmd["r"] = 1;
    return Request(cmd, {{"n", folder_handle}}, cancel_flag);
}

MegaResult<json::Value> MegaApiClient::GetFolderFileDownloadInfo(
    const std::string& folder_handle,
    const std::string& node_handle,
    const std::atomic<bool>& cancel_flag) {
    json::Value cmd(json::Object{});
    cmd["a"] = "g";
    cmd["g"] = 1;
    cmd["ssl"] = 2;
    cmd["n"] = node_handle;
    return Request(cmd, {{"n", folder_handle}}, cancel_flag);
}

MegaResult<std::vector<uint8_t>> MegaApiClient::DownloadChunk(
    const std::string& base_dl_url,
    uint64_t start_byte,
    uint64_t end_byte_inclusive,
    const std::atomic<bool>& cancel_flag,
    const std::atomic<bool>& pause_flag) {
    std::string chunk_url = base_dl_url + "/" + std::to_string(start_byte) + "-" + std::to_string(end_byte_inclusive);
    uint64_t expected_len = (end_byte_inclusive >= start_byte) ? (end_byte_inclusive - start_byte + 1) : 0;

    for (uint32_t attempt = 0; attempt <= m_max_retries; ++attempt) {
        if (cancel_flag.load()) {
            return MegaResult<std::vector<uint8_t>>::Err("ERR_MEGA_CANCELED", "Download canceled");
        }
        if (pause_flag.load()) {
            return MegaResult<std::vector<uint8_t>>::Err("ERR_MEGA_PAUSED", "Download paused");
        }

        auto res = m_transport->GetBytes(chunk_url, cancel_flag, pause_flag);
        if (!res.ok()) {
            if (res.error->code == "ERR_MEGA_CANCELED" || res.error->code == "ERR_MEGA_PAUSED") {
                return MegaResult<std::vector<uint8_t>>::Err(res.error->code, res.error->message);
            }
            if (res.error->retryable && attempt < m_max_retries) {
                uint32_t delay = m_retry_base_delay_ms * (1u << std::min<uint32_t>(attempt, 4));
                if (!SleepWithCancel(delay, cancel_flag, &pause_flag)) {
                    return MegaResult<std::vector<uint8_t>>::Err(
                        cancel_flag.load() ? "ERR_MEGA_CANCELED" : "ERR_MEGA_PAUSED", "Transfer interrupted");
                }
                continue;
            }
            return MegaResult<std::vector<uint8_t>>::Err(res.error->code, res.error->message, 0, res.error->http_status, res.error->retryable);
        }

        const auto& resp = *res.value;
        if (resp.status_code == 509) {
            std::string time_left = "unknown";
            auto it = resp.headers.find("x-mega-time-left");
            if (it != resp.headers.end() && !it->second.empty()) {
                time_left = it->second;
            }
            return MegaResult<std::vector<uint8_t>>::Err(
                "ERR_MEGA_BANDWIDTH_LIMIT",
                "MEGA bandwidth limit reached (" + time_left + " seconds until reset)",
                0,
                509,
                false);
        }

        if (resp.status_code < 200 || resp.status_code >= 300) {
            bool retryable = (resp.status_code == 429 || resp.status_code >= 500);
            if (retryable && attempt < m_max_retries) {
                uint32_t delay = m_retry_base_delay_ms * (1u << std::min<uint32_t>(attempt, 4));
                if (!SleepWithCancel(delay, cancel_flag, &pause_flag)) {
                    return MegaResult<std::vector<uint8_t>>::Err(
                        cancel_flag.load() ? "ERR_MEGA_CANCELED" : "ERR_MEGA_PAUSED", "Transfer interrupted");
                }
                continue;
            }
            return MegaResult<std::vector<uint8_t>>::Err(
                "ERR_MEGA_HTTP_" + std::to_string(resp.status_code),
                "MEGA chunk download returned HTTP " + std::to_string(resp.status_code),
                0,
                resp.status_code,
                retryable);
        }

        if (expected_len > 0 && resp.body.size() != expected_len) {
            if (attempt < m_max_retries) {
                uint32_t delay = m_retry_base_delay_ms * (1u << std::min<uint32_t>(attempt, 4));
                if (!SleepWithCancel(delay, cancel_flag, &pause_flag)) {
                    return MegaResult<std::vector<uint8_t>>::Err(
                        cancel_flag.load() ? "ERR_MEGA_CANCELED" : "ERR_MEGA_PAUSED", "Transfer interrupted");
                }
                continue;
            }
            return MegaResult<std::vector<uint8_t>>::Err(
                "ERR_MEGA_SHORT_CHUNK",
                "MEGA chunk size mismatch (expected " + std::to_string(expected_len) +
                    ", got " + std::to_string(resp.body.size()) + ")",
                0,
                resp.status_code,
                true);
        }

        return MegaResult<std::vector<uint8_t>>::Ok(std::move(resp.body));
    }

    return MegaResult<std::vector<uint8_t>>::Err("ERR_MEGA_MAX_RETRIES", "MEGA chunk download exceeded max retries", 0, 0, true);
}

} // namespace radium::mega
