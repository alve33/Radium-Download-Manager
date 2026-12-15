// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Isolated TeraBox API Client & WinHTTP Transport
#include "terabox/terabox_api.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <sstream>
#include <thread>

#ifdef _WIN32
#include <windows.h>
#include <winhttp.h>
#endif

namespace radium::terabox {

namespace {

std::string ToLowerStr(std::string s) {
    for (char& c : s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

std::string TrimHeader(const std::string& s) {
    size_t start = 0;
    while (start < s.size() && (s[start] == ' ' || s[start] == '\t' || s[start] == '\r' || s[start] == '\n')) ++start;
    size_t end = s.size();
    while (end > start && (s[end - 1] == ' ' || s[end - 1] == '\t' || s[end - 1] == '\r' || s[end - 1] == '\n')) --end;
    return s.substr(start, end - start);
}

#ifdef _WIN32
std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return {};
    int needed = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (needed <= 0) return {};
    std::wstring out(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), needed);
    return out;
}

std::string WideToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    int needed = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    if (needed <= 0) return {};
    std::string out(static_cast<size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), out.data(), needed, nullptr, nullptr);
    return out;
}

struct ScopedWinHttpHandle {
    HINTERNET h{nullptr};
    ScopedWinHttpHandle() = default;
    explicit ScopedWinHttpHandle(HINTERNET handle) : h(handle) {}
    ~ScopedWinHttpHandle() {
        if (h) WinHttpCloseHandle(h);
    }
    ScopedWinHttpHandle(const ScopedWinHttpHandle&) = delete;
    ScopedWinHttpHandle& operator=(const ScopedWinHttpHandle&) = delete;
    ScopedWinHttpHandle(ScopedWinHttpHandle&& other) noexcept : h(other.h) { other.h = nullptr; }
    ScopedWinHttpHandle& operator=(ScopedWinHttpHandle&& other) noexcept {
        if (this != &other) {
            if (h) WinHttpCloseHandle(h);
            h = other.h;
            other.h = nullptr;
        }
        return *this;
    }
    explicit operator bool() const { return h != nullptr; }
};

std::string QueryHeaderString(HINTERNET hRequest, DWORD info_level) {
    DWORD size_bytes = 0;
    WinHttpQueryHeaders(hRequest, info_level, WINHTTP_HEADER_NAME_BY_INDEX, nullptr, &size_bytes, WINHTTP_NO_HEADER_INDEX);
    if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || size_bytes == 0) return "";
    std::wstring buf(size_bytes / sizeof(wchar_t), L'\0');
    if (!WinHttpQueryHeaders(hRequest, info_level, WINHTTP_HEADER_NAME_BY_INDEX, buf.data(), &size_bytes, WINHTTP_NO_HEADER_INDEX)) {
        return "";
    }
    if (!buf.empty() && buf.back() == L'\0') buf.pop_back();
    return WideToUtf8(buf);
}

void ParseResponseHeaders(HINTERNET hRequest, TeraBoxHttpResponse& out) {
    std::string raw = QueryHeaderString(hRequest, WINHTTP_QUERY_RAW_HEADERS_CRLF);
    std::istringstream iss(raw);
    std::string line;
    while (std::getline(iss, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        size_t colon = line.find(':');
        if (colon == std::string::npos) continue;
        std::string name = ToLowerStr(TrimHeader(line.substr(0, colon)));
        std::string val = TrimHeader(line.substr(colon + 1));
        if (name == "set-cookie") {
            out.set_cookies.push_back(val);
        } else if (!name.empty()) {
            out.headers[name] = val;
        }
    }
}
#endif

std::string ResolveRedirectUrl(const std::string& current_url, const std::string& location) {
    if (location.empty()) return "";
    if (location.rfind("http://", 0) == 0 || location.rfind("https://", 0) == 0) {
        return location;
    }
    size_t scheme_end = current_url.find("://");
    if (scheme_end == std::string::npos) return location;
    size_t path_start = current_url.find('/', scheme_end + 3);
    std::string origin = (path_start == std::string::npos) ? current_url : current_url.substr(0, path_start);
    if (location.rfind("//", 0) == 0) {
        return current_url.substr(0, scheme_end + 1) + location;
    }
    if (location[0] == '/') {
        return origin + location;
    }
    return origin + "/" + location;
}

void SleepCancelable(uint32_t ms, const std::atomic<bool>& cancel_flag) {
    uint32_t elapsed = 0;
    while (elapsed < ms && !cancel_flag.load()) {
        uint32_t step = std::min<uint32_t>(50, ms - elapsed);
        std::this_thread::sleep_for(std::chrono::milliseconds(step));
        elapsed += step;
    }
}

} // namespace

