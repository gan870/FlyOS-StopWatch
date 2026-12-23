# -*- coding: utf-8 -*-
"""Generate crisp Google-style 4bpp glyph atlas (glyphs.hpp) from i18n.hpp using Noto Sans SC/TC.

Usage:
    python tools/make_glyphs.py src/core/i18n.hpp src/core/glyphs.hpp
"""
import os
import re
import sys
from PIL import Image, ImageDraw, ImageFont

SIZES = [
    (15, "Caption", "regular"),
    (20, "Body",    "regular"),
    (28, "Title",   "bold"),
    (108, "Hero",   "bold"),
]

# Hero only stores large numeric/clock glyphs to keep flash usage tight.
HERO_CHARS = "0123456789:.,+-%/° "

# Extra symbols commonly used across weather/time/pairing UI.
EXTRA_CHARS = "°↑↓·•…—–×✓←→"

FONT_REGULAR_SC = [
    r"C:\Windows\Fonts\Noto Sans SC Medium (TrueType).otf",
    r"C:\Windows\Fonts\Noto Sans SC (TrueType).otf",
    r"C:\Windows\Fonts\msyh.ttc",
]
FONT_BOLD_SC = [
    r"C:\Windows\Fonts\Noto Sans SC Bold (TrueType).otf",
    r"C:\Windows\Fonts\Noto Sans SC Medium (TrueType).otf",
    r"C:\Windows\Fonts\segoeuib.ttf",
]
FONT_FALLBACK_TC = [
    r"C:\Windows\Fonts\NotoSansTC-VF.ttf",
    r"C:\Windows\Fonts\NotoSansHK-VF.ttf",
    r"C:\Windows\Fonts\msyhbd.ttc",
]


def pick_font_path(candidates):
    for p in candidates:
        if os.path.isfile(p):
            return p
    raise FileNotFoundError(f"No font found among: {candidates}")


def collect_i18n_cps(i18n_path: str):
    with open(i18n_path, "r", encoding="utf-8") as f:
        src = f.read()
    cps = set(range(0x20, 0x7F))
    for ch in EXTRA_CHARS:
        cps.add(ord(ch))
    rows = 0
    for m in re.finditer(r'^\s*X\([^)]+\)', src, re.MULTILINE):
        line = m.group(0)
        rows += 1
        for lit in re.findall(r'"([^"]*)"', line):
            for ch in lit:
                cp = ord(ch)
                if 0x20 <= cp <= 0xFFFF:
                    cps.add(cp)
    print(f"i18n rows parsed: {rows}, unique codepoints: {len(cps)}")
    return sorted(cps)


def has_glyph(font_path: str, cp: int) -> bool:
    """Fast check using fontTools if available, else render test."""
    try:
        cmap = _CMAP_CACHE.get(font_path)
        if cmap is None:
            from fontTools.ttLib import TTFont
            tt = TTFont(font_path, fontNumber=0)
            cmap = tt.getBestCmap() or {}
            tt.close()
            _CMAP_CACHE[font_path] = cmap
        return cp in cmap
    except Exception:
        return True


_CMAP_CACHE = {}


