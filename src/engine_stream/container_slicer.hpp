// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — ISOBMFF (fMP4) sidx Byte-Range Clip Slicer
// Ported from ghost-downloader-3/features/ffmpeg_pack/container.py
#pragma once

#include <algorithm>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace radium::engine_stream::slicer {

struct SidxEntry {
    uint64_t byte_offset{0};      // Absolute byte offset in file
    uint64_t byte_size{0};        // Subsegment size in bytes
    double start_time_sec{0.0};
    double duration_sec{0.0};
    bool starts_with_sap{true};
};

struct Fmp4Index {
    uint64_t init_end_byte{0};    // End offset of ftyp+moov (init segment)
    uint64_t sidx_start_byte{0};
    uint64_t sidx_end_byte{0};
    double total_duration_sec{0.0};
    std::vector<SidxEntry> entries;
};

struct ClipByteSlice {
    uint64_t seg_start_byte{0};
    uint64_t seg_end_byte_inclusive{0};
    double seg_start_time_sec{0.0};
    double seg_duration_sec{0.0};
    double relative_ss_sec{0.0};  // Offset to pass to ffmpeg -ss after prepending init bytes
    double trim_duration_sec{0.0};
};

inline uint32_t ReadBe32(std::span<const uint8_t> d, size_t off) {
    return (static_cast<uint32_t>(d[off]) << 24) |
           (static_cast<uint32_t>(d[off + 1]) << 16) |
           (static_cast<uint32_t>(d[off + 2]) << 8) |
           static_cast<uint32_t>(d[off + 3]);
}

inline uint64_t ReadBe64(std::span<const uint8_t> d, size_t off) {
    return (static_cast<uint64_t>(ReadBe32(d, off)) << 32) |
           static_cast<uint64_t>(ReadBe32(d, off + 4));
}

inline uint16_t ReadBe16(std::span<const uint8_t> d, size_t off) {
    return static_cast<uint16_t>((d[off] << 8) | d[off + 1]);
}

inline bool BoxTypeEq(std::span<const uint8_t> d, size_t off, const char type[4]) {
    return d[off] == static_cast<uint8_t>(type[0]) &&
           d[off + 1] == static_cast<uint8_t>(type[1]) &&
           d[off + 2] == static_cast<uint8_t>(type[2]) &&
           d[off + 3] == static_cast<uint8_t>(type[3]);
}

// Walks top-level ISOBMFF boxes in |header_bytes| (typically first 64 KB) and parses any sidx box.
inline std::optional<Fmp4Index> ParseFmp4SidxIndex(std::span<const uint8_t> header_bytes) {
    Fmp4Index idx;
    bool found_sidx = false;
    size_t pos = 0;
    while (pos + 8 <= header_bytes.size()) {
        uint64_t box_size = ReadBe32(header_bytes, pos);
        size_t hdr_len = 8;
        if (box_size == 1) {
            if (pos + 16 > header_bytes.size()) break;
            box_size = ReadBe64(header_bytes, pos + 8);
            hdr_len = 16;
        } else if (box_size == 0) {
            box_size = header_bytes.size() - pos;
        }
        if (box_size < hdr_len || pos + box_size > header_bytes.size()) break;

        if (BoxTypeEq(header_bytes, pos + 4, "ftyp") || BoxTypeEq(header_bytes, pos + 4, "moov")) {
            idx.init_end_byte = std::max<uint64_t>(idx.init_end_byte, pos + box_size);
        } else if (BoxTypeEq(header_bytes, pos + 4, "sidx")) {
            const size_t body = pos + hdr_len;
            const size_t box_end = static_cast<size_t>(pos + box_size);
            if (body + 24 > box_end) break;

            const uint8_t version = header_bytes[body];
            const uint32_t timescale = ReadBe32(header_bytes, body + 8);
            if (timescale == 0) break;

            size_t cur = body + 12;
            uint64_t earliest_pts = 0;
            uint64_t first_offset = 0;
            if (version == 0) {
                if (cur + 12 > box_end) break;
                earliest_pts = ReadBe32(header_bytes, cur);
                first_offset = ReadBe32(header_bytes, cur + 4);
                cur += 8;
            } else {
                if (cur + 20 > box_end) break;
                earliest_pts = ReadBe64(header_bytes, cur);
                first_offset = ReadBe64(header_bytes, cur + 8);
                cur += 16;
            }
            cur += 2; // reserved
            const uint16_t ref_count = ReadBe16(header_bytes, cur);
            cur += 2;

            idx.sidx_start_byte = pos;
            idx.sidx_end_byte = box_end;
            uint64_t running_off = static_cast<uint64_t>(box_end) + first_offset;
            double running_t = static_cast<double>(earliest_pts) / static_cast<double>(timescale);
            idx.entries.clear();
            idx.entries.reserve(ref_count);

            for (uint16_t i = 0; i < ref_count; ++i) {
                if (cur + 12 > box_end) break;
                const uint32_t ref_info = ReadBe32(header_bytes, cur);
                const uint32_t sub_dur = ReadBe32(header_bytes, cur + 4);
                const uint32_t sap_info = ReadBe32(header_bytes, cur + 8);
                cur += 12;

                const bool is_sidx_ref = (ref_info & 0x80000000U) != 0;
                const uint32_t ref_size = ref_info & 0x7FFFFFFFU;
                if (is_sidx_ref || ref_size == 0) continue;

                const double dur_sec = static_cast<double>(sub_dur) / static_cast<double>(timescale);
                SidxEntry e;
                e.byte_offset = running_off;
                e.byte_size = ref_size;
                e.start_time_sec = running_t;
                e.duration_sec = dur_sec;
                e.starts_with_sap = (sap_info & 0x80000000U) != 0;
                idx.entries.push_back(e);

                running_off += ref_size;
                running_t += dur_sec;
            }
            idx.total_duration_sec = running_t;
            found_sidx = !idx.entries.empty();
        }
        pos += static_cast<size_t>(box_size);
    }
    if (!found_sidx) return std::nullopt;
    return idx;
}

// Computes exact byte range covering [clip_start_sec, clip_end_sec] snapped to SAP subsegments.
inline std::optional<ClipByteSlice> ComputeClipByteSlice(
    const Fmp4Index& idx,
    double clip_start_sec,
    double clip_end_sec) {
    if (idx.entries.empty() || clip_end_sec <= clip_start_sec) return std::nullopt;
    size_t first = idx.entries.size();
    size_t last = 0;
    for (size_t i = 0; i < idx.entries.size(); ++i) {
        const auto& e = idx.entries[i];
        const double e_end = e.start_time_sec + e.duration_sec;
        if (e_end > clip_start_sec && e.start_time_sec < clip_end_sec) {
            if (first == idx.entries.size()) first = i;
            last = i;
        }
    }
    if (first == idx.entries.size()) return std::nullopt;

    // Back up to nearest SAP entry if needed
    while (first > 0 && !idx.entries[first].starts_with_sap) --first;

    const auto& s = idx.entries[first];
    const auto& t = idx.entries[last];
    ClipByteSlice out;
    out.seg_start_byte = s.byte_offset;
    out.seg_end_byte_inclusive = t.byte_offset + t.byte_size - 1;
    out.seg_start_time_sec = s.start_time_sec;
    out.seg_duration_sec = (t.start_time_sec + t.duration_sec) - s.start_time_sec;
    out.relative_ss_sec = std::max(0.0, clip_start_sec - s.start_time_sec);
    out.trim_duration_sec = clip_end_sec - clip_start_sec;
    return out;
}

} // namespace radium::engine_stream::slicer
