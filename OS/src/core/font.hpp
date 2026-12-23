// font.hpp - 位图字体排版（简中 / 繁中 / 拉丁共用一张图集）
//
// 为什么不用系统字库/FreeType：16MB flash 的机器上没必要塞 12MB 的 CJK TTF，
// 而 UI 只会用到文案表里出现过的字。tools/make_glyphs.cpp 从 i18n 表里抽出全部字符，
// 用 GDI 的 GetGlyphOutline(GGO_GRAY8_BITMAP) 抓灰度抗锯齿位图，生成 4bpp 图集。
#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

#include "core/canvas.hpp"

namespace m5sw::font {

enum class Size : std::uint8_t { Caption = 0, Body = 1, Title = 2, Hero = 3 };
inline constexpr int kSizeCount = 4;

int pixel_size(Size s) noexcept;   // 字号（em，像素）
int ascent(Size s) noexcept;       // 行框顶部到基线
int line_height(Size s) noexcept;  // 行高

int text_width(std::string_view utf8, Size s) noexcept;

// 从行框顶部开始画，返回下一段的 pen x。
int draw_text(render::Canvas& c, int x, int line_top, std::string_view utf8, Size s,
              render::Color col);

enum class HAlign : std::uint8_t { Left = 0, Center, Right };
enum class VAlign : std::uint8_t { Top = 0, Middle, Bottom };

void draw_text_in(render::Canvas& c, const glass::Rect& box, std::string_view utf8, Size s,
                  render::Color col, HAlign h = HAlign::Left, VAlign v = VAlign::Middle);

// 超出 max_width 时截断并补 "…"，写进 out（UTF-8）。返回实际宽度。
int fit_text(char* out, std::size_t cap, std::string_view utf8, Size s, int max_width) noexcept;

}  // namespace m5sw::font
