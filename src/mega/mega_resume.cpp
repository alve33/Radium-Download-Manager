// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Isolated MEGA Resume State Persistence

#include "mega/mega_resume.h"

#include "common/json_mini.hpp"

#include <fstream>
#include <sstream>

namespace radium::mega {

std::filesystem::path MegaResumeStore::GetResumeSidecarPath(const std::filesystem::path& part_path) {
    std::filesystem::path p = part_path;
    p += ".megaresume";
    return p;
}

MegaResult<void> MegaResumeStore::Save(const std::filesystem::path& part_path, const MegaResumeState& state) {
    std::filesystem::path sidecar = GetResumeSidecarPath(part_path);
    std::error_code ec;
    if (sidecar.has_parent_path()) {
        std::filesystem::create_directories(sidecar.parent_path(), ec);
    }

    json::Value obj(json::Object{});
    obj["url"] = state.url;
    obj["handle"] = state.handle;
    obj["node_handle"] = state.node_handle;
    obj["file_size"] = static_cast<int64_t>(state.file_size);
    obj["verified_offset"] = static_cast<int64_t>(state.verified_offset);

    std::filesystem::path tmp = sidecar;
    tmp += ".tmp";
    {
        std::ofstream ofs(tmp, std::ios::binary | std::ios::trunc);
        if (!ofs.is_open()) {
            return MegaResult<void>::Err("ERR_MEGA_IO", "Failed to write MEGA resume metadata");
        }
        std::string dumped = obj.dump();
        ofs.write(dumped.data(), static_cast<std::streamsize>(dumped.size()));
        ofs.flush();
        if (!ofs.good()) {
            return MegaResult<void>::Err("ERR_MEGA_IO", "Failed to flush MEGA resume metadata");
        }
    }

    std::filesystem::rename(tmp, sidecar, ec);
    if (ec) {
        std::filesystem::remove(sidecar, ec);
        ec.clear();
        std::filesystem::rename(tmp, sidecar, ec);
        if (ec) {
            return MegaResult<void>::Err("ERR_MEGA_IO", "Failed to commit MEGA resume metadata");
        }
    }
    return MegaResult<void>::Ok();
}

std::optional<MegaResumeState> MegaResumeStore::LoadAndValidate(
    const std::filesystem::path& part_path,
    const std::string& handle,
    uint64_t expected_file_size) {
    std::error_code ec;
    if (!std::filesystem::exists(part_path, ec) || ec) {
        return std::nullopt;
    }
    uint64_t disk_size = std::filesystem::file_size(part_path, ec);
    if (ec) return std::nullopt;

    std::filesystem::path sidecar = GetResumeSidecarPath(part_path);
    if (!std::filesystem::exists(sidecar, ec) || ec) {
        return std::nullopt;
    }

    std::ifstream ifs(sidecar, std::ios::binary);
    if (!ifs.is_open()) return std::nullopt;
    std::ostringstream ss;
    ss << ifs.rdbuf();

    json::Value parsed;
    try {
        parsed = json::Parse(ss.str());
    } catch (const std::exception&) {
        return std::nullopt;
    }
    if (!parsed.is_object()) return std::nullopt;

    MegaResumeState state;
    state.url = parsed.contains("url") ? parsed["url"].as_string() : "";
    state.handle = parsed.contains("handle") ? parsed["handle"].as_string() : "";
    state.node_handle = parsed.contains("node_handle") ? parsed["node_handle"].as_string() : "";
    state.file_size = parsed.contains("file_size") ? static_cast<uint64_t>(parsed["file_size"].as_int64()) : 0;
    state.verified_offset = parsed.contains("verified_offset") ? static_cast<uint64_t>(parsed["verified_offset"].as_int64()) : 0;

    if (state.handle != handle || state.file_size != expected_file_size) {
        return std::nullopt;
    }
    if (state.verified_offset > disk_size || state.verified_offset > expected_file_size) {
        state.verified_offset = std::min(disk_size, expected_file_size);
    }
    return state;
}

void MegaResumeStore::Remove(const std::filesystem::path& part_path) {
    std::error_code ec;
    std::filesystem::remove(GetResumeSidecarPath(part_path), ec);
    std::filesystem::path tmp = GetResumeSidecarPath(part_path);
    tmp += ".tmp";
    std::filesystem::remove(tmp, ec);
}

} // namespace radium::mega
