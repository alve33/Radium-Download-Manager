// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Isolated TeraBox Resume State Persistence
#include "terabox/terabox_resume.h"

#include "common/json_mini.hpp"

#include <fstream>
#include <sstream>

namespace radium::terabox {

std::filesystem::path TeraBoxResumeState::SidecarPath(const std::filesystem::path& part_path) {
    std::filesystem::path p = part_path;
    p += ".tbresume";
    return p;
}

TeraBoxResult<TeraBoxResumeState> TeraBoxResumeState::Load(const std::filesystem::path& part_path) {
    std::filesystem::path sidecar = SidecarPath(part_path);
    std::error_code ec;
    if (!std::filesystem::exists(sidecar, ec)) {
        return TeraBoxResult<TeraBoxResumeState>::Err("ERR_TERABOX_NO_RESUME", "No resume sidecar found");
    }

    std::ifstream ifs(sidecar, std::ios::binary);
    if (!ifs.is_open()) {
        return TeraBoxResult<TeraBoxResumeState>::Err("ERR_TERABOX_RESUME_IO", "Failed to open resume sidecar");
    }

    std::ostringstream oss;
    oss << ifs.rdbuf();

    json::Value root;
    try {
        root = json::Parse(oss.str());
    } catch (const std::exception& ex) {
        return TeraBoxResult<TeraBoxResumeState>::Err(
            "ERR_TERABOX_RESUME_CORRUPT",
            std::string("Corrupt TeraBox resume sidecar: ") + ex.what());
    }

    if (!root.is_object()) {
        return TeraBoxResult<TeraBoxResumeState>::Err("ERR_TERABOX_RESUME_CORRUPT", "Resume sidecar is not a JSON object");
    }

    TeraBoxResumeState state;
    state.url = root["url"].as_string();
    state.fs_id = static_cast<uint64_t>(root["fs_id"].as_int64(0));
    state.file_name = root["file_name"].as_string();
    state.total_bytes = static_cast<uint64_t>(root["total_bytes"].as_int64(0));
    state.segment_size = static_cast<uint64_t>(root["segment_size"].as_int64(0));
    state.single_stream_offset = static_cast<uint64_t>(root["single_stream_offset"].as_int64(0));

    const auto& segs = root["completed_segments"].as_array();
    for (const auto& s : segs) {
        int64_t idx = s.as_int64(-1);
        if (idx >= 0) {
            state.completed_segments.insert(static_cast<uint32_t>(idx));
        }
    }

    return TeraBoxResult<TeraBoxResumeState>::Ok(std::move(state));
}

TeraBoxResult<void> TeraBoxResumeState::Save(const std::filesystem::path& part_path) const {
    std::filesystem::path sidecar = SidecarPath(part_path);
    std::error_code ec;
    if (sidecar.has_parent_path()) {
        std::filesystem::create_directories(sidecar.parent_path(), ec);
    }

    json::Object obj;
    obj["url"] = json::Value(url);
    obj["fs_id"] = json::Value(static_cast<int64_t>(fs_id));
    obj["file_name"] = json::Value(file_name);
    obj["total_bytes"] = json::Value(static_cast<int64_t>(total_bytes));
    obj["segment_size"] = json::Value(static_cast<int64_t>(segment_size));
    obj["single_stream_offset"] = json::Value(static_cast<int64_t>(single_stream_offset));

    json::Array segs;
    for (uint32_t idx : completed_segments) {
        segs.push_back(json::Value(static_cast<int64_t>(idx)));
    }
    obj["completed_segments"] = json::Value(std::move(segs));

    std::filesystem::path tmp = sidecar;
    tmp += ".tmp";
    {
        std::ofstream ofs(tmp, std::ios::binary | std::ios::trunc);
        if (!ofs.is_open()) {
            return TeraBoxResult<void>::Err("ERR_TERABOX_RESUME_IO", "Failed to write resume sidecar");
        }
        ofs << json::Value(std::move(obj)).dump();
        ofs.flush();
        if (!ofs.good()) {
            return TeraBoxResult<void>::Err("ERR_TERABOX_RESUME_IO", "Failed flushing resume sidecar");
        }
    }

    std::filesystem::rename(tmp, sidecar, ec);
    if (ec) {
        std::filesystem::remove(sidecar, ec);
        ec.clear();
        std::filesystem::rename(tmp, sidecar, ec);
        if (ec) {
            return TeraBoxResult<void>::Err("ERR_TERABOX_RESUME_IO", "Failed committing resume sidecar");
        }
    }
    return TeraBoxResult<void>::Ok();
}

void TeraBoxResumeState::Remove(const std::filesystem::path& part_path) {
    std::error_code ec;
    std::filesystem::remove(SidecarPath(part_path), ec);
    std::filesystem::path tmp = SidecarPath(part_path);
    tmp += ".tmp";
    std::filesystem::remove(tmp, ec);
}

} // namespace radium::terabox
