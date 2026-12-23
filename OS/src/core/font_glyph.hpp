// font_glyph.hpp - 字形记录结构（由 tools/make_glyphs.cpp 生成的表使用）
#pragma once

#include <cstdint>

namespace m5sw::font {

// 4bpp 覆盖度位图 + 度量。坐标系以"行框顶部"为原点：
// 画一个字形时，左上角 = (pen_x + bearing_x, line_top + y_from_top)。
struct Glyph {
    std::uint32_t cp;
    std::uint32_t offset;  // 在对应位图数组里的字节偏移
    std::uint8_t w;
    std::uint8_t h;
    std::int8_t bearing_x;
    std::int8_t y_from_top;
    std::uint8_t advance;
};

}  // namespace m5sw::font
