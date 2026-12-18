// SPDX-License-Identifier: Apache-2.0
#include "core/detail/controller_helpers.hpp"
#include "brisk_engine/http_client.hpp"
#include "common/path_sanitizer.hpp"
#include "common/types.hpp"
#include "domain/validation.hpp"
#include "engine_stream/video_extractor.hpp"

#include <cctype>
#include <chrono>
#include <iomanip>
#include <sstream>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace radium::detail {

#ifdef _WIN32
void TriggerSystemShutdown() {
    HANDLE hToken = nullptr;
    if (OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &hToken)) {
        TOKEN_PRIVILEGES tp;
        if (LookupPrivilegeValueW(nullptr, SE_SHUTDOWN_NAME, &tp.Privileges[0].Luid)) {
            tp.PrivilegeCount = 1;
            tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
            AdjustTokenPrivileges(hToken, FALSE, &tp, 0, nullptr, nullptr);
        }
        CloseHandle(hToken);
    }
    InitiateSystemShutdownExW(nullptr, nullptr, 0, TRUE, FALSE, SHTDN_REASON_MAJOR_APPLICATION | SHTDN_REASON_MINOR_OTHER);
}

void TriggerSystemSleep() {
    SetSystemPowerState(TRUE, FALSE);
}

#endif

int64_t QpcNowUs() {
#ifdef _WIN32
    static const int64_t kFreq = []() {
        LARGE_INTEGER f{};
        QueryPerformanceFrequency(&f);
        return f.QuadPart > 0 ? f.QuadPart : 1000000LL;
    }();
    LARGE_INTEGER cnt{};
    QueryPerformanceCounter(&cnt);
    return (cnt.QuadPart * 1000000LL) / kFreq;
#else
    return std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
#endif
}

std::string BytesToHexStr(const std::vector<uint8_t>& bytes) {
    std::ostringstream oss;
    oss << std::hex << std::setfill('0');
    for (uint8_t b : bytes) {
        oss << std::setw(2) << static_cast<unsigned int>(b);
    }
    return oss.str();
}

std::vector<uint8_t> HexStrToBytes(std::string_view hex) {
    std::vector<uint8_t> bytes;
    if (hex.size() % 2 != 0) return bytes;
    bytes.reserve(hex.size() / 2);
    for (size_t i = 0; i < hex.size(); i += 2) {
        unsigned int byte_val = 0;
        std::stringstream ss;
        ss << std::hex << hex.substr(i, 2);
        if (ss >> byte_val) {
            bytes.push_back(static_cast<uint8_t>(byte_val));
        } else {
            return {};
        }
    }
    return bytes;
}

std::string ExtractHostFromUrl(const std::string& url) {
    if (url.empty()) return "";
    auto parsed = radium::brisk::HttpClient::ParseUrl(url);
    if (parsed.ok()) return parsed.value->host;
    return "";
}

std::string ExtractExtensionLower(const std::string& filename) {
    if (filename.empty()) return "";
    auto dot = filename.find_last_of('.');
    if (dot == std::string::npos || dot + 1 >= filename.size()) return "";
    std::string ext = filename.substr(dot + 1);
    for (char& c : ext) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
    }
    return ext;
}

std::optional<std::filesystem::path> ResolveTaskOutputPath(
    const std::filesystem::path& save_dir,
    const std::filesystem::path& relative_path) {
    if (relative_path.empty() || relative_path.is_absolute() || relative_path.has_root_name() ||
        relative_path.has_root_directory()) {
        return std::nullopt;
    }
    for (const auto& component : relative_path) {
        if (component == "..") return std::nullopt;
    }

    std::error_code ec;
    const auto root = std::filesystem::weakly_canonical(save_dir, ec);
    if (ec) return std::nullopt;
    const auto target = std::filesystem::weakly_canonical(root / relative_path, ec);
    if (ec) return std::nullopt;
    const auto relative_target = target.lexically_relative(root);
    if (relative_target.empty() || relative_target.is_absolute()) return std::nullopt;
    const auto first_component = relative_target.begin();
    if (first_component == relative_target.end() || *first_component == "..") return std::nullopt;
    return target;
}

bool IsTransientRetryableError(const std::string& error_code) {
    return radium::domain::IsTransientRetryableErrorCode(error_code);
}

bool IsValidTimeFormat(const std::string& t) {
    return radium::domain::IsValidTimeFormat(t);
}

bool IsTimeInScheduledWindow(const std::string& cur, const std::string& start, const std::string& stop) {
    return radium::domain::IsTimeInScheduledWindow(cur, start, stop);
}

bool HasScheduleWindowElapsed(const std::string& cur, const std::string& start, const std::string& stop) {
    return radium::domain::HasScheduleWindowElapsed(cur, start, stop);
}

bool IsYouTubeOrSiteVideoTask(const radium::TaskModel& task) {
    const bool is_direct_manifest = (task.url.find(".m3u8") != std::string::npos ||
                                     task.url.find(".mpd") != std::string::npos);
    const auto& body = task.stream_options.cached_manifest_body;
    return task.url.find("youtube.com") != std::string::npos ||
           task.url.find("youtu.be") != std::string::npos ||
           task.url.find("googlevideo.com") != std::string::npos ||
           task.page_url.find("youtube.com") != std::string::npos ||
           task.page_url.find("youtu.be") != std::string::npos ||
           body.find("\"radiumType\":\"YOUTUBE_STREAM\"") != std::string::npos ||
           body.find("\"radiumType\":\"SITE_EXTRACTION\"") != std::string::npos ||
           body.find("\"fluxType\":\"YOUTUBE_STREAM\"") != std::string::npos ||
           body.find("\"fluxType\": \"YOUTUBE_STREAM\"") != std::string::npos ||
           (!is_direct_manifest &&
            (radium::PathSanitizer::IsWebpageWatchUrl(task.url) ||
             radium::engine_stream::VideoExtractionManager::IsSupportedVideoSiteUrl(task.url)));
}

} // namespace radium::detail
