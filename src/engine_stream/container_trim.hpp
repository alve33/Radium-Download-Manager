// SPDX-License-Identifier: Apache-2.0
// HTTP-Range MP4/WebM Container Trimming Helper (GD3 features/ffmpeg_pack/container.py port)
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace radium::stream {

struct ContainerIndexSpan {
    uint64_t offset{0};
    uint64_t size{0};
    bool is_webm{false};
    std::vector<uint8_t> ftyp_box;
};

class ContainerTrimmer {
public:
    // Walks top-level MP4 boxes (ftyp, moov, sidx, mdat, including 64-bit largesize == 1)
    // to locate the moov (or sidx) index span for HTTP-Range seek trimming.
    static std::optional<ContainerIndexSpan> FindMp4MoovRange(
        const uint8_t* head,
        size_t head_len,
        uint64_t file_size);

    // Formats time trim suffix, e.g. "[01m30s-02m45s]".
    static std::string BuildTimeSuffix(double start_sec, double end_sec);

    // Builds FFmpeg arguments placing -ss / -to before -i for HTTP-Range fast seek trimming.
    static std::vector<std::string> BuildFfmpegTrimArgs(
        const std::string& input_url,
        const std::string& output_path,
        double start_sec,
        double end_sec);
};

} // namespace radium::stream
