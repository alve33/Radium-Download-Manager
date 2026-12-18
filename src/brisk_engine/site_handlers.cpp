// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Site Interstitial Handlers, Per-Host Identity Presets & Browser Impersonation
#include "brisk_engine/site_handlers.hpp"
#include "brisk_engine/http_client.hpp"
#include "brisk_engine/site_extraction_rules.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <sstream>

#ifdef _WIN32
#include <windows.h>
#endif

namespace radium::brisk {

namespace {

std::string ToLowerStr(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool EqualsIgnoreCase(const std::string& a, const std::string& b) {
    return a.size() == b.size() && ToLowerStr(a) == ToLowerStr(b);
}

bool UnderDomain(const std::string& host, const std::string& domain) {
    std::string lh = ToLowerStr(host);
    std::string ld = ToLowerStr(domain);
    if (lh == ld) return true;
    if (lh.size() > ld.size() + 1 && lh.ends_with(ld)) {
        return lh[lh.size() - ld.size() - 1] == '.';
    }
    return false;
}

std::string ExtractPathOnly(const std::string& path_and_query) {
    size_t q = path_and_query.find('?');
    size_t f = path_and_query.find('#');
    size_t end = std::min(q, f);
    return (end == std::string::npos) ? path_and_query : path_and_query.substr(0, end);
}

std::string ExtractQueryOnly(const std::string& path_and_query) {
    size_t q = path_and_query.find('?');
    if (q == std::string::npos) return {};
    size_t f = path_and_query.find('#', q);
    return (f == std::string::npos) ? path_and_query.substr(q + 1) : path_and_query.substr(q + 1, f - q - 1);
}

std::vector<std::string> SplitPathSegments(const std::string& path) {
    std::vector<std::string> segs;
    size_t i = 0;
    while (i < path.size()) {
        while (i < path.size() && path[i] == '/') ++i;
        if (i >= path.size()) break;
        size_t next = path.find('/', i);
        if (next == std::string::npos) {
            segs.push_back(path.substr(i));
            break;
        }
        segs.push_back(path.substr(i, next - i));
        i = next + 1;
    }
    return segs;
}

std::string UrlDecode(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '+') {
            out.push_back(' ');
        } else if (s[i] == '%' && i + 2 < s.size() &&
                   std::isxdigit(static_cast<unsigned char>(s[i + 1])) &&
                   std::isxdigit(static_cast<unsigned char>(s[i + 2]))) {
            int v = std::stoi(s.substr(i + 1, 2), nullptr, 16);
            out.push_back(static_cast<char>(v));
            i += 2;
        } else {
            out.push_back(s[i]);
        }
    }
    return out;
}

std::string UrlEncode(const std::string& s) {
    static constexpr char kHex[] = "0123456789ABCDEF";
    std::string out;
    out.reserve(s.size() * 2);
    for (unsigned char c : s) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            out.push_back(static_cast<char>(c));
        } else {
            out.push_back('%');
            out.push_back(kHex[(c >> 4) & 0xF]);
            out.push_back(kHex[c & 0xF]);
        }
    }
    return out;
}

std::vector<std::pair<std::string, std::string>> ParseQueryPairs(const std::string& query) {
    std::vector<std::pair<std::string, std::string>> pairs;
    size_t start = 0;
    while (start <= query.size()) {
        size_t amp = query.find('&', start);
        std::string part = (amp == std::string::npos) ? query.substr(start) : query.substr(start, amp - start);
        if (!part.empty()) {
            size_t eq = part.find('=');
            if (eq == std::string::npos) {
                pairs.emplace_back(UrlDecode(part), "");
            } else {
                pairs.emplace_back(UrlDecode(part.substr(0, eq)), UrlDecode(part.substr(eq + 1)));
            }
        }
        if (amp == std::string::npos) break;
        start = amp + 1;
    }
    return pairs;
}

