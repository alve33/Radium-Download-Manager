// SPDX-License-Identifier: Apache-2.0
#include "engine_stream/container_trim.hpp"
#include "engine_stream/container_slicer.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace radium::stream {

namespace {

uint32_t ReadBe32(const uint8_t* p) {
    return (static_cast<uint32_t>(p[0]) << 24) |
           (static_cast<uint32_t>(p[1]) << 16) |
           (static_cast<uint32_t>(p[2]) << 8) |
           static_cast<uint32_t>(p[3]);
}

uint64_t ReadBe64(const uint8_t* p) {
    return (static_cast<uint64_t>(ReadBe32(p)) << 32) |
           static_cast<uint64_t>(ReadBe32(p + 4));
}

bool BoxEquals(const uint8_t* p, const char* fourcc) {
    return std::memcmp(p, fourcc, 4) == 0;
}

} // namespace

std::optional<ContainerIndexSpan> ContainerTrimmer::FindMp4MoovRange(
    const uint8_t* head,
    size_t head_len,
    uint64_t file_size) {
    if (!head || head_len < 8) return std::nullopt;

    // WebM EBML header check (0x1A 0x45 0xDF 0xA3)
    if (head[0] == 0x1A && head[1] == 0x45 && head[2] == 0xDF && head[3] == 0xA3) {
        ContainerIndexSpan span;
        span.offset = 0;
        span.size = head_len;
        span.is_webm = true;
        return span;
    }

    const uint8_t* first_type = head + 4;
    const bool valid_top = BoxEquals(first_type, "ftyp") || BoxEquals(first_type, "styp") ||
                           BoxEquals(first_type, "moov") || BoxEquals(first_type, "moof") ||
                           BoxEquals(first_type, "mdat") || BoxEquals(first_type, "free") ||
                           BoxEquals(first_type, "skip") || BoxEquals(first_type, "wide") ||
                           BoxEquals(first_type, "pdin") || BoxEquals(first_type, "sidx") ||
                           BoxEquals(first_type, "uuid");
    if (!valid_top) return std::nullopt;

    const uint64_t total = (file_size > 0) ? file_size : static_cast<uint64_t>(head_len);
    std::vector<uint8_t> ftyp_bytes;
    std::optional<std::pair<uint64_t, uint64_t>> moov_span;
    std::optional<std::pair<uint64_t, uint64_t>> sidx_span;

    size_t pos = 0;
    while (pos + 8 <= head_len) {
        uint64_t box_size = ReadBe32(head + pos);
        const uint8_t* box_type = head + pos + 4;
        size_t hdr_len = 8;
        if (box_size == 1) {
            if (pos + 16 > head_len) break;
            box_size = ReadBe64(head + pos + 8);
            hdr_len = 16;
        } else if (box_size == 0) {
            box_size = (total > pos) ? (total - pos) : 0;
        }
        if (box_size < hdr_len) break;

        if (BoxEquals(box_type, "ftyp") && pos + box_size <= head_len) {
            ftyp_bytes.assign(head + pos, head + pos + static_cast<size_t>(box_size));
        } else if (BoxEquals(box_type, "moov")) {
            moov_span = {static_cast<uint64_t>(pos), box_size};
        } else if (BoxEquals(box_type, "sidx")) {
            sidx_span = {static_cast<uint64_t>(pos), box_size};
        }

        if (box_size > head_len - pos) break;
        pos += static_cast<size_t>(box_size);
    }

    auto chosen = moov_span.has_value() ? moov_span : sidx_span;
    if (!chosen.has_value()) {
        if (auto fmp4 = engine_stream::slicer::ParseFmp4SidxIndex(std::span<const uint8_t>(head, head_len));
            fmp4.has_value() && fmp4->sidx_end_byte > fmp4->sidx_start_byte) {
            ContainerIndexSpan out;
            out.offset = fmp4->sidx_start_byte;
            out.size = fmp4->sidx_end_byte - fmp4->sidx_start_byte;
            out.is_webm = false;
            out.ftyp_box = std::move(ftyp_bytes);
            return out;
        }
        return std::nullopt;
    }

    ContainerIndexSpan out;
    out.offset = chosen->first;
    out.size = chosen->second;
    out.is_webm = false;
    out.ftyp_box = std::move(ftyp_bytes);
    return out;
}

std::string ContainerTrimmer::BuildTimeSuffix(double start_sec, double end_sec) {
    int s0 = std::max(0, static_cast<int>(start_sec));
    int s1 = std::max(0, static_cast<int>(end_sec));
    if (s0 == 0 && s1 == 0) return {};
    char buf[64]{};
    std::snprintf(buf, sizeof(buf), "[%02dm%02ds-%02dm%02ds]",
                  s0 / 60, s0 % 60, s1 / 60, s1 % 60);
    return std::string(buf);
}

std::vector<std::string> ContainerTrimmer::BuildFfmpegTrimArgs(
    const std::string& input_url,
    const std::string& output_path,
    double start_sec,
    double end_sec) {
    std::vector<std::string> args = {"-y"};
    if (start_sec > 0.0) {
        args.push_back("-ss");
        args.push_back(std::to_string(start_sec));
    }
    if (end_sec > start_sec) {
        args.push_back("-to");
        args.push_back(std::to_string(end_sec));
    }
    args.push_back("-i");
    args.push_back(input_url);
    args.push_back("-c");
    args.push_back("copy");
    args.push_back(output_path);
    return args;
}

} // namespace radium::stream
