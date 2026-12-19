// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Managed Helper Tool Verification & Atomic Replace (Windows-only C++20)
// Ported from prism-download-manager/crates/prism-video/src/tools.rs
#pragma once

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#include <bcrypt.h>
#pragma comment(lib, "bcrypt.lib")
#endif

namespace radium::engine_stream::managed_tools {

inline std::string ToLowerAscii(std::string_view sv) {
    std::string out(sv);
    std::transform(out.begin(), out.end(), out.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

inline bool IsHex64(std::string_view sv) {
    if (sv.size() != 64) return false;
    return std::all_of(sv.begin(), sv.end(), [](unsigned char c) {
        return std::isxdigit(c) != 0;
    });
}

// Parses GNU sha256sum (`<hex>  <file>`), bare hex, or PowerShell `Get-FileHash` (`Hash : <HEX>`).
inline std::string ParseSingleChecksum(std::string_view text) {
    std::istringstream iss{std::string(text)};
    std::string line;
    while (std::getline(iss, line)) {
        // Trim CR/whitespace
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) {
            line.pop_back();
        }
        size_t start = 0;
        while (start < line.size() && (line[start] == ' ' || line[start] == '\t')) ++start;
        std::string_view sv = std::string_view(line).substr(start);
        if (sv.empty()) continue;

        // PowerShell Format-List output: "Hash : ABCDEF..."
        std::string lower = ToLowerAscii(sv);
        if (lower.rfind("hash", 0) == 0) {
            auto colon = sv.find(':');
            if (colon != std::string_view::npos) {
                std::string_view rest = sv.substr(colon + 1);
                while (!rest.empty() && (rest.front() == ' ' || rest.front() == '\t')) rest.remove_prefix(1);
                if (rest.size() >= 64 && IsHex64(rest.substr(0, 64))) {
                    return ToLowerAscii(rest.substr(0, 64));
                }
            }
        }
        // GNU style or bare hex
        if (sv.size() >= 64 && IsHex64(sv.substr(0, 64))) {
            return ToLowerAscii(sv.substr(0, 64));
        }
    }
    return {};
}

// Matches yt-dlp release tag YYYY.MM.DD >= 2025.11.12 (first version supporting --js-runtimes)
inline bool VersionKnowsJsRuntimes(std::string_view version) {
    int y = 0, m = 0, d = 0;
    if (std::sscanf(std::string(version).c_str(), "%d.%d.%d", &y, &m, &d) != 3) {
        return false;
    }
    if (y != 2025) return y > 2025;
    if (m != 11) return m > 11;
    return d >= 12;
}

inline std::string ComputeFileSha256Hex(const std::filesystem::path& path) {
#ifdef _WIN32
    BCRYPT_ALG_HANDLE hAlg = nullptr;
    BCRYPT_HASH_HANDLE hHash = nullptr;
    if (BCryptOpenAlgorithmProvider(&hAlg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0) return {};
    if (BCryptCreateHash(hAlg, &hHash, nullptr, 0, nullptr, 0, 0) != 0) {
        BCryptCloseAlgorithmProvider(hAlg, 0);
        return {};
    }
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs.is_open()) {
        BCryptDestroyHash(hHash);
        BCryptCloseAlgorithmProvider(hAlg, 0);
        return {};
    }
    char buf[65536];
    while (ifs) {
        ifs.read(buf, sizeof(buf));
        std::streamsize n = ifs.gcount();
        if (n > 0) {
            if (BCryptHashData(hHash, reinterpret_cast<PUCHAR>(buf), static_cast<ULONG>(n), 0) != 0) {
                BCryptDestroyHash(hHash);
                BCryptCloseAlgorithmProvider(hAlg, 0);
                return {};
            }
        }
    }
    unsigned char digest[32]{};
    const bool ok = (BCryptFinishHash(hHash, digest, sizeof(digest), 0) == 0);
    BCryptDestroyHash(hHash);
    BCryptCloseAlgorithmProvider(hAlg, 0);
    if (!ok) return {};
    std::ostringstream oss;
    for (unsigned char b : digest) {
        oss << std::hex << std::setw(2) << std::setfill('0') << static_cast<int>(b);
    }
    return oss.str();
#else
    (void)path;
    return {};
#endif
}

// Same-volume atomic replace on Windows, handling locked running executables by moving the old
// binary aside to `<dest>.old-<n>` before moving `<temp_part>` into place.
inline bool AtomicReplaceWindows(const std::filesystem::path& temp_part, const std::filesystem::path& dest, std::string& err_out) {
#ifdef _WIN32
    std::error_code ec;
    if (!std::filesystem::exists(temp_part, ec)) {
        err_out = "Temp tool file missing: " + temp_part.string();
        return false;
    }
    if (MoveFileExW(temp_part.wstring().c_str(), dest.wstring().c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        return true;
    }
    // Locked running exe fallback: side-rename existing dest -> dest.old-<n>
    std::filesystem::path backup;
    for (int n = 1; n <= 32; ++n) {
        std::filesystem::path cand = dest;
        cand += ".old-" + std::to_string(n);
        if (!std::filesystem::exists(cand, ec)) {
            backup = cand;
            break;
        }
    }
    if (!backup.empty() && MoveFileExW(dest.wstring().c_str(), backup.wstring().c_str(), MOVEFILE_REPLACE_EXISTING)) {
        if (MoveFileExW(temp_part.wstring().c_str(), dest.wstring().c_str(), MOVEFILE_WRITE_THROUGH)) {
            // Best-effort cleanup of unlocked backups
            std::filesystem::remove(backup, ec);
            return true;
        }
        // Roll back
        MoveFileExW(backup.wstring().c_str(), dest.wstring().c_str(), MOVEFILE_REPLACE_EXISTING);
    }
    err_out = "Atomic replace failed (Win32 error=" + std::to_string(GetLastError()) + ")";
    return false;
#else
    (void)temp_part;
    (void)dest;
    err_out = "Windows only";
    return false;
#endif
}

inline void CleanupOldToolBackups(const std::filesystem::path& tools_dir) {
    std::error_code ec;
    if (!std::filesystem::exists(tools_dir, ec)) return;
    for (const auto& entry : std::filesystem::directory_iterator(tools_dir, ec)) {
        const std::string name = entry.path().filename().string();
        if (name.find(".old-") != std::string::npos || name.ends_with(".part")) {
            std::filesystem::remove(entry.path(), ec);
        }
    }
}

} // namespace radium::engine_stream::managed_tools