WinHttpTeraBoxTransport::WinHttpTeraBoxTransport() {
#ifdef _WIN32
    HINTERNET hSession = WinHttpOpen(
        L"terabox;1.42.2.150;PC;PC-Windows;10.0.22631;WindowsTeraBox",
        WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        WINHTTP_NO_PROXY_NAME,
        WINHTTP_NO_PROXY_BYPASS,
        0);
    if (hSession) {
        DWORD max_conns = 8;
        WinHttpSetOption(hSession, WINHTTP_OPTION_MAX_CONNS_PER_SERVER, &max_conns, sizeof(max_conns));
        DWORD protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2 | WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3;
        WinHttpSetOption(hSession, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof(protocols));
        WinHttpSetTimeouts(hSession, 15000, 15000, 30000, 60000);
        m_session = hSession;
    }
#endif
}

WinHttpTeraBoxTransport::~WinHttpTeraBoxTransport() {
#ifdef _WIN32
    if (m_session) {
        WinHttpCloseHandle(static_cast<HINTERNET>(m_session));
        m_session = nullptr;
    }
#endif
}

TeraBoxResult<TeraBoxHttpResponse> WinHttpTeraBoxTransport::Request(
    const std::string& method,
    const std::string& url,
    const std::string& body,
    const std::map<std::string, std::string>& headers,
    bool follow_redirects,
    const std::atomic<bool>& cancel_flag,
    const std::atomic<bool>* pause_flag) {
#ifndef _WIN32
    (void)method; (void)url; (void)body; (void)headers; (void)follow_redirects; (void)cancel_flag; (void)pause_flag;
    return TeraBoxResult<TeraBoxHttpResponse>::Err("ERR_TERABOX_UNSUPPORTED_OS", "WinHTTP transport requires Windows");
#else
    if (!m_session) {
        return TeraBoxResult<TeraBoxHttpResponse>::Err("ERR_TERABOX_HTTP_INIT", "WinHttpOpen failed", 0, 0, true);
    }

    std::string current_url = url;
    std::string current_method = method;
    std::string current_body = body;

    for (int redirect_hop = 0; redirect_hop < 8; ++redirect_hop) {
        if (cancel_flag.load()) {
            return TeraBoxResult<TeraBoxHttpResponse>::Err("ERR_TERABOX_CANCELED", "Canceled");
        }
        if (pause_flag && pause_flag->load()) {
            return TeraBoxResult<TeraBoxHttpResponse>::Err("ERR_TERABOX_PAUSED", "Paused");
        }

        std::wstring wurl = Utf8ToWide(current_url);
        URL_COMPONENTS uc{};
        uc.dwStructSize = sizeof(uc);
        wchar_t host_buf[256]{};
        wchar_t path_buf[4096]{};
        uc.lpszHostName = host_buf;
        uc.dwHostNameLength = static_cast<DWORD>(std::size(host_buf));
        uc.lpszUrlPath = path_buf;
        uc.dwUrlPathLength = static_cast<DWORD>(std::size(path_buf));
        if (!WinHttpCrackUrl(wurl.c_str(), 0, 0, &uc)) {
            return TeraBoxResult<TeraBoxHttpResponse>::Err("ERR_TERABOX_INVALID_URL", "WinHttpCrackUrl failed: " + current_url);
        }

        ScopedWinHttpHandle hConnect(WinHttpConnect(
            static_cast<HINTERNET>(m_session),
            std::wstring(uc.lpszHostName, uc.dwHostNameLength).c_str(),
            uc.nPort,
            0));
        if (!hConnect) {
            return TeraBoxResult<TeraBoxHttpResponse>::Err("ERR_TERABOX_NETWORK", "WinHttpConnect failed", 0, 0, true);
        }

        DWORD flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
        std::wstring wmethod = Utf8ToWide(current_method);
        std::wstring wpath(uc.lpszUrlPath, uc.dwUrlPathLength);
        if (wpath.empty()) wpath = L"/";

        ScopedWinHttpHandle hRequest(WinHttpOpenRequest(
            hConnect.h,
            wmethod.c_str(),
            wpath.c_str(),
            nullptr,
            WINHTTP_NO_REFERER,
            WINHTTP_DEFAULT_ACCEPT_TYPES,
            flags));
        if (!hRequest) {
            return TeraBoxResult<TeraBoxHttpResponse>::Err("ERR_TERABOX_NETWORK", "WinHttpOpenRequest failed", 0, 0, true);
        }

        DWORD redirect_policy = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
        WinHttpSetOption(hRequest.h, WINHTTP_OPTION_REDIRECT_POLICY, &redirect_policy, sizeof(redirect_policy));

        std::string hdr_block;
        for (const auto& [k, v] : headers) {
            if (!k.empty() && !v.empty()) {
                hdr_block += k + ": " + v + "\r\n";
            }
        }
        std::wstring whdr = Utf8ToWide(hdr_block);
        const wchar_t* hdr_ptr = whdr.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : whdr.c_str();
        DWORD hdr_len = whdr.empty() ? 0 : static_cast<DWORD>(whdr.size());

        LPVOID opt_body = current_body.empty() ? WINHTTP_NO_REQUEST_DATA : const_cast<char*>(current_body.data());
        DWORD body_len = static_cast<DWORD>(current_body.size());

        if (!WinHttpSendRequest(hRequest.h, hdr_ptr, hdr_len, opt_body, body_len, body_len, 0) ||
            !WinHttpReceiveResponse(hRequest.h, nullptr)) {
            DWORD err = GetLastError();
            return TeraBoxResult<TeraBoxHttpResponse>::Err(
                "ERR_TERABOX_NETWORK",
                "WinHTTP request failed (Win32=" + std::to_string(err) + ")",
                0, 0, true);
        }

        DWORD status_code = 0;
        DWORD status_size = sizeof(status_code);
        WinHttpQueryHeaders(
            hRequest.h,
            WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
            WINHTTP_HEADER_NAME_BY_INDEX,
            &status_code,
            &status_size,
            WINHTTP_NO_HEADER_INDEX);

        TeraBoxHttpResponse resp;
        resp.status_code = static_cast<int>(status_code);
        resp.final_url = current_url;
        ParseResponseHeaders(hRequest.h, resp);

        if (follow_redirects &&
            (resp.status_code == 301 || resp.status_code == 302 || resp.status_code == 303 ||
             resp.status_code == 307 || resp.status_code == 308)) {
            auto loc_it = resp.headers.find("location");
            if (loc_it != resp.headers.end() && !loc_it->second.empty()) {
                current_url = ResolveRedirectUrl(current_url, loc_it->second);
                if (resp.status_code == 303 || ((resp.status_code == 301 || resp.status_code == 302) && current_method == "POST")) {
                    current_method = "GET";
                    current_body.clear();
                }
                continue;
            }
        }

        DWORD avail = 0;
        while (WinHttpQueryDataAvailable(hRequest.h, &avail) && avail > 0) {
            if (cancel_flag.load()) {
                return TeraBoxResult<TeraBoxHttpResponse>::Err("ERR_TERABOX_CANCELED", "Canceled");
            }
            if (pause_flag && pause_flag->load()) {
                return TeraBoxResult<TeraBoxHttpResponse>::Err("ERR_TERABOX_PAUSED", "Paused");
            }
            size_t old_size = resp.body.size();
            resp.body.resize(old_size + avail);
            DWORD read_bytes = 0;
            if (!WinHttpReadData(hRequest.h, resp.body.data() + old_size, avail, &read_bytes)) {
                return TeraBoxResult<TeraBoxHttpResponse>::Err("ERR_TERABOX_NETWORK", "WinHttpReadData failed", 0, resp.status_code, true);
            }
            resp.body.resize(old_size + read_bytes);
        }

        return TeraBoxResult<TeraBoxHttpResponse>::Ok(std::move(resp));
    }

    return TeraBoxResult<TeraBoxHttpResponse>::Err("ERR_TERABOX_TOO_MANY_REDIRECTS", "Exceeded maximum HTTP redirects");
#endif
}

