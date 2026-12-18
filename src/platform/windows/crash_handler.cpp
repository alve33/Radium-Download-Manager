// SPDX-License-Identifier: Apache-2.0
#include "platform/windows/crash_handler.hpp"

#ifdef _WIN32

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <dbghelp.h>
#include <crtdbg.h>
#include <stdlib.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "common/version.hpp"

namespace radium::platform {

namespace {

using MiniDumpWriteDumpFn = BOOL(WINAPI*)(
    HANDLE, DWORD, HANDLE, MINIDUMP_TYPE,
    PMINIDUMP_EXCEPTION_INFORMATION,
    PMINIDUMP_USER_STREAM_INFORMATION,
    PMINIDUMP_CALLBACK_INFORMATION);

std::atomic<bool> g_crash_written{false};
MiniDumpWriteDumpFn g_mini_dump_fn{nullptr};
wchar_t g_crash_dir_buf[4096]{};

std::filesystem::path GetCrashDirectory() {
    if (const wchar_t* local_app = _wgetenv(L"LOCALAPPDATA")) {
        std::filesystem::path dir = std::filesystem::path(local_app) / L"Radium" / L"crashes";
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        return dir;
    }
    std::error_code ec;
    auto dir = std::filesystem::temp_directory_path(ec) / "Radium" / "crashes";
    std::filesystem::create_directories(dir, ec);
    return dir;
}

void RotateOldCrashDumps(const std::filesystem::path& dir, size_t keep_count = 5) {
    std::error_code ec;
    std::vector<std::filesystem::directory_entry> dmps;
    for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
        if (entry.is_regular_file() && entry.path().extension() == ".dmp") {
            dmps.push_back(entry);
        }
    }
    if (dmps.size() <= keep_count) {
        return;
    }
    std::sort(dmps.begin(), dmps.end(), [](const auto& a, const auto& b) {
        std::error_code e1, e2;
        return a.last_write_time(e1) < b.last_write_time(e2);
    });
    const size_t to_remove = dmps.size() - keep_count;
    for (size_t i = 0; i < to_remove; ++i) {
        auto json_pair = dmps[i].path();
        json_pair.replace_extension(".json");
        std::filesystem::remove(dmps[i].path(), ec);
        std::filesystem::remove(json_pair, ec);
    }
}

void WriteCrashArtifacts(EXCEPTION_POINTERS* ex_info, DWORD exception_code, const char* kind) {
    if (g_crash_written.exchange(true, std::memory_order_acq_rel)) {
        return;
    }

    if (g_crash_dir_buf[0] == L'\0') {
        return;
    }

    const ULONGLONG tick = GetTickCount64();
    const DWORD pid = GetCurrentProcessId();
    const DWORD tid = GetCurrentThreadId();

    // 0. Request out-of-process minidump from CrashWatchdog first (client.rs:315 / monitor.rs)
    bool watchdog_dumped = false;
    {
        wchar_t pipe_name[128]{};
        if (swprintf_s(pipe_name, 128, L"\\\\.\\pipe\\RadiumCrash_%lu", static_cast<unsigned long>(pid)) > 0) {
            HANDLE hPipe = CreateFileW(pipe_name, GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
            if (hPipe != INVALID_HANDLE_VALUE) {
                char msg[128]{};
                int mlen = std::snprintf(msg, sizeof(msg), "DUMP:%s", kind ? kind : "unhandled_exception");
                if (mlen > 0) {
                    DWORD written = 0;
                    if (WriteFile(hPipe, msg, static_cast<DWORD>(mlen), &written, nullptr) && written > 0) {
                        watchdog_dumped = true;
                    }
                }
                CloseHandle(hPipe);
                if (watchdog_dumped) {
                    Sleep(300);
                }
            }
        }
    }

    wchar_t dmp_path[4096]{};
    wchar_t meta_path[4096]{};
    if (swprintf_s(dmp_path, 4096, L"%ls\\radium_crash_%llu_%lu.dmp",
                   g_crash_dir_buf, static_cast<unsigned long long>(tick), static_cast<unsigned long>(pid)) < 0 ||
        swprintf_s(meta_path, 4096, L"%ls\\radium_crash_%llu_%lu.json",
                   g_crash_dir_buf, static_cast<unsigned long long>(tick), static_cast<unsigned long>(pid)) < 0) {
        return;
    }

    // 1. Fallback in-process minidump using pre-resolved DbgHelp.dll (only if watchdog did not handle it)
    if (!watchdog_dumped && g_mini_dump_fn) {
        HANDLE hFile = CreateFileW(
            dmp_path,
            GENERIC_WRITE,
            0,
            nullptr,
            CREATE_ALWAYS,
            FILE_ATTRIBUTE_NORMAL,
            nullptr);
        if (hFile != INVALID_HANDLE_VALUE) {
            MINIDUMP_EXCEPTION_INFORMATION mei{};
            mei.ThreadId = tid;
            mei.ExceptionPointers = ex_info;
            mei.ClientPointers = FALSE;
            const MINIDUMP_TYPE dump_type = static_cast<MINIDUMP_TYPE>(
                MiniDumpNormal | MiniDumpWithThreadInfo);
            g_mini_dump_fn(GetCurrentProcess(), pid, hFile, dump_type,
                           ex_info ? &mei : nullptr, nullptr, nullptr);
            CloseHandle(hFile);
        }
    }

    // 2. Write sanitized crash metadata JSON using stack buffer + Win32 WriteFile (no heap allocations)
    HANDLE hMeta = CreateFileW(
        meta_path,
        GENERIC_WRITE,
        0,
        nullptr,
        CREATE_ALWAYS,
        FILE_ATTRIBUTE_NORMAL,
        nullptr);
    if (hMeta != INVALID_HANDLE_VALUE) {
        char json_buf[512]{};
        int len = std::snprintf(
            json_buf, sizeof(json_buf),
            "{\n"
            "  \"version\": \"%s\",\n"
            "  \"kind\": \"%s\",\n"
            "  \"exceptionCode\": \"0x%08lX\",\n"
            "  \"processId\": %lu,\n"
            "  \"threadId\": %lu,\n"
            "  \"uptimeMs\": %llu\n"
            "}\n",
            RADIUM_VERSION_STRING,
            kind ? kind : "unhandled_exception",
            static_cast<unsigned long>(exception_code),
            static_cast<unsigned long>(pid),
            static_cast<unsigned long>(tid),
            static_cast<unsigned long long>(tick));
        if (len > 0) {
            DWORD written = 0;
            WriteFile(hMeta, json_buf, static_cast<DWORD>(len), &written, nullptr);
        }
        CloseHandle(hMeta);
    }
}

LONG WINAPI UnhandledExceptionFilterFn(EXCEPTION_POINTERS* ex_info) {
    DWORD code = ex_info && ex_info->ExceptionRecord ? ex_info->ExceptionRecord->ExceptionCode : 0;
    WriteCrashArtifacts(ex_info, code, "unhandled_exception");
    return EXCEPTION_CONTINUE_SEARCH;
}

void InvalidParameterHandlerFn(const wchar_t*, const wchar_t*, const wchar_t*, unsigned int, uintptr_t) {
    WriteCrashArtifacts(nullptr, 0xC000000DUL, "crt_invalid_parameter");
}

void PurecallHandlerFn() {
    WriteCrashArtifacts(nullptr, 0xC0000005UL, "crt_purecall");
}

} // namespace

void InstallWindowsCrashHandler() {
    static std::atomic<bool> installed{false};
    if (installed.exchange(true, std::memory_order_acq_rel)) {
        return;
    }
    const auto dir = GetCrashDirectory();
    RotateOldCrashDumps(dir, 4);
    const std::wstring wdir = dir.wstring();
    if (wdir.size() < 4096) {
        wcsncpy_s(g_crash_dir_buf, 4096, wdir.c_str(), _TRUNCATE);
    }
    if (HMODULE hDbgHelp = LoadLibraryExW(L"dbghelp.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32)) {
        g_mini_dump_fn = reinterpret_cast<MiniDumpWriteDumpFn>(
            GetProcAddress(hDbgHelp, "MiniDumpWriteDump"));
    }
    SetUnhandledExceptionFilter(UnhandledExceptionFilterFn);
    _set_invalid_parameter_handler(InvalidParameterHandlerFn);
    _set_purecall_handler(PurecallHandlerFn);
}

} // namespace radium::platform

#else
namespace radium::platform {
void InstallWindowsCrashHandler() {}
} // namespace radium::platform
#endif
