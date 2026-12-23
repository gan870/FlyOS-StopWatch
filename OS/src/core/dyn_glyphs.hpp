// dyn_glyphs.hpp - Runtime 4bpp glyph cache for arbitrary UTF-8 pushed by Android phone
//
// Static glyphs.hpp covers all built-in UI strings (Chinese, Traditional, English).
// When the paired phone pushes messages/weather/media containing characters not in
// glyphs.hpp, the watch records those missing codepoints, reports them in the HTTP
// response, and the phone renders them with Noto Sans CJK / system font and POSTs
// the 4bpp packed bitmaps to /api/glyphs.
#pragma once

#include <cstddef>
#include <cstdint>

#include "core/font_glyph.hpp"

namespace m5sw::font {

struct DynGlyphRef {
    Glyph meta;
    const std::uint8_t* bitmap;
};

// Look up a dynamically pushed glyph (returns false if absent).
bool dyn_lookup(std::uint8_t size_idx, std::uint32_t cp, DynGlyphRef& out) noexcept;

// Store or replace a 4bpp glyph bitmap (copies data into PSRAM/heap).
bool dyn_put(std::uint8_t size_idx, std::uint32_t cp, std::uint8_t w, std::uint8_t h,
             std::int8_t bearing_x, std::int8_t y_from_top, std::uint8_t advance,
             const std::uint8_t* bitmap_4bpp, std::size_t byte_len) noexcept;

// Record a missing codepoint encountered during text layout/render.
void dyn_record_missing(std::uint8_t size_idx, std::uint32_t cp) noexcept;

// Export missing (size_idx, codepoint) pairs as JSON array entries and optionally clear.
std::size_t dyn_get_missing(std::uint8_t* out_sizes, std::uint32_t* out_cps,
                            std::size_t max_items) noexcept;
void dyn_clear_missing() noexcept;

// Monotonic version counter bumped whenever a new glyph is added (used to trigger redraw).
std::uint32_t dyn_version() noexcept;

// Clear all cached dynamic glyphs (e.g. on factory reset).
void dyn_reset() noexcept;

}  // namespace m5sw::font