TeraBoxResult<TeraBoxHttpResponse> WinHttpTeraBoxTransport::DownloadRange(
    const std::string& url,
    uint64_t start_byte,
    std::optional<uint64_t> end_byte_inclusive,
    const std::map<std::string, std::string>& headers,
    const std::atomic<bool>& cancel_flag,
    const std::atomic<bool>& pause_flag,
    const std::function<bool(const uint8_t*, size_t)>& on_chunk) {
#ifndef _WIN32
    (void)url; (void)start_byte; (void)end_byte_inclusive; (void)headers;
    (void)cancel_flag; (void)pause_flag; (void)on_chunk;
    return TeraBoxResult<TeraBoxHttpResponse>::Err("ERR_TERABOX_UNSUPPORTED_OS", "WinHTTP transport requires Windows");
#else
    if (!m_session) {
        return TeraBoxResult<TeraBoxHttpResponse>::Err("ERR_TERABOX_HTTP_INIT", "WinHttpOpen failed", 0, 0, true);
    }

    std::string current_url = url;
    for (int redirect_hop = 0; redirect_hop < 10; ++redirect_hop) {
        if (cancel_flag.load()) return TeraBoxResult<TeraBoxHttpResponse>::Err("ERR_TERABOX_CANCELED", "Canceled");
        if (pause_flag.load()) return TeraBoxResult<TeraBoxHttpResponse>::Err("ERR_TERABOX_PAUSED", "Paused");

        std::wstring wurl = Utf8ToWide(current_url);
        URL_COMPONENTS uc{};
        uc.dwStructSize = sizeof(uc);
        wchar_t host_buf[256]{};
        wchar_t path_buf[4096]{};
        uc.lpszHostName = host_buf;
        uc.dwHostNameLength = static_cast<DWORD>(std::size(host_buf));
        uc.lpszUrlPath = path_buf;
        uc.dwUrlPathLength = static_cast<DWORD>(std::size(path_buf));
        if (!WinHttpCrackUrl(wurl.c_str(), 0, 0, &uc)) {
            return TeraBoxResult<TeraBoxHttpResponse>::Err("ERR_TERABOX_INVALID_URL", "Invalid download URL: " + current_url);
        }

        ScopedWinHttpHandle hConnect(WinHttpConnect(
            static_cast<HINTERNET>(m_session),
            std::wstring(uc.lpszHostName, uc.dwHostNameLength).c_str(),
            uc.nPort,
            0));
        if (!hConnect) {
            return TeraBoxResult<TeraBoxHttpResponse>::Err("ERR_TERABOX_NETWORK", "WinHttpConnect failed", 0, 0, true);
        }

        DWORD flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
        std::wstring wpath(uc.lpszUrlPath, uc.dwUrlPathLength);
        if (wpath.empty()) wpath = L"/";

        ScopedWinHttpHandle hRequest(WinHttpOpenRequest(
            hConnect.h,
            L"GET",
            wpath.c_str(),
            nullptr,
            WINHTTP_NO_REFERER,
            WINHTTP_DEFAULT_ACCEPT_TYPES,
            flags));
        if (!hRequest) {
            return TeraBoxResult<TeraBoxHttpResponse>::Err("ERR_TERABOX_NETWORK", "WinHttpOpenRequest failed", 0, 0, true);
        }

        DWORD redirect_policy = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
        WinHttpSetOption(hRequest.h, WINHTTP_OPTION_REDIRECT_POLICY, &redirect_policy, sizeof(redirect_policy));

        std::map<std::string, std::string> req_headers = headers;
        if (start_byte > 0 || end_byte_inclusive.has_value()) {
            std::string range_val = "bytes=" + std::to_string(start_byte) + "-";
            if (end_byte_inclusive.has_value()) {
                range_val += std::to_string(*end_byte_inclusive);
            }
            req_headers["Range"] = range_val;
        }

        std::string hdr_block;
        for (const auto& [k, v] : req_headers) {
            if (!k.empty() && !v.empty()) {
                hdr_block += k + ": " + v + "\r\n";
            }
        }
        std::wstring whdr = Utf8ToWide(hdr_block);
        const wchar_t* hdr_ptr = whdr.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : whdr.c_str();
        DWORD hdr_len = whdr.empty() ? 0 : static_cast<DWORD>(whdr.size());

        if (!WinHttpSendRequest(hRequest.h, hdr_ptr, hdr_len, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
            !WinHttpReceiveResponse(hRequest.h, nullptr)) {
            DWORD err = GetLastError();
            return TeraBoxResult<TeraBoxHttpResponse>::Err(
                "ERR_TERABOX_NETWORK",
                "WinHTTP download failed (Win32=" + std::to_string(err) + ")",
                0, 0, true);
        }

        DWORD status_code = 0;
        DWORD status_size = sizeof(status_code);
        WinHttpQueryHeaders(
            hRequest.h,
            WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
            WINHTTP_HEADER_NAME_BY_INDEX,
            &status_code,
            &status_size,
            WINHTTP_NO_HEADER_INDEX);

        TeraBoxHttpResponse resp;
        resp.status_code = static_cast<int>(status_code);
        resp.final_url = current_url;
        ParseResponseHeaders(hRequest.h, resp);

        if (resp.status_code == 301 || resp.status_code == 302 || resp.status_code == 303 ||
            resp.status_code == 307 || resp.status_code == 308) {
            auto loc_it = resp.headers.find("location");
            if (loc_it != resp.headers.end() && !loc_it->second.empty()) {
                current_url = ResolveRedirectUrl(current_url, loc_it->second);
                continue;
            }
        }

        if (resp.status_code >= 400) {
            bool retryable = (resp.status_code == 429 || resp.status_code >= 500);
            return TeraBoxResult<TeraBoxHttpResponse>::Err(
                resp.status_code == 403 || resp.status_code == 410 ? "ERR_TERABOX_LINK_EXPIRED" : "ERR_TERABOX_HTTP_ERROR",
                "TeraBox CDN returned HTTP " + std::to_string(resp.status_code),
                0,
                resp.status_code,
                retryable);
        }

        std::vector<uint8_t> buf(65536);
        while (true) {
            if (cancel_flag.load()) {
                return TeraBoxResult<TeraBoxHttpResponse>::Err("ERR_TERABOX_CANCELED", "Canceled");
            }
            if (pause_flag.load()) {
                return TeraBoxResult<TeraBoxHttpResponse>::Err("ERR_TERABOX_PAUSED", "Paused");
            }

            DWORD avail = 0;
            if (!WinHttpQueryDataAvailable(hRequest.h, &avail)) {
                return TeraBoxResult<TeraBoxHttpResponse>::Err("ERR_TERABOX_NETWORK", "WinHttpQueryDataAvailable failed", 0, resp.status_code, true);
            }
            if (avail == 0) break;

            DWORD to_read = std::min<DWORD>(avail, static_cast<DWORD>(buf.size()));
            DWORD read_bytes = 0;
            if (!WinHttpReadData(hRequest.h, buf.data(), to_read, &read_bytes)) {
                return TeraBoxResult<TeraBoxHttpResponse>::Err("ERR_TERABOX_NETWORK", "WinHttpReadData failed", 0, resp.status_code, true);
            }
            if (read_bytes == 0) break;

            if (on_chunk && !on_chunk(buf.data(), read_bytes)) {
                if (cancel_flag.load()) return TeraBoxResult<TeraBoxHttpResponse>::Err("ERR_TERABOX_CANCELED", "Canceled");
                if (pause_flag.load()) return TeraBoxResult<TeraBoxHttpResponse>::Err("ERR_TERABOX_PAUSED", "Paused");
                return TeraBoxResult<TeraBoxHttpResponse>::Err("ERR_TERABOX_DISK_WRITE", "Failed writing downloaded chunk to disk");
            }
        }

        return TeraBoxResult<TeraBoxHttpResponse>::Ok(std::move(resp));
    }

    return TeraBoxResult<TeraBoxHttpResponse>::Err("ERR_TERABOX_TOO_MANY_REDIRECTS", "Exceeded maximum CDN redirects");
#endif
}

TeraBoxApiClient::TeraBoxApiClient(
    std::shared_ptr<ITeraBoxHttpTransport> transport,
    std::shared_ptr<TeraBoxAuthSession> auth,
    uint32_t max_retries,
    uint32_t retry_base_delay_ms)
    : m_transport(transport ? std::move(transport) : std::make_shared<WinHttpTeraBoxTransport>()),
      m_auth(auth ? std::move(auth) : std::make_shared<TeraBoxAuthSession>()),
      m_max_retries(max_retries),
      m_retry_base_delay_ms(retry_base_delay_ms) {
    m_auth->EnsureBrowserId();
}

std::string TeraBoxApiClient::UrlEncode(const std::string& value) {
    static const char kHex[] = "0123456789ABCDEF";
    std::string out;
    out.reserve(value.size() * 2);
    for (unsigned char c : value) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            out.push_back(static_cast<char>(c));
        } else {
            out.push_back('%');
            out.push_back(kHex[(c >> 4) & 0x0F]);
            out.push_back(kHex[c & 0x0F]);
        }
    }
    return out;
}

