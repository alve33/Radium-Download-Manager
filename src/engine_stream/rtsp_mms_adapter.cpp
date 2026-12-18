// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — RTSP, MMS & Live Media Stream Adapter
#include "engine_stream/rtsp_mms_adapter.hpp"

#include <chrono>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>
#include <thread>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

#include "common/logger.hpp"
#include "common/path_sanitizer.hpp"
#include "common/process_utils.hpp"
#include "common/speed_meter.hpp"

namespace radium::stream {

RtspMmsAdapter::RtspMmsAdapter(std::filesystem::path ffmpeg_path, bool allow_loopback)
    : m_ffmpeg_path(std::move(ffmpeg_path)), m_allow_loopback(allow_loopback) {
    if (m_ffmpeg_path.empty()) {
        m_ffmpeg_path = PathSanitizer::FindWorkerBinary("ffmpeg", PathSanitizer::GetExecutableDir());
    }
}

bool RtspMmsAdapter::IsStreamUrl(std::string_view url) {
    static const std::string_view kProtocols[] = {
        "rtsp://", "rtsps://", "mms://", "mmst://", "rtmp://", "rtmpe://"
    };
    for (auto proto : kProtocols) {
        if (url.size() >= proto.size() && url.substr(0, proto.size()) == proto) {
            return true;
        }
    }
    return false;
}

bool RtspMmsAdapter::ValidateStreamUrl(std::string_view url) {
    if (!IsStreamUrl(url)) return false;
    for (char c : url) {
        if (static_cast<unsigned char>(c) <= 32 || c == '"' || c == '\\' || c == '\'' || c == '`') {
            return false;
        }
    }
    return true;
}

Result<std::filesystem::path> RtspMmsAdapter::ExecuteStreamCapture(
    TaskModel& task,
    std::atomic<bool>& pause_requested,
    std::atomic<bool>& cancel_requested,
    RtspProgressCallback on_progress) {

    if (!ValidateStreamUrl(task.url)) {
        task.state = TaskState::kFailed;
        task.error_code = "ERR_INVALID_URL";
        task.error_message = "Invalid or dangerous stream URL";
        return Result<std::filesystem::path>::Err(task.error_code, task.error_message);
    }

    if (!m_allow_loopback) {
        std::string host;
        size_t scheme_end = task.url.find("://");
        if (scheme_end != std::string::npos) {
            size_t host_start = scheme_end + 3;
            size_t at_pos = task.url.find('@', host_start);
            size_t slash_pos = task.url.find('/', host_start);
            if (at_pos != std::string::npos && (slash_pos == std::string::npos || at_pos < slash_pos)) {
                host_start = at_pos + 1;
            }
            size_t host_end = task.url.find_first_of(":/?", host_start);
            host = task.url.substr(host_start, host_end == std::string::npos ? std::string::npos : (host_end - host_start));
        }
        std::string lh = host;
        for (char& c : lh) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        bool is_private = (lh == "localhost" || lh == "::1" || lh == "[::1]" || lh == "0.0.0.0" ||
            lh.rfind("127.", 0) == 0 || lh.rfind("10.", 0) == 0 || lh.rfind("169.254.", 0) == 0 ||
            lh.rfind("192.168.", 0) == 0);
        if (!is_private && lh.rfind("172.", 0) == 0) {
            int oct2 = std::atoi(lh.c_str() + 4);
            if (oct2 >= 16 && oct2 <= 31) is_private = true;
        }
        if (is_private) {
            task.state = TaskState::kFailed;
            task.error_code = "ERR_SEC_SSRF_BLOCKED";
            task.error_message = "Private or loopback stream host blocked by SSRF policy";
            return Result<std::filesystem::path>::Err(task.error_code, task.error_message);
        }
    }

    std::error_code ec;
    if (!std::filesystem::exists(m_ffmpeg_path, ec)) {
        m_ffmpeg_path = PathSanitizer::FindWorkerBinary("ffmpeg", PathSanitizer::GetExecutableDir());
        if (!std::filesystem::exists(m_ffmpeg_path, ec)) {
            task.state = TaskState::kFailed;
            task.error_code = "ERR_FFMPEG_MISSING";
            task.error_message = "FFmpeg executable not found in PATH or tools/";
            return Result<std::filesystem::path>::Err(task.error_code, task.error_message);
        }
    }

    std::filesystem::path save_dir(task.save_dir);
    std::filesystem::create_directories(save_dir, ec);

    std::string out_name = task.file_name;
    if (out_name.empty()) {
        out_name = "stream_" + task.task_id.substr(0, 8) + ".mp4";
    }
    std::filesystem::path final_output = save_dir / out_name;
    std::filesystem::path temp_part = save_dir / (out_name + "." + task.task_id + ".part");
    const bool has_existing_part = std::filesystem::exists(temp_part, ec) && std::filesystem::file_size(temp_part, ec) > 0;
    std::filesystem::path capture_target = has_existing_part
        ? (save_dir / (out_name + "." + task.task_id + ".resume.part"))
        : temp_part;

    task.part_path = temp_part.string();
    task.state = TaskState::kDownloading;
    task.status_detail = "Capturing live stream via FFmpeg";

#ifdef _WIN32
    // Windows Job Object for process group containment
    HANDLE hJob = CreateJobObjectW(nullptr, nullptr);
    if (hJob) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION jeli = {0};
        jeli.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(hJob, JobObjectExtendedLimitInformation, &jeli, sizeof(jeli));
    }

