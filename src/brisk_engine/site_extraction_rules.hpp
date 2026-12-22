// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace radium::brisk::sites {

struct UrlParts {
    std::string scheme;
    std::string host;
    uint16_t port{0};
    std::string path_and_query;
};

enum class ExtractedActionKind { kNone = 0, kNextUrl = 1, kFormPost = 2, kRefused = 3 };

struct ExtractedAction {
    ExtractedActionKind kind{ExtractedActionKind::kNone};
    std::string url;
    std::string form_body;
    std::string refusal_code;
    std::string refusal_message;
};

class SiteExtractionEngine {
public:
    using UrlParseFn = std::function<std::optional<UrlParts>(const std::string&)>;
    using ResolveRedirectFn = std::function<std::string(const UrlParts&, const std::string&)>;

    static std::optional<std::pair<std::string, std::string>> CheckNonFileUrl(
        const std::string& url,
        const UrlParseFn& parse_url) {
        if (!parse_url) {
            return std::nullopt;
        }
        const auto parts = parse_url(url);
        if (!parts || !IsHttpScheme(parts->scheme)) {
            return std::nullopt;
        }

        const std::string host = ToLowerAscii(parts->host);
        const auto [path, query] = SplitPathAndQuery(parts->path_and_query);
        const auto segments = SplitPathSegments(path);

        if (host == "drive.google.com") {
            // /drive/[u/<digits>/][mobile/]folders/<drive_id>
            if (!segments.empty() && segments[0] == "drive") {
                size_t idx = 1;
                if (idx + 1 < segments.size() && segments[idx] == "u" &&
                    IsAllDigits(segments[idx + 1])) {
                    idx += 2;
                }
                if (idx < segments.size() && segments[idx] == "mobile") {
                    ++idx;
                }
                if (idx + 1 < segments.size() && segments[idx] == "folders" &&
                    IsValidDriveId(segments[idx + 1])) {
                    return std::pair<std::string, std::string>{
                        "ERR_SITE_FOLDER", "This is a Google Drive folder, not a file"};
                }
            }

            // /folderview?id=<drive_id> or /embeddedfolderview?id=<drive_id>
            if (segments.size() == 1 &&
                (segments[0] == "folderview" || segments[0] == "embeddedfolderview")) {
                const auto id = GetQueryParam(query, "id");
                if (id && IsValidDriveId(*id)) {
                    return std::pair<std::string, std::string>{
                        "ERR_SITE_FOLDER", "This is a Google Drive folder, not a file"};
                }
            }
        }

        if (host == "gofile.io" || host == "www.gofile.io") {
            if (segments.size() >= 2 && segments[0] == "d" && !segments[1].empty()) {
                return std::pair<std::string, std::string>{
                    "ERR_SITE_NEEDS_BROWSER",
                    "This gofile link is a web page, not the file: open it in your browser and "
                    "download from there"};
            }
        }

        return std::nullopt;
    }

    static std::optional<std::string> RewriteDirectUrl(const std::string& url,
                                                       const UrlParseFn& parse_url) {
        if (!parse_url) {
            return std::nullopt;
        }
        const auto parts = parse_url(url);
        if (!parts || !IsHttpScheme(parts->scheme)) {
            return std::nullopt;
        }

        const std::string host = ToLowerAscii(parts->host);
        const auto [path, query] = SplitPathAndQuery(parts->path_and_query);
        const auto segments = SplitPathSegments(path);

        // Google Docs export rewrite
        if (host == "docs.google.com" && !segments.empty()) {
            const std::optional<std::string_view> export_fmt = DocsExportFormat(segments[0]);
            if (export_fmt) {
                size_t idx = 1;
                if (idx + 1 < segments.size() && segments[idx] == "u" &&
                    IsAllDigits(segments[idx + 1])) {
                    idx += 2;
                }
                if (idx + 1 < segments.size() && segments[idx] == "d" &&
                    IsValidDriveId(segments[idx + 1])) {
                    const bool valid_tail =
                        (idx + 2 == segments.size()) ||
                        (idx + 2 < segments.size() && IsDocsViewAction(segments[idx + 2]));
                    if (valid_tail) {
                        std::string result = "https://docs.google.com/";
                        result.append(segments[0]);
                        result.append("/d/");
                        result.append(segments[idx + 1]);
                        result.append("/export?format=");
                        result.append(*export_fmt);
                        if (const auto rk = GetQueryParam(query, "resourcekey");
                            rk && !rk->empty()) {
                            result.append("&resourcekey=");
                            result.append(UrlEncode(*rk));
                        }
                        return result;
                    }
                }
            }
        }

        // Google Drive direct download rewrite
        if (IsDriveHost(host)) {
            std::optional<std::string> drive_id;

            // /file/[u/<digits>/]d/<drive_id>[/view|edit|preview]
            if (!segments.empty() && segments[0] == "file") {
                size_t idx = 1;
                if (idx + 1 < segments.size() && segments[idx] == "u" &&
                    IsAllDigits(segments[idx + 1])) {
                    idx += 2;
                }
                if (idx + 1 < segments.size() && segments[idx] == "d" &&
                    IsValidDriveId(segments[idx + 1])) {
                    const bool valid_tail =
                        (idx + 2 == segments.size()) ||
                        (idx + 2 == segments.size() - 1 &&
                         (segments[idx + 2] == "view" || segments[idx + 2] == "edit" ||
                          segments[idx + 2] == "preview"));
                    if (valid_tail) {
                        drive_id = std::string(segments[idx + 1]);
                    }
                }
            }

            // /uc|open|download?id=<drive_id>
            if (!drive_id && segments.size() == 1 &&
                (segments[0] == "uc" || segments[0] == "open" || segments[0] == "download")) {
                const bool already_confirmed =
                    (host == "drive.usercontent.google.com") &&
                    HasQueryParam(query, "confirm");
                if (!already_confirmed) {
                    if (const auto id = GetQueryParam(query, "id"); id && IsValidDriveId(*id)) {
                        drive_id = *id;
                    }
                }
            }

            if (drive_id) {
                std::string result =
                    "https://drive.usercontent.google.com/download?id=" + *drive_id +
                    "&export=download&confirm=t";
                if (const auto rk = GetQueryParam(query, "resourcekey"); rk && !rk->empty()) {
                    result.append("&resourcekey=");
                    result.append(UrlEncode(*rk));
                }
                if (const auto au = GetQueryParam(query, "authuser"); au && !au->empty()) {
                    result.append("&authuser=");
                    result.append(UrlEncode(*au));
                }
                return result;
            }
        }

        // LuluStream rewrite: /<code> or /e/<code> -> /d/<code>
        if (IsLuluStreamHost(host)) {
            std::string_view code;
            if (segments.size() == 1 && IsLuluCode(segments[0])) {
                code = segments[0];
            } else if (segments.size() == 2 && segments[0] == "e" && IsLuluCode(segments[1])) {
                code = segments[1];
            }
            if (!code.empty()) {
                std::string result = parts->scheme + "://" + parts->host;
                if (parts->port != 0) {
                    result.push_back(':');
                    result.append(std::to_string(parts->port));
                }
                result.append("/d/");
                result.append(code);
                return result;
            }
        }

        return std::nullopt;
    }

