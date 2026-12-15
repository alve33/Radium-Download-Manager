// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Isolated TeraBox URL Parser
#include "terabox/terabox_url_parser.h"

#include <algorithm>
#include <cctype>
#include <map>
#include <vector>

namespace radium::terabox {

namespace {

std::string ToLowerAscii(std::string s) {
    for (char& c : s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

std::string TrimWhitespace(const std::string& s) {
    size_t start = 0;
    while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start]))) ++start;
    size_t end = s.size();
    while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1]))) --end;
    return s.substr(start, end - start);
}

std::string UrlDecodeComponent(const std::string& in) {
    std::string out;
    out.reserve(in.size());
    for (size_t i = 0; i < in.size(); ++i) {
        if (in[i] == '%' && i + 2 < in.size()) {
            auto hex_val = [](char c) -> int {
                if (c >= '0' && c <= '9') return c - '0';
                if (c >= 'a' && c <= 'f') return c - 'a' + 10;
                if (c >= 'A' && c <= 'F') return c - 'A' + 10;
                return -1;
            };
            int hi = hex_val(in[i + 1]);
            int lo = hex_val(in[i + 2]);
            if (hi >= 0 && lo >= 0) {
                out.push_back(static_cast<char>((hi << 4) | lo));
                i += 2;
                continue;
            }
        } else if (in[i] == '+') {
            out.push_back(' ');
            continue;
        }
        out.push_back(in[i]);
    }
    return out;
}

std::map<std::string, std::string> ParseQueryString(const std::string& query) {
    std::map<std::string, std::string> params;
    size_t pos = 0;
    while (pos < query.size()) {
        size_t amp = query.find('&', pos);
        std::string pair = (amp == std::string::npos) ? query.substr(pos) : query.substr(pos, amp - pos);
        size_t eq = pair.find('=');
        if (eq != std::string::npos) {
            std::string k = ToLowerAscii(UrlDecodeComponent(pair.substr(0, eq)));
            std::string v = UrlDecodeComponent(pair.substr(eq + 1));
            if (!k.empty()) params[k] = v;
        }
        if (amp == std::string::npos) break;
        pos = amp + 1;
    }
    return params;
}

bool EndsWithDomain(const std::string& host, const std::string& base_domain) {
    if (host == base_domain) return true;
    if (host.size() > base_domain.size() + 1) {
        size_t offset = host.size() - base_domain.size();
        return host[offset - 1] == '.' && host.compare(offset, base_domain.size(), base_domain) == 0;
    }
    return false;
}

bool IsValidSurlToken(const std::string& token) {
    if (token.empty() || token.size() > 128) return false;
    for (unsigned char c : token) {
        if (!std::isalnum(c) && c != '_' && c != '-') return false;
    }
    return true;
}

struct SplitUrlParts {
    std::string scheme;
    std::string host;
    std::string path;
    std::string query;
    std::string fragment;
};

bool SplitHttpUrl(const std::string& raw, SplitUrlParts& out) {
    std::string s = TrimWhitespace(raw);
    if (s.empty()) return false;

    size_t scheme_end = s.find("://");
    if (scheme_end == std::string::npos) return false;
    out.scheme = ToLowerAscii(s.substr(0, scheme_end));
    if (out.scheme != "http" && out.scheme != "https") return false;

    size_t rest_start = scheme_end + 3;
    size_t path_start = s.find_first_of("/?#", rest_start);
    std::string authority = (path_start == std::string::npos)
        ? s.substr(rest_start)
        : s.substr(rest_start, path_start - rest_start);

    // Strip userinfo if present
    size_t at_pos = authority.rfind('@');
    if (at_pos != std::string::npos) authority = authority.substr(at_pos + 1);
    // Strip port if present
    size_t colon_pos = authority.rfind(':');
    if (colon_pos != std::string::npos) authority = authority.substr(0, colon_pos);
    out.host = ToLowerAscii(authority);
    if (out.host.empty()) return false;

    if (path_start == std::string::npos) {
        out.path = "/";
        return true;
    }

    size_t frag_pos = s.find('#', path_start);
    if (frag_pos != std::string::npos) {
        out.fragment = s.substr(frag_pos + 1);
    }
    std::string path_and_query = (frag_pos == std::string::npos)
        ? s.substr(path_start)
        : s.substr(path_start, frag_pos - path_start);

    size_t q_pos = path_and_query.find('?');
    if (q_pos == std::string::npos) {
        out.path = path_and_query.empty() ? "/" : path_and_query;
    } else {
        out.path = path_and_query.substr(0, q_pos);
        if (out.path.empty()) out.path = "/";
        out.query = path_and_query.substr(q_pos + 1);
    }
    return true;
}

} // namespace