def render_glyph(font_primary, font_tc, primary_path, tc_path, cp: int, em: int, line_ascent: int, supersample: int = 4):
    ch = chr(cp)
    use_font = font_primary
    if not has_glyph(primary_path, cp) and font_tc is not None and has_glyph(tc_path, cp):
        use_font = font_tc

    # Measure at target size using Pillow's TrueType engine.
    advance = max(1, int(round(use_font.getlength(ch))))
    if ch == " ":
        return (cp, 0, 0, 0, 0, advance, b"")

    # Supersample to get silky anti-aliased edges on dark AMOLED.
    ss = supersample if em <= 32 else 2
    hi_em = em * ss
    # Cache supersampled font objects on the function itself
    key = (use_font.path, hi_em)
    hi_font = _HI_CACHE.get(key)
    if hi_font is None:
        hi_font = ImageFont.truetype(use_font.path, hi_em)
        _HI_CACHE[key] = hi_font

    hi_ascent, hi_descent = hi_font.getmetrics()
    pad = hi_em // 2 + 8
    cw = max(hi_em * 2 + pad * 2, int(hi_font.getlength(ch)) + pad * 2)
    ch_h = hi_ascent + hi_descent + pad * 2

    img = Image.new("L", (cw, ch_h), 0)
    draw = ImageDraw.Draw(img)
    origin_x = pad
    origin_y = pad
    draw.text((origin_x, origin_y), ch, fill=255, font=hi_font)

    bbox = img.getbbox()
    if bbox is None:
        return (cp, 0, 0, 0, 0, advance, b"")

    # Align crop box to supersample grid so downsampling keeps crisp baselines.
    x0 = (bbox[0] // ss) * ss
    y0 = (bbox[1] // ss) * ss
    x1 = ((bbox[2] + ss - 1) // ss) * ss
    y1 = ((bbox[3] + ss - 1) // ss) * ss

    crop = img.crop((x0, y0, x1, y1))
    gw = max(1, (x1 - x0) // ss)
    gh = max(1, (y1 - y0) // ss)
    small = crop.resize((gw, gh), Image.LANCZOS)

    # Subtle gamma lift so white-on-black text feels substantial like Google Sans on Wear OS.
    raw = small.tobytes()
    gamma = 0.88 if em <= 20 else 0.94
    nibbles = [min(15, int(round(((b / 255.0) ** gamma) * 15.0))) for b in raw]
    # Pack 2 pixels per byte (high nibble first).
    packed = bytearray((len(nibbles) + 1) // 2)
    for i, v in enumerate(nibbles):
        if i % 2 == 0:
            packed[i // 2] |= (v << 4)
        else:
            packed[i // 2] |= v

    bearing_x = (x0 - origin_x) // ss
    y_from_top = (y0 - origin_y) // ss
    # Clamp signed int8 ranges safely.
    bearing_x = max(-127, min(127, bearing_x))
    y_from_top = max(-127, min(127, y_from_top))
    gw = min(255, gw)
    gh = min(255, gh)
    advance = min(255, advance)
    return (cp, gw, gh, bearing_x, y_from_top, advance, bytes(packed))


_HI_CACHE = {}


def main():
    if len(sys.argv) < 3:
        print("usage: make_glyphs.py <i18n.hpp> <glyphs.hpp>")
        return 2

    i18n_path, out_path = sys.argv[1], sys.argv[2]
    cps = collect_i18n_cps(i18n_path)

    reg_path = pick_font_path(FONT_REGULAR_SC)
    bold_path = pick_font_path(FONT_BOLD_SC)
    tc_path = pick_font_path(FONT_FALLBACK_TC) if any(os.path.isfile(p) for p in FONT_FALLBACK_TC) else None
    print(f"Fonts: regular={os.path.basename(reg_path)} bold={os.path.basename(bold_path)} tc={os.path.basename(tc_path) if tc_path else 'none'}")

    ascents = []
    line_heights = []
    tables = []

    for em, name, weight in SIZES:
        p = bold_path if weight == "bold" else reg_path
        f_primary = ImageFont.truetype(p, em)
        f_tc = ImageFont.truetype(tc_path, em) if tc_path else None
        asc, desc = f_primary.getmetrics()
        # Slightly tighten Hero vertical metrics for clean centering
        if name == "Hero":
            lh = int(round(em * 1.15))
            asc = int(round(em * 0.96))
        else:
            lh = asc + desc
        ascents.append(asc)
        line_heights.append(lh)

        char_list = sorted({ord(c) for c in HERO_CHARS}) if name == "Hero" else cps
        blob = bytearray()
        glyphs = []
        for cp in char_list:
            gcp, gw, gh, bx, yt, adv, packed = render_glyph(f_primary, f_tc, p, tc_path, cp, em, asc)
            # Re-center Hero vertical offset relative to tightened ascent.
            if name == "Hero":
                real_asc, _ = f_primary.getmetrics()
                yt = max(-127, min(127, yt - (real_asc - asc)))
            offset = len(blob)
            blob.extend(packed)
            glyphs.append((gcp, offset, gw, gh, bx, yt, adv))

        tables.append((name, glyphs, bytes(blob)))
        print(f"size {name:8s} em={em:3d} ascent={asc:3d} line={lh:3d} glyphs={len(glyphs):3d} bytes={len(blob)}")

    with open(out_path, "w", encoding="utf-8", newline="\n") as out:
        out.write("// Generated by tools/make_glyphs.py - do not edit by hand.\n")
        out.write(f'// Source fonts: "{os.path.basename(reg_path)}" / "{os.path.basename(bold_path)}"\n')
        out.write("#pragma once\n\n#include <cstddef>\n#include <cstdint>\n\n")
        out.write('#include "core/font_glyph.hpp"\n\n')
        out.write("namespace m5sw::font::data {\n\n")
        out.write("inline constexpr int kPixelSize[4] = {" + ", ".join(str(s[0]) for s in SIZES) + "};\n")
        out.write("inline constexpr int kAscent[4]    = {" + ", ".join(str(x) for x in ascents) + "};\n")
        out.write("inline constexpr int kLineHeight[4]= {" + ", ".join(str(x) for x in line_heights) + "};\n")

        for name, glyphs, blob in tables:
            out.write(f"\ninline constexpr char kBitmap{name}[] =\n")
            if not blob:
                out.write('    ""\n')
            else:
                for i in range(0, len(blob), 32):
                    chunk = "".join(f"\\x{b:02x}" for b in blob[i:i + 32])
                    out.write(f'    "{chunk}"\n')
            out.write(f"    ;\n\ninline constexpr Glyph kGlyphs{name}[] = {{\n")
            for cp, off, gw, gh, bx, yt, adv in glyphs:
                out.write(f"    {{0x{cp:04X}, {off}u, {gw}, {gh}, {bx}, {yt}, {adv}}},\n")
            out.write("};\n")

        out.write(
            "\nstruct Table { const Glyph* glyphs; int count; const char* bitmap; "
            "std::size_t bitmap_size; };\n\n"
            "inline constexpr Table kTables[4] = {\n"
        )
        for name, glyphs, _ in tables:
            out.write(f"    {{kGlyphs{name}, {len(glyphs)}, kBitmap{name}, sizeof(kBitmap{name}) - 1}},\n")
        out.write("};\n\n}  // namespace m5sw::font::data\n")

    print(f"wrote {out_path} ({os.path.getsize(out_path)} bytes)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
