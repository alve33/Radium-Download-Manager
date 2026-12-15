// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Isolated TeraBox Auth, Cookies, Tokens & Signing
#pragma once

#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace radium::terabox {

class TeraBoxAuthSession {
public:
    explicit TeraBoxAuthSession(std::string initial_host = "www.terabox.com");

    void SetBaseHost(const std::string& host);
    std::string GetBaseHost() const;
    std::string GetBaseUrl() const;

    void SetUserAgent(const std::string& ua);
    std::string GetUserAgent() const;

    // Accepts either a raw ndus token or a full "k1=v1; k2=v2" cookie string.
    void SetNdusOrCookieHeader(const std::string& ndus_or_cookie);
    void SetCookie(const std::string& name, const std::string& value);
    void MergeSetCookies(const std::vector<std::string>& set_cookie_headers);
    void EnsureBrowserId();
    std::string BuildCookieHeader() const;

    void SetJsToken(const std::string& token);
    std::string GetJsToken() const;

    void SetBdsToken(const std::string& token);
    std::string GetBdsToken() const;

    // Extract jsToken / bdstoken from HTML returned by GET / or GET /main.
    bool ExtractTokensFromHtml(const std::string& html);

    // RC4 + Base64 download signature: sign(sign3, sign1) from terabox-api / rclone-extra.
    static std::string ComputeDownloadSign(const std::string& sign3, const std::string& sign1);

    // Base64 helpers
    static std::string Base64Encode(const std::vector<uint8_t>& data);

private:
    mutable std::mutex m_mutex;
    std::string m_base_host;
    std::string m_user_agent{"terabox;1.42.2.150;PC;PC-Windows;10.0.22631;WindowsTeraBox"};
    std::map<std::string, std::string> m_cookies;
    std::string m_js_token;
    std::string m_bds_token;
};

} // namespace radium::terabox
