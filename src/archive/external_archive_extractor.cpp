// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Supervised External Archive Extractor (7-Zip / NanaZip / PeaZip)
#include "archive/external_archive_extractor.hpp"
#include "archive/hatch_inplace.hpp"
#include "archive/zip_selective_extract.hpp"

#include <chrono>
#include <cstdlib>
#include <system_error>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>
#endif

namespace radium::archive {

namespace {

std::optional<std::string> DefaultGetenv(std::string_view name) {
    const std::string key(name);
#ifdef _WIN32
    char* buf = nullptr;
    size_t len = 0;
    if (_dupenv_s(&buf, &len, key.c_str()) == 0 && buf != nullptr) {
        std::string val(buf);
        std::free(buf);
        if (!val.empty()) return val;
    }
    return std::nullopt;
#else
    if (const char* v = std::getenv(key.c_str()); v != nullptr && *v != '\0') {
        return std::string(v);
    }
    return std::nullopt;
#endif
}

std::vector<std::filesystem::path> SplitPathList(const std::string& path_var) {
    std::vector<std::filesystem::path> dirs;
#ifdef _WIN32
    constexpr char kSep = ';';
#else
    constexpr char kSep = ':';
#endif
    size_t start = 0;
    while (start <= path_var.size()) {
        size_t pos = path_var.find(kSep, start);
        if (pos == std::string::npos) pos = path_var.size();
        const std::string_view piece(path_var.data() + start, pos - start);
        if (!piece.empty()) {
            dirs.emplace_back(piece);
        }
        if (pos == path_var.size()) break;
        start = pos + 1;
    }
    return dirs;
}

#ifdef _WIN32
std::wstring Utf8ToWide(std::string_view s) {
    if (s.empty()) return {};
    const int needed = MultiByteToWideChar(
        CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (needed <= 0) return {};
    std::wstring out(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(
        CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), needed);
    return out;
}

std::wstring QuoteWinArg(const std::wstring& arg) {
    if (!arg.empty() && arg.find_first_of(L" \t\n\v\"") == std::wstring::npos) {
        return arg;
    }
    std::wstring out;
    out.push_back(L'"');
    for (size_t i = 0; i < arg.size(); ++i) {
        size_t backslashes = 0;
        while (i < arg.size() && arg[i] == L'\\') {
            ++backslashes;
            ++i;
        }
        if (i == arg.size()) {
            out.append(backslashes * 2, L'\\');
            break;
        }
        if (arg[i] == L'"') {
            out.append(backslashes * 2 + 1, L'\\');
            out.push_back(L'"');
        } else {
            out.append(backslashes, L'\\');
            out.push_back(arg[i]);
        }
    }
    out.push_back(L'"');
    return out;
}
#endif

} // namespace

std::vector<std::filesystem::path> Get7ZipCandidatePaths(
    const std::function<std::optional<std::string>(std::string_view)>& getenv_fn) {
    std::vector<std::filesystem::path> candidates;
    if (!getenv_fn) return candidates;

#ifdef _WIN32
    static constexpr std::string_view kProgramVars[] = {
        "ProgramFiles", "ProgramW6432", "ProgramFiles(x86)"
    };
    for (auto var : kProgramVars) {
        if (auto dir = getenv_fn(var); dir.has_value() && !dir->empty()) {
            candidates.push_back(std::filesystem::path(*dir) / "7-Zip" / "7z.exe");
        }
    }
    static constexpr std::string_view kNames[] = {"7z.exe", "7za.exe", "NanaZipC.exe"};
#else
    static constexpr std::string_view kNames[] = {"7zz", "7z", "7za"};
#endif

    if (auto path_var = getenv_fn("PATH"); path_var.has_value() && !path_var->empty()) {
        for (const auto& dir : SplitPathList(*path_var)) {
            for (auto name : kNames) {
                candidates.push_back(dir / name);
            }
        }
    }

#ifdef _WIN32
    for (auto var : kProgramVars) {
        if (auto dir = getenv_fn(var); dir.has_value() && !dir->empty()) {
            candidates.push_back(std::filesystem::path(*dir) / "PeaZip" / "res" / "bin" / "7z" / "7z.exe");
        }
    }
#endif
    return candidates;
}

std::optional<std::filesystem::path> Find7ZipBinary() {
    std::error_code ec;
    for (const auto& p : Get7ZipCandidatePaths(DefaultGetenv)) {
        if (std::filesystem::is_regular_file(p, ec) && !ec) {
            return p;
        }
        ec.clear();
    }
    return std::nullopt;
}

std::vector<std::string> Build7ZipExtractArgs(
    const std::filesystem::path& archive_path,
    const std::filesystem::path& staging_dir,
    bool test_only) {
    std::error_code ec;
    const auto abs_archive = std::filesystem::absolute(archive_path, ec);
    const auto abs_staging = std::filesystem::absolute(staging_dir, ec);
    std::vector<std::string> args;
    args.push_back(test_only ? "t" : "x");
    args.push_back("-y");
    args.push_back("-bso0");
    args.push_back("-bsp0");
    args.push_back("-bd");
    if (!test_only) {
        args.push_back("-o" + abs_staging.string());
    }
    args.push_back("--");
    args.push_back(abs_archive.string());
    return args;
}

Result<ExtractReport> ValidateExtractedTree(
    const std::filesystem::path& staging_dir,
    const ExtractLimits& limits) {
    ExtractReport report;
    std::error_code ec;
    if (!std::filesystem::exists(staging_dir, ec) || ec) {
        return Result<ExtractReport>::Err("ERR_EXTRACT_NO_STAGING", "Staging directory does not exist");
    }

    const auto root_canon = std::filesystem::weakly_canonical(staging_dir, ec);
    if (ec) {
        return Result<ExtractReport>::Err("ERR_EXTRACT_CANON", "Unable to canonicalize staging directory");
    }

    uint64_t total_entries = 0;
    for (const auto& entry : std::filesystem::recursive_directory_iterator(
             root_canon, std::filesystem::directory_options::skip_permission_denied, ec)) {
        if (ec) {
            return Result<ExtractReport>::Err("ERR_EXTRACT_WALK", "Failed scanning staging directory");
        }
        if (++total_entries > limits.max_entries) {
            return Result<ExtractReport>::Err("ERR_EXTRACT_TOO_MANY_ENTRIES", "Extracted archive exceeds entry limit");
        }

        const auto st = entry.symlink_status(ec);
        if (ec || std::filesystem::is_symlink(st)) {
            return Result<ExtractReport>::Err("ERR_EXTRACT_SYMLINK", "Symlinks inside extracted archive are refused");
        }

        const auto rel = std::filesystem::relative(entry.path(), root_canon, ec);
        if (ec) {
            return Result<ExtractReport>::Err("ERR_EXTRACT_RELPATH", "Unable to compute relative extracted path");
        }
        const std::string rel_str = rel.generic_string();
        if (!IsSafeArchiveRelativePath(rel_str)) {
            return Result<ExtractReport>::Err("ERR_EXTRACT_UNSAFE_PATH", "Unsafe relative path in extracted tree");
        }

        if (std::filesystem::is_regular_file(st)) {
            const uint64_t sz = entry.file_size(ec);
            if (ec) {
                return Result<ExtractReport>::Err("ERR_EXTRACT_STAT", "Failed reading extracted file size");
            }
            if (sz > limits.max_total_bytes || report.extracted_bytes > limits.max_total_bytes - sz) {
                return Result<ExtractReport>::Err("ERR_EXTRACT_SIZE_LIMIT", "Extracted archive exceeds byte limit");
            }
            report.extracted_bytes += sz;
            ++report.extracted_files;
            report.relative_paths.push_back(rel_str);
        }
    }

    return Result<ExtractReport>::Ok(std::move(report));
}

Result<ExtractReport> RunSupervised7Zip(
    const std::filesystem::path& tool_path,
    const std::filesystem::path& archive_path,
    const std::filesystem::path& staging_dir,
    const std::optional<std::string>& password,
    bool test_only,
    std::atomic<bool>& cancel_flag,
    const ExtractLimits& limits) {
    if (cancel_flag.load()) {
        return Result<ExtractReport>::Err("ERR_CANCELED", "Archive operation canceled");
    }

    std::error_code ec;
    if (!std::filesystem::is_regular_file(tool_path, ec) || ec) {
        return Result<ExtractReport>::Err("ERR_7ZIP_NOT_FOUND", "7-Zip executable not found");
    }
    if (!std::filesystem::is_regular_file(archive_path, ec) || ec) {
        return Result<ExtractReport>::Err("ERR_ARCHIVE_MISSING", "Archive file not found");
    }
    if (!test_only) {
        std::filesystem::create_directories(staging_dir, ec);
        if (ec) {
            return Result<ExtractReport>::Err("ERR_EXTRACT_MKDIR", "Failed to create staging directory");
        }
    }

#ifndef _WIN32
    (void)password;
    (void)limits;
    return Result<ExtractReport>::Err("ERR_UNSUPPORTED_PLATFORM", "Supervised 7-Zip requires Windows Job Objects");
#else
    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;

    HANDLE stdin_read = nullptr;
    HANDLE stdin_write = nullptr;
    if (!CreatePipe(&stdin_read, &stdin_write, &sa, 0)) {
        return Result<ExtractReport>::Err("ERR_OS_PIPE", "Failed to create stdin pipe for 7-Zip");
    }
    SetHandleInformation(stdin_write, HANDLE_FLAG_INHERIT, 0);

    HANDLE job = CreateJobObjectW(nullptr, nullptr);
    if (job != nullptr) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION jeli{};
        jeli.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(job, JobObjectExtendedLimitInformation, &jeli, sizeof(jeli));
    }