    static ExtractedAction InspectInterstitialHtml(const std::string& at_url,
                                                   const std::string& html_body,
                                                   const UrlParseFn& parse_url,
                                                   const ResolveRedirectFn& resolve_redirect) {
        if (!parse_url || !resolve_redirect) {
            return {};
        }
        const auto at_parts = parse_url(at_url);
        if (!at_parts || !IsHttpScheme(at_parts->scheme)) {
            return {};
        }

        const std::string host = ToLowerAscii(at_parts->host);
        const auto [at_path, at_query] = SplitPathAndQuery(at_parts->path_and_query);
        const auto at_segments = SplitPathSegments(at_path);

        if (IsDriveHost(host)) {
            return InspectDriveHtml(at_url, *at_parts, html_body, parse_url, resolve_redirect);
        }

        if (IsMediaFireNonCdnHost(host)) {
            if (at_segments.size() == 1 && at_segments[0] == "download_repair.php") {
                if (const auto qkey = GetQueryParam(at_query, "qkey"); qkey && !qkey->empty()) {
                    ExtractedAction act;
                    act.kind = ExtractedActionKind::kNextUrl;
                    act.url = "https://www.mediafire.com/file/" + *qkey;
                    return act;
                }
            }
            return InspectMediaFireHtml(*at_parts, html_body, parse_url, resolve_redirect);
        }

        if (IsRapidgatorHost(host)) {
            return InspectRapidgatorHtml(*at_parts, html_body, parse_url, resolve_redirect);
        }

        if (IsLuluStreamHost(host)) {
            return InspectLuluStreamHtml(
                at_url, *at_parts, at_segments, html_body, parse_url, resolve_redirect);
        }

        return {};
    }

    static bool IsSameSiteParty(const std::string& url_a,
                                const std::string& url_b,
                                const UrlParseFn& parse_url) {
        if (!parse_url) {
            return false;
        }
        const auto a = parse_url(url_a);
        const auto b = parse_url(url_b);
        if (!a || !b || !IsHttpScheme(a->scheme) || !IsHttpScheme(b->scheme)) {
            return false;
        }
        if (EffectivePort(*a) != EffectivePort(*b)) {
            return false;
        }

        const std::string host_a = ToLowerAscii(a->host);
        const std::string host_b = ToLowerAscii(b->host);

        if (IsDriveHost(host_a) && IsDriveHost(host_b)) {
            return true;
        }
        if (IsArchiveOrgHost(host_a) && IsArchiveOrgHost(host_b)) {
            return true;
        }
        if (IsRapidgatorHost(host_a) && IsRapidgatorHost(host_b)) {
            return true;
        }
        if (IsLuluStreamHost(host_a) && IsLuluStreamHost(host_b)) {
            return true;
        }
        // Preserve cookies across same-site subdomains (e.g. www.fpo.xxx -> videos15.fpo.xxx)
        // while refusing shared hosting / multi-label public suffixes and raw IP addresses.
        auto registrable_domain = [](const std::string& host) -> std::string {
            if (host.empty() || host.find(':') != std::string::npos) return {};
            bool all_ip_chars = true;
            for (unsigned char c : host) {
                if (!std::isdigit(c) && c != '.') { all_ip_chars = false; break; }
            }
            if (all_ip_chars) return {};
            auto last_dot = host.rfind('.');
            if (last_dot == std::string::npos || last_dot == 0) return {};
            auto prev_dot = host.rfind('.', last_dot - 1);
            if (prev_dot == std::string::npos) return host;
            const std::string last_two = host.substr(prev_dot + 1);
            static constexpr const char* kMultiLabelSuffixes[] = {
                "co.uk", "org.uk", "ac.uk", "gov.uk", "me.uk",
                "com.au", "net.au", "org.au", "co.jp", "ne.jp", "or.jp", "co.kr",
                "com.br", "com.cn", "com.tw", "com.hk", "com.sg", "co.in", "co.nz", "co.za",
                "com.mx", "com.tr", "com.ua", "com.pl", "com.ar",
                "cloudfront.net", "amazonaws.com", "azurewebsites.net", "googleusercontent.com",
                "github.io", "githubusercontent.com", "gitlab.io", "pages.dev", "workers.dev",
                "r2.dev", "vercel.app", "netlify.app", "herokuapp.com", "firebaseapp.com",
                "web.app", "fly.dev", "onrender.com", "b-cdn.net", "fastly.net", "akamaized.net",
                "backblazeb2.com", "digitaloceanspaces.com"
            };
            for (const char* s : kMultiLabelSuffixes) {
                if (last_two == s) {
                    auto third_dot = host.rfind('.', prev_dot - 1);
                    return (third_dot == std::string::npos) ? host : host.substr(third_dot + 1);
                }
            }
            return last_two;
        };
        const std::string reg_a = registrable_domain(host_a);
        const std::string reg_b = registrable_domain(host_b);
        if (!reg_a.empty() && reg_a == reg_b) {
            return true;
        }
        return false;
    }

