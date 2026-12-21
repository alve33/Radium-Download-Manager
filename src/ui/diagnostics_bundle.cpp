// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Telemetry-Free Bug Diagnostics Bundle Generator

#include "ui/diagnostics_bundle.hpp"

#include <algorithm>
#include <chrono>
#include <cctype>
#include <deque>
#include <fstream>
#include <iomanip>
#include <regex>
#include <sstream>
#include <vector>

#include "storage/import_export.hpp"

#ifdef _WIN32
#include <shellapi.h>
#endif

namespace radium::ui {
namespace {

constexpr std::size_t kMaxLogLines = 5000;

std::string MakeTimestampSlug() {
    auto now = std::chrono::system_clock::now();
    std::time_t tt = std::chrono::system_clock::to_time_t(now);
    std::tm tm_buf{};
#ifdef _WIN32
    localtime_s(&tm_buf, &tt);
#else
    localtime_r(&tt, &tm_buf);
#endif
    std::ostringstream oss;
    oss << std::put_time(&tm_buf, "%Y%m%d-%H%M%S");
    return oss.str();
}

std::string UrlEncode(const std::string& s) {
    std::ostringstream out;
    out << std::uppercase << std::hex;
    for (unsigned char c : s) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            out << static_cast<char>(c);
        } else {
            out << '%' << std::setw(2) << std::setfill('0') << static_cast<int>(c);
        }
    }
    return out.str();
}

std::string RedactLogLine(const std::string& line) {
    std::string out = line;
    static const std::regex kAuthHeader(
        R"((Authorization|Proxy-Authorization|Cookie|Set-Cookie|X-Api-Key)\s*:\s*[^\r\n]+)",
        std::regex::icase);
    static const std::regex kBearer(R"(Bearer\s+[A-Za-z0-9\-._~+/]+=*)", std::regex::icase);
    static const std::regex kSecretParam(
        R"(([?&](?:token|key|sig|signature|auth|password|pass|secret|access_token|api_key)=)[^&\s"'<>]+)",
        std::regex::icase);
    static const std::regex kUserCredUrl(R"((https?://)[^/@\s:]+:[^/@\s]+@)", std::regex::icase);
    static const std::regex kWinUserPath(R"(([A-Za-z]:\\Users\\)[^\\/\s]+)", std::regex::icase);

    out = std::regex_replace(out, kAuthHeader, "$1: [REDACTED]");
    out = std::regex_replace(out, kBearer, "Bearer [REDACTED]");
    out = std::regex_replace(out, kSecretParam, "$1[REDACTED]");
    out = std::regex_replace(out, kUserCredUrl, "$1[REDACTED]@");
    out = std::regex_replace(out, kWinUserPath, "$1<USER>");
    return out;
}

std::string CollectSystemSpecs(const std::string& app_version) {
    std::ostringstream oss;
    oss << "Radium Version: v" << app_version << "\n";

#ifdef _WIN32
    using RtlGetVersionFn = LONG(WINAPI*)(OSVERSIONINFOEXW*);
    OSVERSIONINFOEXW osvi{};
    osvi.dwOSVersionInfoSize = sizeof(osvi);
    bool got_os = false;
    if (HMODULE ntdll = GetModuleHandleW(L"ntdll.dll")) {
        auto fn = reinterpret_cast<RtlGetVersionFn>(
            GetProcAddress(ntdll, "RtlGetVersion"));
        if (fn && fn(&osvi) == 0) {
            got_os = true;
        }
    }
    if (got_os) {
        oss << "OS Build: Windows " << osvi.dwMajorVersion << "." << osvi.dwMinorVersion
            << " (Build " << osvi.dwBuildNumber << ")\n";
    } else {
        oss << "OS Build: Windows (version query unavailable)\n";
    }

    SYSTEM_INFO si{};
    GetNativeSystemInfo(&si);
    oss << "CPU Logical Cores: " << si.dwNumberOfProcessors << "\n";

    MEMORYSTATUSEX mem{};
    mem.dwLength = sizeof(mem);
    if (GlobalMemoryStatusEx(&mem)) {
        const double total_gb = static_cast<double>(mem.ullTotalPhys) / (1024.0 * 1024.0 * 1024.0);
        const double avail_gb = static_cast<double>(mem.ullAvailPhys) / (1024.0 * 1024.0 * 1024.0);
        oss << std::fixed << std::setprecision(2)
            << "RAM Total: " << total_gb << " GiB\n"
            << "RAM Available: " << avail_gb << " GiB\n";
    }
#else
    oss << "OS: Non-Windows\n";
#endif
    return oss.str();
}

bool WriteTailDebugLog(
    const std::filesystem::path& state_db_path,
    const std::filesystem::path& out_log_path) {
    const auto base_dir = state_db_path.parent_path();
    const std::vector<std::filesystem::path> candidates = {
        base_dir / "debug.log",
        base_dir / "logs" / "debug.log",
        base_dir / "radium.log",
    };

    std::filesystem::path found;
    std::error_code ec;
    for (const auto& c : candidates) {
        if (!c.empty() && std::filesystem::is_regular_file(c, ec)) {
            found = c;
            break;
        }
    }

    std::ofstream out(out_log_path, std::ios::binary | std::ios::trunc);
    if (!out) return false;

    if (found.empty()) {
        out << "# debug.log not found next to state database.\n";
        return false;
    }

    std::ifstream in(found, std::ios::binary);
    if (!in) {
        out << "# debug.log could not be opened.\n";
        return false;
    }

    std::deque<std::string> tail;
    std::string line;
    while (std::getline(in, line)) {
        if (tail.size() >= kMaxLogLines) {
            tail.pop_front();
        }
        tail.push_back(std::move(line));
    }

    out << "# Radium redacted debug.log (last " << tail.size() << " lines)\n";
    for (const auto& l : tail) {
        out << RedactLogLine(l) << "\n";
    }
    return true;
}

