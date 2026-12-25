// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Native C++20 Stream Worker Executable (N_m3u8DL-RE Compatible + YouTube/Site Extractor)
// Supports:
//   - @args.rsp response file parsing with quoted arguments
//   - HLS (#EXTM3U Master & Media playlists, #EXT-X-MEDIA Audio/Subtitles, #EXT-X-MAP, #EXT-X-KEY AES-128)
//   - MPEG-DASH (<MPD> AdaptationSet, Representation, SegmentTemplate, SegmentTimeline, BaseURL)
//   - YouTube & Site Extraction (YOUTUBE_STREAM descriptors, ytInitialPlayerResponse HTML/JSON extraction,
//     separate adaptive Video+Audio stream downloading & FFmpeg muxing, and external yt-dlp worker delegation)
//   - DRM detection (SAMPLE-AES, CENC, Widevine, PlayReady, FairPlay) & meta.json emission
//   - Multi-threaded HTTP/HTTPS segment downloading via Radium's HttpClient
//   - Native in-process AES-128-CBC segment decryption (OpenSSL EVP / Windows CNG BCrypt)
//   - FFmpeg container muxing (-M format=mp4|mkv:muxer=ffmpeg)

#include "brisk_engine/http_client.hpp"
#include "common/json_mini.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <mutex>
#include <regex>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#include <bcrypt.h>
#else
#include <fcntl.h>
#include <openssl/evp.h>
#ifdef __GLIBC__
#include <malloc.h>
#endif
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace {

struct WorkerOptions {
    std::string input;
    std::string base_url;
    std::filesystem::path tmp_dir{"./tmp"};
    std::filesystem::path save_dir{"."};
    std::string save_name{"output"};
    uint32_t thread_count{32};
    uint32_t download_retry_count{5};
    uint32_t http_request_timeout_ms{30000};
    uint64_t max_speed_kbps{0};
    bool skip_download{false};
    bool write_meta_json{true};
    bool del_after_done{true};
    std::string sub_format{"SRT"};
    std::string ffmpeg_binary_path{"ffmpeg"};
    std::string select_video{"best"};
    std::string select_audio{"all"};
    std::string select_subtitle{"all"};
    std::string mux_format{"mp4"};
    bool drop_video{false};
    bool drop_audio{false};
    bool allow_loopback{false};
    std::string custom_hls_method;
    std::string custom_hls_key;
    std::map<std::string, std::string> headers;
    uint32_t live_record_limit_sec{0};
    bool live_real_time_merge{false};
    bool live_keep_segments{false};
    bool skip_unavailable{false};
};

struct SegmentItem {
    uint32_t index{0};
    uint64_t media_seq{0};
    std::string url;
    double duration{2.0};
    bool encrypted{false};
    std::string method{"NONE"};
    std::string key_uri;
    std::string iv_hex;
    bool has_byte_range{false};
    uint64_t byte_range_len{0};
    uint64_t byte_range_offset{0};
    bool discontinuity{false};
    std::string init_url;
};

struct TrackItem {
    std::string id;
    std::string media_type{"VIDEO"}; // VIDEO, AUDIO, SUBTITLES
    std::string group_id;
    std::string language{"und"};
    std::string name;
    std::string codecs{"avc1.64001f"};
    std::string resolution;
    uint64_t bandwidth{1000000};
    double frame_rate{30.0};
    double duration_sec{0.0};
    bool encrypted{false};
    std::string encryption_method{"NONE"};
    std::string playlist_url;
    std::string init_url;
    std::vector<SegmentItem> segments;
};

struct ManifestMeta {
    std::string url;
    bool is_live{false};
    bool drm_protected{false};
    std::string drm_system;
    std::vector<TrackItem> tracks;
};

std::string Trim(std::string_view sv) {
    while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t' || sv.front() == '\r' || sv.front() == '\n')) {
        sv.remove_prefix(1);
    }
    while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t' || sv.back() == '\r' || sv.back() == '\n')) {
        sv.remove_suffix(1);
    }
    return std::string(sv);
}

std::string ToLower(std::string_view sv) {
    std::string s(sv);
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string ToUpper(std::string_view sv) {
    std::string s(sv);
    for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

std::string StripGooglevideoRangeParams(const std::string& url) {
    if (url.find("googlevideo.com") == std::string::npos && url.find("/videoplayback") == std::string::npos) {
        return url;
    }
    auto qpos = url.find('?');
    if (qpos == std::string::npos) return url;
    std::string base = url.substr(0, qpos);
    std::string query = url.substr(qpos + 1);

    // Parse signed parameter keys from sparams and lsparams so we never strip signed fields
    std::set<std::string> signed_params;
    auto extract_signed = [&](const std::string& key_name) {
        auto p = query.find(key_name + "=");
        if (p != std::string::npos) {
            auto val_start = p + key_name.size() + 1;
            auto val_end = query.find('&', val_start);
            std::string raw_val = (val_end == std::string::npos)
                ? query.substr(val_start)
                : query.substr(val_start, val_end - val_start);
            std::istringstream vss(raw_val);
            std::string item;
            while (std::getline(vss, item, ',')) {
                if (!item.empty()) signed_params.insert(item);
            }
        }
    };
    extract_signed("sparams");
    extract_signed("lsparams");

    std::ostringstream kept;
    bool first = true;
    std::istringstream qss(query);
    std::string pair;
    while (std::getline(qss, pair, '&')) {
        if (pair.empty()) continue;
        auto eq = pair.find('=');
        std::string key = (eq == std::string::npos) ? pair : pair.substr(0, eq);
        // Strip chunk/range/buffer/alr/ump parameters unless explicitly covered by the signature
        if (key == "range" || key == "rn" || key == "rbuf" || key == "ump" || key == "srfvp" || key == "alr") {
            if (signed_params.find(key) == signed_params.end()) {
                continue;
            }
        }
        if (!first) kept << "&";
        kept << pair;
        first = false;
    }
    std::string qs = kept.str();
    return qs.empty() ? base : (base + "?" + qs);
}

std::vector<std::string> SplitShellLine(const std::string& line) {
    std::vector<std::string> tokens;
    std::string cur;
    bool in_quotes = false;
    for (size_t i = 0; i < line.size(); ++i) {
        char c = line[i];
        if (c == '\\' && i + 1 < line.size() && (line[i + 1] == '"' || line[i + 1] == '\\')) {
            cur.push_back(line[++i]);
        } else if (c == '"') {
            in_quotes = !in_quotes;
        } else if (!in_quotes && (c == ' ' || c == '\t')) {
            if (!cur.empty()) {
                tokens.push_back(cur);
                cur.clear();
            }
        } else {
            cur.push_back(c);
        }
    }
    if (!cur.empty()) tokens.push_back(cur);
    return tokens;
}

WorkerOptions ParseWorkerArgs(int argc, char* argv[]) {
    std::vector<std::string> expanded;
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg.size() > 1 && arg.front() == '@') {
            std::filesystem::path rsp_path(arg.substr(1));
            std::ifstream ifs(rsp_path);
            if (!ifs) {
                std::cerr << "ERROR: Response file not found: " << rsp_path.string() << "\n";
                std::exit(2);
            }
            std::string ln;
            while (std::getline(ifs, ln)) {
                ln = Trim(ln);
                if (ln.empty() || ln.front() == '#') continue;
                auto toks = SplitShellLine(ln);
                expanded.insert(expanded.end(), toks.begin(), toks.end());
            }
        } else {
            expanded.push_back(arg);
        }
    }

    for (const auto& tok : expanded) {
        if (tok == "--version" || tok == "-v") {
            std::cout << "N_m3u8DL-RE (Radium Stream Worker v0.3.0 / N_m3u8DL-RE v0.3.0-beta CLI contract)\n";
            std::exit(0);
        }
        if (tok == "--help" || tok == "-h") {
            std::cout << "N_m3u8DL-RE v0.3.0 --auto-select --ffmpeg-binary-path --skip-download --write-meta-json\n";
            std::exit(0);
        }
    }

    WorkerOptions opts;
    for (size_t i = 0; i < expanded.size();) {
        const std::string& tok = expanded[i];
        if (tok == "--no-config" || tok == "--no-ansi-color" || tok == "--disable-update-check" ||
            tok == "-mt" || tok == "--concurrent-download" || tok == "--no-log" || tok == "--auto-select") {
            ++i;
        } else if (tok == "--skip-download") {
            opts.skip_download = true;
            ++i;
        } else if (tok == "--write-meta-json") {
            opts.write_meta_json = true;
            ++i;
        } else if (tok == "--del-after-done") {
            if (i + 1 < expanded.size() && (ToLower(expanded[i + 1]) == "true" || ToLower(expanded[i + 1]) == "false")) {
                opts.del_after_done = (ToLower(expanded[i + 1]) == "true");
                i += 2;
            } else {
                opts.del_after_done = true;
                ++i;
            }
        } else if (tok == "--vod-select-parts" || tok == "--check-segments-count" || tok == "--auto-subtitle-fix") {
            if (i + 1 < expanded.size() && (ToLower(expanded[i + 1]) == "true" || ToLower(expanded[i + 1]) == "false")) {
                i += 2;
            } else {
                ++i;
            }
        } else if (tok == "--download-retry-count" && i + 1 < expanded.size()) {
            try { opts.download_retry_count = static_cast<uint32_t>(std::stoul(expanded[i + 1])); } catch (const std::exception&) {}
            i += 2;
        } else if (tok == "--http-request-timeout" && i + 1 < expanded.size()) {
            try {
                uint32_t sec = static_cast<uint32_t>(std::stoul(expanded[i + 1]));
                opts.http_request_timeout_ms = sec > 0 ? (sec * 1000) : 30000;
            } catch (const std::exception&) {}
            i += 2;
        } else if ((tok == "-R" || tok == "--max-speed") && i + 1 < expanded.size()) {
            std::string val = expanded[i + 1];
            uint64_t multiplier = 1;
            if (!val.empty() && (val.back() == 'k' || val.back() == 'K')) {
                multiplier = 1000;
                val.pop_back();
            } else if (!val.empty() && (val.back() == 'm' || val.back() == 'M')) {
                multiplier = 1000000;
                val.pop_back();
            }
            try { opts.max_speed_kbps = (std::stoull(val) * multiplier) / 1000; } catch (const std::exception&) {}
            i += 2;
        } else if (tok == "--sub-format" && i + 1 < expanded.size()) {
            opts.sub_format = ToUpper(expanded[i + 1]);
            i += 2;
        } else if (tok == "--live-record-limit" && i + 1 < expanded.size()) {
            std::string val = expanded[i + 1];
            uint32_t limit_sec = 0;
            std::vector<std::string> parts;
            std::stringstream pss(val);
            std::string pitem;
            while (std::getline(pss, pitem, ':')) {
                parts.push_back(pitem);
            }
            if (parts.size() == 3) {
                try {
                    limit_sec = std::stoul(parts[0]) * 3600 + std::stoul(parts[1]) * 60 + std::stoul(parts[2]);
                } catch (const std::exception&) {}
            } else if (parts.size() == 2) {
                try {
                    limit_sec = std::stoul(parts[0]) * 60 + std::stoul(parts[1]);
                } catch (const std::exception&) {}
            } else if (!parts.empty()) {
                try {
                    limit_sec = std::stoul(parts[0]);
                } catch (const std::exception&) {}
            }
            opts.live_record_limit_sec = limit_sec;
            i += 2;
        } else if (tok == "--live-real-time-merge") {
            opts.live_real_time_merge = true;
            ++i;
        } else if (tok == "--live-keep-segments") {
            opts.live_keep_segments = true;
            ++i;
        } else if (tok == "--live-pipe-mux") {
            ++i;
        } else if (tok == "--skip-unavailable") {
            opts.skip_unavailable = true;
            ++i;
        } else if (tok == "--ui-language") {
            i += 2;
        } else if (tok == "--base-url" && i + 1 < expanded.size()) {
            opts.base_url = expanded[i + 1];
            i += 2;
        } else if (tok == "--tmp-dir" && i + 1 < expanded.size()) {
            opts.tmp_dir = expanded[i + 1];
            i += 2;
        } else if (tok == "--save-dir" && i + 1 < expanded.size()) {
            opts.save_dir = expanded[i + 1];
            i += 2;
        } else if (tok == "--save-name" && i + 1 < expanded.size()) {
            opts.save_name = expanded[i + 1];
            i += 2;
        } else if (tok == "--thread-count" && i + 1 < expanded.size()) {
            opts.thread_count = static_cast<uint32_t>(std::stoul(expanded[i + 1]));
            i += 2;
        } else if (tok == "--ffmpeg-binary-path" && i + 1 < expanded.size()) {
            opts.ffmpeg_binary_path = expanded[i + 1];
            i += 2;
        } else if ((tok == "-sv" || tok == "--select-video") && i + 1 < expanded.size()) {
            opts.select_video = expanded[i + 1];
            i += 2;
        } else if ((tok == "-sa" || tok == "--select-audio") && i + 1 < expanded.size()) {
            opts.select_audio = expanded[i + 1];
            i += 2;
        } else if ((tok == "-ss" || tok == "--select-subtitle") && i + 1 < expanded.size()) {
            opts.select_subtitle = expanded[i + 1];
            i += 2;
        } else if (tok == "--custom-hls-method" && i + 1 < expanded.size()) {
            opts.custom_hls_method = expanded[i + 1];
            i += 2;
        } else if (tok == "--custom-hls-key" && i + 1 < expanded.size()) {
            opts.custom_hls_key = expanded[i + 1];
            i += 2;
        } else if ((tok == "-M" || tok == "--mux-after-done") && i + 1 < expanded.size()) {
            std::string mux_s = expanded[i + 1];
            if (mux_s.find("format=mkv") != std::string::npos) opts.mux_format = "mkv";
            else if (mux_s.find("format=m4a") != std::string::npos) opts.mux_format = "m4a";
            else if (mux_s.find("format=mp3") != std::string::npos) opts.mux_format = "mp3";
            else if (mux_s.find("format=webm") != std::string::npos) opts.mux_format = "webm";
            else if (mux_s.find("format=ts") != std::string::npos) opts.mux_format = "ts";
            else opts.mux_format = "mp4";

            auto bp_pos = mux_s.find("bin_path=");
            if (bp_pos != std::string::npos) {
                std::string bp = mux_s.substr(bp_pos + 9);
                if (!bp.empty() && bp.front() == '"') {
                    bp.erase(0, 1);
                    auto qend = bp.find('"');
                    if (qend != std::string::npos) bp = bp.substr(0, qend);
                } else {
                    auto kpos = bp.find(":keep=");
                    if (kpos != std::string::npos) bp = bp.substr(0, kpos);
                }
                std::string unescaped;
                for (size_t k = 0; k < bp.size(); ++k) {
                    if (bp[k] == '\\' && k + 1 < bp.size() && (bp[k + 1] == ':' || bp[k + 1] == '\\')) {
                        unescaped.push_back(bp[++k]);
                    } else {
                        unescaped.push_back(bp[k]);
                    }
                }
                std::error_code ec;
                if (!unescaped.empty() && std::filesystem::exists(unescaped, ec)) {
                    opts.ffmpeg_binary_path = unescaped;
                }
            }
            i += 2;
        } else if (tok == "--drop-video") {
            opts.drop_video = true;
            ++i;
        } else if (tok == "--drop-audio") {
            opts.drop_audio = true;
            ++i;
        } else if (tok == "--allow-loopback") {
            opts.allow_loopback = true;
            ++i;
        } else if ((tok == "-H" || tok == "--header") && i + 1 < expanded.size()) {
            std::string hdr = expanded[i + 1];
            auto colon = hdr.find(':');
            if (colon != std::string::npos) {
                opts.headers[Trim(hdr.substr(0, colon))] = Trim(hdr.substr(colon + 1));
            }
            i += 2;
        } else if (!tok.empty() && tok.front() != '-' && opts.input.empty()) {
            opts.input = tok;
            ++i;
        } else {
            ++i;
        }
    }

    const char* env_radium = std::getenv("RADIUM_ALLOW_LOOPBACK");
    const char* env_lb1 = std::getenv("FLUX_ALLOW_LOOPBACK");
    const char* env_lb2 = std::getenv("OPENIDM_ALLOW_LOOPBACK");
    if ((env_radium && std::string(env_radium) == "1") ||
        (env_lb1 && std::string(env_lb1) == "1") ||
        (env_lb2 && std::string(env_lb2) == "1")) {
        opts.allow_loopback = true;
    }

    return opts;
}

