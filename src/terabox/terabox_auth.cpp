// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Isolated TeraBox Auth, Cookies, Tokens & Signing
#include "terabox/terabox_auth.h"

#include <algorithm>
#include <cctype>
#include <random>

#ifdef _WIN32
#include <windows.h>
#include <bcrypt.h>
#endif

namespace radium::terabox {

namespace {

std::string TrimStr(const std::string& s) {
    size_t start = 0;
    while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start]))) ++start;
    size_t end = s.size();
    while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1]))) --end;
    return s.substr(start, end - start);
}

void FillRandomBytes(uint8_t* buf, size_t len) {
#ifdef _WIN32
    if (BCryptGenRandom(nullptr, buf, static_cast<ULONG>(len), BCRYPT_USE_SYSTEM_PREFERRED_RNG) == 0) {
        return;
    }
#endif
    std::random_device rd;
    for (size_t i = 0; i < len; ++i) {
        buf[i] = static_cast<uint8_t>(rd() & 0xFFu);
    }
}

std::string ExtractBetween(const std::string& src, const std::string& left, const std::string& right) {
    size_t pos = src.find(left);
    if (pos == std::string::npos) return "";
    pos += left.size();
    size_t end = src.find(right, pos);
    if (end == std::string::npos) return "";
    return src.substr(pos, end - pos);
}

} // namespace

TeraBoxAuthSession::TeraBoxAuthSession(std::string initial_host)
    : m_base_host(initial_host.empty() ? "www.terabox.com" : std::move(initial_host)) {
    m_cookies["lang"] = "en";
}

void TeraBoxAuthSession::SetBaseHost(const std::string& host) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!host.empty()) m_base_host = host;
}

std::string TeraBoxAuthSession::GetBaseHost() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_base_host;
}

std::string TeraBoxAuthSession::GetBaseUrl() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return "https://" + m_base_host;
}

void TeraBoxAuthSession::SetUserAgent(const std::string& ua) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!ua.empty()) m_user_agent = ua;
}

std::string TeraBoxAuthSession::GetUserAgent() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_user_agent;
}

void TeraBoxAuthSession::SetNdusOrCookieHeader(const std::string& ndus_or_cookie) {
    std::lock_guard<std::mutex> lock(m_mutex);
    std::string trimmed = TrimStr(ndus_or_cookie);
    if (trimmed.empty()) return;

    if (trimmed.find('=') == std::string::npos) {
        m_cookies["ndus"] = trimmed;
        return;
    }

    size_t pos = 0;
    while (pos < trimmed.size()) {
        size_t semi = trimmed.find(';', pos);
        std::string pair = (semi == std::string::npos) ? trimmed.substr(pos) : trimmed.substr(pos, semi - pos);
        size_t eq = pair.find('=');
        if (eq != std::string::npos) {
            std::string k = TrimStr(pair.substr(0, eq));
            std::string v = TrimStr(pair.substr(eq + 1));
            if (!k.empty()) m_cookies[k] = v;
        }
        if (semi == std::string::npos) break;
        pos = semi + 1;
    }
}

void TeraBoxAuthSession::SetCookie(const std::string& name, const std::string& value) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!name.empty()) m_cookies[name] = value;
}

void TeraBoxAuthSession::MergeSetCookies(const std::vector<std::string>& set_cookie_headers) {
    std::lock_guard<std::mutex> lock(m_mutex);
    for (const auto& sc : set_cookie_headers) {
        size_t semi = sc.find(';');
        std::string kv = (semi == std::string::npos) ? sc : sc.substr(0, semi);
        size_t eq = kv.find('=');
        if (eq == std::string::npos) continue;
        std::string name = TrimStr(kv.substr(0, eq));
        std::string val = TrimStr(kv.substr(eq + 1));
        if (!name.empty()) {
            m_cookies[name] = val;
        }
    }
}

void TeraBoxAuthSession::EnsureBrowserId() {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_cookies.count("browserid") && !m_cookies["browserid"].empty()) return;
    std::vector<uint8_t> raw(44);
    FillRandomBytes(raw.data(), raw.size());
    m_cookies["browserid"] = Base64Encode(raw);
}