std::string TeraBoxApiClient::RewriteShareDlink(const std::string& dlink) {
    if (dlink.empty()) return "";
    // Remove volatile tracking parameters if present, as done in terabox-node/app/app-getdl-share.js
    std::string out = dlink;
    auto strip_param = [&](const std::string& key) {
        std::string needle = "&" + key + "=";
        size_t pos = out.find(needle);
        if (pos != std::string::npos) {
            size_t next_amp = out.find('&', pos + 1);
            if (next_amp == std::string::npos) {
                out.erase(pos);
            } else {
                out.erase(pos, next_amp - pos);
            }
        }
    };
    strip_param("chkv");
    strip_param("chkbd");
    strip_param("chkpc");
    strip_param("dp-logid");
    strip_param("dp-callid");
    strip_param("r");
    strip_param("sh");
    if (out.find("origin=dlna") == std::string::npos) {
        out += (out.find('?') == std::string::npos) ? "?origin=dlna" : "&origin=dlna";
    }
    return out;
}

std::string TeraBoxApiClient::ExtractHostFromUrl(const std::string& url) {
    size_t scheme = url.find("://");
    if (scheme == std::string::npos) return "";
    size_t start = scheme + 3;
    size_t end = url.find_first_of("/?#:", start);
    return ToLowerStr(url.substr(start, end == std::string::npos ? std::string::npos : end - start));
}