std::string ResolveUrl(const std::string& base_url, const std::string& rel) {
    if (rel.rfind("http://", 0) == 0 || rel.rfind("https://", 0) == 0) {
        return rel;
    }
    auto qpos = base_url.find('?');
    std::string clean_base = (qpos == std::string::npos) ? base_url : base_url.substr(0, qpos);
    auto scheme_pos = clean_base.find("://");
    if (scheme_pos == std::string::npos) {
        std::filesystem::path bp(clean_base);
        return (bp.parent_path() / rel).string();
    }
    auto first_slash = clean_base.find('/', scheme_pos + 3);
    std::string origin = (first_slash == std::string::npos) ? clean_base : clean_base.substr(0, first_slash);
    if (!rel.empty() && rel.front() == '/') {
        return origin + rel;
    }
    auto last_slash = clean_base.find_last_of('/');
    if (last_slash != std::string::npos && last_slash >= scheme_pos + 3) {
        return clean_base.substr(0, last_slash + 1) + rel;
    }
    return origin + "/" + rel;
}

bool FetchBytes(
    const std::string& url_or_path,
    const std::map<std::string, std::string>& headers,
    std::vector<uint8_t>& out_bytes,
    std::string& out_resolved_url,
    bool allow_loopback = false,
    bool is_manifest_input = false,
    uint32_t timeout_ms = 30000,
    int* out_status = nullptr,
    int* out_retry_after_sec = nullptr) {

    std::error_code ec;
    std::filesystem::path p(url_or_path);
    if (is_manifest_input && std::filesystem::exists(p, ec) && std::filesystem::is_regular_file(p, ec)) {
        std::ifstream ifs(p, std::ios::binary);
        if (!ifs) return false;
        out_bytes.assign((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
        out_resolved_url = std::filesystem::weakly_canonical(p, ec).string();
        return true;
    }

    out_bytes.clear();
    std::string cached_doh_url;
    std::string host_key;
    if (!allow_loopback && (url_or_path.rfind("http://", 0) == 0 || url_or_path.rfind("https://", 0) == 0)) {
        if (auto pu = radium::brisk::HttpClient::ParseUrl(url_or_path); pu.ok() && !pu.value->is_loopback_or_private) {
            host_key = ToLower(pu.value->host);
        }
    }

    static std::mutex s_doh_host_mu;
    static std::unordered_map<std::string, std::string> s_doh_host_cache;
    if (!host_key.empty()) {
        std::lock_guard<std::mutex> lk(s_doh_host_mu);
        auto it = s_doh_host_cache.find(host_key);
        if (it != s_doh_host_cache.end()) {
            cached_doh_url = it->second;
        }
    }

    auto try_get = [&](const std::string& doh_url, radium::Result<radium::brisk::HttpResponseMeta>& out_res) -> bool {
        out_bytes.clear();
        std::atomic<bool> cancel{false};
        bool has_cl = false;
        uint64_t expected_cl = 0;
        radium::brisk::HttpNetworkOptions net_opts;
        net_opts.doh_url = doh_url;
        out_res = radium::brisk::HttpClient::PerformGet(
            url_or_path,
            headers,
            std::nullopt,
            std::nullopt,
            timeout_ms,
            allow_loopback,
            cancel,
            [&](const radium::brisk::HttpResponseMeta& meta) -> bool {
                out_resolved_url = meta.final_url;
                if (out_status) *out_status = meta.status_code;
                if (out_retry_after_sec) *out_retry_after_sec = meta.retry_after_sec;
                has_cl = meta.has_content_length;
                expected_cl = meta.content_length;
                return true;
            },
            [&](const uint8_t* data, size_t len) -> bool {
                out_bytes.insert(out_bytes.end(), data, data + len);
                return true;
            },
            net_opts);
        if (!out_res.ok()) return false;
        if (has_cl && out_bytes.size() != expected_cl) return false;
        return true;
    };

    radium::Result<radium::brisk::HttpResponseMeta> res = radium::Result<radium::brisk::HttpResponseMeta>::Err("ERR_INIT", "");
    if (try_get(cached_doh_url, res)) {
        return true;
    }

    const std::string err_code = res.error ? res.error->code : "";
    const bool doh_eligible = !host_key.empty() &&
        (err_code == "ERR_NET_UNSAFE_HOST" ||
         err_code == "ERR_NET_DNS" ||
         err_code == "ERR_NET_DNS_FAILED" ||
         err_code == "ERR_NET_CONNECT" ||
         err_code == "ERR_NET_CONNECTION_RESET" ||
         err_code == "ERR_NET_TIMEOUT");
    if (doh_eligible) {
        static constexpr const char* kFallbackDohEndpoints[] = {
            "https://cloudflare-dns.com/dns-query",
            "https://dns.google/dns-query"
        };
        for (const char* ep : kFallbackDohEndpoints) {
            if (cached_doh_url == ep) continue;
            if (try_get(ep, res)) {
                std::lock_guard<std::mutex> lk(s_doh_host_mu);
                s_doh_host_cache[host_key] = ep;
                return true;
            }
        }
    }

    if (res.error && !res.error->message.empty()) {
        static std::mutex s_cerr_mu;
        std::lock_guard<std::mutex> lk(s_cerr_mu);
        std::cerr << "WARN: Fetch failed [" << res.error->code << "] " << res.error->message << "\n";
    }
    return false;
}

bool FetchBytesWithRetry(
    const std::string& url_or_path,
    const std::map<std::string, std::string>& headers,
    std::vector<uint8_t>& out_bytes,
    std::string& out_resolved_url,
    uint32_t retry_count = 3,
    uint32_t timeout_ms = 30000,
    bool allow_loopback = false,
    bool is_manifest_input = false,
    const std::atomic<bool>* cancel_flag = nullptr) {

    int last_status = 0;
    int last_retry_after_sec = 0;
    for (uint32_t attempt = 0; attempt <= retry_count; ++attempt) {
        if (cancel_flag && cancel_flag->load()) return false;
        if (attempt > 0) {
            uint32_t backoff = std::min<uint32_t>(3000, 200 * (1 << (attempt - 1)));
            if ((last_status == 429 || last_status == 503) && last_retry_after_sec > 0) {
                backoff = static_cast<uint32_t>(std::min<int>(last_retry_after_sec, 60)) * 1000u;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(backoff));
        }
        last_status = 0;
        last_retry_after_sec = 0;
        if (FetchBytes(url_or_path, headers, out_bytes, out_resolved_url, allow_loopback, is_manifest_input, timeout_ms,
                       &last_status, &last_retry_after_sec)) {
            return true;
        }
        if (last_status == 401 || last_status == 403 || last_status == 404 || last_status == 410) {
            return false;
        }
    }
    return false;
}

std::map<std::string, std::string> ParseM3u8Attributes(const std::string& attr_line) {
    std::map<std::string, std::string> attrs;
    static const std::regex kAttrRe(R"(([A-Z0-9-]+)=("[^"]*"|[^,]*))");
    auto begin = std::sregex_iterator(attr_line.begin(), attr_line.end(), kAttrRe);
    auto end = std::sregex_iterator();
    for (auto it = begin; it != end; ++it) {
        std::string k = (*it)[1].str();
        std::string v = (*it)[2].str();
        if (v.size() >= 2 && v.front() == '"' && v.back() == '"') {
            v = v.substr(1, v.size() - 2);
        }
        attrs[k] = v;
    }
    return attrs;
}

void ParseHlsMediaPlaylist(const std::string& text, const std::string& playlist_url, TrackItem& track, bool& out_is_live) {
    out_is_live = (text.find("#EXT-X-ENDLIST") == std::string::npos);
    bool encrypted = false;
    std::string enc_method = "NONE";
    std::string key_uri;
    std::string key_iv;
    uint64_t media_sequence = 0;
    double total_dur = 0.0;
    double cur_dur = 2.0;
    bool pending_discontinuity = false;
    bool has_byterange = false;
    uint64_t byterange_len = 0;
    uint64_t byterange_offset = 0;
    uint64_t running_byterange_offset = 0;
    std::string cur_init_url;

    std::istringstream iss(text);
    std::string raw_line;
    while (std::getline(iss, raw_line)) {
        std::string ln = Trim(raw_line);
        if (ln.empty()) continue;

        if (ln.rfind("#EXT-X-MEDIA-SEQUENCE:", 0) == 0) {
            try {
                media_sequence = std::stoull(ln.substr(22));
            } catch (const std::exception&) {
                media_sequence = 0;
            }
        } else if (ln.rfind("#EXT-X-DISCONTINUITY", 0) == 0 && ln.rfind("#EXT-X-DISCONTINUITY-SEQUENCE", 0) != 0) {
            pending_discontinuity = true;
        } else if (ln.rfind("#EXT-X-BYTERANGE:", 0) == 0) {
            std::string br = Trim(ln.substr(17));
            auto at = br.find('@');
            try {
                byterange_len = std::stoull(at == std::string::npos ? br : br.substr(0, at));
                if (at != std::string::npos) {
                    byterange_offset = std::stoull(br.substr(at + 1));
                } else {
                    byterange_offset = running_byterange_offset;
                }
                running_byterange_offset = byterange_offset + byterange_len;
                has_byterange = (byterange_len > 0);
            } catch (const std::exception&) {
                has_byterange = false;
            }
        } else if (ln.rfind("#EXT-X-MAP:", 0) == 0) {
            auto attrs = ParseM3u8Attributes(ln.substr(11));
            if (attrs.count("URI")) {
                cur_init_url = ResolveUrl(playlist_url, attrs["URI"]);
                if (track.init_url.empty()) track.init_url = cur_init_url;
            }
        } else if (ln.rfind("#EXT-X-KEY:", 0) == 0) {
            auto attrs = ParseM3u8Attributes(ln.substr(11));
            std::string m = ToUpper(attrs.count("METHOD") ? attrs["METHOD"] : "NONE");
            std::replace(m.begin(), m.end(), '-', '_');
            if (m != "NONE") {
                encrypted = true;
                enc_method = m;
                if (attrs.count("URI")) key_uri = ResolveUrl(playlist_url, attrs["URI"]);
                if (attrs.count("IV")) key_iv = attrs["IV"];
            } else {
                encrypted = false;
                enc_method = "NONE";
            }
        } else if (ln.rfind("#EXTINF:", 0) == 0) {
            std::string val = ln.substr(8);
            auto comma = val.find(',');
            if (comma != std::string::npos) val = val.substr(0, comma);
            try { cur_dur = std::stod(val); } catch (const std::exception&) { cur_dur = 2.0; }
        } else if (ln.front() != '#') {
            SegmentItem seg;
            uint32_t seg_idx = static_cast<uint32_t>(track.segments.size());
            seg.index = seg_idx;
            seg.media_seq = media_sequence + seg_idx;
            seg.url = ResolveUrl(playlist_url, ln);
            seg.duration = cur_dur;
            seg.encrypted = encrypted;
            seg.method = enc_method;
            seg.key_uri = key_uri;
            seg.discontinuity = pending_discontinuity;
            pending_discontinuity = false;
            seg.init_url = cur_init_url;
            if (has_byterange) {
                seg.has_byte_range = true;
                seg.byte_range_len = byterange_len;
                seg.byte_range_offset = byterange_offset;
                has_byterange = false;
            }
            if (encrypted && enc_method == "AES_128") {
                if (!key_iv.empty()) {
                    seg.iv_hex = key_iv;
                } else {
                    uint64_t seq_num = seg.media_seq;
                    char iv_buf[33];
                    std::snprintf(iv_buf, sizeof(iv_buf), "0000000000000000%016llX", static_cast<unsigned long long>(seq_num));
                    seg.iv_hex = iv_buf;
                }
            } else {
                seg.iv_hex = key_iv;
            }
            track.segments.push_back(std::move(seg));
            total_dur += cur_dur;
        }
    }
    track.duration_sec = total_dur;
    track.encrypted = encrypted;
    track.encryption_method = enc_method;
}

double ParseIso8601DurationSec(const std::string& str) {
    if (str.empty() || str[0] != 'P') return 0.0;
    double total_sec = 0.0;
    double cur_val = 0.0;
    bool in_time = false;
    for (size_t i = 1; i < str.size(); ++i) {
        char c = str[i];
        if (c == 'T') {
            in_time = true;
        } else if ((c >= '0' && c <= '9') || c == '.') {
            size_t end_idx = i;
            while (end_idx < str.size() && ((str[end_idx] >= '0' && str[end_idx] <= '9') || str[end_idx] == '.')) {
                ++end_idx;
            }
            try {
                cur_val = std::stod(str.substr(i, end_idx - i));
            } catch (const std::exception&) {
                cur_val = 0.0;
            }
            i = end_idx - 1;
        } else if (c == 'H') {
            total_sec += cur_val * 3600.0;
            cur_val = 0.0;
        } else if (c == 'M') {
            total_sec += in_time ? (cur_val * 60.0) : (cur_val * 86400.0 * 30.0);
            cur_val = 0.0;
        } else if (c == 'S') {
            total_sec += cur_val;
            cur_val = 0.0;
        }
    }
    return total_sec;
}

std::string_view XmlLocalName(std::string_view name) {
    auto colon = name.rfind(':');
    return (colon == std::string_view::npos) ? name : name.substr(colon + 1);
}

std::string UnescapeXmlEntities(std::string_view sv) {
    std::string out;
    out.reserve(sv.size());
    for (size_t i = 0; i < sv.size(); ++i) {
        if (sv[i] == '&') {
            auto semi = sv.find(';', i + 1);
            if (semi != std::string_view::npos && semi - i <= 12) {
                std::string_view ent = sv.substr(i + 1, semi - i - 1);
                if (ent == "amp") { out.push_back('&'); i = semi; continue; }
                if (ent == "lt") { out.push_back('<'); i = semi; continue; }
                if (ent == "gt") { out.push_back('>'); i = semi; continue; }
                if (ent == "quot") { out.push_back('"'); i = semi; continue; }
                if (ent == "apos") { out.push_back('\''); i = semi; continue; }
                if (!ent.empty() && ent[0] == '#') {
                    unsigned long cp = 0;
                    try {
                        if (ent.size() > 1 && (ent[1] == 'x' || ent[1] == 'X')) {
                            cp = std::stoul(std::string(ent.substr(2)), nullptr, 16);
                        } else {
                            cp = std::stoul(std::string(ent.substr(1)), nullptr, 10);
                        }
                        if (cp > 0 && cp < 0x80) {
                            out.push_back(static_cast<char>(cp));
                            i = semi;
                            continue;
                        }
                    } catch (const std::exception&) {}
                }
            }
        }
        out.push_back(sv[i]);
    }
    return out;
}

struct XmlNode {
    std::string tag;
    std::map<std::string, std::string> attrs;
    std::string text;
    std::vector<std::unique_ptr<XmlNode>> children;

    std::string GetAttr(std::string_view name) const {
        auto it = attrs.find(std::string(name));
        return (it != attrs.end()) ? it->second : std::string{};
    }

    const XmlNode* FindChild(std::string_view local_tag) const {
        for (const auto& c : children) {
            if (c->tag == local_tag) return c.get();
        }
        return nullptr;
    }
};

std::unique_ptr<XmlNode> ParseXmlDom(std::string_view xml) {
    auto root = std::make_unique<XmlNode>();
    root->tag = "__root__";
    std::vector<XmlNode*> stack;
    stack.push_back(root.get());

    const size_t n = xml.size();
    size_t i = 0;
    while (i < n) {
        size_t lt = xml.find('<', i);
        if (lt == std::string_view::npos) {
            if (i < n && !stack.empty()) {
                stack.back()->text += UnescapeXmlEntities(xml.substr(i));
            }
            break;
        }
        if (lt > i && !stack.empty()) {
            stack.back()->text += UnescapeXmlEntities(xml.substr(i, lt - i));
        }

        // XML Comment: <!-- ... -->
        if (xml.substr(lt, 4) == "<!--") {
            size_t end = xml.find("-->", lt + 4);
            i = (end == std::string_view::npos) ? n : (end + 3);
            continue;
        }
        // CDATA: <![CDATA[ ... ]]>
        if (xml.substr(lt, 9) == "<![CDATA[") {
            size_t end = xml.find("]]>", lt + 9);
            if (end == std::string_view::npos) break;
            if (!stack.empty()) {
                stack.back()->text.append(xml.substr(lt + 9, end - (lt + 9)));
            }
            i = end + 3;
            continue;
        }
        // Processing instruction <? ... ?> or declaration <! ... >
        if (lt + 1 < n && (xml[lt + 1] == '?' || xml[lt + 1] == '!')) {
            size_t end = (xml[lt + 1] == '?') ? xml.find("?>", lt + 2) : xml.find('>', lt + 2);
            i = (end == std::string_view::npos) ? n : (end + (xml[lt + 1] == '?' ? 2 : 1));
            continue;
        }

        // Closing tag: </name>
        if (lt + 1 < n && xml[lt + 1] == '/') {
            size_t gt = xml.find('>', lt + 2);
            if (gt == std::string_view::npos) break;
            std::string_view raw_name = xml.substr(lt + 2, gt - (lt + 2));
            while (!raw_name.empty() && std::isspace(static_cast<unsigned char>(raw_name.back()))) {
                raw_name.remove_suffix(1);
            }
            while (!raw_name.empty() && std::isspace(static_cast<unsigned char>(raw_name.front()))) {
                raw_name.remove_prefix(1);
            }
            std::string_view local = XmlLocalName(raw_name);
            for (size_t k = stack.size(); k > 1; --k) {
                if (stack[k - 1]->tag == local) {
                    stack.resize(k - 1);
                    break;
                }
            }
            i = gt + 1;
            continue;
        }

        // Opening or self-closing tag: <tag attr="val" ... /?>
        size_t pos = lt + 1;
        while (pos < n && std::isspace(static_cast<unsigned char>(xml[pos]))) ++pos;
        size_t name_start = pos;
        while (pos < n && !std::isspace(static_cast<unsigned char>(xml[pos])) &&
               xml[pos] != '>' && xml[pos] != '/') {
            ++pos;
        }
        if (pos == name_start) {
            i = lt + 1;
            continue;
        }
        auto node = std::make_unique<XmlNode>();
        node->tag = std::string(XmlLocalName(xml.substr(name_start, pos - name_start)));

        bool self_closing = false;
        while (pos < n) {
            while (pos < n && std::isspace(static_cast<unsigned char>(xml[pos]))) ++pos;
            if (pos >= n) break;
            if (xml[pos] == '/') {
                self_closing = true;
                ++pos;
                while (pos < n && xml[pos] != '>') ++pos;
                if (pos < n) ++pos;
                break;
            }
            if (xml[pos] == '>') {
                ++pos;
                break;
            }
            size_t attr_start = pos;
            while (pos < n && !std::isspace(static_cast<unsigned char>(xml[pos])) &&
                   xml[pos] != '=' && xml[pos] != '>' && xml[pos] != '/') {
                ++pos;
            }
            std::string_view raw_attr = xml.substr(attr_start, pos - attr_start);
            while (pos < n && std::isspace(static_cast<unsigned char>(xml[pos]))) ++pos;
            std::string attr_val;
            if (pos < n && xml[pos] == '=') {
                ++pos;
                while (pos < n && std::isspace(static_cast<unsigned char>(xml[pos]))) ++pos;
                if (pos < n && (xml[pos] == '"' || xml[pos] == '\'')) {
                    char q = xml[pos++];
                    size_t val_start = pos;
                    while (pos < n && xml[pos] != q) ++pos;
                    attr_val = UnescapeXmlEntities(xml.substr(val_start, pos - val_start));
                    if (pos < n) ++pos;
                }
            }
            if (!raw_attr.empty()) {
                node->attrs[std::string(XmlLocalName(raw_attr))] = std::move(attr_val);
            }
        }
        i = pos;

        XmlNode* raw_ptr = node.get();
        if (!stack.empty()) {
            stack.back()->children.push_back(std::move(node));
            if (!self_closing && stack.size() < 128) {
                stack.push_back(raw_ptr);
            }
        }
    }
    return root;
}

template <typename Fn>
void WalkXmlDom(const XmlNode* node, Fn&& fn) {
    if (!node) return;
    fn(*node);
    for (const auto& c : node->children) {
        WalkXmlDom(c.get(), fn);
    }
}

std::string ExpandDashTemplate(std::string tmpl, const std::string& rep_id, uint64_t number, uint64_t bandwidth, uint64_t time_val = 0) {
    static constexpr const char kDollarSentinel[] = "\x01RADIUM_DOLLAR\x01";
    size_t pos = 0;
    while ((pos = tmpl.find("$$", pos)) != std::string::npos) {
        tmpl.replace(pos, 2, kDollarSentinel);
        pos += sizeof(kDollarSentinel) - 1;
    }
    pos = 0;
    while ((pos = tmpl.find("$RepresentationID$", pos)) != std::string::npos) {
        tmpl.replace(pos, 18, rep_id);
        pos += rep_id.size();
    }
    pos = 0;
    std::string bw_str = std::to_string(bandwidth);
    while ((pos = tmpl.find("$Bandwidth$", pos)) != std::string::npos) {
        tmpl.replace(pos, 11, bw_str);
        pos += bw_str.size();
    }
    static const std::regex kNumRe(R"(\$Number(?:%0?(\d+)d)?\$)");
    std::smatch m;
    while (std::regex_search(tmpl, m, kNumRe)) {
        int width = 1;
        if (m[1].matched) {
            try { width = std::stoi(m[1].str()); } catch (const std::exception&) {}
        }
        std::ostringstream ss;
        ss << std::setw(width) << std::setfill('0') << number;
        tmpl.replace(m.position(), m.length(), ss.str());
    }
    static const std::regex kTimeRe(R"(\$Time(?:%0?(\d+)d)?\$)");
    while (std::regex_search(tmpl, m, kTimeRe)) {
        int width = 1;
        if (m[1].matched) {
            try { width = std::stoi(m[1].str()); } catch (const std::exception&) {}
        }
        std::ostringstream ss;
        ss << std::setw(width) << std::setfill('0') << time_val;
        tmpl.replace(m.position(), m.length(), ss.str());
    }
    pos = 0;
    while ((pos = tmpl.find(kDollarSentinel, pos)) != std::string::npos) {
        tmpl.replace(pos, sizeof(kDollarSentinel) - 1, "$");
        pos += 1;
    }
    return tmpl;
}

std::string ExtractBalancedJsonObject(const std::string& s, size_t start_pos) {
    size_t open_brace = s.find('{', start_pos);
    if (open_brace == std::string::npos) return "";
    int depth = 0;
    bool in_str = false;
    bool escaped = false;
    for (size_t i = open_brace; i < s.size(); ++i) {
        char c = s[i];
        if (in_str) {
            if (escaped) {
                escaped = false;
            } else if (c == '\\') {
                escaped = true;
            } else if (c == '"') {
                in_str = false;
            }
        } else {
            if (c == '"') {
                in_str = true;
            } else if (c == '{') {
                ++depth;
            } else if (c == '}') {
                --depth;
                if (depth == 0) {
                    return s.substr(open_brace, i - open_brace + 1);
                }
            }
        }
    }
    return "";
}

std::string FindYtDlpBinary() {
    std::error_code ec;
#ifdef _WIN32
    const std::string name = "yt-dlp.exe";
    const char sep = ';';
#else
    const std::string name = "yt-dlp";
    const char sep = ':';
#endif
    const std::filesystem::path local_candidates[] = {
        std::filesystem::current_path(ec) / "tools" / "win-x64" / name,
        std::filesystem::current_path(ec) / "tools" / name
    };
    for (const auto& c : local_candidates) {
        if (std::filesystem::exists(c, ec)) return c.string();
    }
    if (const char* path_env = std::getenv("PATH")) {
        std::stringstream ss(path_env);
        std::string dir;
        while (std::getline(ss, dir, sep)) {
            if (dir.empty()) continue;
            auto cand = std::filesystem::path(dir) / name;
            if (std::filesystem::exists(cand, ec)) return cand.string();
        }
    }
    return "";
}

bool TryExtractViaYtDlp(const std::string& url, ManifestMeta& meta) {
    std::string ytdlp_bin = FindYtDlpBinary();
    if (ytdlp_bin.empty()) return false;

    std::string out;
#ifdef _WIN32
    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;
    HANDLE hReadPipe = NULL, hWritePipe = NULL;
    if (!CreatePipe(&hReadPipe, &hWritePipe, &sa, 0)) return false;
    SetHandleInformation(hReadPipe, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = hWritePipe;
    si.hStdError = hWritePipe;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);

    auto to_wide = [](std::string_view sv) {
        if (sv.empty()) return std::wstring();
        int sz = MultiByteToWideChar(CP_UTF8, 0, sv.data(), static_cast<int>(sv.size()), nullptr, 0);
        std::wstring w(sz, 0);
        MultiByteToWideChar(CP_UTF8, 0, sv.data(), static_cast<int>(sv.size()), w.data(), sz);
        return w;
    };

    std::wstring cmd = L"\"" + to_wide(ytdlp_bin) + L"\" --dump-single-json --no-warnings --no-playlist \"" + to_wide(url) + L"\"";
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        CloseHandle(hReadPipe);
        CloseHandle(hWritePipe);
        return false;
    }
    CloseHandle(hWritePipe);

    char buf[4096];
    DWORD got = 0;
    while (ReadFile(hReadPipe, buf, sizeof(buf), &got, nullptr) && got > 0) {
        out.append(buf, got);
    }
    CloseHandle(hReadPipe);

    WaitForSingleObject(pi.hProcess, 15000);
    DWORD exit_code = 1;
    GetExitCodeProcess(pi.hProcess, &exit_code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);

    if (exit_code != 0 || out.empty()) return false;
#else
    int pipefd[2];
    if (pipe(pipefd) != 0) return false;
    pid_t pid = fork();
    if (pid == 0) {
        ::close(pipefd[0]);
        dup2(pipefd[1], STDOUT_FILENO);
        int devnull = ::open("/dev/null", O_WRONLY);
        if (devnull >= 0) { dup2(devnull, STDERR_FILENO); ::close(devnull); }
        if (pipefd[1] > 2) ::close(pipefd[1]);
        execl(ytdlp_bin.c_str(), ytdlp_bin.c_str(), "--dump-single-json", "--no-warnings", "--no-playlist", url.c_str(), nullptr);
        _exit(127);
    }
    ::close(pipefd[1]);
    char buf[4096];
    ssize_t n = 0;
    while ((n = ::read(pipefd[0], buf, sizeof(buf))) > 0) {
        out.append(buf, static_cast<size_t>(n));
    }
    ::close(pipefd[0]);
    int status = 0;
    waitpid(pid, &status, 0);
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0 || out.empty()) return false;
#endif

    try {
        auto root = radium::json::Parse(out);
        if (!root.is_object()) return false;
        std::string direct_url = root["url"].as_string();
        if (!direct_url.empty()) {
            TrackItem tr;
            tr.id = "vid_0";
            tr.media_type = "VIDEO";
            tr.group_id = "main";
            tr.name = root["title"].as_string("youtube_video");
            tr.resolution = root["resolution"].as_string("1280x720");
            tr.playlist_url = direct_url;
            SegmentItem seg;
            seg.index = 0;
            seg.url = StripGooglevideoRangeParams(direct_url);
            seg.duration = root["duration"].as_double(4.0);
            tr.segments.push_back(std::move(seg));
            tr.duration_sec = root["duration"].as_double(4.0);
            meta.tracks.push_back(std::move(tr));
            return true;
        }
    } catch (const std::exception&) {}
    return false;
}