std::string TeraBoxAuthSession::BuildCookieHeader() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    std::string out;
    bool first = true;
    for (const auto& [k, v] : m_cookies) {
        if (v.empty()) continue;
        if (!first) out += "; ";
        first = false;
        out += k + "=" + v;
    }
    return out;
}

void TeraBoxAuthSession::SetJsToken(const std::string& token) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_js_token = token;
}

std::string TeraBoxAuthSession::GetJsToken() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_js_token;
}

void TeraBoxAuthSession::SetBdsToken(const std::string& token) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_bds_token = token;
}

std::string TeraBoxAuthSession::GetBdsToken() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_bds_token;
}

bool TeraBoxAuthSession::ExtractTokensFromHtml(const std::string& html) {
    if (html.empty()) return false;
    bool found_any = false;

    // Pattern 1 (URL-encoded snippet used by terabox-api and rclone-extra)
    std::string js = ExtractBetween(
        html,
        "function%20fn%28a%29%7Bwindow.jsToken%20%3D%20a%7D%3Bfn%28%22",
        "%22%29");
    // Pattern 2 (partial URL-encoded snippet)
    if (js.empty()) {
        js = ExtractBetween(html, "window.jsToken%20%3D%20a%7D%3Bfn%28%22", "%22%29");
    }
    // Pattern 3 (plain JS snippet)
    if (js.empty()) {
        js = ExtractBetween(html, "window.jsToken = a};fn(\"", "\")");
    }
    if (js.empty()) {
        js = ExtractBetween(html, "window.jsToken=\"", "\"");
    }

    if (!js.empty()) {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_js_token = js;
        found_any = true;
    }

    std::string bds = ExtractBetween(html, "\"bdstoken\":\"", "\"");
    if (!bds.empty()) {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_bds_token = bds;
        found_any = true;
    }

    return found_any;
}

std::string TeraBoxAuthSession::Base64Encode(const std::vector<uint8_t>& data) {
    static const char kTable[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve(((data.size() + 2) / 3) * 4);
    for (size_t i = 0; i < data.size(); i += 3) {
        uint32_t b0 = data[i];
        uint32_t b1 = (i + 1 < data.size()) ? data[i + 1] : 0;
        uint32_t b2 = (i + 2 < data.size()) ? data[i + 2] : 0;
        uint32_t triple = (b0 << 16) | (b1 << 8) | b2;
        out.push_back(kTable[(triple >> 18) & 0x3F]);
        out.push_back(kTable[(triple >> 12) & 0x3F]);
        out.push_back((i + 1 < data.size()) ? kTable[(triple >> 6) & 0x3F] : '=');
        out.push_back((i + 2 < data.size()) ? kTable[triple & 0x3F] : '=');
    }
    return out;
}

std::string TeraBoxAuthSession::ComputeDownloadSign(const std::string& sign3, const std::string& sign1) {
    if (sign3.empty() || sign1.empty()) return "";

    uint8_t s[256];
    uint8_t k[256];
    for (int i = 0; i < 256; ++i) {
        s[i] = static_cast<uint8_t>(i);
        k[i] = static_cast<uint8_t>(sign3[static_cast<size_t>(i) % sign3.size()]);
    }

    int j = 0;
    for (int i = 0; i < 256; ++i) {
        j = (j + s[i] + k[i]) & 0xFF;
        std::swap(s[i], s[j]);
    }

    std::vector<uint8_t> out(sign1.size());
    int i = 0;
    j = 0;
    for (size_t q = 0; q < sign1.size(); ++q) {
        i = (i + 1) & 0xFF;
        j = (j + s[i]) & 0xFF;
        std::swap(s[i], s[j]);
        uint8_t p = s[(s[i] + s[j]) & 0xFF];
        out[q] = static_cast<uint8_t>(sign1[q]) ^ p;
    }

    return Base64Encode(out);
}

} // namespace radium::terabox
