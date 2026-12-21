// SPDX-License-Identifier: Apache-2.0
#include "security/binary_verifier.hpp"

#include "common/crypto_utils.hpp"
#include "common/json_mini.hpp"
#include "common/path_sanitizer.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <softpub.h>
#include <wintrust.h>
#pragma comment(lib, "wintrust.lib")
#endif

namespace radium::security {

namespace {

std::string ToLowerAscii(std::string s) {
    for (char& c : s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

bool IsSubpathOf(const std::filesystem::path& child, const std::filesystem::path& root) {
    if (child.empty() || root.empty()) return false;
    std::error_code ec;
    auto c = std::filesystem::weakly_canonical(child, ec);
    auto r = std::filesystem::weakly_canonical(root, ec);
    if (ec || c.empty() || r.empty()) return false;
    std::string cs = ToLowerAscii(PathSanitizer::PathToUtf8(c));
    std::string rs = ToLowerAscii(PathSanitizer::PathToUtf8(r));
    if (rs.empty()) return false;
    if (rs.back() != '\\' && rs.back() != '/') {
        rs.push_back('\\');
    }
    std::replace(cs.begin(), cs.end(), '/', '\\');
    std::replace(rs.begin(), rs.end(), '/', '\\');
    return cs.rfind(rs, 0) == 0 || (cs + "\\") == rs;
}

bool ConstantTimeEqualHex(const std::string& a, const std::string& b) {
    if (a.size() != b.size() || a.empty()) return false;
    unsigned char diff = 0;
    for (size_t i = 0; i < a.size(); ++i) {
        diff |= static_cast<unsigned char>(a[i] ^ b[i]);
    }
    return diff == 0;
}

std::optional<std::string> LookupHashInManifest(
    const std::filesystem::path& manifest_path,
    const std::string& filename_lower) {
    std::error_code ec;
    if (manifest_path.empty() || !std::filesystem::exists(manifest_path, ec)) {
        return std::nullopt;
    }
    std::ifstream ifs(manifest_path, std::ios::binary);
    if (!ifs) return std::nullopt;
    std::ostringstream ss;
    ss << ifs.rdbuf();
    std::string content = ss.str();

    // Support JSON object {"yt-dlp.exe": "<64-hex>"}
    try {
        auto jval = radium::json::Parse(content);
        if (jval.is_object()) {
            for (const auto& [k, v] : jval.as_object()) {
                if (ToLowerAscii(k) == filename_lower && v.is_string() && v.as_string().size() == 64) {
                    return ToLowerAscii(v.as_string());
                }
            }
        }
    } catch (const std::exception&) {}

    // Support SHA2-256SUMS format: "<64-hex>  <filename>"
    std::istringstream lss(content);
    std::string line;
    while (std::getline(lss, line)) {
        std::istringstream pss(line);
        std::string hex;
        std::string fname;
        if (pss >> hex >> fname) {
            if (hex.size() == 64) {
                std::string base = ToLowerAscii(std::filesystem::path(fname).filename().string());
                if (base == filename_lower) {
                    return ToLowerAscii(hex);
                }
            }
        }
    }
    return std::nullopt;
}

} // namespace

std::filesystem::path BinaryVerifier::DefaultManifestPath() {
    return PathSanitizer::GetDefaultAppDataDir() / "bin" / "tools.sha256.json";
}

BinaryVerifyResult BinaryVerifier::VerifyAuthenticode(const std::filesystem::path& exe_path) {
    BinaryVerifyResult res;
    std::error_code ec;
    if (!std::filesystem::exists(exe_path, ec)) {
        res.reason = "Binary does not exist: " + PathSanitizer::PathToUtf8(exe_path);
        return res;
    }

#ifdef _WIN32
    std::wstring wpath = exe_path.wstring();
    WINTRUST_FILE_INFO file_info{};
    file_info.cbStruct = sizeof(WINTRUST_FILE_INFO);
    file_info.pcwszFilePath = wpath.c_str();

    GUID policy_guid = WINTRUST_ACTION_GENERIC_VERIFY_V2;
    WINTRUST_DATA wtd{};
    wtd.cbStruct = sizeof(WINTRUST_DATA);
    wtd.dwUIChoice = WTD_UI_NONE;
    wtd.fdwRevocationChecks = WTD_REVOKE_WHOLECHAIN;
    wtd.dwUnionChoice = WTD_CHOICE_FILE;
    wtd.pFile = &file_info;
    wtd.dwStateAction = WTD_STATEACTION_VERIFY;
    wtd.dwProvFlags = WTD_SAFER_FLAG | WTD_CACHE_ONLY_URL_RETRIEVAL;

    LONG status = WinVerifyTrust(static_cast<HWND>(INVALID_HANDLE_VALUE), &policy_guid, &wtd);
    wtd.dwStateAction = WTD_STATEACTION_CLOSE;
    WinVerifyTrust(static_cast<HWND>(INVALID_HANDLE_VALUE), &policy_guid, &wtd);

    if (status == ERROR_SUCCESS) {
        res.ok = true;
        res.authenticode_signed = true;
        res.reason = "Valid Authenticode signature";
    } else {
        res.reason = "Authenticode verification failed (0x" +
                     std::to_string(static_cast<unsigned long>(status)) + ")";
    }
#else
    res.reason = "Authenticode is Windows-only";
#endif
    return res;
}

bool BinaryVerifier::IsPathUnderTrustedRoot(const std::filesystem::path& exe_path,
                                            const std::filesystem::path& exe_dir) {
    if (exe_path.empty()) return false;
    std::vector<std::filesystem::path> trusted_roots;
    if (!exe_dir.empty()) {
        trusted_roots.push_back(exe_dir);
        trusted_roots.push_back(exe_dir / "tools");
        std::filesystem::path cur = exe_dir;
        for (int depth = 0; depth < 2 && cur.has_parent_path(); ++depth) {
            cur = cur.parent_path();
            trusted_roots.push_back(cur / "tools");
        }
    }
    const auto app_data = PathSanitizer::GetDefaultAppDataDir();
    if (!app_data.empty()) {
        trusted_roots.push_back(app_data / "bin");
        trusted_roots.push_back(app_data / "tools");
    }
#ifdef _WIN32
    if (const char* pf = std::getenv("ProgramFiles")) {
        if (pf[0] != '\0') trusted_roots.push_back(std::filesystem::path(pf));
    }
    if (const char* pf86 = std::getenv("ProgramFiles(x86)")) {
        if (pf86[0] != '\0') trusted_roots.push_back(std::filesystem::path(pf86));
    }
    if (const char* sysroot = std::getenv("SystemRoot")) {
        if (sysroot[0] != '\0') trusted_roots.push_back(std::filesystem::path(sysroot));
    }
#endif
    for (const auto& root : trusted_roots) {
        if (IsSubpathOf(exe_path, root)) {
            return true;
        }
    }
    return false;
}

Result<void> BinaryVerifier::VerifyToolManifest(const std::filesystem::path& exe_path,
                                                  const std::filesystem::path& manifest_path) {
    std::error_code ec;
    if (!std::filesystem::exists(exe_path, ec)) {
        return Result<void>::Err("ERR_SEC_BINARY_MISSING",
                                 "Tool binary not found: " + PathSanitizer::PathToUtf8(exe_path));
    }
    const std::string fname = ToLowerAscii(exe_path.filename().string());
    auto expected = LookupHashInManifest(manifest_path, fname);
    if (!expected.has_value()) {
        return Result<void>::Err("ERR_SEC_MANIFEST_MISSING",
                                 "No SHA-256 manifest entry for " + fname);
    }
    auto actual = CryptoUtils::ComputeFileSha256Hex(exe_path);
    if (!actual.ok()) {
        return Result<void>::Err(actual.error->code, actual.error->message);
    }
    if (!ConstantTimeEqualHex(ToLowerAscii(*actual.value), *expected)) {
        return Result<void>::Err("ERR_SEC_BINARY_TAMPERED",
                                 "SHA-256 mismatch for " + fname + ": expected " + *expected +
                                 ", got " + *actual.value);
    }
    return Result<void>::Ok();
}

Result<void> BinaryVerifier::VerifyBeforeLaunch(const std::filesystem::path& exe_path,
                                                  const std::filesystem::path& exe_dir,
                                                  const std::filesystem::path& manifest_path) {
    std::error_code ec;
    if (exe_path.empty() || !std::filesystem::exists(exe_path, ec)) {
        return Result<void>::Err("ERR_SEC_BINARY_MISSING",
                                 "Tool binary does not exist: " + PathSanitizer::PathToUtf8(exe_path));
    }

    if (!IsPathUnderTrustedRoot(exe_path, exe_dir)) {
        return Result<void>::Err("ERR_SEC_PATH_HIJACK",
                                 "Refusing to execute tool from untrusted path: " +
                                 PathSanitizer::PathToUtf8(exe_path));
    }

    const std::filesystem::path effective_manifest =
        manifest_path.empty() ? DefaultManifestPath() : manifest_path;
    const std::string fname = ToLowerAscii(exe_path.filename().string());
    if (auto expected = LookupHashInManifest(effective_manifest, fname); expected.has_value()) {
        auto actual = CryptoUtils::ComputeFileSha256Hex(exe_path);
        if (!actual.ok()) {
            return Result<void>::Err(actual.error->code, actual.error->message);
        }
        if (!ConstantTimeEqualHex(ToLowerAscii(*actual.value), *expected)) {
            return Result<void>::Err("ERR_SEC_BINARY_TAMPERED",
                                     "Tool binary SHA-256 tampered: " + fname);
        }
        return Result<void>::Ok();
    }

    // Fail closed for un-manifested binaries in user-writable AppData/{bin,tools} unless Authenticode passes.
    const auto app_data = PathSanitizer::GetDefaultAppDataDir();
    const bool in_writable_appdata = !app_data.empty() &&
        (IsSubpathOf(exe_path, app_data / "bin") || IsSubpathOf(exe_path, app_data / "tools"));
    if (in_writable_appdata) {
        auto auth_res = VerifyAuthenticode(exe_path);
        if (auth_res.ok) {
            return Result<void>::Ok();
        }
        return Result<void>::Err("ERR_SEC_NO_MANIFEST",
                                 "No SHA-256 manifest entry and Authenticode invalid for AppData tool " + fname +
                                 ": " + auth_res.reason);
    }

    // Trusted system/install root verified above and no manifest mismatch found.
    return Result<void>::Ok();
}

Result<std::filesystem::path> BinaryVerifier::StageAndVerifyToolBinary(
    const std::filesystem::path& staged_file,
    const std::string& expected_sha256_hex,
    const std::filesystem::path& dest_dir,
    const std::string& filename) {
    std::error_code ec;
    if (!std::filesystem::exists(staged_file, ec)) {
        return Result<std::filesystem::path>::Err("ERR_SEC_BINARY_MISSING", "Staged binary missing");
    }
    auto actual = CryptoUtils::ComputeFileSha256Hex(staged_file);
    if (!actual.ok()) {
        return Result<std::filesystem::path>::Err(actual.error->code, actual.error->message);
    }
    const std::string expected_lower = ToLowerAscii(expected_sha256_hex);
    if (!ConstantTimeEqualHex(ToLowerAscii(*actual.value), expected_lower)) {
        std::filesystem::remove(staged_file, ec);
        return Result<std::filesystem::path>::Err(
            "ERR_SEC_BINARY_TAMPERED",
            "Staged tool SHA-256 mismatch: expected " + expected_lower + ", got " + *actual.value);
    }

    std::filesystem::create_directories(dest_dir, ec);
    std::filesystem::path final_path = dest_dir / filename;

#ifdef _WIN32
    if (!MoveFileExW(staged_file.wstring().c_str(), final_path.wstring().c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH | MOVEFILE_COPY_ALLOWED)) {
        return Result<std::filesystem::path>::Err(
            "ERR_STORAGE_COMMIT",
            "Failed to promote verified tool binary (" + std::to_string(GetLastError()) + ")");
    }
#else
    std::filesystem::rename(staged_file, final_path, ec);
    if (ec) {
        return Result<std::filesystem::path>::Err("ERR_STORAGE_COMMIT", ec.message());
    }
#endif

    // Record verified hash in manifest
    std::filesystem::path manifest = DefaultManifestPath();
    std::filesystem::create_directories(manifest.parent_path(), ec);
    std::map<std::string, std::string> entries;
    if (std::filesystem::exists(manifest, ec)) {
        std::ifstream ifs(manifest, std::ios::binary);
        std::ostringstream ss;
        ss << ifs.rdbuf();
        try {
            auto parsed = radium::json::Parse(ss.str());
            if (parsed.is_object()) {
                for (const auto& [k, v] : parsed.as_object()) {
                    if (v.is_string()) {
                        entries[ToLowerAscii(k)] = ToLowerAscii(v.as_string());
                    }
                }
            }
        } catch (const std::exception&) {}
    }
    entries[ToLowerAscii(filename)] = expected_lower;

    std::filesystem::path tmp_manifest = manifest;
    tmp_manifest += ".tmp";
    {
        std::ofstream ofs(tmp_manifest, std::ios::binary | std::ios::trunc);
        ofs << "{\n";
        size_t idx = 0;
        for (const auto& [k, v] : entries) {
            ofs << "  \"" << k << "\": \"" << v << "\"";
            if (++idx < entries.size()) ofs << ",";
            ofs << "\n";
        }
        ofs << "}\n";
    }
#ifdef _WIN32
    MoveFileExW(tmp_manifest.wstring().c_str(), manifest.wstring().c_str(),
                MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
#else
    std::filesystem::rename(tmp_manifest, manifest, ec);
#endif
    return Result<std::filesystem::path>::Ok(std::move(final_path));
}

} // namespace radium::security
