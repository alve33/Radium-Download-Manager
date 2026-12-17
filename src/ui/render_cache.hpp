// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <algorithm>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include "ui/design_system.hpp"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace radium::ui {

#ifdef _WIN32

class GdiPrimitiveCache {
public:
    static GdiPrimitiveCache& Instance() {
        thread_local GdiPrimitiveCache inst;
        return inst;
    }

    ~GdiPrimitiveCache() {
        for (auto& [_, br] : m_brushes) {
            if (br) DeleteObject(br);
        }
        for (auto& [_, pn] : m_pens) {
            if (pn) DeleteObject(pn);
        }
        if (m_glass_dc) {
            if (m_glass_old_bmp) SelectObject(m_glass_dc, m_glass_old_bmp);
            DeleteDC(m_glass_dc);
        }
        if (m_glass_bmp) DeleteObject(m_glass_bmp);
    }

    HBRUSH GetSolidBrush(COLORREF color) {
        auto it = m_brushes.find(color);
        if (it != m_brushes.end()) {
            return it->second;
        }
        if (m_brushes.size() >= 128) {
            for (auto& [_, b] : m_brushes) {
                if (b) DeleteObject(b);
            }
            m_brushes.clear();
        }
        HBRUSH br = CreateSolidBrush(color);
        m_brushes.emplace(color, br);
        return br;
    }

    HPEN GetPen(int border_w, COLORREF color) {
        const uint64_t key = (border_w <= 0)
            ? 0xFFFFFFFF00000000ULL
            : (static_cast<uint64_t>(static_cast<uint32_t>(border_w)) << 32) | static_cast<uint64_t>(color);
        auto it = m_pens.find(key);
        if (it != m_pens.end()) {
            return it->second;
        }
        if (m_pens.size() >= 128) {
            for (auto& [_, p] : m_pens) {
                if (p) DeleteObject(p);
            }
            m_pens.clear();
        }
        HPEN pen = (border_w > 0) ? CreatePen(PS_SOLID, border_w, color) : CreatePen(PS_NULL, 0, 0);
        m_pens.emplace(key, pen);
        return pen;
    }

    bool EnsureGlassPixelSurface(HDC ref_dc, HDC& out_dc, uint32_t*& out_bits) {
        if (!m_glass_dc) {
            m_glass_dc = CreateCompatibleDC(ref_dc);
            if (!m_glass_dc) return false;
            BITMAPINFO bmi{};
            bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            bmi.bmiHeader.biWidth = 1;
            bmi.bmiHeader.biHeight = 1;
            bmi.bmiHeader.biPlanes = 1;
            bmi.bmiHeader.biBitCount = 32;
            bmi.bmiHeader.biCompression = BI_RGB;
            void* bits = nullptr;
            m_glass_bmp = CreateDIBSection(m_glass_dc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
            if (!m_glass_bmp || !bits) {
                DeleteDC(m_glass_dc);
                m_glass_dc = nullptr;
                return false;
            }
            m_glass_bits = reinterpret_cast<uint32_t*>(bits);
            m_glass_old_bmp = SelectObject(m_glass_dc, m_glass_bmp);
        }
        out_dc = m_glass_dc;
        out_bits = m_glass_bits;
        return m_glass_dc != nullptr && m_glass_bits != nullptr;
    }

    std::wstring TruncateMiddleCached(HDC hdc, const std::wstring& filename, int max_w, int font_px) {
        if (filename.empty() || max_w <= 0) return filename;

        uint64_t key = 14695981039346656037ULL;
        auto mix = [&](uint64_t v) {
            key ^= v;
            key *= 1099511628211ULL;
        };
        mix(static_cast<uint64_t>(font_px));
        mix(static_cast<uint64_t>(max_w));
        for (wchar_t ch : filename) {
            mix(static_cast<uint64_t>(ch));
        }

        auto cit = m_trunc_cache.find(key);
        if (cit != m_trunc_cache.end() && cit->second.source == filename &&
            cit->second.max_w == max_w && cit->second.font_px == font_px) {
            return cit->second.truncated;
        }

        SIZE sz{};
        if (GetTextExtentPoint32W(hdc, filename.c_str(), static_cast<int>(filename.length()), &sz) && sz.cx <= max_w) {
            StoreTruncCache(key, filename, max_w, font_px, filename);
            return filename;
        }

        auto dot = filename.rfind(L'.');
        std::wstring ext;
        std::wstring stem = filename;
        if (dot != std::wstring::npos && dot > 0 && filename.length() - dot <= 12) {
            ext = filename.substr(dot);
            stem = filename.substr(0, dot);
        }
        const std::wstring ellipsis = L"...";
        int left_len = static_cast<int>(stem.length());
        int keep_tail = (std::min)(4, left_len / 3);
        std::wstring tail = (keep_tail > 0 && stem.length() >= static_cast<size_t>(keep_tail))
            ? stem.substr(stem.length() - keep_tail) + ext : ext;

        int max_head = left_len - keep_tail;
        if (max_head > 2) {
            int lo = 3;
            int hi = max_head;
            int best = 0;
            while (lo <= hi) {
                int mid = lo + (hi - lo) / 2;
                std::wstring candidate = stem.substr(0, static_cast<size_t>(mid)) + ellipsis + tail;
                GetTextExtentPoint32W(hdc, candidate.c_str(), static_cast<int>(candidate.length()), &sz);
                if (sz.cx <= max_w) {
                    best = mid;
                    lo = mid + 1;
                } else {
                    hi = mid - 1;
                }
            }
            if (best >= 3) {
                std::wstring result = stem.substr(0, static_cast<size_t>(best)) + ellipsis + tail;
                StoreTruncCache(key, filename, max_w, font_px, result);
                return result;
            }
        }

        int lo = 1;
        int hi = (std::min)(max_head, 2);
        std::wstring fallback = ellipsis + ext;
        for (int h = hi; h >= lo; --h) {
            std::wstring candidate = stem.substr(0, static_cast<size_t>(h)) + fallback;
            GetTextExtentPoint32W(hdc, candidate.c_str(), static_cast<int>(candidate.length()), &sz);
            if (sz.cx <= max_w) {
                StoreTruncCache(key, filename, max_w, font_px, candidate);
                return candidate;
            }
        }
        StoreTruncCache(key, filename, max_w, font_px, fallback);
        return fallback;
    }

private:
    struct TruncEntry {
        std::wstring source;
        int max_w{0};
        int font_px{0};
        std::wstring truncated;
    };

    void StoreTruncCache(uint64_t key, const std::wstring& src, int max_w, int font_px, const std::wstring& trunc) {
        if (m_trunc_cache.size() >= 2048) {
            m_trunc_cache.clear();
        }
        m_trunc_cache[key] = TruncEntry{src, max_w, font_px, trunc};
    }

    std::unordered_map<COLORREF, HBRUSH> m_brushes;
    std::unordered_map<uint64_t, HPEN> m_pens;
    HDC m_glass_dc{nullptr};
    HBITMAP m_glass_bmp{nullptr};
    HGDIOBJ m_glass_old_bmp{nullptr};
    uint32_t* m_glass_bits{nullptr};
    std::unordered_map<uint64_t, TruncEntry> m_trunc_cache;
};

struct WindowPaintResources {
    HDC back_dc{nullptr};
    HBITMAP back_bmp{nullptr};
    HGDIOBJ back_old_bmp{nullptr};
    int back_w{0};
    int back_h{0};