    static std::optional<std::string> GetRequiredUserAgent(const std::string& url,
                                                           const UrlParseFn& parse_url) {
        if (!parse_url) {
            return std::nullopt;
        }
        const auto parts = parse_url(url);
        if (!parts || !IsHttpScheme(parts->scheme)) {
            return std::nullopt;
        }
        if (IsDriveHost(ToLowerAscii(parts->host))) {
            return std::string(
                "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 "
                "(KHTML, like Gecko) Chrome/124.0.0.0 Safari/537.36");
        }
        return std::nullopt;
    }

    static bool IsExpectedFileUrl(const std::string& url, const UrlParseFn& parse_url) {
        if (!parse_url) {
            return false;
        }
        const auto parts = parse_url(url);
        if (!parts || !IsHttpScheme(parts->scheme)) {
            return false;
        }

        const std::string host = ToLowerAscii(parts->host);
        const auto [path, query] = SplitPathAndQuery(parts->path_and_query);
        const auto segments = SplitPathSegments(path);

        if (IsDriveHost(host)) {
            return !CheckNonFileUrl(url, parse_url).has_value();
        }

        if (MatchesHostOrSubdomain(host, "mediafire.com")) {
            if (StartsWithIgnoreCase(host, "download")) {
                return true;
            }
            if (segments.size() >= 2 &&
                (segments[0] == "file" || segments[0] == "file_premium" ||
                 segments[0] == "download") &&
                !segments[1].empty()) {
                return true;
            }
            if (segments.size() == 1 && segments[0] == "download_repair.php" &&
                HasQueryParam(query, "qkey")) {
                return true;
            }
            return false;
        }

        if (IsRapidgatorHost(host)) {
            return IsRapidgatorFilePath(segments);
        }

        return false;
    }

    static std::optional<std::pair<std::string, std::string>> GetFormRefusalError(
        const std::string& url,
        const UrlParseFn& parse_url) {
        if (!parse_url) {
            return std::nullopt;
        }
        const auto parts = parse_url(url);
        if (!parts || !IsHttpScheme(parts->scheme)) {
            return std::nullopt;
        }
        if (IsLuluStreamHost(ToLowerAscii(parts->host))) {
            return std::pair<std::string, std::string>{
                "ERR_SITE_NOT_TAKEN",
                "LuluStream didn't give the file this time: try again in a moment"};
        }
        return std::nullopt;
    }

private:
    struct HtmlAttribute {
        std::string name;
        std::string value;
    };

    static char ToLowerChar(unsigned char c) {
        return static_cast<char>(std::tolower(c));
    }

    static std::string ToLowerAscii(std::string_view sv) {
        std::string out;
        out.reserve(sv.size());
        for (unsigned char c : sv) {
            out.push_back(ToLowerChar(c));
        }
        return out;
    }

    static bool EqualsIgnoreCase(std::string_view a, std::string_view b) {
        if (a.size() != b.size()) {
            return false;
        }
        for (size_t i = 0; i < a.size(); ++i) {
            if (ToLowerChar(static_cast<unsigned char>(a[i])) !=
                ToLowerChar(static_cast<unsigned char>(b[i]))) {
                return false;
            }
        }
        return true;
    }

    static bool StartsWithIgnoreCase(std::string_view s, std::string_view prefix) {
        return s.size() >= prefix.size() && EqualsIgnoreCase(s.substr(0, prefix.size()), prefix);
    }

    static size_t FindIgnoreCase(std::string_view haystack,
                                 std::string_view needle,
                                 size_t pos = 0) {
        if (needle.empty()) {
            return pos <= haystack.size() ? pos : std::string_view::npos;
        }
        if (haystack.size() < needle.size() || pos > haystack.size() - needle.size()) {
            return std::string_view::npos;
        }
        for (size_t i = pos; i <= haystack.size() - needle.size(); ++i) {
            if (EqualsIgnoreCase(haystack.substr(i, needle.size()), needle)) {
                return i;
            }
        }
        return std::string_view::npos;
    }

    static bool ContainsIgnoreCase(std::string_view haystack, std::string_view needle) {
        return FindIgnoreCase(haystack, needle, 0) != std::string_view::npos;
    }

    static bool IsHttpScheme(std::string_view scheme) {
        return EqualsIgnoreCase(scheme, "http") || EqualsIgnoreCase(scheme, "https");
    }

