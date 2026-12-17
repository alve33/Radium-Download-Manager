// SPDX-License-Identifier: Apache-2.0
#include "domain/validation.hpp"

#include <cctype>

namespace radium::domain {

bool IsValidTimeFormat(std::string_view t) noexcept {
    if (t.empty()) return true;
    if (t.size() != 5 || t[2] != ':') return false;
    if (!std::isdigit(static_cast<unsigned char>(t[0])) || !std::isdigit(static_cast<unsigned char>(t[1])) ||
        !std::isdigit(static_cast<unsigned char>(t[3])) || !std::isdigit(static_cast<unsigned char>(t[4]))) {
        return false;
    }
    const int hh = (t[0] - '0') * 10 + (t[1] - '0');
    const int mm = (t[3] - '0') * 10 + (t[4] - '0');
    return hh >= 0 && hh <= 23 && mm >= 0 && mm <= 59;
}

bool IsTimeInScheduledWindow(std::string_view cur, std::string_view start, std::string_view stop) noexcept {
    if (!IsValidTimeFormat(cur) || cur.empty()) return false;
    if (!IsValidTimeFormat(start) || !IsValidTimeFormat(stop)) return false;
    if (start.empty() && stop.empty()) return true;
    if (!start.empty() && stop.empty()) return cur >= start;
    if (start.empty() && !stop.empty()) return cur < stop;
    if (start < stop) return cur >= start && cur < stop;
    if (start > stop) return cur >= start || cur < stop;
    return false;
}

bool HasScheduleWindowElapsed(std::string_view cur, std::string_view start, std::string_view stop) noexcept {
    if (!IsValidTimeFormat(cur) || cur.empty()) return false;
    if (!IsValidTimeFormat(start) || !IsValidTimeFormat(stop)) return false;
    if (stop.empty()) return false;
    if (start < stop) return cur >= stop;
    if (start > stop) return cur >= stop && cur < start;
    return false;
}

bool IsTransientRetryableErrorCode(std::string_view error_code) noexcept {
    return error_code == "ERR_NETWORK_TIMEOUT" ||
           error_code == "ERR_NET_TIMEOUT" ||
           error_code == "ERR_TIMEOUT" ||
           error_code == "ERR_CONNECTION_RESET" ||
           error_code == "ERR_CONNECTION_CLOSED_PREMATURELY" ||
           error_code == "ERR_NET_CONNECTION_RESET" ||
           error_code == "ERR_NET_CONNECT" ||
           error_code == "ERR_NET_SEND" ||
           error_code == "ERR_NET_DNS" ||
           error_code == "ERR_HTTP_TIMEOUT" ||
           error_code == "ERR_HTTP_5XX_TRANSIENT" ||
           error_code == "ERR_HTTP_429_RATE_LIMITED" ||
           error_code == "ERR_HTTP_503" ||
           error_code == "ERR_HTTP_502" ||
           error_code == "ERR_HTTP_504" ||
           error_code == "ERR_HTTP_429" ||
           error_code == "ERR_FTP_TIMEOUT" ||
           error_code == "ERR_FTP_DISCONNECTED" ||
           error_code == "ERR_FTP_CONNECT" ||
           error_code == "ERR_STREAM_WORKER_CRASH";
}

bool IsSupportedDownloadScheme(std::string_view url) noexcept {
    auto starts_with_ci = [url](std::string_view prefix) {
        if (url.size() < prefix.size()) return false;
        for (size_t i = 0; i < prefix.size(); ++i) {
            if (std::tolower(static_cast<unsigned char>(url[i])) != prefix[i]) return false;
        }
        return true;
    };
    return starts_with_ci("http://") ||
           starts_with_ci("https://") ||
           starts_with_ci("ftp://") ||
           starts_with_ci("ftps://") ||
           starts_with_ci("magnet:?") ||
           starts_with_ci("rtsp://") ||
           starts_with_ci("rtsps://") ||
           starts_with_ci("mms://") ||
           starts_with_ci("rtmp://");
}

} // namespace radium::domain