    UINT font_dpi{0};
    int font_title_px{0};
    int font_body_px{0};
    int font_bold_px{0};
    int font_caption_px{0};
    HFONT hFontTitle{nullptr};
    HFONT hFontBody{nullptr};
    HFONT hFontBold{nullptr};
    HFONT hFontSmall{nullptr};
    HFONT hFontSmallBold{nullptr};

    ~WindowPaintResources() {
        DestroyBackbuffer();
        DestroyFonts();
    }

    HDC EnsureBackbuffer(HDC hdc_screen, int w, int h) {
        int tw = (std::max)(1, w);
        int th = (std::max)(1, h);
        if (!back_dc) {
            back_dc = CreateCompatibleDC(hdc_screen);
            if (!back_dc) return nullptr;
        }
        if (!back_bmp || back_w != tw || back_h != th) {
            if (back_bmp) {
                if (back_old_bmp) SelectObject(back_dc, back_old_bmp);
                DeleteObject(back_bmp);
                back_bmp = nullptr;
                back_old_bmp = nullptr;
            }
            back_bmp = CreateCompatibleBitmap(hdc_screen, tw, th);
            if (!back_bmp) return nullptr;
            back_old_bmp = SelectObject(back_dc, back_bmp);
            back_w = tw;
            back_h = th;
        }
        return back_dc;
    }

    void EnsureFonts(const LayoutMetrics& m) {
        if (hFontTitle &&
            font_dpi == m.dpi &&
            font_title_px == m.font_title_px &&
            font_body_px == m.font_body_px &&
            font_bold_px == m.font_body_strong_px &&
            font_caption_px == m.font_caption_px) {
            return;
        }
        DestroyFonts();
        auto mk = [](int px, int weight) -> HFONT {
            return CreateFontW(
                -px, 0, 0, 0, weight, FALSE, FALSE, FALSE,
                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
        };
        hFontTitle = mk(m.font_title_px, FW_SEMIBOLD);
        hFontBody = mk(m.font_body_px, FW_NORMAL);
        hFontBold = mk(m.font_body_strong_px, FW_SEMIBOLD);
        hFontSmall = mk(m.font_caption_px, FW_NORMAL);
        hFontSmallBold = mk(m.font_caption_px, FW_SEMIBOLD);
        font_dpi = m.dpi;
        font_title_px = m.font_title_px;
        font_body_px = m.font_body_px;
        font_bold_px = m.font_body_strong_px;
        font_caption_px = m.font_caption_px;
    }

private:
    void DestroyBackbuffer() {
        if (back_dc) {
            if (back_old_bmp) {
                SelectObject(back_dc, back_old_bmp);
                back_old_bmp = nullptr;
            }
            DeleteDC(back_dc);
            back_dc = nullptr;
        }
        if (back_bmp) {
            DeleteObject(back_bmp);
            back_bmp = nullptr;
        }
        back_w = 0;
        back_h = 0;
    }

    void DestroyFonts() {
        auto del = [](HFONT& f) {
            if (f) {
                DeleteObject(f);
                f = nullptr;
            }
        };
        del(hFontTitle);
        del(hFontBody);
        del(hFontBold);
        del(hFontSmall);
        del(hFontSmallBold);
    }
};

#endif

} // namespace radium::ui