std::string TeraBoxApiClient::BuildAppQueryParams(bool include_js_token) const {
    std::string q = "app_id=250528&web=1&channel=dubox&clienttype=0";
    if (include_js_token) {
        std::string jt = m_auth->GetJsToken();
        if (!jt.empty()) {
            q += "&jsToken=" + UrlEncode(jt);
        }
    }
    return q;
}

std::map<std::string, std::string> TeraBoxApiClient::BuildApiHeaders(bool is_form_post) const {
    std::map<std::string, std::string> h;
    h["User-Agent"] = m_auth->GetUserAgent();
    h["Accept"] = "application/json, text/plain, */*";
    h["X-Requested-With"] = "XMLHttpRequest";
    h["Referer"] = m_auth->GetBaseUrl() + "/";
    std::string cookie = m_auth->BuildCookieHeader();
    if (!cookie.empty()) {
        h["Cookie"] = cookie;
    }
    if (is_form_post) {
        h["Content-Type"] = "application/x-www-form-urlencoded";
    }
    return h;
}

std::string TeraBoxApiClient::MapApiErrorCode(
    int api_errno,
    std::string& out_code,
    bool& out_retryable,
    bool& out_user_action) {
    out_retryable = false;
    out_user_action = false;
    switch (api_errno) {
        case -1:
            out_code = "ERR_TERABOX_UNAUTHORIZED";
            out_user_action = true;
            return "TeraBox authentication required or session expired";
        case -3:
        case -7:
        case -8:
        case -9:
            out_code = "ERR_TERABOX_NOT_FOUND";
            return "Shared file or directory not found on TeraBox (errno " + std::to_string(api_errno) + ")";
        case -6:
            out_code = "ERR_TERABOX_SESSION_EXPIRED";
            out_retryable = true;
            out_user_action = true;
            return "TeraBox session/region mismatch (errno -6)";
        case -12:
        case 103:
        case 105:
            out_code = "ERR_TERABOX_SHARE_UNAVAILABLE";
            return "TeraBox share link is invalid, expired, or removed (errno " + std::to_string(api_errno) + ")";
        case -62:
        case -105:
        case 117:
            out_code = "ERR_TERABOX_WRONG_PASSWORD";
            out_user_action = true;
            return "Incorrect or missing TeraBox share extraction password";
        case 4000020:
        case 4000023:
        case 450016:
            out_code = "ERR_TERABOX_JSTOKEN_EXPIRED";
            out_retryable = true;
            return "TeraBox jsToken expired";
        case 31066:
        case 9019:
        case 429:
            out_code = "ERR_TERABOX_RATE_LIMITED";
            out_retryable = true;
            return "TeraBox rate limit or server busy (errno " + std::to_string(api_errno) + ")";
        default:
            out_code = "ERR_TERABOX_API_ERROR";
            return "TeraBox API error (errno " + std::to_string(api_errno) + ")";
    }
}