bool ExtractManifestInfo(const WorkerOptions& opts, ManifestMeta& meta);

bool ParseYouTubeJsonIntoMeta(const radium::json::Value& root, const WorkerOptions& opts, ManifestMeta& meta) {
    if (!root.is_object()) return false;

    // Case A: Structured YOUTUBE_STREAM descriptor emitted by Radium extension catch.js
    if (root["radiumType"].as_string() == "YOUTUBE_STREAM" || root["fluxType"].as_string() == "YOUTUBE_STREAM") {
        std::string hls_url = root["hlsManifestUrl"].as_string();
        if (!hls_url.empty()) {
            WorkerOptions sub = opts;
            sub.input = hls_url;
            sub.base_url = hls_url;
            if (ExtractManifestInfo(sub, meta)) return true;
        }
        std::string dash_url = root["dashManifestUrl"].as_string();
        if (!dash_url.empty()) {
            WorkerOptions sub = opts;
            sub.input = dash_url;
            sub.base_url = dash_url;
            if (ExtractManifestInfo(sub, meta)) return true;
        }

        std::string video_url = StripGooglevideoRangeParams(root["videoUrl"].as_string());
        std::string audio_url = StripGooglevideoRangeParams(root["audioUrl"].as_string());
        std::string watch_url = root["watchUrl"].as_string(opts.base_url);

        if (!video_url.empty()) {
            meta.url = watch_url.empty() ? video_url : watch_url;
            TrackItem vtr;
            vtr.id = "vid_0";
            vtr.media_type = "VIDEO";
            vtr.group_id = "youtube_video";
            vtr.language = "und";
            vtr.name = root["title"].as_string("youtube_video");
            vtr.resolution = root["resolution"].as_string("1280x720");
            vtr.codecs = "avc1.64001f";
            vtr.bandwidth = 2500000;
            vtr.playlist_url = video_url;
            SegmentItem vseg;
            vseg.index = 0;
            vseg.url = video_url;
            vseg.duration = 4.0;
            vtr.segments.push_back(std::move(vseg));
            vtr.duration_sec = 4.0;
            meta.tracks.push_back(std::move(vtr));

            if (!audio_url.empty() && audio_url != video_url) {
                TrackItem atr;
                atr.id = "aud_0";
                atr.media_type = "AUDIO";
                atr.group_id = "youtube_audio";
                atr.language = "en";
                atr.name = "audio_main";
                atr.codecs = "mp4a.40.2";
                atr.bandwidth = 128000;
                atr.playlist_url = audio_url;
                SegmentItem aseg;
                aseg.index = 0;
                aseg.url = audio_url;
                aseg.duration = 4.0;
                atr.segments.push_back(std::move(aseg));
                atr.duration_sec = 4.0;
                meta.tracks.push_back(std::move(atr));
            }
            return true;
        }

        if (!watch_url.empty() && watch_url != opts.input) {
            if (TryExtractViaYtDlp(watch_url, meta)) return true;
            WorkerOptions sub = opts;
            sub.input = watch_url;
            sub.base_url = watch_url;
            return ExtractManifestInfo(sub, meta);
        }
        return false;
    }

    // Case B: Raw ytInitialPlayerResponse JSON object
    const auto& play_status = root["playabilityStatus"];
    if (play_status.is_object()) {
        std::string st = play_status["status"].as_string("OK");
        if (st != "OK" && !root["streamingData"].is_object()) {
            std::string reason = play_status["reason"].as_string("Stream status: " + st);
            std::cerr << "ERROR: YouTube stream unplayable: " << reason << "\n";
            return false;
        }
    }

    const auto& sdata = root["streamingData"];
    if (!sdata.is_object()) return false;

    std::string hls_url = sdata["hlsManifestUrl"].as_string();
    if (!hls_url.empty()) {
        WorkerOptions sub = opts;
        sub.input = hls_url;
        sub.base_url = hls_url;
        if (ExtractManifestInfo(sub, meta)) return true;
    }

    std::string dash_url = sdata["dashManifestUrl"].as_string();
    if (!dash_url.empty()) {
        WorkerOptions sub = opts;
        sub.input = dash_url;
        sub.base_url = dash_url;
        if (ExtractManifestInfo(sub, meta)) return true;
    }

    std::string best_video_url;
    std::string best_video_res = "640x360";
    uint64_t best_video_bw = 0;
    std::string best_audio_url;
    uint64_t best_audio_bw = 0;

    if (sdata["adaptiveFormats"].is_array()) {
        for (const auto& item : sdata["adaptiveFormats"].as_array()) {
            std::string u = item["url"].as_string();
            if (u.empty()) continue;
            std::string mime = ToLower(item["mimeType"].as_string());
            uint64_t bw = static_cast<uint64_t>(item["bitrate"].as_int64(item["averageBitrate"].as_int64(500000)));
            if (mime.rfind("video/", 0) == 0) {
                if (bw >= best_video_bw) {
                    best_video_bw = bw;
                    best_video_url = StripGooglevideoRangeParams(u);
                    std::string q = item["qualityLabel"].as_string();
                    if (!q.empty()) best_video_res = q;
                }
            } else if (mime.rfind("audio/", 0) == 0) {
                if (bw >= best_audio_bw) {
                    best_audio_bw = bw;
                    best_audio_url = StripGooglevideoRangeParams(u);
                }
            }
        }
    }

    if (best_video_url.empty() && sdata["formats"].is_array()) {
        for (const auto& item : sdata["formats"].as_array()) {
            std::string u = item["url"].as_string();
            if (u.empty()) continue;
            uint64_t bw = static_cast<uint64_t>(item["bitrate"].as_int64(1000000));
            if (bw >= best_video_bw || best_video_url.empty()) {
                best_video_bw = bw;
                best_video_url = StripGooglevideoRangeParams(u);
                std::string q = item["qualityLabel"].as_string();
                if (!q.empty()) best_video_res = q;
            }
        }
    }

    if (!best_video_url.empty()) {
        TrackItem vtr;
        vtr.id = "vid_0";
        vtr.media_type = "VIDEO";
        vtr.group_id = "youtube_video";
        vtr.name = root["videoDetails"]["title"].as_string("youtube_video");
        vtr.resolution = best_video_res;
        vtr.bandwidth = best_video_bw > 0 ? best_video_bw : 1500000;
        vtr.playlist_url = best_video_url;
        SegmentItem vseg;
        vseg.index = 0;
        vseg.url = best_video_url;
        vseg.duration = 4.0;
        vtr.segments.push_back(std::move(vseg));
        vtr.duration_sec = 4.0;
        meta.tracks.push_back(std::move(vtr));

        if (!best_audio_url.empty() && best_audio_url != best_video_url) {
            TrackItem atr;
            atr.id = "aud_0";
            atr.media_type = "AUDIO";
            atr.group_id = "youtube_audio";
            atr.language = "en";
            atr.name = "audio_main";
            atr.bandwidth = best_audio_bw > 0 ? best_audio_bw : 128000;
            atr.playlist_url = best_audio_url;
            SegmentItem aseg;
            aseg.index = 0;
            aseg.url = best_audio_url;
            aseg.duration = 4.0;
            atr.segments.push_back(std::move(aseg));
            atr.duration_sec = 4.0;
            meta.tracks.push_back(std::move(atr));
        }
        return true;
    }

    std::cerr << "ERROR: YouTube stream requires external signature deciphering (install yt-dlp in tools/ or PATH)\n";
    return false;
}

