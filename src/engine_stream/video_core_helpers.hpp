// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Video Core Helpers (Clean-room ISO C++20)
// Managed tool verification status, subtitle sidecar naming & filtering,
// honest short-playlist reporting, and yt-dlp error classification.
#pragma once

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include "engine_stream/managed_tools.hpp"
#include "engine_stream/pinned_tools_manifest.hpp"
#include "engine_stream/video_extractor.hpp"

namespace radium::engine_stream::video_core {

inline std::string ToLowerAsciiCopy(std::string_view sv) {
    std::string out(sv);
    std::transform(out.begin(), out.end(), out.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

// ---------------------------------------------------------------------------
// 2a. Managed Tool Verification (refuse unverified / tampered binaries)
// ---------------------------------------------------------------------------
enum class ToolVerifyStatus {
    kVerified = 0,
    kMissing,
    kHashMismatch,
    kUnverifiedRefused,
    kHashUnavailable
};

struct ToolVerifyResult {
    ToolVerifyStatus status{ToolVerifyStatus::kMissing};
    bool allowed_to_run{false};
    std::string actual_sha256;
    std::string message;
};

inline ToolVerifyResult VerifyPinnedToolBinary(
    const std::filesystem::path& binary_path,
    std::string_view expected_sha256_hex,
    bool allow_unpinned_local = false) {
    std::error_code ec;
    if (binary_path.empty() || !std::filesystem::exists(binary_path, ec) ||
        !std::filesystem::is_regular_file(binary_path, ec)) {
        return ToolVerifyResult{
            ToolVerifyStatus::kMissing, false, "",
            "Helper binary not found: " + binary_path.string()};
    }

    const std::string expected_clean = ToLowerAsciiCopy(expected_sha256_hex);
    if (expected_clean.empty() || !managed_tools::IsHex64(expected_clean)) {
        if (!allow_unpinned_local) {
            return ToolVerifyResult{
                ToolVerifyStatus::kUnverifiedRefused, false, "",
                "Refusing to run unverified helper binary without a pinned SHA-256 hash."};
        }
        return ToolVerifyResult{
            ToolVerifyStatus::kVerified, true, "",
            "Local helper binary permitted (unpinned override)."};
    }

    const std::string actual = managed_tools::ComputeFileSha256Hex(binary_path);
    if (actual.empty()) {
        return ToolVerifyResult{
            ToolVerifyStatus::kHashUnavailable, false, "",
            "Could not compute SHA-256 hash for helper binary."};
    }
    if (actual != expected_clean) {
        return ToolVerifyResult{
            ToolVerifyStatus::kHashMismatch, false, actual,
            "Helper binary SHA-256 mismatch (expected " + expected_clean.substr(0, 12) +
                "..., got " + actual.substr(0, 12) + "...). Execution refused."};
    }
    return ToolVerifyResult{
        ToolVerifyStatus::kVerified, true, actual,
        "Helper binary SHA-256 verified."};
}

struct ManagedToolStatus {
    std::string tool_name;
    std::filesystem::path resolved_path;
    bool present{false};
    bool has_pinned_hash{false};
    ToolVerifyStatus verify_status{ToolVerifyStatus::kMissing};
    std::string sha256_prefix;
    std::string detail;
};

// Restores `<dest>.old-1` backup created during atomic update if a new binary fails verification.
inline bool RollbackToolBinary(const std::filesystem::path& dest, std::string& err_out) {
#ifdef _WIN32
    std::error_code ec;
    std::filesystem::path backup = dest;
    backup += ".old-1";
    if (!std::filesystem::exists(backup, ec)) {
        err_out = "No previous verified backup found: " + backup.string();
        return false;
    }
    if (MoveFileExW(backup.wstring().c_str(), dest.wstring().c_str(),
                    MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        return true;
    }
    err_out = "Rollback failed (Win32 error=" + std::to_string(GetLastError()) + ")";
    return false;
#else
    (void)dest;
    err_out = "Windows only";
    return false;
#endif
}

inline ManagedToolStatus InspectManagedTool(
    std::string_view tool_name,
    const std::filesystem::path& binary_path,
    bool allow_unpinned_local = true) {
    ManagedToolStatus st;
    st.tool_name = std::string(tool_name);
    st.resolved_path = binary_path;
    std::error_code ec;
    st.present = !binary_path.empty() && std::filesystem::exists(binary_path, ec) &&
                 std::filesystem::is_regular_file(binary_path, ec);
    if (!st.present) {
        st.verify_status = ToolVerifyStatus::kMissing;
        st.detail = "Not installed";
        return st;
    }
    std::string expected_sha256;
    std::filesystem::path sidecar = binary_path;
    sidecar += ".sha256";
    if (std::filesystem::exists(sidecar, ec)) {
        std::ifstream ifs(sidecar, std::ios::binary);
        if (ifs) {
            std::string txt((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
            expected_sha256 = managed_tools::ParseSingleChecksum(txt);
        }
    }
    if (expected_sha256.empty()) {
        if (const auto* pinned = pinned_tools::FindPinnedTool(tool_name);
            pinned && pinned->sha256_hex && pinned->sha256_hex[0] != '\0') {
            expected_sha256 = pinned->sha256_hex;
        }
    }
    st.has_pinned_hash = !expected_sha256.empty();
    auto vr = VerifyPinnedToolBinary(binary_path, expected_sha256,
                                     allow_unpinned_local && !st.has_pinned_hash);
    st.verify_status = vr.status;
    st.sha256_prefix = vr.actual_sha256.size() >= 12 ? vr.actual_sha256.substr(0, 12) : vr.actual_sha256;
    st.detail = vr.message;
    return st;
}

// ---------------------------------------------------------------------------
// 2d. Subtitle Sidecar Naming & Track Filtering
// ---------------------------------------------------------------------------
inline std::string SanitizeSubtitleToken(std::string_view raw) {
    std::string out;
    out.reserve(raw.size());
    for (unsigned char c : raw) {
        if (std::isalnum(c) || c == '-' || c == '_') {
            out.push_back(static_cast<char>(std::tolower(c)));
        }
    }
    return out;
}

inline std::string FormatSubtitleSidecarName(
    std::string_view video_stem,
    std::string_view language_code,
    std::string_view ext,
    bool is_auto_generated = false) {
    std::string stem(video_stem.empty() ? "video" : video_stem);
    for (char& c : stem) {
        if (c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' ||
            c == '"' || c == '<' || c == '>' || c == '|') {
            c = '_';
        }
    }
    std::string lang = SanitizeSubtitleToken(language_code);
    if (lang.empty()) lang = "und";

    std::string clean_ext(ext);
    if (!clean_ext.empty() && clean_ext.front() == '.') clean_ext.erase(0, 1);
    clean_ext = SanitizeSubtitleToken(clean_ext);
    if (clean_ext.empty()) clean_ext = "srt";

    std::string name = stem + "." + lang;
    if (is_auto_generated) name += ".auto";
    name += "." + clean_ext;
    return name;
}

inline std::vector<SubtitleTrack> FilterAndOrderSubtitles(
    const std::vector<SubtitleTrack>& tracks,
    const std::vector<std::string>& preferred_langs,
    bool include_auto_generated = false) {
    std::vector<SubtitleTrack> result;
    std::vector<std::string> prefs_lower;
    prefs_lower.reserve(preferred_langs.size());
    for (const auto& p : preferred_langs) {
        const std::string lp = SanitizeSubtitleToken(p);
        if (!lp.empty()) prefs_lower.push_back(lp);
    }

    auto match_rank = [&](const SubtitleTrack& t) -> int {
        const std::string tl = SanitizeSubtitleToken(t.language_code);
        for (size_t i = 0; i < prefs_lower.size(); ++i) {
            if (tl == prefs_lower[i]) return static_cast<int>(i);
            if (tl.rfind(prefs_lower[i] + "-", 0) == 0) return static_cast<int>(i);
        }
        return prefs_lower.empty() ? 0 : 1000;
    };

    for (const auto& t : tracks) {
        if (t.is_auto_generated && !include_auto_generated) continue;
        if (!prefs_lower.empty() && match_rank(t) >= 1000) continue;
        result.push_back(t);
    }

    std::stable_sort(result.begin(), result.end(), [&](const SubtitleTrack& a, const SubtitleTrack& b) {
        const int ra = match_rank(a);
        const int rb = match_rank(b);
        if (ra != rb) return ra < rb;
        if (a.is_auto_generated != b.is_auto_generated) return !a.is_auto_generated;
        return a.language_code < b.language_code;
    });
    return result;
}

// ---------------------------------------------------------------------------
// 2e. Honest Short-Playlist Reporting & Error Classification
// ---------------------------------------------------------------------------
struct PlaylistOutcome {
    size_t downloaded{0};
    size_t total{0};
    size_t unavailable{0};
    size_t skipped{0};
    std::vector<std::string> failed_items;
};

inline std::string FormatPlaylistSummary(const PlaylistOutcome& out) {
    if (out.total == 0) return "Playlist is empty.";
    std::ostringstream oss;
    oss << out.downloaded << " of " << out.total << " downloaded";
    if (out.unavailable > 0) {
        oss << ", " << out.unavailable << " unavailable";
    }
    if (out.skipped > 0) {
        oss << ", " << out.skipped << " skipped";
    }
    return oss.str();
}

enum class YtDlpErrorKind {
    kNone = 0,
    kBotCheck,
    kRateLimited,
    kGeoBlocked,
    kDrmProtected,
    kPrivateOrRemoved,
    kAgeRestricted,
    kAuthExpired,
    kJsRuntimeMissing,
    kUnknown
};

struct YtDlpErrorClassification {
    YtDlpErrorKind kind{YtDlpErrorKind::kUnknown};
    bool retryable_with_backoff{false};
    bool needs_browser_cookies{false};
    std::string user_message;
};

inline YtDlpErrorClassification ClassifyYtDlpError(std::string_view stderr_text) {
    const std::string s = ToLowerAsciiCopy(stderr_text);
    if (s.empty()) {
        return {YtDlpErrorKind::kNone, false, false, ""};
    }
    if (s.find("drm") != std::string::npos || s.find("widevine") != std::string::npos ||
        s.find("fairplay") != std::string::npos || s.find("playready") != std::string::npos) {
        return {YtDlpErrorKind::kDrmProtected, false, false,
                "Stream is DRM-protected and cannot be downloaded."};
    }
    if (s.find("sign in to confirm you're not a bot") != std::string::npos ||
        s.find("confirm you are not a bot") != std::string::npos ||
        s.find("captcha") != std::string::npos) {
        return {YtDlpErrorKind::kBotCheck, true, true,
                "Site requested a bot verification check. Retry later or refresh browser cookies."};
    }
    if (s.find("http error 429") != std::string::npos || s.find("too many requests") != std::string::npos ||
        s.find("rate limit") != std::string::npos) {
        return {YtDlpErrorKind::kRateLimited, true, false,
                "Rate-limited by the server (HTTP 429). Retrying with backoff."};
    }
    if (s.find("not available in your country") != std::string::npos ||
        s.find("geo-restricted") != std::string::npos || s.find("geo blocked") != std::string::npos) {
        return {YtDlpErrorKind::kGeoBlocked, false, false,
                "Video is geo-restricted in your region."};
    }
    if (s.find("private video") != std::string::npos || s.find("video unavailable") != std::string::npos ||
        s.find("has been removed") != std::string::npos || s.find("deleted") != std::string::npos) {
        return {YtDlpErrorKind::kPrivateOrRemoved, false, false,
                "Video is private, deleted, or unavailable."};
    }
    if (s.find("age-restricted") != std::string::npos || s.find("confirm your age") != std::string::npos) {
        return {YtDlpErrorKind::kAgeRestricted, false, true,
                "Video is age-restricted. Sign in and export browser cookies to access."};
    }
    if (s.find("http error 403") != std::string::npos || s.find("cookies") != std::string::npos ||
        s.find("login required") != std::string::npos) {
        return {YtDlpErrorKind::kAuthExpired, true, true,
                "Authentication expired or rejected (HTTP 403). Refresh cookies and retry."};
    }
    if (s.find("js runtime") != std::string::npos || s.find("n challenge") != std::string::npos ||
        s.find("signature extraction failed") != std::string::npos) {
        return {YtDlpErrorKind::kJsRuntimeMissing, false, false,
                "JavaScript runtime required for extraction (check helper tool status)."};
    }
    return {YtDlpErrorKind::kUnknown, false, false,
            "Video extraction failed. See task diagnostics for details."};
}

} // namespace radium::engine_stream::video_core
