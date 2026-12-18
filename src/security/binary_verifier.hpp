// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <filesystem>
#include <string>
#include <vector>
#include "common/types.hpp"

namespace radium::security {

struct BinaryVerifyResult {
    bool ok{false};
    bool authenticode_signed{false};
    bool manifest_matched{false};
    std::string sha256_hex;
    std::string reason;
};

// Cryptographic verification & path-hijack defense for external tool binaries
// (yt-dlp.exe, ffmpeg.exe, ffprobe.exe, N_m3u8DL-RE.exe).
class BinaryVerifier {
public:
    // Checks Windows Authenticode signature via WinVerifyTrust.
    static BinaryVerifyResult VerifyAuthenticode(const std::filesystem::path& exe_path);

    // Returns true only if exe_path resides inside a trusted root:
    // exe_dir, exe_dir/tools, %LOCALAPPDATA%\Radium\bin, %LOCALAPPDATA%\Radium\tools,
    // %ProgramFiles%, or %SystemRoot% (or build output dirs in dev mode).
    // Rejects arbitrary CWD / untrusted working-directory PATH shadowing.
    static bool IsPathUnderTrustedRoot(const std::filesystem::path& exe_path,
                                       const std::filesystem::path& exe_dir);

    // Verifies exe_path's SHA-256 against a JSON or SHA2-256SUMS manifest file.
    static Result<void> VerifyToolManifest(const std::filesystem::path& exe_path,
                                           const std::filesystem::path& manifest_path);

    // Full pre-launch security gate:
    // 1. Confirms file exists and IsPathUnderTrustedRoot(exe_path, exe_dir).
    // 2. If a manifest entry exists (in manifest_path or %LOCALAPPDATA%\Radium\bin\tools.sha256.json),
    //    requires an exact SHA-256 match (fails with ERR_SEC_BINARY_TAMPERED on mismatch).
    // 3. Otherwise accepts exe_dir-bundled binaries or valid Authenticode-signed binaries.
    static Result<void> VerifyBeforeLaunch(const std::filesystem::path& exe_path,
                                           const std::filesystem::path& exe_dir,
                                           const std::filesystem::path& manifest_path = {});

    // Stages a downloaded binary, verifies its SHA-256, records it in tools.sha256.json,
    // and atomically moves it into dest_dir / filename.
    static Result<std::filesystem::path> StageAndVerifyToolBinary(
        const std::filesystem::path& staged_file,
        const std::string& expected_sha256_hex,
        const std::filesystem::path& dest_dir,
        const std::string& filename);

    // Returns default managed manifest path (%LOCALAPPDATA%\Radium\bin\tools.sha256.json).
    static std::filesystem::path DefaultManifestPath();
};

} // namespace radium::security
