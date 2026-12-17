// SPDX-License-Identifier: Apache-2.0
// Radium Domain Layer — Pure Business & Validation Rules
// Pure C++20: zero Win32, SQLite, or UI dependencies.
#pragma once

#include <string>
#include <string_view>

namespace radium::domain {

bool IsValidTimeFormat(std::string_view hhmm) noexcept;
bool IsTimeInScheduledWindow(std::string_view cur, std::string_view start, std::string_view stop) noexcept;
bool HasScheduleWindowElapsed(std::string_view cur, std::string_view start, std::string_view stop) noexcept;
bool IsTransientRetryableErrorCode(std::string_view error_code) noexcept;
bool IsSupportedDownloadScheme(std::string_view url) noexcept;

} // namespace radium::domain
