// SPDX-License-Identifier: Apache-2.0
// Radium Stream Engine — Command/format selector construction and ACL-restricted response/cookie writers.
#include "engine_stream/nm3u8dl_re_adapter.hpp"
#include "engine_stream/video_extractor.hpp"

#include <algorithm>
#include <cctype>
#include <regex>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#include <sddl.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace radium::stream {

namespace {

std::string TrimCmdView(std::string_view sv) {
    while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t' || sv.front() == '\r' || sv.front() == '\n')) {
        sv.remove_prefix(1);
    }
    while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t' || sv.back() == '\r' || sv.back() == '\n')) {
        sv.remove_suffix(1);
    }
    return std::string(sv);
}

std::string ToLowerCmdStr(std::string_view sv) {
    std::string s(sv);
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

} // namespace

std::string Nm3u8dlReAdapter::BuildYtDlpFormatSelector(
    std::string_view requested_filter,
    int target_height,
    bool wants_audio_only,
    std::string_view preferred_container) {
    std::string filter_s = ToLowerCmdStr(TrimCmdView(requested_filter));
    std::string cont = ToLowerCmdStr(TrimCmdView(preferred_container));
    if (cont.empty()) cont = "mp4";

    if (wants_audio_only || filter_s == "audio" || filter_s == "audio-only") {
        return "bestaudio[ext=m4a]/bestaudio[ext=aac]/bestaudio/best/ba";
    }

    if (target_height > 0) {
        std::string hs = std::to_string(target_height);
        int min_w = 0;
        int min_h = 0;
        if (target_height >= 2160) {
            min_w = 2600;
            min_h = 1450;
        } else if (target_height >= 1440) {
            min_w = 1950;
            min_h = 1100;
        } else if (target_height >= 1080) {
            min_w = 1300;
            min_h = 750;
        } else if (target_height >= 720) {
            min_w = 900;
            min_h = 500;
        } else if (target_height >= 480) {
            min_w = 650;
            min_h = 370;
        } else if (target_height >= 360) {
            min_w = 450;
            min_h = 250;
        } else {
            min_w = static_cast<int>(target_height * 1.2);
            min_h = static_cast<int>(target_height * 0.7);
        }
        std::string ws = std::to_string(min_w);
        std::string h_min = std::to_string(min_h);

        if (cont == "mkv" || cont == "webm") {
            return "bestvideo[height<=" + hs + "][width>=" + ws + "]+bestaudio/"
                   "bestvideo[height=" + hs + "]+bestaudio/"
                   "bestvideo[width=" + hs + "]+bestaudio/"
                   "bestvideo[height<=" + hs + "][height>=" + h_min + "]+bestaudio/"
                   "best[height<=" + hs + "]/bestvideo[height<=" + hs + "]+bestaudio/b";
        }

        return "bestvideo[height<=" + hs + "][width>=" + ws + "][vcodec^=avc1]+bestaudio[ext=m4a]/"
               "bestvideo[height=" + hs + "][vcodec^=avc1]+bestaudio[ext=m4a]/"
               "bestvideo[width=" + hs + "][vcodec^=avc1]+bestaudio[ext=m4a]/"
               "bestvideo[height<=" + hs + "][height>=" + h_min + "][vcodec^=avc1]+bestaudio[ext=m4a]/"
               "bestvideo[height<=" + hs + "][width>=" + ws + "][ext=mp4]+bestaudio[ext=m4a]/"
               "bestvideo[height=" + hs + "][ext=mp4]+bestaudio[ext=m4a]/"
               "bestvideo[width=" + hs + "][ext=mp4]+bestaudio[ext=m4a]/"
               "bestvideo[height<=" + hs + "][height>=" + h_min + "][ext=mp4]+bestaudio[ext=m4a]/"
               "bestvideo[height<=" + hs + "][width>=" + ws + "]+bestaudio/"
               "bestvideo[height=" + hs + "]+bestaudio/"
               "bestvideo[width=" + hs + "]+bestaudio/"
               "bestvideo[height<=" + hs + "][height>=" + h_min + "]+bestaudio/"
               "best[height<=" + hs + "]/bestvideo[height<=" + hs + "]+bestaudio/b";
    }

    if (!filter_s.empty() && filter_s != "best" && filter_s != "auto") {
        if (std::all_of(filter_s.begin(), filter_s.end(), ::isdigit)) {
            return filter_s + "+bestaudio/" + filter_s;
        }
        std::smatch hm;
        static const std::regex kHRe(R"((\d{3,4})p?)");
        if (std::regex_search(filter_s, hm, kHRe)) {
            int th = std::stoi(hm[1].str());
            return BuildYtDlpFormatSelector(requested_filter, th, false, preferred_container);
        }
    }

    if (cont == "mkv" || cont == "webm") {
        return "bestvideo+bestaudio/best";
    }
    return "bestvideo[ext=mp4]+bestaudio[ext=m4a]/bestvideo+bestaudio/best[ext=mp4]/best";
}