std::string BuildUrl(const ParsedUrl& base, const std::string& host, const std::string& path,
                     const std::vector<std::pair<std::string, std::string>>& pairs) {
    std::ostringstream oss;
    oss << base.scheme << "://" << host;
    const uint16_t def_port = (base.scheme == "https") ? 443 : 80;
    if (base.port != def_port) {
        oss << ":" << base.port;
    }
    oss << (path.empty() ? "/" : path);
    if (!pairs.empty()) {
        oss << "?";
        for (size_t i = 0; i < pairs.size(); ++i) {
            if (i > 0) oss << "&";
            oss << UrlEncode(pairs[i].first) << "=" << UrlEncode(pairs[i].second);
        }
    }
    return oss.str();
}

std::string HtmlDecode(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '&') {
            if (s.compare(i, 5, "&amp;") == 0) { out.push_back('&'); i += 4; continue; }
            if (s.compare(i, 4, "&lt;") == 0) { out.push_back('<'); i += 3; continue; }
            if (s.compare(i, 4, "&gt;") == 0) { out.push_back('>'); i += 3; continue; }
            if (s.compare(i, 6, "&quot;") == 0) { out.push_back('"'); i += 5; continue; }
            if (s.compare(i, 5, "&#39;") == 0 || s.compare(i, 6, "&apos;") == 0) {
                out.push_back('\'');
                i += (s[i + 1] == '#') ? 4 : 5;
                continue;
            }
        }
        out.push_back(s[i]);
    }
    return out;
}

std::optional<std::string> ExtractHtmlAttr(const std::string& tag, const std::string& attr_name) {
    std::string lower_tag = ToLowerStr(tag);
    std::string target = ToLowerStr(attr_name);
    size_t pos = 0;
    while (pos < lower_tag.size()) {
        size_t found = lower_tag.find(target, pos);
        if (found == std::string::npos) return std::nullopt;
        if (found > 0 && !std::isspace(static_cast<unsigned char>(lower_tag[found - 1]))) {
            pos = found + target.size();
            continue;
        }
        size_t after = found + target.size();
        while (after < lower_tag.size() && std::isspace(static_cast<unsigned char>(lower_tag[after]))) ++after;
        if (after >= lower_tag.size() || lower_tag[after] != '=') {
            pos = after;
            continue;
        }
        ++after;
        while (after < lower_tag.size() && std::isspace(static_cast<unsigned char>(lower_tag[after]))) ++after;
        if (after >= tag.size()) return std::nullopt;
        char quote = tag[after];
        if (quote == '"' || quote == '\'') {
            size_t end_q = tag.find(quote, after + 1);
            if (end_q == std::string::npos) return std::nullopt;
            return tag.substr(after + 1, end_q - (after + 1));
        }
        size_t end_w = after;
        while (end_w < tag.size() && !std::isspace(static_cast<unsigned char>(tag[end_w])) && tag[end_w] != '>') ++end_w;
        return tag.substr(after, end_w - after);
    }
    return std::nullopt;
}

std::vector<std::pair<size_t, std::string>> FindHtmlTags(const std::string& html, const std::string& tag_name) {
    std::vector<std::pair<size_t, std::string>> result;
    std::string lower = ToLowerStr(html);
    std::string needle = "<" + ToLowerStr(tag_name);
    size_t pos = 0;
    while ((pos = lower.find(needle, pos)) != std::string::npos) {
        size_t after = pos + needle.size();
        if (after < lower.size() &&
            !std::isspace(static_cast<unsigned char>(lower[after])) &&
            lower[after] != '>' && lower[after] != '/') {
            pos = after;
            continue;
        }
        size_t end = html.find('>', after);
        if (end == std::string::npos) break;
        result.emplace_back(pos, html.substr(pos, end - pos + 1));
        pos = end + 1;
    }
    return result;
}