TeraBoxResult<void> TeraBoxApiClient::RefreshJsToken(const std::atomic<bool>& cancel_flag) {
    std::map<std::string, std::string> headers;
    headers["User-Agent"] = m_auth->GetUserAgent();
    headers["Accept"] = "text/html,application/xhtml+xml,application/xml;q=0.9,*/*;q=0.8";
    std::string cookie = m_auth->BuildCookieHeader();
    if (!cookie.empty()) headers["Cookie"] = cookie;

    std::string url = m_auth->GetBaseUrl() + "/main";
    auto res = m_transport->Request("GET", url, "", headers, true, cancel_flag);
    if (!res.ok()) {
        return TeraBoxResult<void>::Err(res.error->code, res.error->message, 0, res.error->http_status, res.error->retryable);
    }

    m_auth->MergeSetCookies(res.value->set_cookies);
    if (!res.value->final_url.empty()) {
        std::string new_host = ExtractHostFromUrl(res.value->final_url);
        if (!new_host.empty()) m_auth->SetBaseHost(new_host);
    }

    std::string html = res.value->BodyAsString();
    m_auth->ExtractTokensFromHtml(html);

    if (m_auth->GetJsToken().empty()) {
        // Fallback to root "/" if /main did not contain jsToken
        auto root_res = m_transport->Request("GET", m_auth->GetBaseUrl() + "/", "", headers, true, cancel_flag);
        if (root_res.ok()) {
            m_auth->MergeSetCookies(root_res.value->set_cookies);
            m_auth->ExtractTokensFromHtml(root_res.value->BodyAsString());
        }
    }

    return TeraBoxResult<void>::Ok();
}