    static uint16_t EffectivePort(const UrlParts& parts) {
        if (parts.port != 0) {
            return parts.port;
        }
        if (EqualsIgnoreCase(parts.scheme, "https")) {
            return 443;
        }
        if (EqualsIgnoreCase(parts.scheme, "http")) {
            return 80;
        }
        return 0;
    }

    static bool MatchesHostOrSubdomain(std::string_view lower_host, std::string_view domain) {
        if (lower_host == domain) {
            return true;
        }
        if (lower_host.size() > domain.size() + 1) {
            const size_t offset = lower_host.size() - domain.size();
            return lower_host[offset - 1] == '.' && lower_host.substr(offset) == domain;
        }
        return false;
    }

    static bool IsDriveHost(std::string_view lower_host) {
        return lower_host == "drive.google.com" || lower_host == "docs.google.com" ||
               lower_host == "drive.usercontent.google.com";
    }

    static bool IsArchiveOrgHost(std::string_view lower_host) {
        return MatchesHostOrSubdomain(lower_host, "archive.org");
    }

    static bool IsRapidgatorHost(std::string_view lower_host) {
        return MatchesHostOrSubdomain(lower_host, "rapidgator.net");
    }

    static bool IsMediaFireNonCdnHost(std::string_view lower_host) {
        return MatchesHostOrSubdomain(lower_host, "mediafire.com") &&
               !StartsWithIgnoreCase(lower_host, "download");
    }

    static bool IsLuluStreamHost(std::string_view lower_host) {
        return MatchesHostOrSubdomain(lower_host, "lulustream.com") ||
               MatchesHostOrSubdomain(lower_host, "luluvdo.com") ||
               MatchesHostOrSubdomain(lower_host, "luluvid.com") ||
               MatchesHostOrSubdomain(lower_host, "lulu.st") ||
               MatchesHostOrSubdomain(lower_host, "732158.com");
    }

    static bool IsAllDigits(std::string_view s) {
        if (s.empty()) {
            return false;
        }
        for (unsigned char c : s) {
            if (!std::isdigit(c)) {
                return false;
            }
        }
        return true;
    }

    static bool IsAllHex(std::string_view s) {
        if (s.empty()) {
            return false;
        }
        for (unsigned char c : s) {
            if (!std::isxdigit(c)) {
                return false;
            }
        }
        return true;
    }

    static bool IsValidDriveId(std::string_view s) {
        if (s.size() < 25) {
            return false;
        }
        for (unsigned char c : s) {
            if (!std::isalnum(c) && c != '_' && c != '-') {
                return false;
            }
        }
        return true;
    }

    static bool IsLuluCode(std::string_view s) {
        if (s.size() != 12) {
            return false;
        }
        for (unsigned char c : s) {
            if (!std::isalnum(c)) {
                return false;
            }
        }
        return true;
    }

    static std::optional<std::string_view> DocsExportFormat(std::string_view doc_type) {
        if (doc_type == "document") {
            return "docx";
        }
        if (doc_type == "spreadsheets") {
            return "xlsx";
        }
        if (doc_type == "presentation") {
            return "pptx";
        }
        if (doc_type == "drawings") {
            return "png";
        }
        return std::nullopt;
    }

    static bool IsDocsViewAction(std::string_view seg) {
        return seg == "edit" || seg == "view" || seg == "htmlview" || seg == "preview" ||
               seg == "copy" || seg == "mobilebasic";
    }

    static bool IsRapidgatorFilePath(const std::vector<std::string_view>& segments) {
        if (segments.size() >= 2 && segments[0] == "file" && IsAllHex(segments[1])) {
            return true;
        }
        if (segments.size() >= 2 && segments[0] == "download" && !segments[1].empty()) {
            return true;
        }
        return false;
    }

    static std::pair<std::string_view, std::string_view> SplitPathAndQuery(
        std::string_view path_and_query) {
        const size_t hash_pos = path_and_query.find('#');
        if (hash_pos != std::string_view::npos) {
            path_and_query = path_and_query.substr(0, hash_pos);
        }
        const size_t q_pos = path_and_query.find('?');
        if (q_pos == std::string_view::npos) {
            return {path_and_query, std::string_view{}};
        }
        return {path_and_query.substr(0, q_pos), path_and_query.substr(q_pos + 1)};
    }

    static std::vector<std::string_view> SplitPathSegments(std::string_view path) {
        std::vector<std::string_view> out;
        size_t pos = 0;
        while (pos < path.size()) {
            while (pos < path.size() && path[pos] == '/') {
                ++pos;
            }
            if (pos >= path.size()) {
                break;
            }
            const size_t next = path.find('/', pos);
            if (next == std::string_view::npos) {
                out.push_back(path.substr(pos));
                break;
            }
            out.push_back(path.substr(pos, next - pos));
            pos = next + 1;
        }
        return out;
    }

    static std::string UrlDecode(std::string_view sv) {
        std::string out;
        out.reserve(sv.size());
        for (size_t i = 0; i < sv.size(); ++i) {
            if (sv[i] == '+') {
                out.push_back(' ');
            } else if (sv[i] == '%' && i + 2 < sv.size() &&
                       std::isxdigit(static_cast<unsigned char>(sv[i + 1])) &&
                       std::isxdigit(static_cast<unsigned char>(sv[i + 2]))) {
                auto hex_val = [](char c) -> int {
                    if (c >= '0' && c <= '9') return c - '0';
                    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
                    return 10 + (c - 'A');
                };
                out.push_back(static_cast<char>((hex_val(sv[i + 1]) << 4) | hex_val(sv[i + 2])));
                i += 2;
            } else {
                out.push_back(sv[i]);
            }
        }
        return out;
    }