std::optional<std::string> ExtractTextOfClass(const std::string& html, const std::string& class_name) {
    std::string lower = ToLowerStr(html);
    size_t cpos = lower.find(ToLowerStr(class_name));
    if (cpos == std::string::npos) return std::nullopt;
    size_t gt = html.find('>', cpos);
    if (gt == std::string::npos) return std::nullopt;
    size_t lt = html.find("</", gt + 1);
    if (lt == std::string::npos) lt = html.size();
    std::string raw = html.substr(gt + 1, lt - (gt + 1));
    std::string cleaned;
    bool in_tag = false;
    for (char c : raw) {
        if (c == '<') { in_tag = true; continue; }
        if (c == '>') { in_tag = false; continue; }
        if (!in_tag) cleaned.push_back(c);
    }
    cleaned = HtmlDecode(cleaned);
    while (!cleaned.empty() && std::isspace(static_cast<unsigned char>(cleaned.front()))) cleaned.erase(cleaned.begin());
    while (!cleaned.empty() && std::isspace(static_cast<unsigned char>(cleaned.back()))) cleaned.pop_back();
    if (cleaned.empty()) return std::nullopt;
    if (cleaned.size() > 300) cleaned = cleaned.substr(0, 297) + "...";
    return cleaned;
}

// --- Google Drive ---
constexpr const char* kDriveHost = "drive.google.com";
constexpr const char* kDocsHost = "docs.google.com";
constexpr const char* kDriveUserContent = "drive.usercontent.google.com";

bool IsDriveHost(const ParsedUrl& pu) {
    return (pu.scheme == "http" || pu.scheme == "https") &&
           (EqualsIgnoreCase(pu.host, kDriveHost) ||
            EqualsIgnoreCase(pu.host, kDocsHost) ||
            EqualsIgnoreCase(pu.host, kDriveUserContent));
}

bool IsDriveId(const std::string& s) {
    if (s.size() < 25) return false;
    for (char c : s) {
        if (!std::isalnum(static_cast<unsigned char>(c)) && c != '_' && c != '-') return false;
    }
    return true;
}

std::optional<std::string> QueryFirst(const std::vector<std::pair<std::string, std::string>>& pairs, const std::string& key) {
    for (const auto& [k, v] : pairs) {
        if (k == key && !v.empty()) return v;
    }
    return std::nullopt;
}

bool IsDigits(const std::string& s) {
    if (s.empty()) return false;
    for (char c : s) if (!std::isdigit(static_cast<unsigned char>(c))) return false;
    return true;
}

// --- MediaFire ---
bool IsMediaFireHost(const ParsedUrl& pu) {
    return (pu.scheme == "http" || pu.scheme == "https") && UnderDomain(pu.host, "mediafire.com");
}

bool IsMediaFireFileHost(const ParsedUrl& pu) {
    if (!IsMediaFireHost(pu)) return false;
    std::string lh = ToLowerStr(pu.host);
    const std::string suffix = ".mediafire.com";
    if (!lh.ends_with(suffix)) return false;
    std::string sub = lh.substr(0, lh.size() - suffix.size());
    if (sub.rfind("download", 0) != 0) return false;
    std::string num = sub.substr(8);
    return IsDigits(num);
}

bool IsMediaFireKey(const std::string& s) {
    if (s.size() < 6 || s.size() > 64) return false;
    for (char c : s) if (!std::isalnum(static_cast<unsigned char>(c))) return false;
    return true;
}

std::optional<std::string> MediaFireFileKey(const ParsedUrl& pu) {
    if (!IsMediaFireFileHost(pu)) return std::nullopt;
    auto segs = SplitPathSegments(ExtractPathOnly(pu.path_and_query));
    if (segs.size() < 3) return std::nullopt;
    if (!segs[0].empty() && IsMediaFireKey(segs[1]) && !segs[2].empty()) {
        return segs[1];
    }
    return std::nullopt;
}

// --- Rapidgator ---
bool IsRapidgatorHost(const ParsedUrl& pu) {
    return (pu.scheme == "http" || pu.scheme == "https") &&
           (UnderDomain(pu.host, "rapidgator.net") || UnderDomain(pu.host, "rg.to"));
}