#ifdef _WIN32
bool RunZipWithTar(
    const std::filesystem::path& staging_dir,
    const std::filesystem::path& zip_path) {
    std::wstring cmd = L"tar.exe -a -c -f \"" + zip_path.wstring() +
                       L"\" -C \"" + staging_dir.wstring() + L"\" .";
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi{};
    std::vector<wchar_t> cmd_buf(cmd.begin(), cmd.end());
    cmd_buf.push_back(L'\0');

    if (!CreateProcessW(nullptr, cmd_buf.data(), nullptr, nullptr, FALSE,
                        CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        return false;
    }
    WaitForSingleObject(pi.hProcess, 15000);
    DWORD exit_code = 1;
    GetExitCodeProcess(pi.hProcess, &exit_code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    std::error_code ec;
    return exit_code == 0 && std::filesystem::is_regular_file(zip_path, ec);
}

std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return {};
    std::wstring out(static_cast<std::size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n);
    return out;
}
#endif

} // namespace

DiagnosticsBundleResult CreateDiagnosticsBundle(
    const std::filesystem::path& state_db_path,
    const std::string& app_version) {
    DiagnosticsBundleResult res;
    std::error_code ec;
    const auto temp_root = std::filesystem::temp_directory_path(ec);
    if (ec) {
        res.error_message = "Failed to locate system temporary directory.";
        return res;
    }

    const std::string slug = MakeTimestampSlug();
    res.staging_dir = temp_root / ("radium-diag-" + slug);
    res.zip_path = temp_root / ("radium-diagnostics-" + slug + ".zip");
    std::filesystem::create_directories(res.staging_dir, ec);
    if (ec) {
        res.error_message = "Failed to create diagnostics staging directory.";
        return res;
    }

    res.system_specs_summary = CollectSystemSpecs(app_version);
    {
        std::ofstream specs_out(res.staging_dir / "system_specs.txt", std::ios::binary | std::ios::trunc);
        if (specs_out) {
            specs_out << res.system_specs_summary;
        }
    }

    res.log_included = WriteTailDebugLog(state_db_path, res.staging_dir / "debug.log");
    res.host_policy_included = radium::storage::TaskImportExport::ExportSanitizedHostPolicyDb(
        state_db_path, res.staging_dir / "host_policy.db");

#ifdef _WIN32
    const bool zipped = RunZipWithTar(res.staging_dir, res.zip_path);
    if (zipped) {
        std::filesystem::remove_all(res.staging_dir, ec);
        res.ok = true;
    } else {
        res.error_message = "Created staging folder but tar.exe failed to compress .zip.";
        res.ok = false;
    }
#else
    res.ok = true;
#endif

    const std::string issue_body =
        "### System Specs\n"
        "```\n" + res.system_specs_summary + "```\n\n"
        "### Diagnostics Bundle\n"
        "Please drag and drop `" + res.zip_path.filename().string() + "` into this issue.\n"
        "*(Contains redacted last 5,000 lines of `debug.log` and sanitized `host_policy.db` schema/limits.)*\n\n"
        "### What happened?\n"
        "(Describe the issue here — include CDN/host name if related to `tail_policy` or `STALL_GAPS`.)\n";

    res.github_issue_url =
        "https://github.com/alve33/Radium-Download-Manager/issues/new"
        "?template=bug_report.yml"
        "&title=" + UrlEncode("[Bug]: ") +
        "&diagnostics=" + UrlEncode(issue_body);

    return res;
}

#ifdef _WIN32
void RunReportBugWithDiagnosticsFlow(
    HWND hwnd_parent,
    const std::filesystem::path& state_db_path,
    const std::string& app_version) {
    auto res = CreateDiagnosticsBundle(state_db_path, app_version);

    std::wstring msg;
    if (res.ok) {
        msg = L"A redacted diagnostics bundle has been created (zero telemetry):\n\n" +
              res.zip_path.wstring() +
              L"\n\nContents:\n"
              L"• system_specs.txt (OS build, RAM, CPU cores)\n"
              L"• debug.log (" + std::wstring(res.log_included ? L"last 5,000 lines, redacted" : L"not found") + L")\n"
              L"• host_policy.db (" + std::wstring(res.host_policy_included ? L"schema + limits, hosts hashed" : L"not found") + L")\n\n"
              L"Your default browser will open a pre-filled GitHub Bug Report. "
              L"Drag and drop the .zip file into the issue.";
        ShellExecuteW(hwnd_parent, L"open", Utf8ToWide(res.github_issue_url).c_str(),
                      nullptr, nullptr, SW_SHOWNORMAL);
        std::wstring explore_arg = L"/select,\"" + res.zip_path.wstring() + L"\"";
        ShellExecuteW(hwnd_parent, L"open", L"explorer.exe",
                      explore_arg.c_str(), nullptr, SW_SHOWNORMAL);
        MessageBoxW(hwnd_parent, msg.c_str(), L"Report Bug with Diagnostics",
                    MB_OK | MB_ICONINFORMATION);
    } else {
        msg = L"Could not create the diagnostics .zip archive.\n\n" +
              Utf8ToWide(res.error_message) + L"\n\nStaging folder:\n" +
              res.staging_dir.wstring();
        MessageBoxW(hwnd_parent, msg.c_str(), L"Report Bug with Diagnostics",
                    MB_OK | MB_ICONWARNING);
    }
}
#endif

} // namespace radium::ui