Result<std::filesystem::path> Nm3u8dlReAdapter::WriteRestrictedResponseFile(
    const std::filesystem::path& task_tmp_dir,
    const std::string& filename,
    const std::vector<std::string>& lines) {

    std::error_code ec;
    std::filesystem::create_directories(task_tmp_dir, ec);
    if (ec) {
        return Result<std::filesystem::path>::Err("ERR_STORAGE_TMP", "Cannot create task temp dir");
    }
    std::filesystem::path rsp_path = task_tmp_dir / filename;

#ifdef _WIN32
    SECURITY_ATTRIBUTES sa;
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = FALSE;
    PSECURITY_DESCRIPTOR pSD = nullptr;
    if (ConvertStringSecurityDescriptorToSecurityDescriptorW(
            L"D:P(A;;GA;;;SY)(A;;GA;;;OW)",
            SDDL_REVISION_1,
            &pSD,
            nullptr)) {
        sa.lpSecurityDescriptor = pSD;
    } else {
        sa.lpSecurityDescriptor = nullptr;
    }

    HANDLE hFile = CreateFileW(
        rsp_path.wstring().c_str(),
        GENERIC_WRITE,
        0, // Exclusive access (no sharing while writing credentials)
        &sa,
        CREATE_ALWAYS,
        FILE_ATTRIBUTE_TEMPORARY,
        nullptr);

    if (pSD) {
        LocalFree(pSD);
    }

    if (hFile == INVALID_HANDLE_VALUE) {
        return Result<std::filesystem::path>::Err("ERR_STORAGE_RSP", "Cannot create restricted response file");
    }
    std::ostringstream content;
    for (const auto& line : lines) content << line << "\n";
    std::string data = content.str();
    DWORD written = 0;
    BOOL ok = WriteFile(hFile, data.data(), static_cast<DWORD>(data.size()), &written, nullptr);
    FlushFileBuffers(hFile);
    CloseHandle(hFile);
    if (!ok || written != static_cast<DWORD>(data.size())) {
        return Result<std::filesystem::path>::Err("ERR_STORAGE_RSP", "Incomplete write to response file");
    }
    return Result<std::filesystem::path>::Ok(rsp_path);
#else
    ::chmod(task_tmp_dir.c_str(), 0700);
    int fd = ::open(rsp_path.c_str(), O_CREAT | O_WRONLY | O_TRUNC, 0600);
    if (fd < 0) {
        return Result<std::filesystem::path>::Err("ERR_STORAGE_RSP", "Cannot create restricted response file");
    }

    std::ostringstream content;
    for (const auto& line : lines) {
        content << line << "\n";
    }
    std::string data = content.str();
    ssize_t w = ::write(fd, data.data(), data.size());
    ::fsync(fd);
    ::close(fd);
    if (w != static_cast<ssize_t>(data.size())) {
        return Result<std::filesystem::path>::Err("ERR_STORAGE_RSP", "Incomplete write to response file");
    }
    return Result<std::filesystem::path>::Ok(rsp_path);
#endif
}

Result<std::filesystem::path> Nm3u8dlReAdapter::WriteNetscapeCookieFile(
    const std::filesystem::path& task_tmp_dir,
    const std::string& filename,
    const std::string& cookie_str,
    const std::string& domain_hint) {
    if (cookie_str.empty()) {
        return Result<std::filesystem::path>::Err("ERR_COOKIE_EMPTY", "Cookie string is empty");
    }

    std::string primary_domain = ".youtube.com";
    std::string root_domain;
    if (!domain_hint.empty()) {
        std::string d = domain_hint;
        auto ppos = d.find("://");
        if (ppos != std::string::npos) d = d.substr(ppos + 3);
        auto spos = d.find_first_of("/:?#");
        if (spos != std::string::npos) d = d.substr(0, spos);
        if (d.find("youtube.com") != std::string::npos || d.find("youtu.be") != std::string::npos) {
            primary_domain = ".youtube.com";
        } else if (!d.empty()) {
            std::string reg = engine_stream::VideoExtractionManager::ExtractRegistrableDomain(d);
            if (!reg.empty()) {
                root_domain = "." + reg;
                primary_domain = root_domain;
            } else {
                primary_domain = (d.front() == '.') ? d : ("." + d);
            }
        }
    }

    std::vector<std::string> lines;
    lines.push_back("# Netscape HTTP Cookie File");
    lines.push_back("# https://curl.se/docs/http-cookies.html");
    lines.push_back("# This file is generated by Radium Download Manager. Do not edit.");

    std::string_view sv = cookie_str;
    while (!sv.empty()) {
        auto semi = sv.find(';');
        std::string_view pair = (semi != std::string_view::npos) ? sv.substr(0, semi) : sv;
        sv = (semi != std::string_view::npos) ? sv.substr(semi + 1) : std::string_view();

        while (!pair.empty() && (pair.front() == ' ' || pair.front() == '\t' || pair.front() == '\r' || pair.front() == '\n')) {
            pair.remove_prefix(1);
        }
        while (!pair.empty() && (pair.back() == ' ' || pair.back() == '\t' || pair.back() == '\r' || pair.back() == '\n')) {
            pair.remove_suffix(1);
        }
        if (pair.empty()) continue;

        auto eq = pair.find('=');
        if (eq == std::string_view::npos || eq == 0) continue;

        std::string key(pair.substr(0, eq));
        std::string val(pair.substr(eq + 1));

        std::string entry = primary_domain + "\tTRUE\t/\tTRUE\t2147483647\t" + key + "\t" + val;
        lines.push_back(entry);

        if (primary_domain == ".youtube.com") {
            std::string gentry = ".google.com\tTRUE\t/\tTRUE\t2147483647\t" + key + "\t" + val;
            lines.push_back(gentry);
        }
    }

    return WriteRestrictedResponseFile(task_tmp_dir, filename, lines);
}

} // namespace radium::stream