bool IsRapidgatorFileLink(const ParsedUrl& pu) {
    if (pu.scheme != "http" && pu.scheme != "https") return false;
    std::string lh = ToLowerStr(pu.host);
    const std::string suffix = ".rapidgator.net";
    if (!lh.ends_with(suffix)) return false;
    std::string label = lh.substr(0, lh.size() - suffix.size());
    if (label.empty() || label == "www" || label.find('.') != std::string::npos) return false;
    auto segs = SplitPathSegments(ExtractPathOnly(pu.path_and_query));
    if (segs.size() >= 2 && segs[0] == "download") return true;
    auto qpairs = ParseQueryPairs(ExtractQueryOnly(pu.path_and_query));
    for (const auto& [k, v] : qpairs) {
        if (k == "r" && v.rfind("download", 0) == 0) return true;
    }
    return false;
}

// --- LuluStream ---
bool IsLuluHost(const ParsedUrl& pu) {
    return (pu.scheme == "http" || pu.scheme == "https") &&
           (UnderDomain(pu.host, "lulustream.com") ||
            UnderDomain(pu.host, "luluvdo.com") ||
            UnderDomain(pu.host, "lplaygo.com"));
}

bool IsLuluCode(const std::string& s) {
    if (s.size() != 12) return false;
    for (char c : s) {
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'))) return false;
    }
    return true;
}

std::optional<std::pair<std::string, char>> ParseLuluCodeMode(const std::string& s) {
    size_t us = s.rfind('_');
    if (us == std::string::npos || us + 2 != s.size()) return std::nullopt;
    std::string code = s.substr(0, us);
    char mode = s[us + 1];
    if (!IsLuluCode(code) || mode < 'a' || mode > 'z') return std::nullopt;
    return std::make_pair(code, mode);
}

// --- Internet Archive ---
bool IsArchiveHost(const ParsedUrl& pu) {
    return (pu.scheme == "http" || pu.scheme == "https") && UnderDomain(pu.host, "archive.org");
}

} // namespace

namespace {

sites::SiteExtractionEngine::UrlParseFn MakeSiteUrlParser() {
    return [](const std::string& raw) -> std::optional<sites::UrlParts> {
        auto pr = HttpClient::ParseUrl(raw);
        if (!pr.ok()) return std::nullopt;
        sites::UrlParts out;
        out.scheme = pr.value->scheme;
        out.host = pr.value->host;
        out.port = pr.value->port;
        out.path_and_query = pr.value->path_and_query;
        return out;
    };
}

sites::SiteExtractionEngine::ResolveRedirectFn MakeSiteRedirectResolver() {
    return [](const sites::UrlParts& base, const std::string& rel) -> std::string {
        ParsedUrl pu;
        pu.scheme = base.scheme;
        pu.host = base.host;
        pu.port = base.port;
        pu.path_and_query = base.path_and_query;
        return HttpClient::ResolveRedirectTarget(pu, rel);
    };
}

} // namespace

std::optional<std::pair<std::string, std::string>> SiteHandlers::CheckNotAFile(const std::string& url) {
    return sites::SiteExtractionEngine::CheckNonFileUrl(url, MakeSiteUrlParser());
}

std::optional<std::string> SiteHandlers::RewriteUrl(const std::string& url) {
    return sites::SiteExtractionEngine::RewriteDirectUrl(url, MakeSiteUrlParser());
}

SitePageAction SiteHandlers::ReadPage(const std::string& at_url, const std::string& html_body) {
    auto extracted = sites::SiteExtractionEngine::InspectInterstitialHtml(
        at_url, html_body, MakeSiteUrlParser(), MakeSiteRedirectResolver());
    SitePageAction out;
    out.kind = static_cast<SiteActionKind>(static_cast<int>(extracted.kind));
    out.url = std::move(extracted.url);
    out.form_body = std::move(extracted.form_body);
    out.refusal_code = std::move(extracted.refusal_code);
    out.refusal_message = std::move(extracted.refusal_message);
    return out;
}

bool SiteHandlers::SameParty(const std::string& url_a, const std::string& url_b) {
    return sites::SiteExtractionEngine::IsSameSiteParty(url_a, url_b, MakeSiteUrlParser());
}

std::optional<std::string> SiteHandlers::SiteUserAgent(const std::string& url) {
    return sites::SiteExtractionEngine::GetRequiredUserAgent(url, MakeSiteUrlParser());
}