bool TeraBoxUrlParser::IsTeraBoxHost(const std::string& host_in) {
    std::string host = ToLowerAscii(TrimWhitespace(host_in));
    static const char* const kKnownDomains[] = {
        "terabox.com",
        "terabox.app",
        "teraboxapp.com",
        "1024tera.com",
        "1024terabox.com",
        "nephobox.com",
        "mirrobox.com",
        "freeterabox.com",
        "4funbox.com",
        "momerybox.com",
        "tibibox.com",
        "terasharelink.com",
        "terafileshare.com",
        "teraboxlink.com",
        "dubox.com"
    };
    for (const char* dom : kKnownDomains) {
        if (EndsWithDomain(host, dom)) return true;
    }
    return false;
}

bool TeraBoxUrlParser::IsTeraBoxUrl(const std::string& url) {
    SplitUrlParts parts;
    if (!SplitHttpUrl(url, parts)) return false;
    if (!IsTeraBoxHost(parts.host)) return false;

    // Recognize share URLs (/s/..., /sharing/link?surl=..., /wap/share/link?surl=...)
    if (parts.path.rfind("/s/", 0) == 0 && parts.path.size() > 3) return true;
    if (parts.path == "/sharing/link" || parts.path == "/wap/share/link") {
        auto q = ParseQueryString(parts.query);
        if (q.count("surl") && !q["surl"].empty()) return true;
    }
    return false;
}

TeraBoxResult<TeraBoxParsedUrl> TeraBoxUrlParser::ParseUrl(const std::string& url) {
    SplitUrlParts parts;
    if (!SplitHttpUrl(url, parts)) {
        return TeraBoxResult<TeraBoxParsedUrl>::Err(
            "ERR_TERABOX_INVALID_URL", "Invalid HTTP/HTTPS URL for TeraBox");
    }
    if (!IsTeraBoxHost(parts.host)) {
        return TeraBoxResult<TeraBoxParsedUrl>::Err(
            "ERR_TERABOX_UNSUPPORTED_HOST", "URL host is not a recognized TeraBox domain: " + parts.host);
    }

    TeraBoxParsedUrl parsed;
    parsed.host = parts.host;
    parsed.raw_url = TrimWhitespace(url);

    auto q = ParseQueryString(parts.query);
    if (q.count("pwd")) parsed.password = q["pwd"];
    else if (q.count("password")) parsed.password = q["password"];

    if (q.count("fs_id") || q.count("fid")) {
        const std::string& fid_str = q.count("fs_id") ? q["fs_id"] : q["fid"];
        try {
            if (!fid_str.empty()) parsed.target_fs_id = std::stoull(fid_str);
        } catch (...) {
            parsed.target_fs_id = 0;
        }
    }
    if (q.count("path")) {
        parsed.target_remote_path = q["path"];
    }

    std::string raw_surl;
    if (parts.path.rfind("/s/", 0) == 0) {
        std::string rest = parts.path.substr(3);
        size_t slash = rest.find('/');
        if (slash != std::string::npos) rest = rest.substr(0, slash);
        raw_surl = rest;
        // TeraBox /s/1<surl> links prefix '1' before the actual surl token
        if (raw_surl.size() > 1 && raw_surl[0] == '1') {
            parsed.shorturl_param = raw_surl;
            parsed.surl = raw_surl.substr(1);
        } else {
            parsed.surl = raw_surl;
            parsed.shorturl_param = "1" + raw_surl;
        }
    } else if (parts.path == "/sharing/link" || parts.path == "/wap/share/link") {
        if (q.count("surl")) {
            raw_surl = q["surl"];
            if (raw_surl.size() > 1 && raw_surl[0] == '1') {
                parsed.surl = raw_surl.substr(1);
                parsed.shorturl_param = raw_surl;
            } else {
                parsed.surl = raw_surl;
                parsed.shorturl_param = "1" + raw_surl;
            }
        }
    }

    if (!IsValidSurlToken(parsed.surl)) {
        return TeraBoxResult<TeraBoxParsedUrl>::Err(
            "ERR_TERABOX_INVALID_SHARE_ID",
            "Could not extract a valid TeraBox share ID (surl) from URL");
    }

    parsed.type = (parsed.target_fs_id != 0 || !parsed.target_remote_path.empty())
        ? TeraBoxLinkType::kShareFileInFolder
        : TeraBoxLinkType::kShareLink;

    return TeraBoxResult<TeraBoxParsedUrl>::Ok(std::move(parsed));
}

} // namespace radium::terabox
