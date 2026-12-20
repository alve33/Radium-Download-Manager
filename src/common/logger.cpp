// SPDX-License-Identifier: Apache-2.0
#include "common/logger.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <regex>
#include <sstream>

namespace radium {

Logger& Logger::Instance() {
    static Logger inst;
    return inst;
}

void Logger::SetLogFile(const std::filesystem::path& log_path) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_ofs.is_open()) {
        m_ofs.flush();
        m_ofs.close();
    }
    m_log_path = log_path;
    m_log_bytes_written = 0;
    std::error_code ec;
    if (m_log_path.has_parent_path()) {
        std::filesystem::create_directories(m_log_path.parent_path(), ec);
    }
    if (!m_log_path.empty()) {
        if (std::filesystem::exists(m_log_path, ec)) {
            m_log_bytes_written = std::filesystem::file_size(m_log_path, ec);
        }
        m_ofs.open(m_log_path, std::ios::app);
    }
}

namespace {
bool ContainsCaseInsensitive(std::string_view haystack, std::string_view needle) {
    if (needle.empty() || haystack.size() < needle.size()) return false;
    auto it = std::search(
        haystack.begin(), haystack.end(),
        needle.begin(), needle.end(),
        [](char a, char b) {
            return std::tolower(static_cast<unsigned char>(a)) ==
                   std::tolower(static_cast<unsigned char>(b));
        });
    return it != haystack.end();
}
} // namespace

std::string Logger::RedactSensitiveData(std::string_view input) {
    const bool maybe_userinfo = (input.find("://") != std::string_view::npos && input.find('@') != std::string_view::npos);
    const bool maybe_header = (input.find(':') != std::string_view::npos);
    const bool maybe_query = (input.find('=') != std::string_view::npos &&
                              (input.find('?') != std::string_view::npos || input.find('&') != std::string_view::npos));
    if (!maybe_userinfo && !maybe_header && !maybe_query) {
        return std::string(input);
    }
    std::string out(input);
    if (maybe_userinfo) {
        static const std::regex kUserinfoRegex(R"(([a-zA-Z][a-zA-Z0-9+.-]*://)([^\s/@]+@))");
        out = std::regex_replace(out, kUserinfoRegex, "$1[REDACTED]@");
    }
    const bool has_sensitive_kw =
        ContainsCaseInsensitive(out, "cookie") ||
        ContainsCaseInsensitive(out, "auth") ||
        ContainsCaseInsensitive(out, "token") ||
        ContainsCaseInsensitive(out, "key") ||
        ContainsCaseInsensitive(out, "secret") ||
        ContainsCaseInsensitive(out, "sig") ||
        ContainsCaseInsensitive(out, "pwd") ||
        ContainsCaseInsensitive(out, "password") ||
        ContainsCaseInsensitive(out, "ndus") ||
        ContainsCaseInsensitive(out, "bduss") ||
        ContainsCaseInsensitive(out, "bdclnd") ||
        ContainsCaseInsensitive(out, "randsk") ||
        ContainsCaseInsensitive(out, "hdnea") ||
        ContainsCaseInsensitive(out, "policy") ||
        ContainsCaseInsensitive(out, "sign");
    if (!has_sensitive_kw) {
        return out;
    }

    // 1. Redact HTTP headers: Cookie, Set-Cookie, Authorization, Proxy-Authorization, X-Auth-Token, X-Api-Key, X-TeraBox-*
    static const std::regex kHeaderRegex(
        R"(((?:Cookie|Set-Cookie|Authorization|Proxy-Authorization|X-Auth-Token|X-Api-Key|X-Api-Token|X-TeraBox-Cookie|X-TeraBox-Password)\s*:\s*)([^\r\n"]+))",
        std::regex_constants::icase);
    out = std::regex_replace(out, kHeaderRegex, "$1[REDACTED]");

    // 2. Redact JSON fields: "Cookie": "...", "token": "...", "secret": "...", "Authorization": "..."
    static const std::regex kJsonCookieRegex(
        R"re(("(?:cookie|set-cookie|authorization|proxy-authorization|token|access_token|refresh_token|authtoken|api_key|apikey|client_secret|secret|password|ndus|bduss|bdclnd|randsk|jstoken|bdstoken)"\s*:\s*")([^"]*)("))re",
        std::regex_constants::icase);
    out = std::regex_replace(out, kJsonCookieRegex, "$1[REDACTED]$3");

    // 3. Redact sensitive URL query string tokens (incl. debrid apikey/api_key)
    static const std::regex kQueryTokenRegex(
        R"(([?&](?:token|access_token|auth|key|apikey|api_key|access_key|client_secret|sig|signature|hdnea|Policy|Signature|Key-Pair-Id|X-Amz-Signature|X-Amz-Credential|X-Amz-Security-Token|pwd|password|ndus|bduss|bdclnd|jsToken|bdstoken|randsk|sign)=)([^&\s"']+))",
        std::regex_constants::icase);
    out = std::regex_replace(out, kQueryTokenRegex, "$1[REDACTED]");

    return out;
}

void Logger::Log(LogLevel level, std::string_view component, std::string_view message) {
    std::string redacted = RedactSensitiveData(message);
    const char* lvl_str = "INFO";
    switch (level) {
        case LogLevel::kDebug: lvl_str = "DEBUG"; break;
        case LogLevel::kInfo:  lvl_str = "INFO";  break;
        case LogLevel::kWarn:  lvl_str = "WARN";  break;
        case LogLevel::kError: lvl_str = "ERROR"; break;
    }

    auto now = std::chrono::system_clock::now();
    auto tt = std::chrono::system_clock::to_time_t(now);
    std::tm tm_buf{};
#ifdef _WIN32
    gmtime_s(&tm_buf, &tt);
#else
    gmtime_r(&tt, &tm_buf);
#endif
    std::ostringstream line;
    line << std::put_time(&tm_buf, "%Y-%m-%dT%H:%M:%SZ")
         << " [" << lvl_str << "] [" << component << "] " << redacted;

    std::string formatted = line.str();
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_ring_buffer.size() >= 500) {
        m_ring_buffer.pop_front();
    }
    m_ring_buffer.push_back(formatted);

    if (!m_log_path.empty()) {
        constexpr uint64_t kMaxLogBytes = 10ULL * 1024ULL * 1024ULL;
        if (m_log_bytes_written >= kMaxLogBytes) {
            if (m_ofs.is_open()) {
                m_ofs.flush();
                m_ofs.close();
            }
            std::error_code ec;
            auto rotated = m_log_path;
            rotated += ".1";
            std::filesystem::remove(rotated, ec);
            std::filesystem::rename(m_log_path, rotated, ec);
            m_log_bytes_written = 0;
            m_ofs.open(m_log_path, std::ios::app);
        } else if (!m_ofs.is_open()) {
            m_ofs.open(m_log_path, std::ios::app);
        }
        if (m_ofs.is_open()) {
            m_ofs << formatted << '\n';
            m_log_bytes_written += formatted.size() + 1;
            if (level >= LogLevel::kWarn) {
                m_ofs.flush();
            }
        }
    }
}

std::vector<std::string> Logger::GetRecentLines(size_t max_lines) const {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_ring_buffer.size() <= max_lines) {
        return std::vector<std::string>(m_ring_buffer.begin(), m_ring_buffer.end());
    }
    return std::vector<std::string>(m_ring_buffer.end() - static_cast<std::ptrdiff_t>(max_lines), m_ring_buffer.end());
}

} // namespace radium