bool ExtractManifestInfo(const WorkerOptions& opts, ManifestMeta& meta) {
    std::vector<uint8_t> raw_bytes;
    std::string resolved_url;
    if (!FetchBytesWithRetry(opts.input, opts.headers, raw_bytes, resolved_url, opts.download_retry_count, opts.http_request_timeout_ms, opts.allow_loopback, true)) {
        return false;
    }
    std::string base_url = opts.base_url.empty() ? resolved_url : opts.base_url;
    std::string text(reinterpret_cast<const char*>(raw_bytes.data()), raw_bytes.size());
    text = Trim(text);
    meta.url = resolved_url;

    // 1. HLS (#EXTM3U)
    if (text.rfind("#EXTM3U", 0) == 0) {
        if (text.find("#EXT-X-STREAM-INF") != std::string::npos) {
            std::istringstream iss(text);
            std::vector<std::string> lines;
            std::string l;
            while (std::getline(iss, l)) {
                l = Trim(l);
                if (!l.empty()) lines.push_back(l);
            }
            uint32_t vid_idx = 0, aud_idx = 0, sub_idx = 0;
            uint32_t variant_attempts = 0;
            for (size_t i = 0; i < lines.size(); ++i) {
                const std::string& ln = lines[i];
                if (ln.rfind("#EXT-X-KEY:", 0) == 0 || ln.rfind("#EXT-X-SESSION-KEY:", 0) == 0) {
                    auto attrs = ParseM3u8Attributes(ln.substr(ln.find(':') + 1));
                    std::string m = ToUpper(attrs["METHOD"]);
                    std::replace(m.begin(), m.end(), '-', '_');
                    std::string kf = ToLower(attrs["KEYFORMAT"]);
                    std::string uri_low = ToLower(attrs["URI"]);
                    const bool drm_kf = (!kf.empty() && kf != "identity");
                    const bool drm_uri = (uri_low.find("skd://") != std::string::npos ||
                                          uri_low.find("playready") != std::string::npos ||
                                          uri_low.find("widevine") != std::string::npos);
                    if (m == "SAMPLE_AES_CTR" || m == "SAMPLE_AES" || m == "CENC" || drm_kf || drm_uri) {
                        meta.drm_protected = true;
                        meta.drm_system = !m.empty() ? m : "DRM";
                    }
                } else if (ln.rfind("#EXT-X-FAXS-CM:", 0) == 0) {
                    meta.drm_protected = true;
                    meta.drm_system = "FAXS";
                } else if (ln.rfind("#EXT-X-MEDIA:", 0) == 0) {
                    auto attrs = ParseM3u8Attributes(ln.substr(13));
                    std::string mtype = ToUpper(attrs.count("TYPE") ? attrs["TYPE"] : "AUDIO");
                    std::string uri = attrs["URI"];
                    if (uri.empty()) continue;
                    std::string sub_url = ResolveUrl(base_url, uri);
                    std::vector<uint8_t> sub_bytes;
                    std::string sub_res_url;
                    if (!FetchBytesWithRetry(sub_url, opts.headers, sub_bytes, sub_res_url, opts.download_retry_count, opts.http_request_timeout_ms, opts.allow_loopback, false)) continue;
                    TrackItem tr;
                    tr.id = (mtype == "AUDIO") ? ("aud_" + std::to_string(aud_idx++)) : ("sub_" + std::to_string(sub_idx++));
                    tr.media_type = (mtype == "AUDIO") ? "AUDIO" : "SUBTITLES";
                    tr.group_id = attrs["GROUP-ID"];
                    tr.language = attrs.count("LANGUAGE") ? attrs["LANGUAGE"] : "und";
                    tr.name = attrs.count("NAME") ? attrs["NAME"] : tr.id;
                    tr.codecs = (mtype == "AUDIO") ? "mp4a.40.2" : "wvtt";
                    tr.bandwidth = (mtype == "AUDIO") ? 128000 : 1000;
                    tr.frame_rate = 0.0;
                    tr.playlist_url = sub_url;
                    bool is_live = false;
                    ParseHlsMediaPlaylist(std::string(reinterpret_cast<const char*>(sub_bytes.data()), sub_bytes.size()), sub_url, tr, is_live);
                    meta.tracks.push_back(std::move(tr));
                } else if (ln.rfind("#EXT-X-STREAM-INF:", 0) == 0) {
                    auto attrs = ParseM3u8Attributes(ln.substr(18));
                    if (i + 1 < lines.size() && lines[i + 1].front() != '#') {
                        ++variant_attempts;
                        std::string var_url = ResolveUrl(base_url, lines[i + 1]);
                        std::vector<uint8_t> var_bytes;
                        std::string var_res_url;
                        if (!FetchBytesWithRetry(var_url, opts.headers, var_bytes, var_res_url, opts.download_retry_count, opts.http_request_timeout_ms, opts.allow_loopback, false)) continue;
                        TrackItem tr;
                        tr.id = "vid_" + std::to_string(vid_idx++);
                        tr.media_type = "VIDEO";
                        tr.group_id = attrs.count("AUDIO") ? attrs["AUDIO"] : "main";
                        tr.language = "und";
                        tr.resolution = attrs.count("RESOLUTION") ? attrs["RESOLUTION"] : "1280x720";
                        try { tr.bandwidth = std::stoull(attrs.count("BANDWIDTH") ? attrs["BANDWIDTH"] : "1500000"); } catch (const std::exception&) { tr.bandwidth = 1500000; }
                        try { tr.frame_rate = std::stod(attrs.count("FRAME-RATE") ? attrs["FRAME-RATE"] : "30.0"); } catch (const std::exception&) { tr.frame_rate = 30.0; }
                        tr.codecs = attrs.count("CODECS") ? attrs["CODECS"] : "avc1.64001f";
                        tr.name = tr.resolution + "_" + std::to_string(tr.bandwidth);
                        tr.playlist_url = var_url;
                        bool is_live = false;
                        ParseHlsMediaPlaylist(std::string(reinterpret_cast<const char*>(var_bytes.data()), var_bytes.size()), var_url, tr, is_live);
                        if (tr.encryption_method == "SAMPLE_AES_CTR" || tr.encryption_method == "SAMPLE_AES" || tr.encryption_method == "CENC") {
                            meta.drm_protected = true;
                            meta.drm_system = tr.encryption_method;
                        }
                        meta.tracks.push_back(std::move(tr));
                    }
                }
            }
            if (variant_attempts > 0 && meta.tracks.empty()) {
                std::cerr << "ERROR: Failed to fetch any HLS variant playlist (" << variant_attempts << " attempted)\n";
                return false;
            }
        } else {
            TrackItem tr;
            tr.id = "vid_0";
            tr.media_type = "VIDEO";
            tr.group_id = "main";
            tr.language = "und";
            tr.name = "main";
            tr.codecs = "avc1.64001f";
            tr.resolution = "1280x720";
            tr.bandwidth = 2500000;
            tr.frame_rate = 30.0;
            tr.playlist_url = base_url;
            ParseHlsMediaPlaylist(text, base_url, tr, meta.is_live);
            if (tr.encryption_method == "SAMPLE_AES_CTR" || tr.encryption_method == "SAMPLE_AES" || tr.encryption_method == "CENC") {
                meta.drm_protected = true;
                meta.drm_system = tr.encryption_method;
            }
            meta.tracks.push_back(std::move(tr));
        }
        return true;
    }

    // 2. MPEG-DASH (<MPD) via XML DOM parser
    auto dom_root = ParseXmlDom(text);
    const XmlNode* mpd_node = dom_root->FindChild("MPD");
    if (mpd_node) {
        WalkXmlDom(mpd_node, [&](const XmlNode& node) {
            if (node.tag == "ContentProtection" && !meta.drm_protected) {
                meta.drm_protected = true;
                std::string scheme = node.GetAttr("schemeIdUri");
                meta.drm_system = scheme.empty() ? "CENC" : scheme;
            }
        });
        meta.is_live = (ToLower(mpd_node->GetAttr("type")) == "dynamic");

        std::string mpd_duration_str = mpd_node->GetAttr("mediaPresentationDuration");
        double mpd_duration_sec = ParseIso8601DurationSec(mpd_duration_str);
        std::string mpd_base = base_url;
        if (const XmlNode* mb = mpd_node->FindChild("BaseURL"); mb && !Trim(mb->text).empty()) {
            mpd_base = ResolveUrl(mpd_base, Trim(mb->text));
        }

        std::vector<const XmlNode*> periods;
        for (const auto& ch : mpd_node->children) {
            if (ch->tag == "Period") {
                periods.push_back(ch.get());
            }
        }
        if (periods.empty()) {
            periods.push_back(mpd_node);
        }

        uint32_t vid_idx = 0, aud_idx = 0, sub_idx = 0;
        // Process Period(s) with 4-level BaseURL stacking: MPD -> Period -> AdaptationSet -> Representation (dash.rs:665)
        const XmlNode* active_period = periods.front();
        double period_duration_sec = ParseIso8601DurationSec(active_period->GetAttr("duration"));
        if (period_duration_sec <= 0.0) {
            period_duration_sec = mpd_duration_sec;
        }
        std::string period_base = mpd_base;
        if (active_period != mpd_node) {
            if (const XmlNode* pb = active_period->FindChild("BaseURL"); pb && !Trim(pb->text).empty()) {
                period_base = ResolveUrl(period_base, Trim(pb->text));
            }
        }

        std::vector<const XmlNode*> adapt_sets;
        WalkXmlDom(active_period, [&](const XmlNode& node) {
            if (node.tag == "AdaptationSet") {
                adapt_sets.push_back(&node);
            }
        });

        for (const XmlNode* adapt : adapt_sets) {
            std::string mime = adapt->GetAttr("mimeType");
            std::string content_type = adapt->GetAttr("contentType");
            std::string lang = adapt->GetAttr("lang");
            if (lang.empty()) lang = "und";
            std::string adapt_codecs = adapt->GetAttr("codecs");
            const XmlNode* adapt_tmpl = adapt->FindChild("SegmentTemplate");
            const XmlNode* adapt_base_url = adapt->FindChild("BaseURL");
            std::string adapt_base = period_base;
            if (adapt_base_url && !Trim(adapt_base_url->text).empty()) {
                adapt_base = ResolveUrl(adapt_base, Trim(adapt_base_url->text));
            }

            for (const auto& rep_uptr : adapt->children) {
                if (rep_uptr->tag != "Representation") continue;
                const XmlNode* rep = rep_uptr.get();

                std::string rep_id = rep->GetAttr("id");
                if (rep_id.empty()) rep_id = "0";
                std::string rep_mime = rep->GetAttr("mimeType");
                if (rep_mime.empty()) rep_mime = mime;
                std::string codecs = rep->GetAttr("codecs");
                if (codecs.empty()) codecs = adapt_codecs;
                if (codecs.empty()) codecs = "avc1";
                uint64_t bw = 1000000;
                try {
                    std::string bw_s = rep->GetAttr("bandwidth");
                    if (!bw_s.empty()) bw = std::stoull(bw_s);
                } catch (const std::exception&) {}
                std::string width = rep->GetAttr("width");
                std::string height = rep->GetAttr("height");
                std::string res = (!width.empty() && !height.empty()) ? (width + "x" + height) : "";
                std::string mime_low = rep_mime;
                for (char& ch : mime_low) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
                std::string ct_low = content_type;
                for (char& ch : ct_low) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
                std::string codecs_low = codecs;
                for (char& ch : codecs_low) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));

                const bool is_subtitle = (ct_low == "text" || ct_low.find("sub") != std::string::npos ||
                                          mime_low.find("text") != std::string::npos ||
                                          mime_low.find("vtt") != std::string::npos ||
                                          mime_low.find("ttml") != std::string::npos ||
                                          codecs_low.find("wvtt") != std::string::npos ||
                                          codecs_low.find("stpp") != std::string::npos);
                const bool is_video = !is_subtitle &&
                    (mime_low.find("video") != std::string::npos || ct_low.find("video") != std::string::npos || !res.empty());

                TrackItem tr;
                if (is_subtitle) {
                    tr.id = "sub_" + std::to_string(sub_idx++);
                    tr.media_type = "SUBTITLES";
                } else if (is_video) {
                    tr.id = "vid_" + std::to_string(vid_idx++);
                    tr.media_type = "VIDEO";
                } else {
                    tr.id = "aud_" + std::to_string(aud_idx++);
                    tr.media_type = "AUDIO";
                }
                tr.group_id = rep_id;
                tr.language = lang;
                tr.name = tr.media_type + "_" + rep_id;
                tr.codecs = codecs;
                tr.resolution = res;
                tr.bandwidth = bw;
                tr.frame_rate = is_video ? 30.0 : 0.0;
                tr.encrypted = meta.drm_protected;
                tr.encryption_method = meta.drm_protected ? "CENC" : "NONE";
                tr.playlist_url = base_url;

                const XmlNode* seg_tmpl = rep->FindChild("SegmentTemplate");
                if (!seg_tmpl) seg_tmpl = adapt_tmpl;
                std::string rep_base = adapt_base;
                if (const XmlNode* rep_bu = rep->FindChild("BaseURL"); rep_bu && !Trim(rep_bu->text).empty()) {
                    rep_base = ResolveUrl(rep_base, Trim(rep_bu->text));
                }

                constexpr size_t kMaxDashSegments = 100000;
                if (seg_tmpl) {
                    std::string init_pat = seg_tmpl->GetAttr("initialization");
                    std::string media_pat = seg_tmpl->GetAttr("media");
                    int start_num = 1;
                    int count = 0;
                    try {
                        std::string sn = seg_tmpl->GetAttr("startNumber");
                        if (!sn.empty()) start_num = std::stoi(sn);
                        std::string sc = seg_tmpl->GetAttr("segmentCount");
                        if (!sc.empty()) count = std::stoi(sc);
                    } catch (const std::exception&) {}

                    uint64_t timescale = 1;
                    std::string ts_str = seg_tmpl->GetAttr("timescale");
                    if (!ts_str.empty()) {
                        try { timescale = std::stoull(ts_str); } catch (const std::exception&) {}
                    }
                    if (timescale == 0) timescale = 1;

                    struct TimelineEntry {
                        uint64_t number;
                        uint64_t time;
                        double duration_sec;
                    };
                    std::vector<TimelineEntry> timeline_segments;

                    const XmlNode* timeline = seg_tmpl->FindChild("SegmentTimeline");
                    const XmlNode* s_parent = timeline ? timeline : seg_tmpl;
                    uint64_t current_time = 0;
                    uint64_t cur_num = static_cast<uint64_t>(start_num);
                    for (size_t s_idx = 0; s_idx < s_parent->children.size(); ++s_idx) {
                        const auto& s_uptr = s_parent->children[s_idx];
                        if (s_uptr->tag != "S") continue;
                        std::string t_str = s_uptr->GetAttr("t");
                        if (!t_str.empty()) {
                            try { current_time = std::stoull(t_str); } catch (const std::exception&) {}
                        }
                        uint64_t d = 0;
                        std::string d_str = s_uptr->GetAttr("d");
                        if (!d_str.empty()) {
                            try { d = std::stoull(d_str); } catch (const std::exception&) {}
                        }
                        int r = 0;
                        std::string r_str = s_uptr->GetAttr("r");
                        if (!r_str.empty()) {
                            try { r = std::stoi(r_str); } catch (const std::exception&) {}
                        }
                        int repeat_count = 0;
                        if (r >= 0) {
                            repeat_count = r;
                        } else if (r == -1 && d > 0) {
                            uint64_t next_t = 0;
                            for (size_t nxt = s_idx + 1; nxt < s_parent->children.size(); ++nxt) {
                                if (s_parent->children[nxt]->tag == "S") {
                                    std::string nt_str = s_parent->children[nxt]->GetAttr("t");
                                    if (!nt_str.empty()) {
                                        try { next_t = std::stoull(nt_str); } catch (const std::exception&) {}
                                    }
                                    break;
                                }
                            }
                            if (next_t > current_time) {
                                const uint64_t est = (next_t - current_time + d - 1ULL) / d;
                                repeat_count = (est > 0) ? static_cast<int>(est - 1ULL) : 0;
                            } else if (period_duration_sec > 0.0) {
                                const double total_ticks = period_duration_sec * static_cast<double>(timescale);
                                if (total_ticks > static_cast<double>(current_time)) {
                                    const double rem_ticks = total_ticks - static_cast<double>(current_time);
                                    const int est = static_cast<int>(std::ceil(rem_ticks / static_cast<double>(d)));
                                    repeat_count = (est > 0) ? (est - 1) : 0;
                                }
                            }
                        }
                        double dur_sec = (d > 0) ? (static_cast<double>(d) / static_cast<double>(timescale)) : 2.0;

                        for (int k = 0; k <= repeat_count && timeline_segments.size() < kMaxDashSegments; ++k) {
                            timeline_segments.push_back({cur_num++, current_time, dur_sec});
                            current_time += d;
                        }
                    }

                    if (!init_pat.empty()) {
                        uint64_t init_time = timeline_segments.empty() ? 0 : timeline_segments.front().time;
                        tr.init_url = ResolveUrl(rep_base, ExpandDashTemplate(init_pat, rep_id, start_num, bw, init_time));
                    }

                    if (!timeline_segments.empty()) {
                        double total_dur = 0.0;
                        for (const auto& ts : timeline_segments) {
                            std::string m_rel = ExpandDashTemplate(media_pat, rep_id, ts.number, bw, ts.time);
                            SegmentItem seg;
                            seg.index = static_cast<uint32_t>(tr.segments.size());
                            seg.url = ResolveUrl(rep_base, m_rel);
                            seg.duration = ts.duration_sec;
                            seg.encrypted = meta.drm_protected;
                            seg.method = meta.drm_protected ? "CENC" : "NONE";
                            tr.segments.push_back(std::move(seg));
                            total_dur += ts.duration_sec;
                        }
                        if (mpd_duration_sec <= 0.0) {
                            tr.duration_sec = total_dur;
                        }
                    } else {
                        uint64_t seg_dur = 0;
                        std::string dur_str = seg_tmpl->GetAttr("duration");
                        if (!dur_str.empty()) {
                            try { seg_dur = std::stoull(dur_str); } catch (const std::exception&) {}
                        }
                        if (count <= 0 && mpd_duration_sec > 0.0 && seg_dur > 0) {
                            double seg_duration_sec = static_cast<double>(seg_dur) / static_cast<double>(timescale);
                            if (seg_duration_sec > 0.0) {
                                count = static_cast<int>(std::ceil(mpd_duration_sec / seg_duration_sec));
                            }
                        }
                        if (count <= 0) count = 3;
                        if (static_cast<size_t>(count) > kMaxDashSegments) count = static_cast<int>(kMaxDashSegments);

                        double seg_duration_sec = (seg_dur > 0) ? (static_cast<double>(seg_dur) / static_cast<double>(timescale)) : 2.0;

                        for (int n = start_num; n < start_num + count; ++n) {
                            uint64_t seg_time = static_cast<uint64_t>(n - start_num) * seg_dur;
                            std::string m_rel = ExpandDashTemplate(media_pat, rep_id, n, bw, seg_time);
                            SegmentItem seg;
                            seg.index = static_cast<uint32_t>(tr.segments.size());
                            seg.url = ResolveUrl(rep_base, m_rel);
                            seg.duration = seg_duration_sec;
                            seg.encrypted = meta.drm_protected;
                            seg.method = meta.drm_protected ? "CENC" : "NONE";
                            tr.segments.push_back(std::move(seg));
                        }
                        if (mpd_duration_sec <= 0.0) {
                            tr.duration_sec = tr.segments.size() * seg_duration_sec;
                        }
                    }
                } else {
                    if (!rep_base.empty() && rep_base != base_url) {
                        SegmentItem seg;
                        seg.index = 0;
                        seg.url = rep_base;
                        seg.duration = 4.0;
                        seg.encrypted = meta.drm_protected;
                        seg.method = meta.drm_protected ? "CENC" : "NONE";
                        tr.segments.push_back(std::move(seg));
                    }
                }
                if (mpd_duration_sec > 0.0) {
                    tr.duration_sec = mpd_duration_sec;
                } else if (tr.duration_sec <= 0.0) {
                    tr.duration_sec = tr.segments.size() * 2.0;
                }
                meta.tracks.push_back(std::move(tr));
            }
        }
        return true;
    }

    // 3. JSON Stream Descriptor (YOUTUBE_STREAM or ytInitialPlayerResponse JSON)
    if (!text.empty() && text.front() == '{') {
        try {
            auto root = radium::json::Parse(text);
            if (ParseYouTubeJsonIntoMeta(root, opts, meta)) {
                return true;
            }
        } catch (const std::exception&) {}
    }

    // 4. HTML Webpage containing ytInitialPlayerResponse (YouTube watch/shorts/embed page)
    auto yt_pos = text.find("ytInitialPlayerResponse");
    if (yt_pos != std::string::npos) {
        std::string json_str = ExtractBalancedJsonObject(text, yt_pos);
        if (!json_str.empty()) {
            try {
                auto root = radium::json::Parse(json_str);
                if (ParseYouTubeJsonIntoMeta(root, opts, meta)) {
                    return true;
                }
            } catch (const std::exception&) {}
        }
    }

    // 5. Fallback to external yt-dlp binary if input is a webpage URL
    if (TryExtractViaYtDlp(base_url, meta)) {
        return true;
    }

    return false;
}