    std::wstring cmdline = QuoteWinArg(tool_path.wstring());
    for (const auto& arg : Build7ZipExtractArgs(archive_path, staging_dir, test_only)) {
        cmdline.push_back(L' ');
        cmdline.append(QuoteWinArg(Utf8ToWide(arg)));
    }

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdInput = stdin_read;
    si.hStdOutput = nullptr;
    si.hStdError = nullptr;

    PROCESS_INFORMATION pi{};
    const std::wstring cwd = staging_dir.empty() ? L"" : std::filesystem::absolute(staging_dir, ec).wstring();
    const BOOL created = CreateProcessW(
        tool_path.c_str(),
        cmdline.data(),
        nullptr,
        nullptr,
        TRUE,
        CREATE_NO_WINDOW | CREATE_SUSPENDED,
        nullptr,
        cwd.empty() ? nullptr : cwd.c_str(),
        &si,
        &pi);

    CloseHandle(stdin_read);
    if (!created) {
        CloseHandle(stdin_write);
        if (job != nullptr) CloseHandle(job);
        return Result<ExtractReport>::Err("ERR_OS_SPAWN", "Failed to spawn 7-Zip process");
    }

    if (job != nullptr) {
        AssignProcessToJobObject(job, pi.hProcess);
    }
    ResumeThread(pi.hThread);
    CloseHandle(pi.hThread);

