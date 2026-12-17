// SPDX-License-Identifier: Apache-2.0
#ifdef _WIN32
#include "ui/win32_main_window.hpp"
#include "ui/design/win32_theme_helpers.hpp"
#include "ui/localization.hpp"
#include "ui/render_cache.hpp"
#include "ui/startup_log_dialog.hpp"
#include "ui/extension_setup_dialog.hpp"
#include "security/admin_check.hpp"
#include "common/startup_diagnostic.hpp"
#include "brisk_engine/http_client.hpp"
#include "common/central_config.hpp"
#include "common/crypto_utils.hpp"
#include "common/json_mini.hpp"
#include "common/logger.hpp"
#include "common/path_sanitizer.hpp"
#include "common/semver.hpp"
#include "common/version.hpp"
#include "core/extension_installer.hpp"
#include "core/update_manager.hpp"
#include "platform/windows_integrations.hpp"
#include "storage/import_export.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <deque>
#include <fstream>
#include <iomanip>
#include <regex>
#include <sstream>
#include <thread>

#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <commdlg.h>
#include <dwmapi.h>
#include <objidl.h>
#include <gdiplus.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <winreg.h>
#include <uiautomation.h>

#include "ui/rendering/icon_renderer.hpp"

namespace radium::ui {

void DrawRoundedBoxGdi(HDC hdc, const RECT& rc, int radius, ColorRgba bg, ColorRgba border, int border_w) {
    auto& cache = GdiPrimitiveCache::Instance();
    HPEN hPen = cache.GetPen(border_w, border.ToWin32ColorRef());
    HBRUSH hBrush = cache.GetSolidBrush(bg.ToWin32ColorRef());
    HGDIOBJ oldPen = SelectObject(hdc, hPen);
    HGDIOBJ oldBrush = SelectObject(hdc, hBrush);

    RoundRect(hdc, rc.left, rc.top, rc.right, rc.bottom, radius, radius);

    SelectObject(hdc, oldBrush);
    SelectObject(hdc, oldPen);
}

void DrawCheckboxGdi(HDC hdc, const RECT& rc, bool checked, const ThemePalette& pal) {
    const bool is_light = (pal.mode == ThemeMode::kLight);
    ColorRgba actual_bg = checked ? pal.accent_primary : (is_light ? ColorRgba{0xFF, 0xFF, 0xFF, 255} : pal.surface_elevated);
    ColorRgba actual_border = checked ? pal.accent_primary : (is_light ? ColorRgba{0x94, 0xA3, 0xB8, 255} : ColorRgba{0x52, 0x52, 0x5E, 255});

    Gdiplus::Graphics g(hdc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    float x = static_cast<float>(rc.left);
    float y = static_cast<float>(rc.top);
    float w = static_cast<float>(std::max<LONG>(4, rc.right - rc.left));
    float h = static_cast<float>(std::max<LONG>(4, rc.bottom - rc.top));
    float r = std::min(4.0f, std::min(w, h) * 0.3f);
    float d = r * 2.0f;

    Gdiplus::GraphicsPath path;
    path.AddArc(x, y, d, d, 180.0f, 90.0f);
    path.AddArc(x + w - d, y, d, d, 270.0f, 90.0f);
    path.AddArc(x + w - d, y + h - d, d, d, 0.0f, 90.0f);
    path.AddArc(x, y + h - d, d, d, 90.0f, 90.0f);
    path.CloseFigure();

    Gdiplus::SolidBrush fill_b(Gdiplus::Color(255, actual_bg.r, actual_bg.g, actual_bg.b));
    g.FillPath(&fill_b, &path);

    if (!checked) {
        Gdiplus::Pen brd_pen(Gdiplus::Color(255, actual_border.r, actual_border.g, actual_border.b), 1.2f);
        g.DrawPath(&brd_pen, &path);
    } else {
        Gdiplus::Pen chk_pen(Gdiplus::Color(255, 255, 255, 255), 1.8f);
        chk_pen.SetStartCap(Gdiplus::LineCapRound);
        chk_pen.SetEndCap(Gdiplus::LineCapRound);
        chk_pen.SetLineJoin(Gdiplus::LineJoinRound);
        Gdiplus::PointF pts[3] = {
            {x + w * 0.23f, y + h * 0.52f},
            {x + w * 0.43f, y + h * 0.72f},
            {x + w * 0.78f, y + h * 0.29f}
        };
        g.DrawLines(&chk_pen, pts, 3);
    }
}

void DrawCheckboxGdi(HDC hdc, const RECT& rc, bool checked, ColorRgba bg, ColorRgba border, ColorRgba check_col) {
    ColorRgba actual_bg = checked ? border : bg;
    ColorRgba actual_border = border;
    DrawRoundedBoxGdi(hdc, rc, 4, actual_bg, actual_border, 1);
    if (checked) {
        Gdiplus::Graphics g(hdc);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        float x = static_cast<float>(rc.left);
        float y = static_cast<float>(rc.top);
        float w = static_cast<float>(std::max<LONG>(4, rc.right - rc.left));
        float h = static_cast<float>(std::max<LONG>(4, rc.bottom - rc.top));
        Gdiplus::Pen chk_pen(Gdiplus::Color(255, check_col.r, check_col.g, check_col.b), 1.8f);
        chk_pen.SetStartCap(Gdiplus::LineCapRound);
        chk_pen.SetEndCap(Gdiplus::LineCapRound);
        chk_pen.SetLineJoin(Gdiplus::LineJoinRound);
        Gdiplus::PointF pts[3] = {
            {x + w * 0.23f, y + h * 0.52f},
            {x + w * 0.43f, y + h * 0.72f},
            {x + w * 0.78f, y + h * 0.29f}
        };
        g.DrawLines(&chk_pen, pts, 3);
    }
}

void DrawDocFileIconGdi(HDC hdc, int x, int y, int w, int h, ColorRgba col) {
    Gdiplus::Graphics g(hdc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    Gdiplus::Pen pen(Gdiplus::Color(col.a, col.r, col.g, col.b), 1.6f);
    pen.SetStartCap(Gdiplus::LineCapRound);
    pen.SetEndCap(Gdiplus::LineCapRound);
    pen.SetLineJoin(Gdiplus::LineJoinRound);

    float fx = static_cast<float>(x);
    float fy = static_cast<float>(y);
    float fw = static_cast<float>(w);
    float fh = static_cast<float>(h);
    float fold = fw * 0.35f;

    Gdiplus::PointF pts[5] = {
        {fx, fy},
        {fx + fw - fold, fy},
        {fx + fw, fy + fold},
        {fx + fw, fy + fh},
        {fx, fy + fh}
    };
    g.DrawPolygon(&pen, pts, 5);
    g.DrawLine(&pen, fx + fw - fold, fy, fx + fw - fold, fy + fold);
    g.DrawLine(&pen, fx + fw - fold, fy + fold, fx + fw, fy + fold);
}

void DrawVideoFileIconGdi(HDC hdc, int x, int y, int w, int h, ColorRgba accent) {
    // Premium Lucide video icon: rounded camera body + angled lens
    Gdiplus::Graphics g(hdc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    Gdiplus::Pen pen(Gdiplus::Color(accent.a, accent.r, accent.g, accent.b), 1.6f);
    pen.SetStartCap(Gdiplus::LineCapRound);
    pen.SetEndCap(Gdiplus::LineCapRound);
    pen.SetLineJoin(Gdiplus::LineJoinRound);

    float fx = static_cast<float>(x);
    float fy = static_cast<float>(y);
    float fw = static_cast<float>(w);
    float fh = static_cast<float>(h);

    // Box body: 68% width
    float body_w = fw * 0.68f;
    float body_h = fh * 0.72f;
    float body_y = fy + (fh - body_h) * 0.5f;
    g.DrawRectangle(&pen, fx, body_y, body_w, body_h);

    // Lens trapezoid
    Gdiplus::PointF lens[3] = {
        {fx + body_w, fy + fh * 0.38f},
        {fx + fw, fy + fh * 0.22f},
        {fx + fw, fy + fh * 0.78f}
    };
    g.DrawLines(&pen, lens, 3);
    g.DrawLine(&pen, fx + fw, fy + fh * 0.78f, fx + body_w, fy + fh * 0.62f);
}

void DrawAudioFileIconGdi(HDC hdc, int x, int y, int w, int h, ColorRgba accent) {
    // Premium Lucide music icon: eighth notes connected with beam
    Gdiplus::Graphics g(hdc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    Gdiplus::Pen pen(Gdiplus::Color(accent.a, accent.r, accent.g, accent.b), 1.6f);
    pen.SetStartCap(Gdiplus::LineCapRound);
    pen.SetEndCap(Gdiplus::LineCapRound);
    pen.SetLineJoin(Gdiplus::LineJoinRound);

    float fx = static_cast<float>(x);
    float fy = static_cast<float>(y);
    float fw = static_cast<float>(w);
    float fh = static_cast<float>(h);

    // Stems & Beam
    g.DrawLine(&pen, fx + fw * 0.35f, fy + fh * 0.25f, fx + fw * 0.85f, fy + fh * 0.12f);
    g.DrawLine(&pen, fx + fw * 0.35f, fy + fh * 0.25f, fx + fw * 0.35f, fy + fh * 0.75f);
    g.DrawLine(&pen, fx + fw * 0.85f, fy + fh * 0.12f, fx + fw * 0.85f, fy + fh * 0.65f);

    // Note heads
    Gdiplus::SolidBrush br(Gdiplus::Color(accent.a, accent.r, accent.g, accent.b));
    g.FillEllipse(&br, fx + fw * 0.15f, fy + fh * 0.65f, fw * 0.26f, fh * 0.22f);
    g.FillEllipse(&br, fx + fw * 0.65f, fy + fh * 0.55f, fw * 0.26f, fh * 0.22f);
}

void DrawArchiveFileIconGdi(HDC hdc, int x, int y, int w, int h, ColorRgba accent) {
    // Premium Lucide archive box icon
    Gdiplus::Graphics g(hdc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    Gdiplus::Pen pen(Gdiplus::Color(accent.a, accent.r, accent.g, accent.b), 1.6f);
    pen.SetStartCap(Gdiplus::LineCapRound);
    pen.SetEndCap(Gdiplus::LineCapRound);
    pen.SetLineJoin(Gdiplus::LineJoinRound);

    float fx = static_cast<float>(x);
    float fy = static_cast<float>(y);
    float fw = static_cast<float>(w);
    float fh = static_cast<float>(h);

    // Top lid box
    g.DrawRectangle(&pen, fx + 1.0f, fy + 2.0f, fw - 2.0f, fh * 0.28f);
    // Body
    Gdiplus::PointF body[4] = {
        {fx + 2.5f, fy + 2.0f + fh * 0.28f},
        {fx + 2.5f, fy + fh - 1.0f},
        {fx + fw - 2.5f, fy + fh - 1.0f},
        {fx + fw - 2.5f, fy + 2.0f + fh * 0.28f}
    };
    g.DrawLines(&pen, body, 4);
    // Handle slot
    g.DrawLine(&pen, fx + fw * 0.38f, fy + fh * 0.58f, fx + fw * 0.62f, fy + fh * 0.58f);
}

void DrawPdfFileIconGdi(HDC hdc, int x, int y, int w, int h, ColorRgba accent) {
    DrawDocFileIconGdi(hdc, x, y, w, h, accent);
    Gdiplus::Graphics g(hdc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    float cx = static_cast<float>(x + w / 2);
    float cy = static_cast<float>(y + h / 2 + 1);
    Gdiplus::Pen pen(Gdiplus::Color(accent.a, accent.r, accent.g, accent.b), 1.3f);
    pen.SetStartCap(Gdiplus::LineCapRound);
    pen.SetEndCap(Gdiplus::LineCapRound);
    // Subtle PDF indicator mark
    g.DrawLine(&pen, cx - 4.0f, cy - 2.0f, cx + 4.0f, cy - 2.0f);
    g.DrawLine(&pen, cx - 4.0f, cy + 2.0f, cx + 1.0f, cy + 2.0f);
}

void DrawImageFileIconGdi(HDC hdc, int x, int y, int w, int h, ColorRgba accent) {
    DrawDocFileIconGdi(hdc, x, y, w, h, accent);
    Gdiplus::Graphics g(hdc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    float cx = static_cast<float>(x + w / 2);
    float cy = static_cast<float>(y + h / 2 + 1);
    Gdiplus::Pen pen(Gdiplus::Color(accent.a, accent.r, accent.g, accent.b), 1.2f);
    g.DrawEllipse(&pen, cx + 1.0f, cy - 4.0f, 3.5f, 3.5f);
    Gdiplus::PointF m1[3] = {{cx - 5.5f, cy + 5.0f}, {cx - 2.0f, cy - 0.5f}, {cx + 2.0f, cy + 5.0f}};
    g.DrawLines(&pen, m1, 3);
    Gdiplus::PointF m2[3] = {{cx - 0.5f, cy + 5.0f}, {cx + 2.5f, cy + 1.5f}, {cx + 5.5f, cy + 5.0f}};
    g.DrawLines(&pen, m2, 3);
}

void DrawExecutableFileIconGdi(HDC hdc, int x, int y, int w, int h, ColorRgba accent) {
    DrawDocFileIconGdi(hdc, x, y, w, h, accent);
    Gdiplus::Graphics g(hdc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    float cx = static_cast<float>(x + w / 2);
    float cy = static_cast<float>(y + h / 2 + 1);
    Gdiplus::Pen pen(Gdiplus::Color(accent.a, accent.r, accent.g, accent.b), 1.2f);
    g.DrawRectangle(&pen, cx - 5.0f, cy - 4.0f, 10.0f, 8.0f);
    g.DrawLine(&pen, cx - 5.0f, cy - 1.5f, cx + 5.0f, cy - 1.5f);
}

void DrawDocumentFileIconGdi(HDC hdc, int x, int y, int w, int h, ColorRgba accent) {
    DrawDocFileIconGdi(hdc, x, y, w, h, accent);
    Gdiplus::Graphics g(hdc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    float cx = static_cast<float>(x + w / 2);
    float cy = static_cast<float>(y + h / 2 + 1);
    Gdiplus::Pen pen(Gdiplus::Color(accent.a, accent.r, accent.g, accent.b), 1.3f);
    pen.SetStartCap(Gdiplus::LineCapRound);
    pen.SetEndCap(Gdiplus::LineCapRound);
    g.DrawLine(&pen, cx - 4.0f, cy - 3.0f, cx + 4.0f, cy - 3.0f);
    g.DrawLine(&pen, cx - 4.0f, cy, cx + 4.0f, cy);
    g.DrawLine(&pen, cx - 4.0f, cy + 3.0f, cx + 2.0f, cy + 3.0f);
}

void DrawGenericFileIconGdi(HDC hdc, int x, int y, int w, int h, ColorRgba accent) {
    DrawDocFileIconGdi(hdc, x, y, w, h, accent);
}

void DrawFileTypeIconGdi(HDC hdc, int x, int y, int w, int h, const FormattedTaskRow& r, const ThemePalette& pal) {
    std::string name = ToLower(r.full_filename_tooltip.empty() ? r.display_filename : r.full_filename_tooltip);
    auto ext_pos = name.rfind('.');
    std::string ext = (ext_pos != std::string::npos) ? name.substr(ext_pos) : "";

    ColorRgba glyphCol = (pal.mode == ThemeMode::kLight) ? ColorRgba{0x33, 0x41, 0x55, 255} : ColorRgba{0xD4, 0xD4, 0xD8, 255};

    // Draw vector glyph directly without background box, scaled ~1.2x larger
    int pad = static_cast<int>(static_cast<float>(w) * 0.12f);
    int gx = x + pad;
    int gy = y + pad;
    int gw = w - pad * 2;
    int gh = h - pad * 2;

    if (r.category == "PDF" || ext == ".pdf") {
        DrawPdfFileIconGdi(hdc, gx, gy, gw, gh, glyphCol);
    } else if (r.category == "Audio" || ext == ".mp3" || ext == ".m4a" || ext == ".aac" ||
               ext == ".flac" || ext == ".wav" || ext == ".ogg" || ext == ".opus") {
        DrawAudioFileIconGdi(hdc, gx, gy, gw, gh, glyphCol);
    } else if (r.category == "Compressed" || ext == ".zip" || ext == ".rar" || ext == ".7z" ||
               ext == ".tar" || ext == ".gz" || ext == ".bz2" || ext == ".xz" || ext == ".iso") {
        DrawArchiveFileIconGdi(hdc, gx, gy, gw, gh, glyphCol);
    } else if (r.category == "Image" || ext == ".png" || ext == ".jpg" || ext == ".jpeg" ||
               ext == ".gif" || ext == ".webp" || ext == ".svg" || ext == ".bmp" || ext == ".ico") {
        DrawImageFileIconGdi(hdc, gx, gy, gw, gh, glyphCol);
    } else if (r.category == "Programs" || ext == ".exe" || ext == ".msi" || ext == ".dll" ||
               ext == ".bat" || ext == ".cmd" || ext == ".ps1") {
        DrawExecutableFileIconGdi(hdc, gx, gy, gw, gh, glyphCol);
    } else if (r.is_stream || r.category == "Video" || ext == ".mp4" || ext == ".mkv" || ext == ".webm" ||
               ext == ".avi" || ext == ".mov" || ext == ".flv" || ext == ".ts" || ext == ".m4v" || ext == ".m3u8" || ext == ".mpd") {
        DrawVideoFileIconGdi(hdc, gx, gy, gw, gh, glyphCol);
    } else {
        DrawDocumentFileIconGdi(hdc, gx, gy, gw, gh, glyphCol);
    }
}

void DrawPauseGlyphGdi(HDC hdc, const RECT& rc, ColorRgba col) {
    Gdiplus::Graphics g(hdc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    float cx = (rc.left + rc.right) * 0.5f;
    float cy = (rc.top + rc.bottom) * 0.5f;
    Gdiplus::Pen pen(Gdiplus::Color(col.a, col.r, col.g, col.b), 2.2f);
    pen.SetStartCap(Gdiplus::LineCapRound);
    pen.SetEndCap(Gdiplus::LineCapRound);
    g.DrawLine(&pen, cx - 3.0f, cy - 5.0f, cx - 3.0f, cy + 5.0f);
    g.DrawLine(&pen, cx + 3.0f, cy - 5.0f, cx + 3.0f, cy + 5.0f);
}

void DrawPlayGlyphGdi(HDC hdc, const RECT& rc, ColorRgba col) {
    Gdiplus::Graphics g(hdc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    float cx = (rc.left + rc.right) * 0.5f;
    float cy = (rc.top + rc.bottom) * 0.5f;
    float sz = 4.5f;
    Gdiplus::PointF pts[3] = {
        {cx - sz + 1.0f, cy - sz},
        {cx + sz + 0.5f, cy},
        {cx - sz + 1.0f, cy + sz}
    };
    Gdiplus::SolidBrush br(Gdiplus::Color(col.a, col.r, col.g, col.b));
    g.FillPolygon(&br, pts, 3);
}

void DrawTrashGlyphGdi(HDC hdc, const RECT& rc, ColorRgba col) {
    Gdiplus::Graphics g(hdc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    Gdiplus::Pen p(Gdiplus::Color(col.a, col.r, col.g, col.b), 1.5f);
    p.SetStartCap(Gdiplus::LineCapRound);
    p.SetEndCap(Gdiplus::LineCapRound);

    float t_cx = (rc.left + rc.right) * 0.5f;
    float t_cy = (rc.top + rc.bottom) * 0.5f;
    g.DrawLine(&p, t_cx - 6.0f, t_cy - 4.0f, t_cx + 6.0f, t_cy - 4.0f);
    g.DrawLine(&p, t_cx - 2.5f, t_cy - 6.0f, t_cx + 2.5f, t_cy - 6.0f);
    Gdiplus::PointF body[4] = {
        {t_cx - 4.5f, t_cy - 4.0f},
        {t_cx - 3.5f, t_cy + 5.5f},
        {t_cx + 3.5f, t_cy + 5.5f},
        {t_cx + 4.5f, t_cy - 4.0f}
    };
    g.DrawLines(&p, body, 4);
    g.DrawLine(&p, t_cx - 1.5f, t_cy - 1.5f, t_cx - 1.5f, t_cy + 3.5f);
    g.DrawLine(&p, t_cx + 1.5f, t_cy - 1.5f, t_cx + 1.5f, t_cy + 3.5f);
}

void DrawFolderGlyphGdi(HDC hdc, const RECT& rc, ColorRgba col) {
    Gdiplus::Graphics g(hdc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    Gdiplus::Pen p(Gdiplus::Color(col.a, col.r, col.g, col.b), 1.5f);
    p.SetStartCap(Gdiplus::LineCapRound);
    p.SetEndCap(Gdiplus::LineCapRound);
    p.SetLineJoin(Gdiplus::LineJoinRound);

    float cx = (rc.left + rc.right) * 0.5f;
    float cy = (rc.top + rc.bottom) * 0.5f;
    Gdiplus::PointF pts[7] = {
        {cx - 6.5f, cy - 4.5f},
        {cx - 1.5f, cy - 4.5f},
        {cx,        cy - 2.5f},
        {cx + 6.5f, cy - 2.5f},
        {cx + 6.5f, cy + 5.0f},
        {cx - 6.5f, cy + 5.0f},
        {cx - 6.5f, cy - 4.5f}
    };
    g.DrawLines(&p, pts, 7);
}

void DrawCloseGlyphGdi(HDC hdc, const RECT& rc, ColorRgba col) {
    Gdiplus::Graphics g(hdc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    Gdiplus::Pen p(Gdiplus::Color(col.a, col.r, col.g, col.b), 1.6f);
    p.SetStartCap(Gdiplus::LineCapRound);
    p.SetEndCap(Gdiplus::LineCapRound);

    float cx = (rc.left + rc.right) * 0.5f;
    float cy = (rc.top + rc.bottom) * 0.5f;
    g.DrawLine(&p, cx - 4.5f, cy - 4.5f, cx + 4.5f, cy + 4.5f);
    g.DrawLine(&p, cx + 4.5f, cy - 4.5f, cx - 4.5f, cy + 4.5f);
}

std::wstring MiddleTruncateFilename(HDC hdc, const std::wstring& filename, int max_w) {
    if (filename.empty() || max_w <= 0) return filename;
    TEXTMETRICW tm{};
    int font_px = GetTextMetricsW(hdc, &tm) ? tm.tmHeight : 14;
    return GdiPrimitiveCache::Instance().TruncateMiddleCached(hdc, filename, max_w, font_px);
}

void DrawSearchGlassGdi(HDC hdc, int x, int y, int size, ColorRgba col) {
    Gdiplus::Graphics g(hdc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    Gdiplus::Pen pen(Gdiplus::Color(col.a, col.r, col.g, col.b), 1.8f);
    float radius = static_cast<float>(size - 4);
    g.DrawEllipse(&pen, static_cast<float>(x), static_cast<float>(y), radius, radius);
    g.DrawLine(&pen, static_cast<float>(x) + radius * 0.85f, static_cast<float>(y) + radius * 0.85f,
               static_cast<float>(x + size + 2), static_cast<float>(y + size + 2));
}

void DrawGearGlyphGdi(HDC hdc, const RECT& rc, ColorRgba col) {
    Gdiplus::Graphics g(hdc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    float cx = (rc.left + rc.right) * 0.5f;
    float cy = (rc.top + rc.bottom) * 0.5f;
    Gdiplus::Pen pen(Gdiplus::Color(col.a, col.r, col.g, col.b), 1.8f);

    float r_outer = 6.0f;
    g.DrawEllipse(&pen, cx - r_outer, cy - r_outer, r_outer * 2.0f, r_outer * 2.0f);
    float r_inner = 2.5f;
    g.DrawEllipse(&pen, cx - r_inner, cy - r_inner, r_inner * 2.0f, r_inner * 2.0f);

    float tooth = 2.5f;
    for (int i = 0; i < 8; ++i) {
        float angle = i * 3.14159265f / 4.0f;
        float x1 = cx + std::cos(angle) * r_outer;
        float y1 = cy + std::sin(angle) * r_outer;
        float x2 = cx + std::cos(angle) * (r_outer + tooth);
        float y2 = cy + std::sin(angle) * (r_outer + tooth);
        g.DrawLine(&pen, x1, y1, x2, y2);
    }
}

void DrawGlobeGlyphGdi(HDC hdc, const RECT& rc, ColorRgba col) {
    Gdiplus::Graphics g(hdc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    float cx = (rc.left + rc.right) * 0.5f;
    float cy = (rc.top + rc.bottom) * 0.5f;
    float radius = std::max(5.0f, static_cast<float>(std::min(rc.right - rc.left, rc.bottom - rc.top)) / 3.0f);
    Gdiplus::Pen pen(Gdiplus::Color(col.a, col.r, col.g, col.b), 1.5f);

    g.DrawEllipse(&pen, cx - radius, cy - radius, radius * 2.0f, radius * 2.0f);
    g.DrawEllipse(&pen, cx - radius * 0.5f, cy - radius, radius, radius * 2.0f);
    g.DrawLine(&pen, cx - radius, cy, cx + radius, cy);
    float lat_y = radius * 0.5f;
    float lat_x = std::sqrt(std::max(0.0f, radius * radius - lat_y * lat_y));
    g.DrawLine(&pen, cx - lat_x, cy - lat_y, cx + lat_x, cy - lat_y);
    g.DrawLine(&pen, cx - lat_x, cy + lat_y, cx + lat_x, cy + lat_y);
}

void DrawThemeGlyphGdi(HDC hdc, const RECT& rc, ColorRgba col, ColorRgba cutout, bool show_moon) {
    const int cx = (rc.left + rc.right) / 2;
    const int cy = (rc.top + rc.bottom) / 2;
    const int glyph_size = static_cast<int>(std::min(rc.right - rc.left, rc.bottom - rc.top));
    const int radius = std::max(4, glyph_size / 4);
    const int stroke = std::max(1, glyph_size / 18);
    HPEN pen = CreatePen(PS_SOLID, stroke, col.ToWin32ColorRef());
    HPEN cutout_pen = CreatePen(PS_SOLID, 1, cutout.ToWin32ColorRef());
    HBRUSH brush = CreateSolidBrush(col.ToWin32ColorRef());
    HBRUSH cutout_brush = CreateSolidBrush(cutout.ToWin32ColorRef());
    HGDIOBJ old_pen = SelectObject(hdc, pen);
    HGDIOBJ old_brush = SelectObject(hdc, brush);
    if (show_moon) {
        Ellipse(hdc, cx - radius, cy - radius, cx + radius + 1, cy + radius + 1);
        HGDIOBJ previous_brush = SelectObject(hdc, cutout_brush);
        HGDIOBJ previous_pen = SelectObject(hdc, cutout_pen);
        const int inner_radius = std::max(3, radius - 1);
        const int crescent_offset = std::max(2, radius / 2);
        Ellipse(hdc, cx - inner_radius + crescent_offset, cy - inner_radius - 1,
                cx + inner_radius + crescent_offset, cy + inner_radius + 1);
        SelectObject(hdc, previous_pen);
        SelectObject(hdc, previous_brush);
    } else {
        // A clean outlined center and short, evenly spaced rays read as a
        // modern sun glyph at toolbar scale without the heavy spoked look.
        const int center_radius = std::max(2, glyph_size / 11);
        const int ring_radius = std::max(center_radius + 2, glyph_size / 5);
        HGDIOBJ previous_brush = SelectObject(hdc, cutout_brush);
        HGDIOBJ previous_pen = SelectObject(hdc, pen);
        Ellipse(hdc, cx - ring_radius, cy - ring_radius, cx + ring_radius + 1, cy + ring_radius + 1);
        SelectObject(hdc, brush);
        Ellipse(hdc, cx - center_radius, cy - center_radius,
                cx + center_radius + 1, cy + center_radius + 1);
        for (int ray = 0; ray < 8; ++ray) {
            const double angle = ray * 3.14159265358979323846 / 4.0;
            const int ray_inner = ring_radius + std::max(2, glyph_size / 14);
            const int ray_outer = ray_inner + std::max(2, glyph_size / 12);
            const int x1 = cx + static_cast<int>(ray_inner * std::cos(angle));
            const int y1 = cy + static_cast<int>(ray_inner * std::sin(angle));
            const int x2 = cx + static_cast<int>(ray_outer * std::cos(angle));
            const int y2 = cy + static_cast<int>(ray_outer * std::sin(angle));
            MoveToEx(hdc, x1, y1, nullptr);
            LineTo(hdc, x2, y2);
        }
        SelectObject(hdc, previous_pen);
        SelectObject(hdc, previous_brush);
    }
    SelectObject(hdc, old_brush);
    SelectObject(hdc, old_pen);
    DeleteObject(brush);
    DeleteObject(cutout_brush);
    DeleteObject(cutout_pen);
    DeleteObject(pen);
}

void DrawSlidersGlyphGdi(HDC hdc, const RECT& rc, ColorRgba col) {
    DrawGearGlyphGdi(hdc, rc, col);
}

void DrawCaretGlyphGdi(HDC hdc, int cx, int cy, ColorRgba col, bool up) {
    int w = 3;
    POINT pts[3];
    if (up) {
        pts[0] = {cx - w, cy + 2};
        pts[1] = {cx, cy - 2};
        pts[2] = {cx + w, cy + 2};
    } else {
        pts[0] = {cx - w, cy - 2};
        pts[1] = {cx, cy + 2};
        pts[2] = {cx + w, cy - 2};
    }
    HPEN hPen = CreatePen(PS_SOLID, 1, col.ToWin32ColorRef());
    HBRUSH hBrush = CreateSolidBrush(col.ToWin32ColorRef());
    HGDIOBJ oldPen = SelectObject(hdc, hPen);
    HGDIOBJ oldBrush = SelectObject(hdc, hBrush);
    Polygon(hdc, pts, 3);
    SelectObject(hdc, oldBrush);
    SelectObject(hdc, oldPen);
    DeleteObject(hBrush);
    DeleteObject(hPen);
}

void DrawFunnelGlyphGdi(HDC hdc, int x, int y, int size, ColorRgba col) {
    POINT pts[4] = {
        {x, y},
        {x + size, y},
        {x + size / 2 + 1, y + size - 2},
        {x + size / 2 - 1, y + size - 2}
    };
    HPEN hPen = CreatePen(PS_SOLID, 1, col.ToWin32ColorRef());
    HBRUSH hBrush = CreateSolidBrush(col.ToWin32ColorRef());
    HGDIOBJ oldPen = SelectObject(hdc, hPen);
    HGDIOBJ oldBrush = SelectObject(hdc, hBrush);
    Polygon(hdc, pts, 4);
    SelectObject(hdc, oldBrush);
    SelectObject(hdc, oldPen);
    DeleteObject(hBrush);
    DeleteObject(hPen);
}

void DrawHamburgerGlyphGdi(HDC hdc, int x, int y, int w, int h, ColorRgba col) {
    HPEN hPen = CreatePen(PS_SOLID, 1, col.ToWin32ColorRef());
    HGDIOBJ oldPen = SelectObject(hdc, hPen);
    int y0 = y + 1;
    int y1 = y + h / 2;
    int y2 = y + h - 2;
    MoveToEx(hdc, x, y0, nullptr); LineTo(hdc, x + w, y0);
    MoveToEx(hdc, x, y1, nullptr); LineTo(hdc, x + w, y1);
    MoveToEx(hdc, x, y2, nullptr); LineTo(hdc, x + w, y2);
    SelectObject(hdc, oldPen);
    DeleteObject(hPen);
}

void DrawTimerClockGdi(HDC hdc, int x, int y, int radius, ColorRgba col) {
    HPEN hPen = CreatePen(PS_SOLID, 1, col.ToWin32ColorRef());
    HGDIOBJ oldPen = SelectObject(hdc, hPen);
    HGDIOBJ oldBrush = SelectObject(hdc, GetStockObject(NULL_BRUSH));

    Ellipse(hdc, x - radius, y - radius, x + radius, y + radius);
    MoveToEx(hdc, x, y, nullptr);
    LineTo(hdc, x, y - radius + 3);
    MoveToEx(hdc, x, y, nullptr);
    LineTo(hdc, x + radius - 4, y);

    SelectObject(hdc, oldBrush);
    SelectObject(hdc, oldPen);
    DeleteObject(hPen);
}

HICON CreateRadiumAppIcon() {
    static HICON s_cached_icon = nullptr;
    if (s_cached_icon) return s_cached_icon;

    HINSTANCE hInst = GetModuleHandleW(nullptr);
    s_cached_icon = LoadIconW(hInst, MAKEINTRESOURCEW(1));
    if (s_cached_icon) return s_cached_icon;

    int size = 32;
    HDC hdcScreen = GetDC(nullptr);
    HDC hdc = CreateCompatibleDC(hdcScreen);
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = size;
    bi.bmiHeader.biHeight = -size;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP hbmColor = CreateDIBSection(hdc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    HGDIOBJ oldBm = SelectObject(hdc, hbmColor);

    RECT rc{0, 0, size, size};
    HBRUSH bgBr = CreateSolidBrush(RGB(0x16, 0x16, 0x18));
    FillRect(hdc, &rc, bgBr);
    DeleteObject(bgBr);

    RECT sqRc{2, 2, size - 2, size - 2};
    DrawRoundedBoxGdi(hdc, sqRc, 8, {0xFF, 0x47, 0x57, 255}, {0xFF, 0x47, 0x57, 255}, 1);

    HFONT hFont = CreateFontW(
        -20, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    HGDIOBJ oldFont = SelectObject(hdc, hFont);
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, RGB(255, 255, 255));
    RECT textRc{2, 2, size - 2, size - 2};
    DrawTextW(hdc, L"R", 1, &textRc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    SelectObject(hdc, oldFont);
    DeleteObject(hFont);

    SelectObject(hdc, oldBm);
    DeleteDC(hdc);
    ReleaseDC(nullptr, hdcScreen);

    HBITMAP hbmMask = CreateBitmap(size, size, 1, 1, nullptr);
    ICONINFO ii{};
    ii.fIcon = TRUE;
    ii.hbmMask = hbmMask;
    ii.hbmColor = hbmColor;
    s_cached_icon = CreateIconIndirect(&ii);
    DeleteObject(hbmColor);
    DeleteObject(hbmMask);
    return s_cached_icon;
}

} // namespace radium::ui
#endif
