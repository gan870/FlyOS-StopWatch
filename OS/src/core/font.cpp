#include "core/font.hpp"

#include "core/dyn_glyphs.hpp"
#include "core/glyphs.hpp"

namespace m5sw::font {
namespace {

const data::Table& table_for(Size s) noexcept { return data::kTables[static_cast<int>(s)]; }

// UTF-8 decode; invalid bytes advance by 1 so trailing text isn't swallowed.
std::uint32_t decode(std::string_view s, std::size_t& i) noexcept {
    const auto c = static_cast<unsigned char>(s[i]);
    if (c < 0x80) {
        ++i;
        return c;
    }
    std::size_t len = 0;
    std::uint32_t cp = 0;
    if ((c & 0xE0) == 0xC0) {
        len = 2;
        cp = c & 0x1Fu;
    } else if ((c & 0xF0) == 0xE0) {
        len = 3;
        cp = c & 0x0Fu;
    } else if ((c & 0xF8) == 0xF0) {
        len = 4;
        cp = c & 0x07u;
    } else {
        ++i;
        return 0xFFFD;
    }
    if (i + len > s.size()) {
        ++i;
        return 0xFFFD;
    }
    for (std::size_t k = 1; k < len; ++k) {
        cp = (cp << 6) | (static_cast<unsigned char>(s[i + k]) & 0x3Fu);
    }
    i += len;
    return cp;
}

const Glyph* lookup_static(const data::Table& t, std::uint32_t cp) noexcept {
    int lo = 0;
    int hi = t.count - 1;
    while (lo <= hi) {
        const int mid = lo + (hi - lo) / 2;
        const std::uint32_t v = t.glyphs[mid].cp;
        if (v == cp) return &t.glyphs[mid];
        if (v < cp) lo = mid + 1;
        else hi = mid - 1;
    }
    return nullptr;
}

struct ResolvedGlyph {
    Glyph meta;
    const std::uint8_t* bitmap;
    std::uint32_t offset;
};

bool lookup_any(Size s, std::uint32_t cp, ResolvedGlyph& out, bool record_miss) noexcept {
    const auto si = static_cast<std::uint8_t>(s);
    const data::Table& t = table_for(s);
    if (const Glyph* g = lookup_static(t, cp)) {
        out.meta = *g;
        out.bitmap = reinterpret_cast<const std::uint8_t*>(t.bitmap);
        out.offset = g->offset;
        return true;
    }
    DynGlyphRef dyn{};
    if (dyn_lookup(si, cp, dyn)) {
        out.meta = dyn.meta;
        out.bitmap = dyn.bitmap;
        out.offset = 0u;
        return true;
    }
    if (record_miss) dyn_record_missing(si, cp);
    return false;
}

inline std::uint8_t nibble(const std::uint8_t* bytes, std::uint32_t offset, int index) noexcept {
    const std::uint8_t byte = bytes[offset + static_cast<std::uint32_t>(index / 2)];
    return (index % 2 == 0) ? static_cast<std::uint8_t>(byte >> 4)
                            : static_cast<std::uint8_t>(byte & 0x0F);
}

}  // namespace

int pixel_size(Size s) noexcept { return data::kPixelSize[static_cast<int>(s)]; }
int ascent(Size s) noexcept { return data::kAscent[static_cast<int>(s)]; }
int line_height(Size s) noexcept { return data::kLineHeight[static_cast<int>(s)]; }

int text_width(std::string_view utf8, Size s) noexcept {
    const int fallback = data::kPixelSize[static_cast<int>(s)] * 3 / 4;
    int w = 0;
    std::size_t i = 0;
    ResolvedGlyph g{};
    while (i < utf8.size()) {
        const std::uint32_t cp = decode(utf8, i);
        w += lookup_any(s, cp, g, false) ? static_cast<int>(g.meta.advance)
                                         : (cp < 0x80 ? fallback * 2 / 3 : data::kPixelSize[static_cast<int>(s)]);
    }
    return w;
}

int draw_text(render::Canvas& c, int x, int line_top, std::string_view utf8, Size s,
              render::Color col) {
    const int em = data::kPixelSize[static_cast<int>(s)];
    int pen = x;
    std::size_t i = 0;
    ResolvedGlyph rg{};
    while (i < utf8.size()) {
        const std::uint32_t cp = decode(utf8, i);
        if (!lookup_any(s, cp, rg, true)) {
            if (cp >= 0x80 && cp != 0xFE0F && cp != 0x200D && col.a > 0) {
                // Draw subtle rounded tofu placeholder while waiting for dynamic phone glyph.
                const int box = em * 3 / 4;
                c.stroke_round_rect(glass::Rect{pen + 1, line_top + (em - box) / 2 + 1, box, box},
                                    2, 1, render::alpha(col, 90));
                pen += em;
            } else {
                pen += em / 2;
            }
            continue;
        }
        const Glyph& g = rg.meta;
        if (g.w > 0 && g.h > 0 && rg.bitmap != nullptr && col.a > 0) {
            const int gx = pen + g.bearing_x;
            const int gy = line_top + g.y_from_top;
            const int gw = g.w;
            for (int row = 0; row < g.h; ++row) {
                for (int colm = 0; colm < gw; ++colm) {
                    const std::uint8_t a = nibble(rg.bitmap, rg.offset, row * gw + colm);
                    if (a == 0) continue;
                    const std::uint8_t cov = static_cast<std::uint8_t>(a * 17u);
                    const std::uint8_t alpha =
                        static_cast<std::uint8_t>((static_cast<unsigned>(col.a) * cov + 127u) / 255u);
                    if (alpha == 0) continue;
                    c.blend_pixel(gx + colm, gy + row, render::Color{alpha, col.r, col.g, col.b});
                }
            }
        }
        pen += static_cast<int>(g.advance);
    }
    return pen;
}

void draw_text_in(render::Canvas& c, const glass::Rect& box, std::string_view utf8, Size s,
                  render::Color col, HAlign h, VAlign v) {
    const int lh = line_height(s);
    int top = box.y;
    switch (v) {
        case VAlign::Middle:
            top = box.y + (box.h - lh) / 2;
            break;
        case VAlign::Bottom:
            top = box.y + box.h - lh;
            break;
        case VAlign::Top:
            break;
    }
    const int w = text_width(utf8, s);
    int x = box.x;
    switch (h) {
        case HAlign::Center:
            x = box.x + (box.w - w) / 2;
            break;
        case HAlign::Right:
            x = box.x + box.w - w;
            break;
        case HAlign::Left:
            break;
    }
    draw_text(c, x, top, utf8, s, col);
}

int fit_text(char* out, std::size_t cap, std::string_view utf8, Size s, int max_width) noexcept {
    if (cap == 0) return 0;
    const int em = data::kPixelSize[static_cast<int>(s)];
    const int ellipsis_w = text_width("\xE2\x80\xA6", s);

    int total = text_width(utf8, s);
    if (total <= max_width) {
        const std::size_t n = utf8.size() < cap - 1 ? utf8.size() : cap - 1;
        for (std::size_t i = 0; i < n; ++i) out[i] = utf8[i];
        out[n] = '\0';
        return total;
    }

    const int limit = max_width > ellipsis_w ? max_width - ellipsis_w : 0;
    std::size_t i = 0;
    std::size_t used = 0;
    int w = 0;
    int last_good = 0;
    int last_good_w = 0;
    ResolvedGlyph rg{};
    while (i < utf8.size()) {
        const std::size_t start = i;
        const std::uint32_t cp = decode(utf8, i);
        const int adv = lookup_any(s, cp, rg, false) ? static_cast<int>(rg.meta.advance)
                                                     : (cp < 0x80 ? em / 2 : em);
        if (w + adv > limit) break;
        w += adv;
        const std::size_t span = i - start;
        if (used + span > cap - 4) break;
        for (std::size_t k = 0; k < span; ++k) out[used + k] = utf8[start + k];
        used += span;
        last_good = static_cast<int>(used);
        last_good_w = w;
    }
    char* tail = out + last_good;
    if (last_good + 3 < static_cast<int>(cap)) {
        tail[0] = static_cast<char>(0xE2);
        tail[1] = static_cast<char>(0x80);
        tail[2] = static_cast<char>(0xA6);
        last_good += 3;
        last_good_w += ellipsis_w;
    }
    out[last_good < static_cast<int>(cap) ? last_good : static_cast<int>(cap) - 1] = '\0';
    return last_good_w;
}

}  // namespace m5sw::font