TeraBoxResult<json::Value> TeraBoxApiClient::ExecuteApiJson(
    const std::string& method,
    const std::string& path_and_query,
    const std::string& form_body,
    bool include_js_token,
    const std::atomic<bool>& cancel_flag) {
    int js_refresh_count = 0; // Kept strictly outside retry loop to prevent infinite refresh loops
    int region_switch_count = 0;

    for (uint32_t attempt = 0; attempt <= m_max_retries; ++attempt) {
        if (cancel_flag.load()) {
            return TeraBoxResult<json::Value>::Err("ERR_TERABOX_CANCELED", "Canceled");
        }

        if (include_js_token && m_auth->GetJsToken().empty() && js_refresh_count == 0) {
            ++js_refresh_count;
            RefreshJsToken(cancel_flag);
        }

        std::string sep = (path_and_query.find('?') == std::string::npos) ? "?" : "&";
        std::string full_url = m_auth->GetBaseUrl() + path_and_query + sep + BuildAppQueryParams(include_js_token);

        auto headers = BuildApiHeaders(method == "POST");
        auto http_res = m_transport->Request(method, full_url, form_body, headers, true, cancel_flag);
        if (!http_res.ok()) {
            if (http_res.error->retryable && attempt < m_max_retries) {
                SleepCancelable(m_retry_base_delay_ms * (1u << std::min<uint32_t>(attempt, 4u)), cancel_flag);
                continue;
            }
            return TeraBoxResult<json::Value>::Err(
                http_res.error->code, http_res.error->message, 0, http_res.error->http_status, http_res.error->retryable);
        }

        m_auth->MergeSetCookies(http_res.value->set_cookies);

        // Check regional domain prefix header (terabox-api: region-domain-prefix, rclone-extra: url-domain-prefix)
        auto check_prefix_header = [&](const std::string& hdr_name) -> bool {
            auto it = http_res.value->headers.find(hdr_name);
            if (it != http_res.value->headers.end() && !it->second.empty() && region_switch_count < 2) {
                std::string prefix = it->second;
                std::string cur_host = m_auth->GetBaseHost();
                size_t dot = cur_host.find('.');
                std::string base_domain = (dot != std::string::npos) ? cur_host.substr(dot + 1) : cur_host;
                m_auth->SetBaseHost(prefix + "." + base_domain);
                ++region_switch_count;
                return true;
            }
            return false;
        };

        if (http_res.value->status_code == 429 || http_res.value->status_code >= 500) {
            if (attempt < m_max_retries) {
                SleepCancelable(m_retry_base_delay_ms * (1u << std::min<uint32_t>(attempt, 4u)), cancel_flag);
                continue;
            }
            return TeraBoxResult<json::Value>::Err(
                "ERR_TERABOX_HTTP_ERROR",
                "TeraBox API returned HTTP " + std::to_string(http_res.value->status_code),
                0,
                http_res.value->status_code,
                true);
        }

        json::Value parsed;
        try {
            parsed = json::Parse(http_res.value->BodyAsString());
        } catch (const std::exception& ex) {
            return TeraBoxResult<json::Value>::Err(
                "ERR_TERABOX_INVALID_JSON",
                std::string("Failed to parse TeraBox API JSON: ") + ex.what(),
                0,
                http_res.value->status_code,
                false);
        }

        if (!parsed.is_object()) {
            return TeraBoxResult<json::Value>::Err(
                "ERR_TERABOX_INVALID_JSON",
                "TeraBox API response is not a JSON object",
                0,
                http_res.value->status_code);
        }

        int api_errno = static_cast<int>(parsed["errno"].as_int64(0));
        if (api_errno == 0) {
            return TeraBoxResult<json::Value>::Ok(std::move(parsed));
        }

        // Handle jsToken refresh
        if ((api_errno == 4000020 || api_errno == 4000023 || api_errno == 450016) && js_refresh_count < 2) {
            ++js_refresh_count;
            RefreshJsToken(cancel_flag);
            continue;
        }

        // Handle regional domain redirect on errno == -6
        if (api_errno == -6 && (check_prefix_header("url-domain-prefix") || check_prefix_header("region-domain-prefix"))) {
            continue;
        }

        std::string err_code;
        bool retryable = false;
        bool user_action = false;
        std::string msg = MapApiErrorCode(api_errno, err_code, retryable, user_action);
        if (parsed.contains("errmsg") && parsed["errmsg"].is_string() && !parsed["errmsg"].as_string().empty()) {
            msg += " (" + parsed["errmsg"].as_string() + ")";
        }

        if (retryable && attempt < m_max_retries && api_errno != -6) {
            SleepCancelable(m_retry_base_delay_ms * (1u << std::min<uint32_t>(attempt, 4u)), cancel_flag);
            continue;
        }

        return TeraBoxResult<json::Value>::Err(err_code, msg, api_errno, http_res.value->status_code, retryable, user_action);
    }

    return TeraBoxResult<json::Value>::Err("ERR_TERABOX_RETRY_EXHAUSTED", "TeraBox API request failed after retries", 0, 0, true);
}