    static std::string UrlEncode(std::string_view sv) {
        static constexpr char kHex[] = "0123456789ABCDEF";
        std::string out;
        out.reserve(sv.size());
        for (unsigned char c : sv) {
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

    static std::vector<std::pair<std::string, std::string>> ParseQueryParams(
        std::string_view query) {
        std::vector<std::pair<std::string, std::string>> params;
        size_t pos = 0;
        while (pos < query.size()) {
            const size_t amp = query.find('&', pos);
            const std::string_view pair =
                (amp == std::string_view::npos) ? query.substr(pos) : query.substr(pos, amp - pos);
            if (!pair.empty()) {
                const size_t eq = pair.find('=');
                if (eq == std::string_view::npos) {
                    params.emplace_back(UrlDecode(pair), std::string{});
                } else {
                    params.emplace_back(UrlDecode(pair.substr(0, eq)),
                                        UrlDecode(pair.substr(eq + 1)));
                }
            }
            if (amp == std::string_view::npos) {
                break;
            }
            pos = amp + 1;
        }
        return params;
    }

    static bool HasQueryParam(std::string_view query, std::string_view name) {
        const auto params = ParseQueryParams(query);
        for (const auto& [k, v] : params) {
            if (k == name) {
                return true;
            }
        }
        return false;
    }

    static std::optional<std::string> GetQueryParam(std::string_view query,
                                                    std::string_view name) {
        const auto params = ParseQueryParams(query);
        for (const auto& [k, v] : params) {
            if (k == name) {
                return v;
            }
        }
        return std::nullopt;
    }

    static std::string DecodeHtmlEntities(std::string_view sv) {
        std::string out;
        out.reserve(sv.size());
        for (size_t i = 0; i < sv.size(); ++i) {
            if (sv[i] == '&') {
                const size_t semi = sv.find(';', i + 1);
                if (semi != std::string_view::npos && semi - i <= 12) {
                    const std::string_view entity = sv.substr(i + 1, semi - i - 1);
                    if (entity == "amp") {
                        out.push_back('&');
                        i = semi;
                        continue;
                    }
                    if (entity == "lt") {
                        out.push_back('<');
                        i = semi;
                        continue;
                    }
                    if (entity == "gt") {
                        out.push_back('>');
                        i = semi;
                        continue;
                    }
                    if (entity == "quot") {
                        out.push_back('"');
                        i = semi;
                        continue;
                    }
                    if (entity == "apos" || entity == "#39") {
                        out.push_back('\'');
                        i = semi;
                        continue;
                    }
                    if (entity == "nbsp") {
                        out.push_back(' ');
                        i = semi;
                        continue;
                    }
                    if (entity.size() >= 2 && entity[0] == '#') {
                        uint32_t cp = 0;
                        bool ok = true;
                        if (entity[1] == 'x' || entity[1] == 'X') {
                            if (entity.size() == 2) ok = false;
                            for (size_t j = 2; j < entity.size(); ++j) {
                                unsigned char c = static_cast<unsigned char>(entity[j]);
                                if (!std::isxdigit(c)) {
                                    ok = false;
                                    break;
                                }
                                cp = (cp << 4) |
                                     (std::isdigit(c) ? (c - '0') : (10 + ToLowerChar(c) - 'a'));
                            }
                        } else {
                            for (size_t j = 1; j < entity.size(); ++j) {
                                unsigned char c = static_cast<unsigned char>(entity[j]);
                                if (!std::isdigit(c)) {
                                    ok = false;
                                    break;
                                }
                                cp = cp * 10 + (c - '0');
                            }
                        }
                        if (ok && cp > 0 && cp < 128) {
                            out.push_back(static_cast<char>(cp));
                            i = semi;
                            continue;
                        }
                    }
                }
            }
            out.push_back(sv[i]);
        }
        return out;
    }

    static std::vector<HtmlAttribute> ParseTagAttributes(std::string_view tag_inner) {
        std::vector<HtmlAttribute> attrs;
        size_t pos = 0;
        // Skip tag name
        while (pos < tag_inner.size() &&
               !std::isspace(static_cast<unsigned char>(tag_inner[pos])) &&
               tag_inner[pos] != '/') {
            ++pos;
        }
        while (pos < tag_inner.size()) {
            while (pos < tag_inner.size() &&
                   (std::isspace(static_cast<unsigned char>(tag_inner[pos])) ||
                    tag_inner[pos] == '/')) {
                ++pos;
            }
            if (pos >= tag_inner.size()) {
                break;
            }
            const size_t name_start = pos;
            while (pos < tag_inner.size() &&
                   !std::isspace(static_cast<unsigned char>(tag_inner[pos])) &&
                   tag_inner[pos] != '=' && tag_inner[pos] != '/') {
                ++pos;
            }
            std::string name = ToLowerAscii(tag_inner.substr(name_start, pos - name_start));
            while (pos < tag_inner.size() &&
                   std::isspace(static_cast<unsigned char>(tag_inner[pos]))) {
                ++pos;
            }
            std::string value;
            if (pos < tag_inner.size() && tag_inner[pos] == '=') {
                ++pos;
                while (pos < tag_inner.size() &&
                       std::isspace(static_cast<unsigned char>(tag_inner[pos]))) {
                    ++pos;
                }
                if (pos < tag_inner.size() &&
                    (tag_inner[pos] == '"' || tag_inner[pos] == '\'')) {
                    const char quote = tag_inner[pos++];
                    const size_t val_start = pos;
                    const size_t val_end = tag_inner.find(quote, pos);
                    if (val_end == std::string_view::npos) {
                        value = DecodeHtmlEntities(tag_inner.substr(val_start));
                        pos = tag_inner.size();
                    } else {
                        value = DecodeHtmlEntities(tag_inner.substr(val_start, val_end - val_start));
                        pos = val_end + 1;
                    }
                } else {
                    const size_t val_start = pos;
                    while (pos < tag_inner.size() &&
                           !std::isspace(static_cast<unsigned char>(tag_inner[pos]))) {
                        ++pos;
                    }
                    value = DecodeHtmlEntities(tag_inner.substr(val_start, pos - val_start));
                }
            }
            if (!name.empty()) {
                attrs.push_back({std::move(name), std::move(value)});
            }
        }
        return attrs;
    }

    static std::optional<std::string_view> GetAttr(const std::vector<HtmlAttribute>& attrs,
                                                   std::string_view name) {
        for (const auto& attr : attrs) {
            if (attr.name == name) {
                return attr.value;
            }
        }
        return std::nullopt;
    }

    static bool ClassListContains(std::string_view class_attr, std::string_view token) {
        size_t pos = 0;
        while (pos < class_attr.size()) {
            while (pos < class_attr.size() &&
                   std::isspace(static_cast<unsigned char>(class_attr[pos]))) {
                ++pos;
            }
            if (pos >= class_attr.size()) {
                break;
            }
            const size_t start = pos;
            while (pos < class_attr.size() &&
                   !std::isspace(static_cast<unsigned char>(class_attr[pos]))) {
                ++pos;
            }
            if (class_attr.substr(start, pos - start) == token) {
                return true;
            }
        }
        return false;
    }

    static size_t FindTagEnd(std::string_view html, size_t tag_start) {
        char quote = 0;
        for (size_t i = tag_start + 1; i < html.size(); ++i) {
            const char c = html[i];
            if (quote != 0) {
                if (c == quote) {
                    quote = 0;
                }
            } else {
                if (c == '"' || c == '\'') {
                    quote = c;
                } else if (c == '>') {
                    return i;
                }
            }
        }
        return std::string_view::npos;
    }

    static std::string StripTagsAndCollapseSpace(std::string_view html) {
        std::string text;
        bool in_tag = false;
        char quote = 0;
        for (size_t i = 0; i < html.size(); ++i) {
            const char c = html[i];
            if (in_tag) {
                if (quote != 0) {
                    if (c == quote) quote = 0;
                } else if (c == '"' || c == '\'') {
                    quote = c;
                } else if (c == '>') {
                    in_tag = false;
                }
            } else if (c == '<') {
                in_tag = true;
            } else {
                text.push_back(c);
            }
        }
        const std::string decoded = DecodeHtmlEntities(text);
        std::string collapsed;
        collapsed.reserve(decoded.size());
        bool prev_space = true;
        for (unsigned char c : decoded) {
            if (std::isspace(c)) {
                if (!prev_space) {
                    collapsed.push_back(' ');
                    prev_space = true;
                }
            } else {
                collapsed.push_back(static_cast<char>(c));
                prev_space = false;
            }
        }
        if (!collapsed.empty() && collapsed.back() == ' ') {
            collapsed.pop_back();
        }
        return collapsed;
    }

    template <typename Fn>
    static void ForEachTag(std::string_view html, std::string_view tag_name, Fn&& callback) {
        size_t pos = 0;
        while (pos < html.size()) {
            const size_t open = html.find('<', pos);
            if (open == std::string_view::npos) {
                break;
            }
            const size_t close = FindTagEnd(html, open);
            if (close == std::string_view::npos) {
                break;
            }
            const std::string_view inner = html.substr(open + 1, close - open - 1);
            if (inner.size() >= tag_name.size() &&
                EqualsIgnoreCase(inner.substr(0, tag_name.size()), tag_name) &&
                (inner.size() == tag_name.size() ||
                 std::isspace(static_cast<unsigned char>(inner[tag_name.size()])) ||
                 inner[tag_name.size()] == '/')) {
                if (!callback(open, close, ParseTagAttributes(inner))) {
                    break;
                }
            }
            pos = close + 1;
        }
    }

    static std::string MergeQueryParams(const std::string& base_url,
                                        const UrlParts& parsed_base,
                                        const std::vector<std::pair<std::string, std::string>>& extra) {
        const auto [path, query] = SplitPathAndQuery(parsed_base.path_and_query);
        auto merged = ParseQueryParams(query);
        for (const auto& [k, v] : extra) {
            bool updated = false;
            for (auto& existing : merged) {
                if (existing.first == k) {
                    existing.second = v;
                    updated = true;
                    break;
                }
            }
            if (!updated) {
                merged.emplace_back(k, v);
            }
        }

        const size_t q_pos = base_url.find('?');
        const size_t hash_pos = base_url.find('#');
        const size_t cut = std::min(q_pos, hash_pos);
        std::string out = (cut == std::string::npos) ? base_url : base_url.substr(0, cut);
        if (!merged.empty()) {
            out.push_back('?');
            for (size_t i = 0; i < merged.size(); ++i) {
                if (i > 0) out.push_back('&');
                out.append(UrlEncode(merged[i].first));
                out.push_back('=');
                out.append(UrlEncode(merged[i].second));
            }
        }
        return out;
    }

    static ExtractedAction InspectDriveHtml(const std::string& at_url,
                                            const UrlParts& at_parts,
                                            const std::string& html_body,
                                            const UrlParseFn& parse_url,
                                            const ResolveRedirectFn& resolve_redirect) {
        ExtractedAction result;

        // 1. <form id="download-form">
        ForEachTag(html_body, "form", [&](size_t, size_t close, const auto& attrs) {
            const auto id = GetAttr(attrs, "id");
            if (!id || *id != "download-form") {
                return true;
            }
            const size_t form_end = FindIgnoreCase(html_body, "</form>", close + 1);
            const std::string_view form_inner =
                (form_end == std::string_view::npos)
                    ? std::string_view(html_body).substr(close + 1)
                    : std::string_view(html_body).substr(close + 1, form_end - (close + 1));

            const auto action_attr = GetAttr(attrs, "action");
            const std::string resolved_action =
                (action_attr && !action_attr->empty())
                    ? resolve_redirect(at_parts, std::string(*action_attr))
                    : at_url;
            const auto action_parts = parse_url(resolved_action);
            if (!action_parts || !IsHttpScheme(action_parts->scheme) ||
                !IsDriveHost(ToLowerAscii(action_parts->host))) {
                return true;
            }

            std::vector<std::pair<std::string, std::string>> inputs;
            ForEachTag(form_inner, "input", [&](size_t, size_t, const auto& in_attrs) {
                const auto name = GetAttr(in_attrs, "name");
                if (name && !name->empty()) {
                    const auto val = GetAttr(in_attrs, "value");
                    inputs.emplace_back(std::string(*name), val ? std::string(*val) : std::string{});
                }
                return true;
            });

            result.kind = ExtractedActionKind::kNextUrl;
            result.url = MergeQueryParams(resolved_action, *action_parts, inputs);
            return false;
        });
        if (result.kind != ExtractedActionKind::kNone) {
            return result;
        }

        // 2. <a href="..."> containing /uc? and confirm=
        ForEachTag(html_body, "a", [&](size_t, size_t, const auto& attrs) {
            const auto href = GetAttr(attrs, "href");
            if (href && ContainsIgnoreCase(*href, "/uc?") && ContainsIgnoreCase(*href, "confirm=")) {
                const std::string resolved = resolve_redirect(at_parts, std::string(*href));
                if (!resolved.empty()) {
                    result.kind = ExtractedActionKind::kNextUrl;
                    result.url = resolved;
                    return false;
                }
            }
            return true;
        });
        if (result.kind != ExtractedActionKind::kNone) {
            return result;
        }

        // 3. Error text from class uc-error-subcaption / uc-error-caption
        std::string subcaption_text;
        std::string caption_text;
        size_t pos = 0;
        while (pos < html_body.size()) {
            const size_t open = html_body.find('<', pos);
            if (open == std::string_view::npos) break;
            const size_t close = FindTagEnd(html_body, open);
            if (close == std::string_view::npos) break;
            const std::string_view inner = std::string_view(html_body).substr(open + 1, close - open - 1);
            if (!inner.empty() && inner[0] != '/') {
                size_t name_end = 0;
                while (name_end < inner.size() &&
                       !std::isspace(static_cast<unsigned char>(inner[name_end])) &&
                       inner[name_end] != '/') {
                    ++name_end;
                }
                const std::string_view tag = inner.substr(0, name_end);
                const auto attrs = ParseTagAttributes(inner);
                if (const auto cls = GetAttr(attrs, "class")) {
                    const bool is_sub = ClassListContains(*cls, "uc-error-subcaption");
                    const bool is_cap = ClassListContains(*cls, "uc-error-caption");
                    if (is_sub || is_cap) {
                        const std::string closing_tag = "</" + std::string(tag) + ">";
                        const size_t end_tag = FindIgnoreCase(html_body, closing_tag, close + 1);
                        const std::string_view content =
                            (end_tag == std::string_view::npos)
                                ? std::string_view(html_body).substr(close + 1)
                                : std::string_view(html_body).substr(close + 1, end_tag - (close + 1));
                        std::string extracted = StripTagsAndCollapseSpace(content);
                        if (!extracted.empty()) {
                            if (is_sub && subcaption_text.empty()) {
                                subcaption_text = std::move(extracted);
                            } else if (is_cap && caption_text.empty()) {
                                caption_text = std::move(extracted);
                            }
                        }
                    }
                }
            }
            pos = close + 1;
        }

        if (!subcaption_text.empty() || !caption_text.empty()) {
            result.kind = ExtractedActionKind::kRefused;
            result.refusal_code = "ERR_SITE_DRIVE_REFUSED";
            result.refusal_message = !subcaption_text.empty() ? subcaption_text : caption_text;
        }
        return result;
    }

    static ExtractedAction InspectMediaFireHtml(const UrlParts& at_parts,
                                                const std::string& html_body,
                                                const UrlParseFn& parse_url,
                                                const ResolveRedirectFn& resolve_redirect) {
        ExtractedAction result;
        ForEachTag(html_body, "a", [&](size_t, size_t, const auto& attrs) {
            const auto id = GetAttr(attrs, "id");
            if (!id || !EqualsIgnoreCase(*id, "downloadButton")) {
                return true;
            }
            const auto href = GetAttr(attrs, "href");
            if (!href || href->empty()) {
                return true;
            }
            const std::string resolved = resolve_redirect(at_parts, std::string(*href));
            const auto p = parse_url(resolved);
            if (p && IsHttpScheme(p->scheme) &&
                MatchesHostOrSubdomain(ToLowerAscii(p->host), "mediafire.com")) {
                result.kind = ExtractedActionKind::kNextUrl;
                result.url = resolved;
                return false;
            }
            return true;
        });
        return result;
    }

    static ExtractedAction InspectRapidgatorHtml(const UrlParts& at_parts,
                                                 const std::string& html_body,
                                                 const UrlParseFn& parse_url,
                                                 const ResolveRedirectFn& resolve_redirect) {
        ExtractedAction result;
        ForEachTag(html_body, "a", [&](size_t, size_t, const auto& attrs) {
            const auto href = GetAttr(attrs, "href");
            if (!href || href->empty()) {
                return true;
            }
            const std::string resolved = resolve_redirect(at_parts, std::string(*href));
            const auto p = parse_url(resolved);
            if (!p || !IsHttpScheme(p->scheme) || !IsRapidgatorHost(ToLowerAscii(p->host))) {
                return true;
            }
            const auto [path, query] = SplitPathAndQuery(p->path_and_query);
            if (IsRapidgatorFilePath(SplitPathSegments(path))) {
                result.kind = ExtractedActionKind::kNextUrl;
                result.url = resolved;
                return false;
            }
            return true;
        });
        return result;
    }

    static ExtractedAction InspectLuluStreamHtml(const std::string& at_url,
                                                 const UrlParts& at_parts,
                                                 const std::vector<std::string_view>& at_segments,
                                                 const std::string& html_body,
                                                 const UrlParseFn& parse_url,
                                                 const ResolveRedirectFn& resolve_redirect) {
        ExtractedAction result;
        if (at_segments.size() != 2 || at_segments[0] != "d") {
            return result;
        }

        const std::string_view seg = at_segments[1];
        if (IsLuluCode(seg)) {
            // /d/<code> -> look for <a href=...> ending in /d/<code>_{o,h,n,l}
            const std::string expected_prefix = "/d/" + std::string(seg) + "_";
            ForEachTag(html_body, "a", [&](size_t, size_t, const auto& attrs) {
                const auto href = GetAttr(attrs, "href");
                if (!href || href->empty()) {
                    return true;
                }
                const std::string resolved = resolve_redirect(at_parts, std::string(*href));
                const auto p = parse_url(resolved);
                if (!p || !IsHttpScheme(p->scheme)) {
                    return true;
                }
                const auto [p_path, p_query] = SplitPathAndQuery(p->path_and_query);
                if (p_path.size() == expected_prefix.size() + 1 &&
                    p_path.compare(0, expected_prefix.size(), expected_prefix) == 0) {
                    const char mode = p_path.back();
                    if (mode == 'o' || mode == 'h' || mode == 'n' || mode == 'l') {
                        result.kind = ExtractedActionKind::kNextUrl;
                        result.url = resolved;
                        return false;
                    }
                }
                return true;
            });
            return result;
        }

        // /d/<code>_<mode>
        const size_t underscore = seg.find('_');
        if (underscore == 12 && IsLuluCode(seg.substr(0, 12)) && underscore + 1 < seg.size()) {
            if (ContainsIgnoreCase(html_body, "data-sitekey")) {
                result.kind = ExtractedActionKind::kRefused;
                result.refusal_code = "ERR_SITE_NEEDS_BROWSER";
                result.refusal_message =
                    "This LuluStream page requires a browser CAPTCHA to download";
                return result;
            }

            // <form> with input name="op" value="download_orig"
            ForEachTag(html_body, "form", [&](size_t, size_t close, const auto& attrs) {
                const size_t form_end = FindIgnoreCase(html_body, "</form>", close + 1);
                const std::string_view form_inner =
                    (form_end == std::string_view::npos)
                        ? std::string_view(html_body).substr(close + 1)
                        : std::string_view(html_body).substr(close + 1, form_end - (close + 1));

                bool has_download_orig = false;
                std::vector<std::pair<std::string, std::string>> inputs;
                ForEachTag(form_inner, "input", [&](size_t, size_t, const auto& in_attrs) {
                    const auto name = GetAttr(in_attrs, "name");
                    const auto val = GetAttr(in_attrs, "value");
                    if (name && !name->empty()) {
                        if (*name == "op" && val && *val == "download_orig") {
                            has_download_orig = true;
                        }
                        inputs.emplace_back(std::string(*name),
                                            val ? std::string(*val) : std::string{});
                    }
                    return true;
                });

                if (!has_download_orig) {
                    return true;
                }

                const auto action_attr = GetAttr(attrs, "action");
                const std::string resolved_action =
                    (action_attr && !action_attr->empty())
                        ? resolve_redirect(at_parts, std::string(*action_attr))
                        : at_url;

                std::string body;
                for (size_t i = 0; i < inputs.size(); ++i) {
                    if (i > 0) body.push_back('&');
                    body.append(UrlEncode(inputs[i].first));
                    body.push_back('=');
                    body.append(UrlEncode(inputs[i].second));
                }

                result.kind = ExtractedActionKind::kFormPost;
                result.url = resolved_action;
                result.form_body = std::move(body);
                return false;
            });
            if (result.kind != ExtractedActionKind::kNone) {
                return result;
            }

            // <a href=...> containing <code>_<mode> on non-Lulu host
            ForEachTag(html_body, "a", [&](size_t, size_t, const auto& attrs) {
                const auto href = GetAttr(attrs, "href");
                if (!href || href->empty()) {
                    return true;
                }
                const std::string resolved = resolve_redirect(at_parts, std::string(*href));
                const auto p = parse_url(resolved);
                if (p && IsHttpScheme(p->scheme) && !IsLuluStreamHost(ToLowerAscii(p->host)) &&
                    resolved.find(seg) != std::string::npos) {
                    result.kind = ExtractedActionKind::kNextUrl;
                    result.url = resolved;
                    return false;
                }
                return true;
            });
        }

        return result;
    }
};

}  // namespace radium::brisk::sites