bool SiteHandlers::ExpectsFile(const std::string& url) {
    return sites::SiteExtractionEngine::IsExpectedFileUrl(url, MakeSiteUrlParser());
}

std::optional<std::pair<std::string, std::string>> SiteHandlers::FormRefused(const std::string& url) {
    return sites::SiteExtractionEngine::GetFormRefusalError(url, MakeSiteUrlParser());
}

std::optional<IdentityPreset> SiteHandlers::MatchIdentityPreset(
    const std::string& host,
    const std::vector<IdentityPreset>& presets) {
    std::string lhost = ToLowerStr(host);
    for (const auto& preset : presets) {
        if (!preset.enabled) continue;
        for (const auto& pat : preset.hosts) {
            std::string lpat = ToLowerStr(pat);
            if (lpat.rfind("*.", 0) == 0) {
                std::string suffix = lpat.substr(2);
                if (lhost == suffix || UnderDomain(lhost, suffix)) return preset;
            } else if (lhost == lpat) {
                return preset;
            }
        }
    }
    return std::nullopt;
}

std::map<std::string, std::string> SiteHandlers::BuildBrowserImpersonationHeaders(
    const std::string& profile,
    const std::map<std::string, std::string>& base_headers) {
    std::map<std::string, std::string> hdrs = base_headers;
    auto has_ci = [&](const std::string& key) {
        for (const auto& [k, _] : hdrs) {
            if (EqualsIgnoreCase(k, key)) return true;
        }
        return false;
    };

    const std::string lprof = ToLowerStr(profile);
    if (!has_ci("user-agent")) {
        if (lprof == "firefox") {
            hdrs["User-Agent"] = "Mozilla/5.0 (Windows NT 10.0; Win64; x64; rv:132.0) Gecko/20100101 Firefox/132.0";
        } else if (lprof == "edge") {
            hdrs["User-Agent"] = "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36 Edg/131.0.0.0";
        } else {
            hdrs["User-Agent"] = "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36";
        }
    }
    if (lprof != "firefox" && lprof != "safari") {
        if (!has_ci("sec-ch-ua")) hdrs["Sec-CH-UA"] = "\"Chromium\";v=\"131\", \"Not_A Brand\";v=\"24\"";
        if (!has_ci("sec-ch-ua-mobile")) hdrs["Sec-CH-UA-Mobile"] = "?0";
        if (!has_ci("sec-ch-ua-platform")) hdrs["Sec-CH-UA-Platform"] = "\"Windows\"";
    }
    if (!has_ci("accept")) {
        hdrs["Accept"] = "text/html,application/xhtml+xml,application/xml;q=0.9,image/avif,image/webp,*/*;q=0.8";
    }
    if (!has_ci("accept-language")) hdrs["Accept-Language"] = "en-US,en;q=0.9";
    if (!has_ci("sec-fetch-dest")) hdrs["Sec-Fetch-Dest"] = "document";
    if (!has_ci("sec-fetch-mode")) hdrs["Sec-Fetch-Mode"] = "navigate";
    if (!has_ci("sec-fetch-site")) hdrs["Sec-Fetch-Site"] = "none";
    if (!has_ci("upgrade-insecure-requests")) hdrs["Upgrade-Insecure-Requests"] = "1";
    return hdrs;
}

std::string SiteHandlers::FindCurlImpersonateBinary() {
    static constexpr const char* kCandidates[] = {
        "curl-impersonate-chrome.exe",
        "curl_chrome116.exe",
        "curl_ff117.exe",
        "curl-impersonate.exe"
    };
#ifdef _WIN32
    wchar_t exe_buf[MAX_PATH]{};
    if (GetModuleFileNameW(nullptr, exe_buf, MAX_PATH) > 0) {
        std::filesystem::path dir = std::filesystem::path(exe_buf).parent_path();
        for (const char* name : kCandidates) {
            std::error_code ec;
            auto p1 = dir / name;
            if (std::filesystem::exists(p1, ec)) return p1.string();
            auto p2 = dir / "tools" / "win-x64" / name;
            if (std::filesystem::exists(p2, ec)) return p2.string();
        }
    }
#endif
    return {};
}

} // namespace radium::brisk
