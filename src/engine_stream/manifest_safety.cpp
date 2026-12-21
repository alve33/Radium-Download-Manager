// SPDX-License-Identifier: Apache-2.0
// Radium Stream Engine — Manifest URL, body, SSRF, and flag-injection safety validation.
#include "engine_stream/nm3u8dl_re_adapter.hpp"
#include "brisk_engine/http_client.hpp"
#include "common/path_sanitizer.hpp"

#include <cctype>
#include <exception>
#include <sstream>
#include <string>
#include <string_view>

namespace radium::stream {

namespace {

std::string TrimManifestView(std::string_view sv) {
    while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t' || sv.front() == '\r' || sv.front() == '\n')) {
        sv.remove_prefix(1);
    }
    while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t' || sv.back() == '\r' || sv.back() == '\n')) {
        sv.remove_suffix(1);
    }
    return std::string(sv);
}

} // namespace

Result<void> Nm3u8dlReAdapter::ValidateManifestSafety(std::string_view url, std::string_view body) const {
    if (!url.empty()) {
        if (url.front() == '-' || url.front() == '@') {
            return Result<void>::Err("ERR_SEC_FLAG_INJECTION", "Manifest URL cannot begin with '-' or '@'");
        }
        for (char c : url) {
            if (static_cast<unsigned char>(c) <= 32 || c == '"' || c == '\\' || c == '\'' || c == '`') {
                return Result<void>::Err("ERR_SEC_FLAG_INJECTION", "Invalid or dangerous characters in manifest URL");
            }
        }
        auto pu = brisk::HttpClient::ParseUrl(url);
        if (!pu.ok()) {
            return Result<void>::Err(pu.error->code, pu.error->message);
        }
        if (pu.value->is_loopback_or_private && !m_cfg.allow_loopback_manifests) {
            return Result<void>::Err("ERR_SEC_SSRF_BLOCKED", "Loopback/private manifest URLs are blocked");
        }
    }

    if (body.size() > 10 * 1024 * 1024) {
        return Result<void>::Err("ERR_STREAM_MANIFEST_TOO_LARGE", "Manifest exceeds 10 MB maximum size limit");
    }

    // Defect B Fix: Reject JSON descriptors or non-manifest bodies passed as cached_manifest_body
    std::string trimmed = TrimManifestView(body);
    if (!trimmed.empty()) {
        if (trimmed.front() == '{' || trimmed.front() == '[') {
            return Result<void>::Err(
                "ERR_STREAM_INVALID_MANIFEST",
                "Nm3u8dlReAdapter expects actual HLS (#EXTM3U) or DASH (<MPD) manifest text, not a JSON descriptor");
        }
        bool is_hls = (trimmed.rfind("#EXTM3U", 0) == 0 ||
                       trimmed.find("#EXT-X-STREAM-INF") != std::string::npos ||
                       trimmed.find("#EXT-X-TARGETDURATION") != std::string::npos);
        bool is_dash = (trimmed.find("<MPD") != std::string::npos ||
                        trimmed.find(":MPD") != std::string::npos);
        bool is_mss = (trimmed.find("<SmoothStreamingMedia") != std::string::npos);
        if (!is_hls && !is_dash && !is_mss) {
            return Result<void>::Err(
                "ERR_STREAM_INVALID_MANIFEST",
                "Cached manifest body is not a valid HLS (#EXTM3U) or MPEG-DASH (<MPD) manifest");
        }
    } else if (!url.empty() && PathSanitizer::IsWebpageWatchUrl(url)) {
        return Result<void>::Err(
            "ERR_STREAM_INVALID_MANIFEST",
            "Webpage watch URL cannot be passed directly to N_m3u8DL-RE as an HLS/DASH manifest");
    }

    std::string lower(body);
    for (char& c : lower) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

    // Line-by-line structural check for URI lines and key tags
    std::istringstream stream(lower);
    std::string line;
    while (std::getline(stream, line)) {
        line = TrimManifestView(line);
        if (line.empty()) continue;
        if (line.find("file://") != std::string::npos ||
            line.find("smb://") != std::string::npos ||
            line.find("\\\\") != std::string::npos) {
            return Result<void>::Err("ERR_SEC_HOSTILE_MANIFEST", "Manifest contains forbidden local file/UNC URI");
        }
        if (!m_cfg.allow_loopback_manifests) {
            bool is_private_or_loopback = false;
            const char* bad_prefixes[] = {
                "http://127.", "https://127.",
                "http://localhost", "https://localhost",
                "http://169.254.", "https://169.254.",
                "http://10.", "https://10.",
                "http://192.168.", "https://192.168.",
                "http://[::1]", "https://[::1]",
                "http://[fe80:", "https://[fe80:"
            };
            for (const char* bp : bad_prefixes) {
                if (line.find(bp) != std::string::npos) {
                    is_private_or_loopback = true;
                    break;
                }
            }
            if (!is_private_or_loopback && (line.find("http://172.") != std::string::npos || line.find("https://172.") != std::string::npos)) {
                auto pos = line.find("://172.");
                if (pos != std::string::npos) {
                    size_t oct_start = pos + 7;
                    size_t oct_end = line.find('.', oct_start);
                    if (oct_end != std::string::npos) {
                        try {
                            int oct = std::stoi(line.substr(oct_start, oct_end - oct_start));
                            if (oct >= 16 && oct <= 31) is_private_or_loopback = true;
                        } catch (const std::exception&) {}
                    }
                }
            }
            if (is_private_or_loopback) {
                return Result<void>::Err("ERR_SEC_HOSTILE_MANIFEST", "Manifest contains loopback/link-local SSRF segment URI");
            }
        }
    }
    return Result<void>::Ok();
}

} // namespace radium::stream