TeraBoxResult<json::Value> TeraBoxApiClient::GetShortUrlInfo(
    const std::string& shorturl_param,
    const std::atomic<bool>& cancel_flag) {
    m_auth->EnsureBrowserId();
    std::string path = "/api/shorturlinfo?shorturl=" + UrlEncode(shorturl_param) + "&root=1";
    return ExecuteApiJson("GET", path, "", false, cancel_flag);
}

TeraBoxResult<void> TeraBoxApiClient::VerifySharePassword(
    const std::string& surl,
    const std::string& password,
    const std::atomic<bool>& cancel_flag) {
    if (password.empty()) {
        return TeraBoxResult<void>::Err(
            "ERR_TERABOX_PASSWORD_REQUIRED",
            "This TeraBox share link is password-protected",
            -105, 0, false, true);
    }
    std::string path = "/share/verify?surl=" + UrlEncode(surl);
    std::string body = "pwd=" + UrlEncode(password) + "&vcode=&vcode_str=";
    auto res = ExecuteApiJson("POST", path, body, true, cancel_flag);
    if (!res.ok()) {
        return TeraBoxResult<void>::Err(
            res.error->code, res.error->message, res.error->api_errno,
            res.error->http_status, res.error->retryable, res.error->user_action_resumable);
    }
    if (res.value->contains("randsk") && (*res.value)["randsk"].is_string()) {
        m_auth->SetCookie("BDCLND", (*res.value)["randsk"].as_string());
    }
    return TeraBoxResult<void>::Ok();
}

TeraBoxResult<json::Value> TeraBoxApiClient::ListShareDirectory(
    const std::string& surl,
    const std::string& remote_dir,
    int page,
    int num,
    const std::atomic<bool>& cancel_flag) {
    m_auth->EnsureBrowserId();
    std::string path = "/share/list?shorturl=" + UrlEncode(surl) +
                       "&by=name&order=asc&num=" + std::to_string(num) +
                       "&page=" + std::to_string(page);
    if (remote_dir.empty() || remote_dir == "/") {
        path += "&root=1";
    } else {
        path += "&dir=" + UrlEncode(remote_dir);
    }
    return ExecuteApiJson("GET", path, "", true, cancel_flag);
}

TeraBoxResult<json::Value> TeraBoxApiClient::GetFileMetas(
    const std::vector<std::string>& remote_paths,
    const std::atomic<bool>& cancel_flag) {
    json::Array arr;
    for (const auto& p : remote_paths) {
        arr.push_back(json::Value(p));
    }
    std::string body = "dlink=1&origin=dlna&target=" + UrlEncode(json::Value(std::move(arr)).dump());
    return ExecuteApiJson("POST", "/api/filemetas", body, true, cancel_flag);
}

TeraBoxResult<std::string> TeraBoxApiClient::GetSignedDownloadLink(
    uint64_t fs_id,
    const std::atomic<bool>& cancel_flag) {
    auto home_res = ExecuteApiJson("GET", "/api/home/info", "", true, cancel_flag);
    if (!home_res.ok()) {
        return TeraBoxResult<std::string>::Err(
            home_res.error->code, home_res.error->message, home_res.error->api_errno, home_res.error->http_status);
    }
    const auto& data = (*home_res.value)["data"];
    std::string sign1 = data["sign1"].as_string();
    std::string sign3 = data["sign3"].as_string();
    int64_t ts = data["timestamp"].as_int64();
    if (sign1.empty() || sign3.empty()) {
        return TeraBoxResult<std::string>::Err("ERR_TERABOX_SIGN_FAILED", "Missing sign1/sign3 from /api/home/info");
    }

    std::string sign = TeraBoxAuthSession::ComputeDownloadSign(sign3, sign1);
    std::string fidlist = "[" + std::to_string(fs_id) + "]";
    std::string body = "fidlist=" + UrlEncode(fidlist) +
                       "&type=dlink&vip=2&sign=" + UrlEncode(sign) +
                       "&timestamp=" + std::to_string(ts) + "&need_speed=1";

    auto dl_res = ExecuteApiJson("POST", "/api/download", body, true, cancel_flag);
    if (!dl_res.ok()) {
        return TeraBoxResult<std::string>::Err(
            dl_res.error->code, dl_res.error->message, dl_res.error->api_errno, dl_res.error->http_status);
    }

    const auto& dlink_arr = (*dl_res.value)["dlink"].as_array();
    if (!dlink_arr.empty() && dlink_arr[0].is_object()) {
        std::string url = dlink_arr[0]["dlink"].as_string();
        if (!url.empty()) return TeraBoxResult<std::string>::Ok(std::move(url));
    }
    return TeraBoxResult<std::string>::Err("ERR_TERABOX_NO_DLINK", "No dlink returned from /api/download");
}

} // namespace radium::terabox
