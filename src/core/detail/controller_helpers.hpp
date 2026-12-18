// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace radium {
struct AppSettings;
struct TaskModel;
std::string SerializeAppSettings(const AppSettings& settings);
} // namespace radium

namespace radium::detail {

#ifdef _WIN32
void TriggerSystemShutdown();
void TriggerSystemSleep();
#endif

int64_t QpcNowUs();
std::string BytesToHexStr(const std::vector<uint8_t>& bytes);
std::vector<uint8_t> HexStrToBytes(std::string_view hex);
std::string ExtractHostFromUrl(const std::string& url);
std::string ExtractExtensionLower(const std::string& filename);
std::optional<std::filesystem::path> ResolveTaskOutputPath(
    const std::filesystem::path& save_dir,
    const std::filesystem::path& relative_path);
bool IsTransientRetryableError(const std::string& error_code);
bool IsValidTimeFormat(const std::string& t);
bool IsTimeInScheduledWindow(const std::string& cur, const std::string& start, const std::string& stop);
bool HasScheduleWindowElapsed(const std::string& cur, const std::string& start, const std::string& stop);
bool IsYouTubeOrSiteVideoTask(const radium::TaskModel& task);

} // namespace radium::detail