std::vector<TrackItem> SelectTracks(const std::vector<TrackItem>& tracks, const std::string& media_type, const std::string& filter_expr) {
    std::vector<TrackItem> candidates;
    for (const auto& t : tracks) {
        if (t.media_type == media_type) candidates.push_back(t);
    }
    std::string fl = ToLower(Trim(filter_expr));
    if (candidates.empty() || fl == "none" || fl == "false" || fl == "drop") {
        return {};
    }

    std::sort(candidates.begin(), candidates.end(), [](const TrackItem& a, const TrackItem& b) {
        return a.bandwidth > b.bandwidth;
    });

    if (fl == "all") {
        return candidates;
    }
    if (fl == "worst") {
        return {candidates.back()};
    }
    if (fl == "best" || fl.empty()) {
        return {candidates.front()};
    }

    // Helper to parse width and height from a resolution string (e.g. "1920x1080", "256x144", "1080p")
    auto parse_wh = [](std::string_view r, int& out_w, int& out_h) {
        out_w = 0;
        out_h = 0;
        auto x_pos = r.find('x');
        if (x_pos == std::string_view::npos) x_pos = r.find('X');
        if (x_pos != std::string_view::npos) {
            try {
                out_w = std::stoi(std::string(r.substr(0, x_pos)));
                out_h = std::stoi(std::string(r.substr(x_pos + 1)));
            } catch (const std::exception&) {}
        } else {
            std::smatch m;
            std::string s(r);
            static const std::regex kRe(R"((\d{3,4})p?)");
            if (std::regex_search(s, m, kRe)) {
                try { out_h = std::stoi(m[1].str()); } catch (const std::exception&) {}
            }
        }
    };

    // Helper to extract height from a filter or selector (e.g. "144", "144p", "res=144*", "res='144p*'", "height=144")
    auto extract_target_height = [](std::string_view f) -> int {
        std::string s(f);
        std::smatch m;
        static const std::regex kRe(R"((?:height\s*=\s*|res\s*=\s*["']?|^)(\d{3,4})p?)");
        if (std::regex_search(s, m, kRe)) {
            try { return std::stoi(m[1].str()); } catch (const std::exception&) {}
        }
        return 0;
    };

    int req_target_h = extract_target_height(fl);

    // Check if composite filter with colons or key-values (e.g. res=..., codecs=..., lang=..., for=...)
    bool is_composite = (fl.find(':') != std::string::npos || fl.find('=') != std::string::npos);
    if (!is_composite) {
        for (const auto& c : candidates) {
            std::string rl = ToLower(c.resolution);
            std::string idl = ToLower(c.id);
            std::string langl = ToLower(c.language);
            std::string namel = ToLower(c.name);
            if (rl == fl || idl == fl || langl == fl || namel == fl) {
                return {c};
            }
            if (req_target_h > 0) {
                int cw = 0, ch = 0;
                parse_wh(c.resolution, cw, ch);
                std::string suffix = "x" + std::to_string(req_target_h);
                std::string p_str = std::to_string(req_target_h) + "p";
                if (ch == req_target_h || rl.ends_with(suffix) || rl == p_str ||
                    rl.find(p_str) != std::string::npos || idl.find(p_str) != std::string::npos ||
                    namel.find(p_str) != std::string::npos) {
                    return {c};
                }
            }
        }
        // If a specific target height was requested and no exact match found, find closest resolution
        if (req_target_h > 0) {
            const TrackItem* best_closest = &candidates.front();
            int min_diff = 999999;
            for (const auto& c : candidates) {
                int cw = 0, ch = 0;
                parse_wh(c.resolution, cw, ch);
                if (ch > 0) {
                    int diff = std::abs(ch - req_target_h);
                    if (diff < min_diff) {
                        min_diff = diff;
                        best_closest = &c;
                    }
                }
            }
            return {*best_closest};
        }
        return {candidates.front()};
    }

    // Parse composite filter key-value pairs
    std::map<std::string, std::string> criteria;
    std::string for_target = (media_type == "AUDIO") ? "best" : "best";
    std::stringstream fss(fl);
    std::string item;
    while (std::getline(fss, item, ':')) {
        item = Trim(item);
        if (item.empty()) continue;
        auto eq = item.find('=');
        if (eq != std::string::npos) {
            std::string k = Trim(item.substr(0, eq));
            std::string v = Trim(item.substr(eq + 1));
            if (v.size() >= 2 && ((v.front() == '"' && v.back() == '"') || (v.front() == '\'' && v.back() == '\''))) {
                v = v.substr(1, v.size() - 2);
            }
            if (k == "for") {
                for_target = v;
            } else {
                criteria[k] = v;
            }
        }
    }

    std::vector<TrackItem> matched;
    int crit_target_h = 0;
    if (criteria.count("res")) {
        crit_target_h = extract_target_height(criteria["res"]);
    } else if (criteria.count("height")) {
        try { crit_target_h = std::stoi(criteria["height"]); } catch (const std::exception&) {}
    }

    for (const auto& c : candidates) {
        bool pass = true;
        std::string rl = ToLower(c.resolution);
        std::string idl = ToLower(c.id);
        std::string langl = ToLower(c.language);
        std::string codl = ToLower(c.codecs);
        std::string namel = ToLower(c.name);
        int cw = 0, ch = 0;
        parse_wh(c.resolution, cw, ch);

        for (const auto& [k, v] : criteria) {
            if (k == "res") {
                std::string target_res = v;
                bool res_matched = false;
                if (crit_target_h > 0 && ch == crit_target_h) {
                    res_matched = true;
                } else if (!target_res.empty() && target_res.back() == '*') {
                    std::string prefix = target_res.substr(0, target_res.size() - 1);
                    if (rl.rfind(prefix, 0) == 0 || rl.find(prefix) != std::string::npos ||
                        namel.find(prefix) != std::string::npos) {
                        res_matched = true;
                    }
                } else if (rl == target_res || rl.find(target_res) != std::string::npos) {
                    res_matched = true;
                }
                if (!res_matched) pass = false;
            } else if (k == "height") {
                try {
                    int h_val = std::stoi(v);
                    if (ch != h_val) pass = false;
                } catch (const std::exception&) {
                    pass = false;
                }
            } else if (k == "codecs") {
                std::string target_c = v;
                if (!target_c.empty() && target_c.back() == '*') {
                    std::string prefix = target_c.substr(0, target_c.size() - 1);
                    if (codl.rfind(prefix, 0) != 0 && codl.find(prefix) == std::string::npos) pass = false;
                } else if (codl.find(target_c) == std::string::npos) {
                    pass = false;
                }
            } else if (k == "lang" || k == "language") {
                if (langl != v && langl.find(v) == std::string::npos && v.find(langl) == std::string::npos) {
                    pass = false;
                }
            } else if (k == "id") {
                if (idl != v && idl.rfind(v, 0) != 0) pass = false;
            } else if (k == "name" || k == "group") {
                if (namel.find(v) == std::string::npos) pass = false;
            } else if (k == "bw") {
                try {
                    uint64_t target_bw = std::stoull(v.front() == '>' || v.front() == '<' ? v.substr(1) : v);
                    if (v.rfind(">=", 0) == 0 && c.bandwidth < target_bw) pass = false;
                    else if (v.front() == '<' && c.bandwidth > target_bw) pass = false;
                } catch (const std::exception&) {}
            }
            if (!pass) break;
        }
        if (pass) matched.push_back(c);
    }

    if (matched.empty()) {
        if (crit_target_h > 0) {
            const TrackItem* best_closest = &candidates.front();
            int min_diff = 999999;
            for (const auto& c : candidates) {
                int cw = 0, ch = 0;
                parse_wh(c.resolution, cw, ch);
                if (ch > 0) {
                    int diff = std::abs(ch - crit_target_h);
                    if (diff < min_diff) {
                        min_diff = diff;
                        best_closest = &c;
                    }
                }
            }
            return {*best_closest};
        }
        matched = candidates;
    }

    if (for_target == "all") {
        return matched;
    }
    if (for_target == "worst") {
        return {matched.back()};
    }
    return {matched.front()};
}

std::vector<uint8_t> HexToBytes(std::string_view hex_sv) {
    std::string h(hex_sv);
    if (h.rfind("0x", 0) == 0 || h.rfind("0X", 0) == 0) h = h.substr(2);
    if (h.size() % 2 != 0) h = "0" + h;
    std::vector<uint8_t> out;
    out.reserve(h.size() / 2);
    for (size_t i = 0; i + 1 < h.size(); i += 2) {
        char buf[3] = {h[i], h[i + 1], 0};
        out.push_back(static_cast<uint8_t>(std::strtoul(buf, nullptr, 16)));
    }
    return out;
}

bool DecryptAes128Cbc(
    const std::vector<uint8_t>& cipher,
    const std::vector<uint8_t>& key,
    const std::vector<uint8_t>& iv,
    std::vector<uint8_t>& plain_out) {
    if (key.size() != 16 || iv.size() != 16 || cipher.empty()) return false;

#ifdef _WIN32
    BCRYPT_ALG_HANDLE hAlg = nullptr;
    BCRYPT_KEY_HANDLE hKey = nullptr;
    if (BCryptOpenAlgorithmProvider(&hAlg, BCRYPT_AES_ALGORITHM, nullptr, 0) != 0) return false;
    BCryptSetProperty(hAlg, BCRYPT_CHAINING_MODE, reinterpret_cast<PUCHAR>(const_cast<wchar_t*>(BCRYPT_CHAIN_MODE_CBC)), sizeof(BCRYPT_CHAIN_MODE_CBC), 0);
    if (BCryptGenerateSymmetricKey(hAlg, &hKey, nullptr, 0, const_cast<PUCHAR>(key.data()), 16, 0) != 0) {
        BCryptCloseAlgorithmProvider(hAlg, 0);
        return false;
    }
    std::vector<uint8_t> iv_copy = iv;
    ULONG out_len = 0;
    plain_out.resize(cipher.size());
    NTSTATUS st = BCryptDecrypt(
        hKey,
        const_cast<PUCHAR>(cipher.data()),
        static_cast<ULONG>(cipher.size()),
        nullptr,
        iv_copy.data(),
        16,
        plain_out.data(),
        static_cast<ULONG>(plain_out.size()),
        &out_len,
        BCRYPT_BLOCK_PADDING);
    BCryptDestroyKey(hKey);
    BCryptCloseAlgorithmProvider(hAlg, 0);
    if (st != 0) return false;
    plain_out.resize(out_len);
    return true;
#else
    EVP_CIPHER_CTX* ctx = EVP_CIPHER_CTX_new();
    if (!ctx) return false;
    plain_out.resize(cipher.size() + 16);
    int len1 = 0, len2 = 0;
    if (EVP_DecryptInit_ex(ctx, EVP_aes_128_cbc(), nullptr, key.data(), iv.data()) != 1 ||
        EVP_DecryptUpdate(ctx, plain_out.data(), &len1, cipher.data(), static_cast<int>(cipher.size())) != 1 ||
        EVP_DecryptFinal_ex(ctx, plain_out.data() + len1, &len2) != 1) {
        EVP_CIPHER_CTX_free(ctx);
        return false;
    }
    EVP_CIPHER_CTX_free(ctx);
    plain_out.resize(static_cast<size_t>(len1 + len2));
    return true;
#endif
}

void AppendBinaryFile(std::ofstream& out_f, const std::filesystem::path& src_path, std::vector<char>& copy_buf) {
    std::ifstream ifs(src_path, std::ios::binary);
    while (ifs) {
        ifs.read(copy_buf.data(), static_cast<std::streamsize>(copy_buf.size()));
        std::streamsize n = ifs.gcount();
        if (n > 0) out_f.write(copy_buf.data(), n);
    }
}

bool DownloadAndAssembleTrack(
    const TrackItem& track,
    const WorkerOptions& opts,
    const std::filesystem::path& track_dir,
    std::filesystem::path& out_assembled) {

    std::error_code ec;
    std::filesystem::create_directories(track_dir, ec);

    std::filesystem::path init_file;
    if (!track.init_url.empty()) {
        init_file = track_dir / "_init.mp4";
        if (!std::filesystem::exists(init_file, ec)) {
            std::vector<uint8_t> ibytes;
            std::string rurl;
            if (!FetchBytesWithRetry(track.init_url, opts.headers, ibytes, rurl, opts.download_retry_count, opts.http_request_timeout_ms, opts.allow_loopback)) return false;
            std::ofstream ofs(init_file, std::ios::binary);
            ofs.write(reinterpret_cast<const char*>(ibytes.data()), static_cast<std::streamsize>(ibytes.size()));
        }
    }

    size_t total_segs = track.segments.size();
    if (total_segs == 0) return false;

    // FluxDown VodProof variant-identity resume guard: strip ephemeral signing query params
    // so rotated signed URLs still resume cleanly while changed quality/playlists invalidate stale segments.
    auto strip_signing_params = [](const std::string& raw_url) -> std::string {
        auto qpos = raw_url.find('?');
        if (qpos == std::string::npos) return raw_url;
        std::string base = raw_url.substr(0, qpos);
        std::string query = raw_url.substr(qpos + 1);
        std::vector<std::string> kept;
        std::istringstream qss(query);
        std::string kv;
        while (std::getline(qss, kv, '&')) {
            if (kv.empty()) continue;
            auto eq = kv.find('=');
            std::string k = ToUpper(eq == std::string::npos ? kv : kv.substr(0, eq));
            if (k == "SIG" || k == "SIGN" || k == "SIGNATURE" || k == "TOKEN" || k == "EXP" ||
                k == "EXPIRES" || k == "KEY-PAIR-ID" || k == "POLICY" || k == "HDNEA" ||
                k == "HDNTS" || k == "AUTH_KEY" || k.rfind("X-AMZ-", 0) == 0 || k.rfind("X-GOOG-", 0) == 0) {
                continue;
            }
            kept.push_back(kv);
        }
        if (kept.empty()) return base;
        std::sort(kept.begin(), kept.end());
        std::string out = base + "?";
        for (size_t i = 0; i < kept.size(); ++i) {
            if (i > 0) out.push_back('&');
            out += kept[i];
        }
        return out;
    };
    const std::string vod_proof = track.id + "|" + std::to_string(total_segs) + "|" +
                                  strip_signing_params(track.init_url) + "|" +
                                  strip_signing_params(track.segments.front().url) + "|" +
                                  strip_signing_params(track.segments.back().url);
    const std::filesystem::path proof_path = track_dir / ".radium_vod_proof";
    {
        std::string existing_proof;
        if (std::filesystem::exists(proof_path, ec)) {
            std::ifstream pfs(proof_path, std::ios::binary);
            std::getline(pfs, existing_proof);
        }
        if (!existing_proof.empty() && existing_proof != vod_proof) {
            std::cerr << "WARN: Variant identity changed on resume; clearing stale segments in " << track_dir.string() << "\n";
            for (const auto& entry : std::filesystem::directory_iterator(track_dir, ec)) {
                auto name = entry.path().filename().string();
                if (name.rfind("seg_", 0) == 0) {
                    std::filesystem::remove(entry.path(), ec);
                }
            }
        }
        std::ofstream pfs(proof_path, std::ios::binary | std::ios::trunc);
        pfs << vod_proof;
    }

    std::mutex mu;
    std::map<std::string, std::vector<uint8_t>> key_cache;
    std::vector<std::filesystem::path> seg_files(total_segs);
    std::atomic<size_t> next_idx{0};
    std::atomic<size_t> done_segs{0};
    std::atomic<uint64_t> downloaded_bytes{0};
    std::atomic<bool> failed{false};

    uint32_t workers_count = std::clamp<uint32_t>(opts.thread_count, 1u, static_cast<uint32_t>(total_segs));
    std::vector<std::thread> workers;
    auto start_time = std::chrono::steady_clock::now();

    for (uint32_t w = 0; w < workers_count; ++w) {
        workers.emplace_back([&]() {
            while (!failed.load()) {
                size_t idx = next_idx.fetch_add(1);
                if (idx >= total_segs) break;

                const auto& seg = track.segments[idx];
                std::string ext = (track.media_type == "SUBTITLES") ? ".vtt" : ".ts";
                char name_buf[32];
                std::snprintf(name_buf, sizeof(name_buf), "seg_%05zu%s", idx, ext.c_str());
                std::filesystem::path seg_path = track_dir / name_buf;

                uint64_t seg_sz = 0;
                if (std::filesystem::exists(seg_path, ec) && std::filesystem::file_size(seg_path, ec) > 0) {
                    seg_sz = std::filesystem::file_size(seg_path, ec);
                } else {
                    std::vector<uint8_t> raw;
                    std::string rurl;
                    std::map<std::string, std::string> seg_headers = opts.headers;
                    if (seg.has_byte_range && seg.byte_range_len > 0) {
                        uint64_t end_byte = seg.byte_range_offset + seg.byte_range_len - 1;
                        seg_headers["Range"] = "bytes=" + std::to_string(seg.byte_range_offset) + "-" + std::to_string(end_byte);
                    }
                    if (!FetchBytesWithRetry(seg.url, seg_headers, raw, rurl, opts.download_retry_count, opts.http_request_timeout_ms, opts.allow_loopback, false, &failed)) {
                        if (opts.skip_unavailable) {
                            std::cerr << "WARN: Skipping unavailable segment " << idx << "\n";
                            done_segs.fetch_add(1);
                            continue;
                        }
                        failed.store(true);
                        break;
                    }
                    if (seg.encrypted && seg.method == "AES_128") {
                        std::vector<uint8_t> key_bytes;
                        if (!opts.custom_hls_key.empty()) {
                            key_bytes = HexToBytes(opts.custom_hls_key);
                        } else {
                            {
                                std::lock_guard<std::mutex> lk(mu);
                                if (key_cache.count(seg.key_uri)) {
                                    key_bytes = key_cache[seg.key_uri];
                                }
                            }
                            if (key_bytes.empty()) {
                                std::string krurl;
                                if (!FetchBytesWithRetry(seg.key_uri, opts.headers, key_bytes, krurl, opts.download_retry_count, opts.http_request_timeout_ms, opts.allow_loopback, false, &failed) || key_bytes.size() != 16) {
                                    failed.store(true);
                                    break;
                                }
                                std::lock_guard<std::mutex> lk(mu);
                                key_cache[seg.key_uri] = key_bytes;
                            }
                        }

                        std::vector<uint8_t> iv_bytes(16, 0);
                        if (!seg.iv_hex.empty()) {
                            auto parsed_iv = HexToBytes(seg.iv_hex);
                            if (parsed_iv.size() >= 16) {
                                std::memcpy(iv_bytes.data(), parsed_iv.data() + (parsed_iv.size() - 16), 16);
                            } else if (!parsed_iv.empty()) {
                                std::memcpy(iv_bytes.data() + (16 - parsed_iv.size()), parsed_iv.data(), parsed_iv.size());
                            }
                        } else {
                            uint64_t seq = seg.media_seq > 0 ? seg.media_seq : seg.index;
                            for (int b = 15; b >= 8; --b) {
                                iv_bytes[b] = static_cast<uint8_t>(seq & 0xFF);
                                seq >>= 8;
                            }
                        }

                        std::vector<uint8_t> decrypted;
                        if ((raw.size() % 16) != 0 || !DecryptAes128Cbc(raw, key_bytes, iv_bytes, decrypted)) {
                            failed.store(true);
                            break;
                        }
                        raw = std::move(decrypted);
                    } else if (!raw.empty() && raw[0] == 0x47 && (raw.size() % 188) != 0) {
                        // Truncated MPEG-TS segment (pieces.rs short_without_length)
                        failed.store(true);
                        break;
                    }

                    std::filesystem::path seg_part_path = seg_path;
                    seg_part_path += ".part";
                    {
                        std::ofstream ofs(seg_part_path, std::ios::binary | std::ios::trunc);
                        if (!ofs) {
                            failed.store(true);
                            break;
                        }
                        if (!raw.empty()) {
                            ofs.write(reinterpret_cast<const char*>(raw.data()), static_cast<std::streamsize>(raw.size()));
                        }
                        ofs.flush();
                        if (!ofs.good()) {
                            failed.store(true);
                            break;
                        }
                    }
#ifdef _WIN32
                    if (!MoveFileExW(seg_part_path.wstring().c_str(), seg_path.wstring().c_str(), MOVEFILE_REPLACE_EXISTING)) {
                        std::filesystem::remove(seg_part_path, ec);
                        failed.store(true);
                        break;
                    }
#else
                    std::filesystem::rename(seg_part_path, seg_path, ec);
                    if (ec) {
                        std::filesystem::remove(seg_part_path, ec);
                        failed.store(true);
                        break;
                    }
#endif
                    seg_sz = raw.size();
                }

                if (opts.max_speed_kbps > 0) {
                    uint64_t max_bytes_per_sec = (opts.max_speed_kbps * 1000) / 8;
                    if (max_bytes_per_sec > 0) {
                        auto now_throttle = std::chrono::steady_clock::now();
                        double elapsed = std::chrono::duration<double>(now_throttle - start_time).count();
                        if (elapsed > 0.05) {
                            double current_rate = static_cast<double>(downloaded_bytes.load()) / elapsed;
                            if (current_rate > static_cast<double>(max_bytes_per_sec)) {
                                std::this_thread::sleep_for(std::chrono::milliseconds(40));
                            }
                        }
                    }
                }

                {
                    std::lock_guard<std::mutex> lk(mu);
                    seg_files[idx] = seg_path;
                    size_t done = ++done_segs;
                    uint64_t tot_dl = (downloaded_bytes += seg_sz);
                    double pct = (static_cast<double>(done) * 100.0) / static_cast<double>(total_segs);
                    double dl_mb = static_cast<double>(tot_dl) / 1048576.0;
                    double est_tot_mb = dl_mb / std::max(0.01, pct / 100.0);
                    auto now = std::chrono::steady_clock::now();
                    double elapsed_sec = std::chrono::duration<double>(now - start_time).count();
                    double speed_mbps = (elapsed_sec > 0.1) ? (dl_mb / elapsed_sec) : 0.0;
                    std::string prefix = "Vid";
                    if (track.media_type == "AUDIO") prefix = "Aud";
                    else if (track.media_type == "SUBTITLES") prefix = "Sub";
                    std::cout << prefix << " " << (track.resolution.empty() ? track.language : track.resolution)
                              << " | " << (track.bandwidth / 1000) << " Kbps | "
                              << done << "/" << total_segs << " "
                              << std::fixed << std::setprecision(2) << pct << "% | "
                              << dl_mb << "MB/" << est_tot_mb << "MB | "
                              << speed_mbps << "MBps\n" << std::flush;
                }
            }
        });
    }

    for (auto& th : workers) {
        if (th.joinable()) th.join();
    }
    if (failed.load()) return false;

    std::string assembled_ext = (track.media_type == "SUBTITLES") ? ".vtt" : ".mp4";
    out_assembled = track_dir / ("assembled_" + track.id + assembled_ext);
    std::vector<char> io_buf(1024 * 1024);
    std::ofstream out_f;
    out_f.rdbuf()->pubsetbuf(io_buf.data(), static_cast<std::streamsize>(io_buf.size()));
    out_f.open(out_assembled, std::ios::binary);
    if (!out_f) return false;

    std::vector<char> copy_buf(1024 * 1024);

    if (!init_file.empty() && std::filesystem::exists(init_file, ec)) {
        AppendBinaryFile(out_f, init_file, copy_buf);
    }

    if (track.media_type == "SUBTITLES") {
        bool first_sub = true;
        for (const auto& sf : seg_files) {
            if (first_sub) {
                AppendBinaryFile(out_f, sf, copy_buf);
                first_sub = false;
            } else {
                std::ifstream ifs(sf, std::ios::binary);
                std::string sub_ln;
                bool skipped_hdr = false;
                while (std::getline(ifs, sub_ln)) {
                    std::string t = Trim(sub_ln);
                    if (!skipped_hdr && (t == "WEBVTT" || t.rfind("WEBVTT", 0) == 0 || t.rfind("X-TIMESTAMP-MAP", 0) == 0)) {
                        continue;
                    }
                    skipped_hdr = true;
                    out_f << sub_ln << "\n";
                }
            }
        }
    } else {
        for (const auto& sf : seg_files) {
            AppendBinaryFile(out_f, sf, copy_buf);
        }
    }
    out_f.close();
    return true;
}

static std::atomic<bool> g_live_stop_requested{false};

#ifdef _WIN32
static BOOL WINAPI ConsoleCtrlHandler(DWORD dwCtrlType) {
    if (dwCtrlType == CTRL_C_EVENT || dwCtrlType == CTRL_BREAK_EVENT || dwCtrlType == CTRL_CLOSE_EVENT) {
        g_live_stop_requested.store(true);
        return TRUE;
    }
    return FALSE;
}
#else
static void SignalHandler(int) {
    g_live_stop_requested.store(true);
}
#endif

static void DecryptLiveSegmentIfNeeded(
    const SegmentItem& seg,
    const WorkerOptions& opts,
    std::map<std::string, std::vector<uint8_t>>& key_cache,
    std::vector<uint8_t>& raw) {
    if (!seg.encrypted || seg.method != "AES_128") return;
    std::vector<uint8_t> key_bytes;
    if (!opts.custom_hls_key.empty()) {
        key_bytes = HexToBytes(opts.custom_hls_key);
    } else {
        auto it = key_cache.find(seg.key_uri);
        if (it != key_cache.end()) {
            key_bytes = it->second;
        } else {
            std::string krurl;
            if (FetchBytesWithRetry(seg.key_uri, opts.headers, key_bytes, krurl, opts.download_retry_count,
                                    opts.http_request_timeout_ms, opts.allow_loopback, false, &g_live_stop_requested) &&
                key_bytes.size() == 16) {
                key_cache[seg.key_uri] = key_bytes;
            }
        }
    }
    if (key_bytes.size() != 16) {
        std::cerr << "WARN: Live AES-128 key fetch failed for segment " << seg.index << "; refusing raw ciphertext\n";
        raw.clear();
        return;
    }
    std::vector<uint8_t> iv_bytes(16, 0);
    if (!seg.iv_hex.empty()) {
        auto parsed_iv = HexToBytes(seg.iv_hex);
        if (parsed_iv.size() >= 16) {
            std::memcpy(iv_bytes.data(), parsed_iv.data() + (parsed_iv.size() - 16), 16);
        } else if (!parsed_iv.empty()) {
            std::memcpy(iv_bytes.data() + (16 - parsed_iv.size()), parsed_iv.data(), parsed_iv.size());
        }
    } else {
        uint64_t seq = seg.index;
        for (int b = 15; b >= 8; --b) {
            iv_bytes[b] = static_cast<uint8_t>(seq & 0xFF);
            seq >>= 8;
        }
    }
    std::vector<uint8_t> decrypted;
    if (DecryptAes128Cbc(raw, key_bytes, iv_bytes, decrypted)) {
        raw = std::move(decrypted);
    } else {
        std::cerr << "WARN: Live AES-128 decryption failed for segment " << seg.index << "; refusing raw ciphertext\n";
        raw.clear();
    }
}

bool DownloadAndAssembleLiveTrack(
    TrackItem& track,
    const WorkerOptions& opts,
    const std::filesystem::path& track_dir,
    std::filesystem::path& out_assembled) {

    std::error_code ec;
    std::filesystem::create_directories(track_dir, ec);

#ifdef _WIN32
    SetConsoleCtrlHandler(ConsoleCtrlHandler, TRUE);
    HANDLE hStopEvent = nullptr;
    HANDLE hStopThreadDone = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    std::thread stop_watcher;
    wchar_t stop_ev_name[256]{};
    DWORD stop_ev_len = GetEnvironmentVariableW(L"RADIUM_LIVE_STOP_EVENT", stop_ev_name, 256);
    if (stop_ev_len > 0 && stop_ev_len < 256) {
        hStopEvent = OpenEventW(SYNCHRONIZE, FALSE, stop_ev_name);
        if (hStopEvent && hStopThreadDone) {
            stop_watcher = std::thread([hStopEvent, hStopThreadDone]() {
                HANDLE handles[2] = { hStopEvent, hStopThreadDone };
                DWORD res = WaitForMultipleObjects(2, handles, FALSE, INFINITE);
                if (res == WAIT_OBJECT_0) {
                    g_live_stop_requested.store(true);
                }
            });
        }
    }
    struct StopWatcherGuard {
        HANDLE hStopEvent;
        HANDLE hStopThreadDone;
        std::thread& t;
        ~StopWatcherGuard() {
            if (hStopThreadDone) SetEvent(hStopThreadDone);
            if (t.joinable()) t.join();
            if (hStopThreadDone) CloseHandle(hStopThreadDone);
            if (hStopEvent) CloseHandle(hStopEvent);
        }
    } stop_guard{hStopEvent, hStopThreadDone, stop_watcher};
#else
    struct sigaction sa{};
    sa.sa_handler = SignalHandler;
    sigaction(SIGINT, &sa, nullptr);
    sigaction(SIGTERM, &sa, nullptr);
#endif

    std::filesystem::path init_file;
    if (!track.init_url.empty()) {
        init_file = track_dir / "_init.mp4";
        if (!std::filesystem::exists(init_file, ec)) {
            std::vector<uint8_t> ibytes;
            std::string rurl;
            if (FetchBytesWithRetry(track.init_url, opts.headers, ibytes, rurl, opts.download_retry_count, opts.http_request_timeout_ms, opts.allow_loopback)) {
                std::ofstream ofs(init_file, std::ios::binary);
                ofs.write(reinterpret_cast<const char*>(ibytes.data()), static_cast<std::streamsize>(ibytes.size()));
            }
        }
    }

    std::set<std::string> seen_urls;
    std::vector<std::filesystem::path> seg_files;
    double total_recorded_sec = 0.0;
    std::map<std::string, std::vector<uint8_t>> key_cache;
    size_t seg_file_counter = 0;

    std::cout << "[Live] Recording dynamic stream: " << track.id << " ("
              << (track.resolution.empty() ? track.language : track.resolution) << ")\n" << std::flush;

    while (!g_live_stop_requested.load()) {
        for (const auto& seg : track.segments) {
            if (seen_urls.count(seg.url)) continue;
            seen_urls.insert(seg.url);

            std::string ext = (track.media_type == "SUBTITLES") ? ".vtt" : ".ts";
            char name_buf[32];
            std::snprintf(name_buf, sizeof(name_buf), "live_seg_%05zu%s", seg_file_counter++, ext.c_str());
            std::filesystem::path seg_path = track_dir / name_buf;

            std::vector<uint8_t> raw;
            std::string rurl;
            if (!FetchBytesWithRetry(seg.url, opts.headers, raw, rurl, opts.download_retry_count, opts.http_request_timeout_ms, opts.allow_loopback, false, &g_live_stop_requested)) {
                continue;
            }

            DecryptLiveSegmentIfNeeded(seg, opts, key_cache, raw);

            std::ofstream ofs(seg_path, std::ios::binary);
            ofs.write(reinterpret_cast<const char*>(raw.data()), static_cast<std::streamsize>(raw.size()));
            ofs.close();

            seg_files.push_back(seg_path);
            total_recorded_sec += seg.duration;

            std::cout << "[Live] Recorded " << std::fixed << std::setprecision(1) << total_recorded_sec
                      << "s (" << seg_files.size() << " segments)\n" << std::flush;

            if (opts.live_record_limit_sec > 0 && total_recorded_sec >= static_cast<double>(opts.live_record_limit_sec)) {
                break;
            }
        }

        if (opts.live_record_limit_sec > 0 && total_recorded_sec >= static_cast<double>(opts.live_record_limit_sec)) {
            break;
        }

        if (track.playlist_url.empty() || g_live_stop_requested.load()) {
            break;
        }

        // FluxDown clamped live poll interval [1s, 10s] based on target segment duration
        double target_dur_s = (!track.segments.empty() && track.segments.back().duration > 0.0)
            ? track.segments.back().duration : 2.0;
        int poll_ms = static_cast<int>(std::clamp(target_dur_s * 500.0, 1000.0, 10000.0));
        int poll_ticks = std::max(1, poll_ms / 100);
        for (int p = 0; p < poll_ticks; ++p) {
            if (g_live_stop_requested.load()) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        if (g_live_stop_requested.load()) break;

        // Re-fetch playlist for newly arrived sliding window segments
        std::vector<uint8_t> pl_bytes;
        std::string pl_res_url;
        if (!FetchBytesWithRetry(track.playlist_url, opts.headers, pl_bytes, pl_res_url, opts.download_retry_count, opts.http_request_timeout_ms, opts.allow_loopback, false, &g_live_stop_requested)) {
            continue;
        }
        std::string pl_text(reinterpret_cast<const char*>(pl_bytes.data()), pl_bytes.size());
        bool still_live = true;
        TrackItem refreshed_track;
        refreshed_track.id = track.id;
        refreshed_track.media_type = track.media_type;
        refreshed_track.playlist_url = track.playlist_url;
        ParseHlsMediaPlaylist(pl_text, track.playlist_url, refreshed_track, still_live);
        track.segments = std::move(refreshed_track.segments);

        if (!still_live) {
            // #EXT-X-ENDLIST was reached; process any final segments then break
            for (const auto& seg : track.segments) {
                if (seen_urls.count(seg.url)) continue;
                seen_urls.insert(seg.url);

                std::string ext = (track.media_type == "SUBTITLES") ? ".vtt" : ".ts";
                char name_buf[32];
                std::snprintf(name_buf, sizeof(name_buf), "live_seg_%05zu%s", seg_file_counter++, ext.c_str());
                std::filesystem::path seg_path = track_dir / name_buf;

                std::vector<uint8_t> raw;
                std::string rurl;
                if (FetchBytesWithRetry(seg.url, opts.headers, raw, rurl, opts.download_retry_count, opts.http_request_timeout_ms, opts.allow_loopback, false, &g_live_stop_requested)) {
                    DecryptLiveSegmentIfNeeded(seg, opts, key_cache, raw);
                    if (raw.empty()) continue;
                    std::ofstream ofs(seg_path, std::ios::binary);
                    ofs.write(reinterpret_cast<const char*>(raw.data()), static_cast<std::streamsize>(raw.size()));
                    ofs.close();
                    seg_files.push_back(seg_path);
                    total_recorded_sec += seg.duration;
                }
            }
            break;
        }
    }

    if (seg_files.empty()) return false;

    std::string assembled_ext = (track.media_type == "SUBTITLES") ? ".vtt" : ".mp4";
    out_assembled = track_dir / ("assembled_" + track.id + assembled_ext);
    std::vector<char> io_buf(1024 * 1024);
    std::ofstream out_f;
    out_f.rdbuf()->pubsetbuf(io_buf.data(), static_cast<std::streamsize>(io_buf.size()));
    out_f.open(out_assembled, std::ios::binary);
    if (!out_f) return false;

    std::vector<char> copy_buf(1024 * 1024);

    if (!init_file.empty() && std::filesystem::exists(init_file, ec)) {
        AppendBinaryFile(out_f, init_file, copy_buf);
    }

    for (const auto& sf : seg_files) {
        AppendBinaryFile(out_f, sf, copy_buf);
    }
    out_f.close();
    return true;
}

int RunFfmpegMux(const std::string& ffmpeg_bin, const std::vector<std::string>& args) {
#ifdef _WIN32
    auto escape_win_arg = [](const std::string& a) {
        std::string out = "\"";
        for (char c : a) {
            if (c == '"') out += "\\\"";
            else out.push_back(c);
        }
        out.push_back('"');
        return out;
    };
    std::ostringstream cmd;
    cmd << escape_win_arg(ffmpeg_bin);
    for (const auto& a : args) {
        cmd << " " << escape_win_arg(a);
    }
    std::string cmd_s = cmd.str();
    int wlen = MultiByteToWideChar(CP_UTF8, 0, cmd_s.data(), static_cast<int>(cmd_s.size()), nullptr, 0);
    std::wstring wcmd(wlen, 0);
    if (wlen > 0) {
        MultiByteToWideChar(CP_UTF8, 0, cmd_s.data(), static_cast<int>(cmd_s.size()), wcmd.data(), wlen);
    }
    STARTUPINFOW si{sizeof(STARTUPINFOW)};
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, wcmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        return -1;
    }
    // Scale FFmpeg mux timeout generously (10 min) and kill hung child on timeout
    if (WaitForSingleObject(pi.hProcess, 600000) == WAIT_TIMEOUT) {
        TerminateProcess(pi.hProcess, 1);
        WaitForSingleObject(pi.hProcess, 2000);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        return -2;
    }
    DWORD exit_code = 1;
    GetExitCodeProcess(pi.hProcess, &exit_code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return static_cast<int>(exit_code);
#else
    pid_t pid = fork();
    if (pid == 0) {
        std::vector<char*> argv_ptrs;
        argv_ptrs.push_back(const_cast<char*>(ffmpeg_bin.c_str()));
        for (const auto& a : args) {
            argv_ptrs.push_back(const_cast<char*>(a.c_str()));
        }
        argv_ptrs.push_back(nullptr);
        execvp(ffmpeg_bin.c_str(), argv_ptrs.data());
        _exit(127);
    }
    int status = 0;
    waitpid(pid, &status, 0);
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
#endif
}

} // namespace

int main(int argc, char* argv[]) {
#ifdef __GLIBC__
    mallopt(M_ARENA_MAX, 2);
#endif
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--version" || a == "-v") {
            std::cout << "N_m3u8DL-RE (Radium Stream Worker v0.3.0 / N_m3u8DL-RE v0.3.0-beta CLI contract)\n";
            return 0;
        }
        if (a == "--help" || a == "-h") {
            std::cout << "N_m3u8DL-RE v0.3.0 --auto-select --ffmpeg-binary-path --skip-download --write-meta-json\n";
            return 0;
        }
    }
    WorkerOptions opts = ParseWorkerArgs(argc, argv);
    if (opts.input.empty()) {
        std::cerr << "ERROR: Missing manifest input URL or file\n";
        return 1;
    }

    std::error_code ec;
    std::filesystem::create_directories(opts.tmp_dir, ec);

    ManifestMeta meta;
    if (!ExtractManifestInfo(opts, meta)) {
        std::cerr << "ERROR: Failed to parse manifest: " << opts.input << "\n";
        return 2;
    }

    if (opts.write_meta_json) {
        radium::json::Value root = radium::json::Object{};
        root["url"] = meta.url;
        root["isLive"] = meta.is_live;
        root["drmProtected"] = meta.drm_protected;
        root["drmSystem"] = meta.drm_system;
        radium::json::Array tarr;
        for (const auto& tr : meta.tracks) {
            radium::json::Value tobj = radium::json::Object{};
            tobj["id"] = tr.id;
            tobj["mediaType"] = tr.media_type;
            tobj["groupId"] = tr.group_id;
            tobj["language"] = tr.language;
            tobj["name"] = tr.name;
            tobj["codecs"] = tr.codecs;
            tobj["resolution"] = tr.resolution;
            tobj["bandwidth"] = tr.bandwidth;
            tobj["frameRate"] = tr.frame_rate;
            tobj["segmentsCount"] = static_cast<int64_t>(tr.segments.size());
            tobj["durationSec"] = tr.duration_sec;
            tobj["encrypted"] = tr.encrypted;
            tobj["encryptionMethod"] = tr.encryption_method;
            tarr.push_back(std::move(tobj));
        }
        root["tracks"] = std::move(tarr);

        std::ofstream mofs(opts.tmp_dir / "meta.json", std::ios::binary);
        mofs << root.dump();
        mofs.close();
    }

    if (opts.skip_download) {
        return 0;
    }

    if (meta.drm_protected) {
        std::cerr << "ERROR: DRM protected stream (" << meta.drm_system << ") is not supported.\n";
        return 3;
    }

    auto sel_video = SelectTracks(meta.tracks, "VIDEO", opts.select_video);
    auto sel_audio = SelectTracks(meta.tracks, "AUDIO", opts.select_audio);
    auto sel_subs = SelectTracks(meta.tracks, "SUBTITLES", opts.select_subtitle);

    std::vector<TrackItem> chosen;
    if (!opts.drop_video) {
        chosen.insert(chosen.end(), sel_video.begin(), sel_video.end());
    }
    if (!opts.drop_audio) {
        chosen.insert(chosen.end(), sel_audio.begin(), sel_audio.end());
    }
    chosen.insert(chosen.end(), sel_subs.begin(), sel_subs.end());

    if (chosen.empty()) {
        std::cerr << "ERROR: No tracks matched selection criteria\n";
        return 4;
    }

    std::vector<std::pair<TrackItem, std::filesystem::path>> assembled_inputs;
    for (auto tr : chosen) {
        std::filesystem::path tdir = opts.tmp_dir / ("track_" + tr.id);
        std::filesystem::path assembled_path;
        bool ok = false;
        if (meta.is_live || opts.live_record_limit_sec > 0) {
            ok = DownloadAndAssembleLiveTrack(tr, opts, tdir, assembled_path);
        } else {
            ok = DownloadAndAssembleTrack(tr, opts, tdir, assembled_path);
        }
        if (!ok) {
            std::cerr << "ERROR: Failed to download segments for track " << tr.id << "\n";
            return 4;
        }
        assembled_inputs.push_back({tr, assembled_path});
    }

    std::cout << "Muxing selected tracks with FFmpeg...\n" << std::flush;
    std::filesystem::create_directories(opts.save_dir, ec);
    std::filesystem::path out_file = opts.save_dir / (opts.save_name + "." + opts.mux_format);

    std::vector<std::string> ff_args = {"-y", "-loglevel", "error"};
    for (const auto& [tr, apath] : assembled_inputs) {
        ff_args.push_back("-i");
        ff_args.push_back(apath.string());
    }
    for (size_t idx = 0; idx < assembled_inputs.size(); ++idx) {
        ff_args.push_back("-map");
        ff_args.push_back(std::to_string(idx));
    }

    size_t a_idx = 0;
    size_t s_idx = 0;
    bool has_subs = false;
    for (const auto& [tr, _] : assembled_inputs) {
        if (tr.media_type == "AUDIO") {
            if (!tr.language.empty() && tr.language != "und") {
                ff_args.push_back("-metadata:s:a:" + std::to_string(a_idx));
                ff_args.push_back("language=" + tr.language);
            }
            if (!tr.name.empty()) {
                ff_args.push_back("-metadata:s:a:" + std::to_string(a_idx));
                ff_args.push_back("title=" + tr.name);
            }
            ++a_idx;
        } else if (tr.media_type == "SUBTITLES") {
            has_subs = true;
            if (!tr.language.empty() && tr.language != "und") {
                ff_args.push_back("-metadata:s:s:" + std::to_string(s_idx));
                ff_args.push_back("language=" + tr.language);
            }
            if (!tr.name.empty()) {
                ff_args.push_back("-metadata:s:s:" + std::to_string(s_idx));
                ff_args.push_back("title=" + tr.name);
            }
            ++s_idx;
        }
    }

    if (opts.mux_format == "m4a") {
        ff_args.insert(ff_args.end(), {"-c:a", "copy", "-vn"});
    } else if (opts.mux_format == "mp3") {
        ff_args.insert(ff_args.end(), {"-c:a", "libmp3lame", "-q:a", "2", "-vn"});
    } else if (opts.mux_format == "opus") {
        ff_args.insert(ff_args.end(), {"-c:a", "libopus", "-b:a", "160k", "-vn"});
    } else if (opts.mux_format == "flac") {
        ff_args.insert(ff_args.end(), {"-c:a", "flac", "-vn"});
    } else if (opts.mux_format == "wav") {
        ff_args.insert(ff_args.end(), {"-c:a", "pcm_s16le", "-vn"});
    } else if (opts.mux_format == "mp4") {
        ff_args.insert(ff_args.end(), {"-c:v", "copy", "-c:a", "copy"});
        if (has_subs) {
            ff_args.insert(ff_args.end(), {"-c:s", "mov_text"});
        }
    } else if (opts.mux_format == "mkv") {
        ff_args.insert(ff_args.end(), {"-c:v", "copy", "-c:a", "copy"});
        if (has_subs) {
            ff_args.insert(ff_args.end(), {"-c:s", (opts.sub_format == "VTT" ? "webvtt" : "subrip")});
        }
    } else {
        ff_args.insert(ff_args.end(), {"-c", "copy"});
    }
    ff_args.push_back(out_file.string());

    int mux_rc = RunFfmpegMux(opts.ffmpeg_binary_path, ff_args);
    if (mux_rc != 0) {
        std::cerr << "ERROR: FFmpeg muxing failed with exit code " << mux_rc << "\n";
        return 5;
    }

    if (opts.del_after_done && !opts.live_keep_segments) {
        for (const auto& [tr, apath] : assembled_inputs) {
            std::filesystem::remove(apath, ec);
            std::filesystem::remove_all(opts.tmp_dir / ("track_" + tr.id), ec);
        }
    }

    std::cout << "Done: " << out_file.string() << "\n" << std::flush;
    return 0;
}