    // Feed password strictly via stdin (never on the command line).
    if (password.has_value()) {
        std::string line = *password + "\n";
        DWORD written = 0;
        WriteFile(stdin_write, line.data(), static_cast<DWORD>(line.size()), &written, nullptr);
    }
    CloseHandle(stdin_write);

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(limits.timeout_ms);
    DWORD exit_code = 1;
    bool timed_out = false;
    bool canceled = false;

    for (;;) {
        if (cancel_flag.load()) {
            canceled = true;
            TerminateProcess(pi.hProcess, 1);
            break;
        }
        if (std::chrono::steady_clock::now() >= deadline) {
            timed_out = true;
            TerminateProcess(pi.hProcess, 1);
            break;
        }
        const DWORD wait = WaitForSingleObject(pi.hProcess, 100);
        if (wait == WAIT_OBJECT_0) {
            GetExitCodeProcess(pi.hProcess, &exit_code);
            break;
        }
    }

    CloseHandle(pi.hProcess);
    if (job != nullptr) CloseHandle(job);

    if (canceled) {
        return Result<ExtractReport>::Err("ERR_CANCELED", "7-Zip operation canceled");
    }
    if (timed_out) {
        return Result<ExtractReport>::Err("ERR_EXTRACT_TIMEOUT", "7-Zip operation timed out");
    }
    if (exit_code != 0) {
        return Result<ExtractReport>::Err(
            "ERR_7ZIP_FAILED",
            "7-Zip exited with non-zero code " + std::to_string(exit_code));
    }