    // Pipes for stderr capture and graceful stdin 'q' shutdown
    HANDLE hStdErrRead = nullptr, hStdErrWrite = nullptr;
    HANDLE hStdInRead = nullptr, hStdInWrite = nullptr;
    SECURITY_ATTRIBUTES sa;
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;
    sa.lpSecurityDescriptor = nullptr;

    CreatePipe(&hStdErrRead, &hStdErrWrite, &sa, 0);
    SetHandleInformation(hStdErrRead, HANDLE_FLAG_INHERIT, 0);
    CreatePipe(&hStdInRead, &hStdInWrite, &sa, 0);
    SetHandleInformation(hStdInWrite, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOEXW si{};
    si.StartupInfo.cb = sizeof(si);
    si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    si.StartupInfo.hStdInput = hStdInRead ? hStdInRead : GetStdHandle(STD_INPUT_HANDLE);
    si.StartupInfo.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
    si.StartupInfo.hStdError = hStdErrWrite;

    SIZE_T attr_list_size = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &attr_list_size);
    std::vector<uint8_t> attr_buf(attr_list_size);
    LPPROC_THREAD_ATTRIBUTE_LIST attr_list = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attr_buf.data());
    HANDLE inherit_handles[2] = {hStdErrWrite, hStdInRead};
    DWORD inherit_count = hStdInRead ? 2 : 1;
    bool has_attr_list = false;
    if (attr_list_size > 0 && InitializeProcThreadAttributeList(attr_list, 1, 0, &attr_list_size)) {
        if (UpdateProcThreadAttribute(attr_list, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                                      inherit_handles, inherit_count * sizeof(HANDLE), nullptr, nullptr)) {
            si.lpAttributeList = attr_list;
            has_attr_list = true;
        } else {
            DeleteProcThreadAttributeList(attr_list);
        }
    }

    PROCESS_INFORMATION pi = {0};

    auto infer_muxer_format = [](const std::string& name) -> std::wstring {
        auto dot = name.rfind('.');
        std::string ext = (dot == std::string::npos) ? "" : name.substr(dot);
        for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (ext == ".mp4" || ext == ".m4a" || ext == ".mov") return L"mp4";
        if (ext == ".ts") return L"mpegts";
        if (ext == ".webm") return L"webm";
        if (ext == ".flv") return L"flv";
        return L"matroska";
    };

    // Non-destructive capture: never overwrite prior temp_part on resume
    std::vector<std::wstring> argv = {
        m_ffmpeg_path.wstring(),
        L"-y",
        L"-i",
        PathSanitizer::Utf8ToPath(task.url).wstring(),
        L"-c",
        L"copy",
        L"-f",
        infer_muxer_format(out_name),
        capture_target.wstring()
    };
    std::wstring cmd = radium::process::BuildWindowsCommandLine(argv);

    std::vector<wchar_t> cmd_buf(cmd.begin(), cmd.end());
    cmd_buf.push_back(L'\0');

    DWORD create_flags = CREATE_NO_WINDOW | (has_attr_list ? EXTENDED_STARTUPINFO_PRESENT : 0);
    BOOL ok = CreateProcessW(
        nullptr, cmd_buf.data(), nullptr, nullptr, TRUE,
        create_flags, nullptr, nullptr, &si.StartupInfo, &pi);

    if (has_attr_list) {
        DeleteProcThreadAttributeList(attr_list);
    }
    CloseHandle(hStdErrWrite);
    if (hStdInRead) CloseHandle(hStdInRead);

    if (!ok) {
        if (hStdErrRead) CloseHandle(hStdErrRead);
        if (hStdInWrite) CloseHandle(hStdInWrite);
        if (hJob) CloseHandle(hJob);
        task.state = TaskState::kFailed;
        task.error_code = "ERR_PROCESS_SPAWN";
        task.error_message = "Failed to spawn FFmpeg process";
        return Result<std::filesystem::path>::Err(task.error_code, task.error_message);
    }

    if (hJob) {
        AssignProcessToJobObject(hJob, pi.hProcess);
    }

    char buffer[1024];
    DWORD bytesRead = 0;
    std::string line_accum;

    DWORD exit_code = 0;
    radium::TransferSpeedMeter rtsp_speed_meter;
    rtsp_speed_meter.Reset(task.downloaded_bytes);
    while (true) {
        if (pause_requested.load() || cancel_requested.load()) {
            if (hStdInWrite) {
                DWORD wr = 0;
                const char quit_cmd[] = "q\n";
                WriteFile(hStdInWrite, quit_cmd, 2, &wr, nullptr);
                CloseHandle(hStdInWrite);
                hStdInWrite = nullptr;
            }
            if (WaitForSingleObject(pi.hProcess, 3000) != WAIT_OBJECT_0) {
                TerminateProcess(pi.hProcess, 1);
            }
            break;
        }

        DWORD avail = 0;
        if (PeekNamedPipe(hStdErrRead, nullptr, 0, nullptr, &avail, nullptr) && avail > 0) {
            if (ReadFile(hStdErrRead, buffer, sizeof(buffer) - 1, &bytesRead, nullptr) && bytesRead > 0) {
                buffer[bytesRead] = '\0';
                line_accum += buffer;

                size_t nl;
                while ((nl = line_accum.find('\n')) != std::string::npos || (nl = line_accum.find('\r')) != std::string::npos) {
                    std::string line = line_accum.substr(0, nl);
                    line_accum.erase(0, nl + 1);

                    // Parse time=00:01:23.45 and size
                    auto time_pos = line.find("time=");
                    if (time_pos != std::string::npos) {
                        std::string time_str = line.substr(time_pos + 5, 11);
                        int h = 0, m = 0;
                        double s = 0.0;
                        if (sscanf(time_str.c_str(), "%d:%d:%lf", &h, &m, &s) == 3) {
                            double dur = h * 3600.0 + m * 60.0 + s;
                            task.downloaded_bytes = std::filesystem::exists(temp_part, ec) ? std::filesystem::file_size(temp_part, ec) : 0;
                            task.speed_bps = rtsp_speed_meter.Update(task.downloaded_bytes);
                            task.status_detail = "Capturing stream (" + time_str + ")";

                            if (on_progress) {
                                RtspProgress prog;
                                prog.task_id = task.task_id;
                                prog.downloaded_bytes = task.downloaded_bytes;
                                prog.duration_sec = dur;
                                prog.speed_bps = task.speed_bps;
                                prog.status_detail = task.status_detail;
                                on_progress(prog);
                            }
                        }
                    }
                }
            }
        }

        if (GetExitCodeProcess(pi.hProcess, &exit_code) && exit_code != STILL_ACTIVE) {
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }

    WaitForSingleObject(pi.hProcess, 1000);
    GetExitCodeProcess(pi.hProcess, &exit_code);

    if (hStdInWrite) {
        CloseHandle(hStdInWrite);
        hStdInWrite = nullptr;
    }
    CloseHandle(hStdErrRead);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    if (hJob) CloseHandle(hJob);

    if (cancel_requested.load()) {
        std::filesystem::remove(temp_part, ec);
        if (capture_target != temp_part) std::filesystem::remove(capture_target, ec);
        task.state = TaskState::kCanceled;
        task.status_detail = "Canceled";
        return Result<std::filesystem::path>::Err("ERR_CANCELED", "Stream capture canceled");
    }

    if (pause_requested.load()) {
        task.state = TaskState::kPaused;
        task.status_detail = "Paused";
        return Result<std::filesystem::path>::Err("ERR_PAUSED", "Stream capture paused");
    }

    if (exit_code != 0) {
        std::error_code ec_rem;
        if (capture_target != temp_part) {
            std::filesystem::remove(capture_target, ec_rem);
        } else {
            std::filesystem::remove(temp_part, ec_rem);
        }
        task.state = TaskState::kFailed;
        task.error_code = "ERR_FFMPEG_FAILED";
        task.error_message = "FFmpeg process failed with exit code " + std::to_string(exit_code);
        task.status_detail = task.error_message;
        return Result<std::filesystem::path>::Err(task.error_code, task.error_message);
    }

    if (capture_target != temp_part && std::filesystem::exists(capture_target, ec) &&
        std::filesystem::file_size(capture_target, ec) > 0) {
        // Append resumed stream segment into temp_part via FFmpeg concat demuxer
        std::filesystem::path concat_list = save_dir / (out_name + "." + task.task_id + ".concat.txt");
        std::filesystem::path merged_part = save_dir / (out_name + "." + task.task_id + ".merged.part");
        {
            std::ofstream ofs(concat_list);
            ofs << "file '" << temp_part.generic_string() << "'\n";
            ofs << "file '" << capture_target.generic_string() << "'\n";
        }
        std::wstring mcmd = L"\"" + m_ffmpeg_path.wstring() + L"\" -nostdin -y -f concat -safe 0 -i \"" +
                            concat_list.wstring() + L"\" -c copy \"" + merged_part.wstring() + L"\"";
        std::vector<wchar_t> mcmd_buf(mcmd.begin(), mcmd.end());
        mcmd_buf.push_back(L'\0');
        STARTUPINFOW msi{};
        msi.cb = sizeof(msi);
        PROCESS_INFORMATION mpi{};
        if (CreateProcessW(nullptr, mcmd_buf.data(), nullptr, nullptr, FALSE,
                           CREATE_NO_WINDOW, nullptr, nullptr, &msi, &mpi)) {
            WaitForSingleObject(mpi.hProcess, 30000);
            DWORD mexit = 1;
            GetExitCodeProcess(mpi.hProcess, &mexit);
            CloseHandle(mpi.hProcess);
            CloseHandle(mpi.hThread);
            if (mexit == 0 && std::filesystem::exists(merged_part, ec) &&
                std::filesystem::file_size(merged_part, ec) > 0) {
                std::filesystem::rename(merged_part, temp_part, ec);
            }
        }
        std::filesystem::remove(concat_list, ec);
        std::filesystem::remove(capture_target, ec);
        std::filesystem::remove(merged_part, ec);
    }

    if (std::filesystem::exists(temp_part, ec) && std::filesystem::file_size(temp_part, ec) > 0) {
        std::filesystem::rename(temp_part, final_output, ec);
        task.state = TaskState::kCompleted;
        task.downloaded_bytes = std::filesystem::file_size(final_output, ec);
        task.total_bytes = task.downloaded_bytes;
        task.status_detail = "Stream Capture Completed";
        return Result<std::filesystem::path>::Ok(final_output);
    }

    task.state = TaskState::kFailed;
    task.error_code = "ERR_STREAM_EMPTY";
    task.error_message = "Stream capture produced empty file";
    task.status_detail = task.error_message;
    return Result<std::filesystem::path>::Err(task.error_code, task.error_message);

#else
    (void)pause_requested;
    (void)cancel_requested;
    (void)on_progress;
    (void)final_output;
    (void)temp_part;
    task.state = TaskState::kFailed;
    task.error_code = "ERR_UNSUPPORTED_PLATFORM";
    task.error_message = "RTSP/MMS stream capture is unsupported on this platform";
    task.status_detail = task.error_message;
    return Result<std::filesystem::path>::Err(task.error_code, task.error_message);
#endif
}

} // namespace radium::stream
