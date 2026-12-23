# SPDX-License-Identifier: Apache-2.0
"""
generate_branding_assets.py - Reproducible branding assets for Radium Download Manager.

Design source of truth: assets/branding/RDM_Logo.svg — minimal double chevron,
flat charcoal tile (#101216), coral #FF4757 + off-white #F2F6FA, no gradients.
This script mirrors that SVG geometry with Pillow only (no SVG rasteriser
dependency on Windows) and generates:

  - src/app/radium.ico                  16/24 (small variant) + 32/48/64/128/256
  - extension/icons/icon-{16,32,48,128}.png   (16 uses the small variant)
  - docs/images/radium-logo.png         256
  - installer/msix/Assets/*.png         Square44/71/150/310, StoreLogo,
                                        targetsize-24/48 unplated, Wide310x150, SplashScreen

Keep the geometry/colours below in sync with RDM_Logo.svg when the logo changes.
Small sizes use assets/branding/RDM_Logo_Small.svg geometry (larger mark,
thicker strokes) so the chevrons stay legible at 16-24 px.
"""

import io
import struct
from pathlib import Path

from PIL import Image, ImageDraw

REPO_ROOT = Path(__file__).resolve().parent.parent
MASTER_SVG = REPO_ROOT / "assets" / "branding" / "RDM_Logo.svg"
SMALL_SVG = REPO_ROOT / "assets" / "branding" / "RDM_Logo_Small.svg"

S = 2048            # master render size (2x the 1024 design grid)
K = S / 1024.0      # design-unit -> pixel scale
BG = (16, 18, 22, 255)        # #101216
CORAL = (255, 71, 87, 255)    # #FF4757
WHITE = (242, 246, 250, 255)  # #F2F6FA

# (tile inset, tile radius, stroke width, chevron point rows) per variant.
FULL = (44, 220, 96, [(300, 312), (512, 502), (724, 312)],
        [(300, 522), (512, 712), (724, 522)])
SMALL = (24, 220, 116, [(268, 292), (512, 510), (756, 292)],
         [(268, 514), (512, 732), (756, 514)])


def _chevron(draw, points, color, width, scale=1.0):
    pts = [((512 + (x - 512) * scale) * K, (512 + (y - 512) * scale) * K)
           for x, y in points]
    w = round(width * K * scale)
    draw.line(pts, fill=color, width=w, joint="curve")
    for x, y in (pts[0], pts[-1]):  # round caps
        draw.ellipse([x - w / 2, y - w / 2, x + w / 2, y + w / 2], fill=color)


def render_master(small=False, plated=True):
    inset, radius, width, top, bottom = SMALL if small else FULL
    scale = 1.0 if plated else 1.22  # unplated: bare mark, larger
    im = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    if plated:
        d.rounded_rectangle(
            [inset * K, inset * K, (1024 - inset) * K, (1024 - inset) * K],
            radius=radius * K, fill=BG)
    _chevron(d, top, CORAL, width, scale)
    _chevron(d, bottom, WHITE, width, scale)
    return im


_CACHE = {}


def _cached_master(small=False, plated=True):
    key = (small, plated)
    if key not in _CACHE:
        _CACHE[key] = render_master(small=small, plated=plated)
    return _CACHE[key]


def render_logo(size, small=None):
    if small is None:
        small = size <= 24
    return _cached_master(small=small).resize(
        (size, size), Image.Resampling.LANCZOS)


def create_ico(output_path, sizes=(16, 24, 32, 48, 64, 128, 256)):
    png_datas = []
    for s in sizes:
        buf = io.BytesIO()
        render_logo(s).save(buf, format="PNG")
        png_datas.append(buf.getvalue())
    header = struct.pack("<HHH", 0, 1, len(sizes))
    entries, offset = [], 6 + len(sizes) * 16
    for s, data in zip(sizes, png_datas):
        entries.append(struct.pack(
            "<BBBBHHII", 0 if s == 256 else s, 0 if s == 256 else s,
            0, 0, 1, 32, len(data), offset))
        offset += len(data)
    output_path.parent.mkdir(parents=True, exist_ok=True)
    with open(output_path, "wb") as f:
        f.write(header)
        for e in entries:
            f.write(e)
        for data in png_datas:
            f.write(data)
    print(f"  [+] ICO ({', '.join(map(str, sizes))}): {output_path}")


def _save(im, path):
    path.parent.mkdir(parents=True, exist_ok=True)
    im.save(path)
    print(f"  [+] {path} ({im.width}x{im.height})")


def main():
    for svg in (MASTER_SVG, SMALL_SVG):
        if not svg.exists():
            raise FileNotFoundError(f"Master SVG not found at {svg}")
    print("==> Generating branding assets (minimal double chevron)...")

    create_ico(REPO_ROOT / "src" / "app" / "radium.ico")

    ext_dir = REPO_ROOT / "extension" / "icons"
    for s in (16, 32, 48, 128):
        _save(render_logo(s), ext_dir / f"icon-{s}.png")
    dist_ext = REPO_ROOT / "dist" / "extension" / "icons"
    if dist_ext.parent.exists():
        for s in (16, 32, 48, 128):
            _save(render_logo(s), dist_ext / f"icon-{s}.png")

    _save(render_logo(256), REPO_ROOT / "docs" / "images" / "radium-logo.png")

    msix = REPO_ROOT / "installer" / "msix" / "Assets"
    for name, s in [("Square44x44Logo.png", 44), ("Square71x71Logo.png", 71),
                    ("Square150x150Logo.png", 150),
                    ("Square310x310Logo.png", 310), ("StoreLogo.png", 50)]:
        _save(render_logo(s, small=False), msix / name)
    for s in (24, 48):  # unplated: bare mark, transparent background
        mark = _cached_master(small=True, plated=False).resize(
            (s, s), Image.Resampling.LANCZOS)
        _save(mark, msix / f"Square44x44Logo.targetsize-{s}_altform-unplated.png")
    for name, (w, h) in [("Wide310x150Logo.png", (310, 150)),
                         ("SplashScreen.png", (620, 300))]:
        canvas = Image.new("RGBA", (w, h), (0, 0, 0, 0))
        icon_h = round(h * 0.75)
        canvas.alpha_composite(render_logo(icon_h, small=False),
                               ((w - icon_h) // 2, (h - icon_h) // 2))
        _save(canvas, msix / name)

    print("==> All branding assets generated successfully.")


if __name__ == "__main__":
    main()