    if (test_only) {
        return Result<ExtractReport>::Ok(ExtractReport{});
    }
    return ValidateExtractedTree(staging_dir, limits);
#endif
}

Result<ExtractReport> RunSupervised7ZipWithPasswordList(
    const std::filesystem::path& tool_path,
    const std::filesystem::path& archive_path,
    const std::filesystem::path& staging_dir,
    const std::vector<std::string>& saved_passwords,
    bool test_only,
    std::atomic<bool>& cancel_flag,
    std::optional<std::string>* out_matched_password,
    const ExtractLimits& limits) {
    constexpr size_t kMaxPasswordAttempts = 64;
    if (out_matched_password) out_matched_password->reset();
    auto res = RunSupervised7Zip(tool_path, archive_path, staging_dir, std::nullopt, test_only, cancel_flag, limits);
    if (res.ok() || cancel_flag.load()) return res;
    // Fail fast on non-password errors (missing tool, missing archive, timeout, size limit)
    if (res.error.has_value()) {
        const auto& code = res.error->code;
        if (code == "ERR_7ZIP_NOT_FOUND" || code == "ERR_ARCHIVE_MISSING" ||
            code == "ERR_EXTRACT_MKDIR" || code == "ERR_CANCELED" ||
            code == "ERR_EXTRACT_TIMEOUT" || code == "ERR_EXTRACT_SIZE_LIMIT") {
            return res;
        }
    }
    size_t attempts = 0;
    for (const auto& pw : saved_passwords) {
        if (cancel_flag.load()) {
            return Result<ExtractReport>::Err("ERR_CANCELED", "Archive operation canceled");
        }
        if (pw.empty()) continue;
        if (++attempts > kMaxPasswordAttempts) break;
        res = RunSupervised7Zip(tool_path, archive_path, staging_dir, pw, test_only, cancel_flag, limits);
        if (res.ok()) {
            if (out_matched_password) *out_matched_password = pw;
            return res;
        }
    }
    return res;
}

bool MoveToRecycleBinWindows(const std::filesystem::path& path) {
#ifdef _WIN32
    std::error_code ec;
    if (path.empty() || !std::filesystem::exists(path, ec)) return false;
    std::wstring double_null = path.wstring();
    double_null.push_back(L'\0');
    double_null.push_back(L'\0');
    SHFILEOPSTRUCTW op{};
    op.wFunc = FO_DELETE;
    op.pFrom = double_null.c_str();
    op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_NOERRORUI | FOF_SILENT;
    return SHFileOperationW(&op) == 0 && !op.fAnyOperationsAborted;
#else
    (void)path;
    return false;
#endif
}

Result<ExtractReport> RunInPlace7ZipExtract(
    const std::filesystem::path& tool_path,
    const std::filesystem::path& archive_path,
    const std::vector<std::string>& saved_passwords,
    bool delete_archive_on_success,
    std::atomic<bool>& cancel_flag,
    std::filesystem::path* out_extracted_dir,
    const ExtractLimits& limits) {
    auto plan = hatch::PlanInPlaceExtraction(archive_path, delete_archive_on_success);
    if (!plan.collision_free) {
        return Result<ExtractReport>::Err(
            plan.error_reason.empty() ? "ERR_INPLACE_PLAN_FAILED" : plan.error_reason,
            "In-place extraction preflight failed");
    }
    auto res = RunSupervised7ZipWithPasswordList(
        tool_path, archive_path, plan.target_dir, saved_passwords, false, cancel_flag, nullptr, limits);
    if (!res.ok()) return res;
    if (out_extracted_dir) *out_extracted_dir = plan.target_dir;
    if (delete_archive_on_success) {
        MoveToRecycleBinWindows(archive_path);
    }
    return res;
}

} // namespace radium::archive
