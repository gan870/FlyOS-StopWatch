#include "canvas_rgba.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "core/glass.hpp"
#include "core/raster.hpp"

namespace m5sw::host {

RgbaCanvas::RgbaCanvas(int w, int h)
    : w_(w), h_(h), px_(static_cast<std::size_t>(w) * h, 0xFF000000u) {}

void RgbaCanvas::clear(render::Color c) {
    const auto p = glass::premultiply(c.a, c.r, c.g, c.b);
    std::fill(px_.begin(), px_.end(), p);
}

void RgbaCanvas::blend_pixel(int x, int y, render::Color c) {
    if (x < 0 || y < 0 || x >= w_ || y >= h_) return;
    const std::size_t i = static_cast<std::size_t>(y) * static_cast<std::size_t>(w_) +
                          static_cast<std::size_t>(x);
    px_[i] = glass::blend_over(px_[i], glass::premultiply(c.a, c.r, c.g, c.b));
}

// 形状绘制全部走共用光栅器，保证和设备端像素级一致。
void RgbaCanvas::fill_rect(const glass::Rect& r, render::Color c) {
    raster::Rasterizer<RgbaCanvas>(*this).fill_rect(r, c);
}

void RgbaCanvas::fill_round_rect(const glass::Rect& r, int radius, render::Color c) {
    raster::Rasterizer<RgbaCanvas>(*this).fill_round_rect(r, radius, c);
}

void RgbaCanvas::stroke_round_rect(const glass::Rect& r, int radius, int thickness, render::Color c) {
    raster::Rasterizer<RgbaCanvas>(*this).stroke_round_rect(r, radius, thickness, c);
}

void RgbaCanvas::fill_circle(int cx, int cy, int radius, render::Color c) {
    raster::Rasterizer<RgbaCanvas>(*this).fill_circle(cx, cy, radius, c);
}

void RgbaCanvas::stroke_circle(int cx, int cy, int radius, int thickness, render::Color c) {
    raster::Rasterizer<RgbaCanvas>(*this).stroke_circle(cx, cy, radius, thickness, c);
}

void RgbaCanvas::arc(int cx, int cy, int radius, float start_deg, float end_deg, int thickness,
                     render::Color c) {
    raster::Rasterizer<RgbaCanvas>(*this).arc(cx, cy, radius, start_deg, end_deg, thickness, c);
}

void RgbaCanvas::line(int x0, int y0, int x1, int y1, int thickness, render::Color c) {
    raster::Rasterizer<RgbaCanvas>(*this).line(x0, y0, x1, y1, thickness, c);
}

void RgbaCanvas::blit_backdrop(const render::Backdrop& bg, const glass::Rect& src, int dst_x, int dst_y) {
    const auto* img = dynamic_cast<const ImageBackdrop*>(&bg);
    if (img == nullptr) return;
    const auto& px = img->pixels();
    for (int y = 0; y < src.h; ++y) {
        const int sy = src.y + y;
        if (sy < 0 || sy >= img->height()) continue;
        const int dy = dst_y + y;
        if (dy < 0 || dy >= h_) continue;
        for (int x = 0; x < src.w; ++x) {
            const int sx = src.x + x;
            if (sx < 0 || sx >= img->width()) continue;
            const int dx = dst_x + x;
            if (dx < 0 || dx >= w_) continue;
            const std::size_t di = static_cast<std::size_t>(dy) * static_cast<std::size_t>(w_) +
                                   static_cast<std::size_t>(dx);
            const std::size_t si =
                static_cast<std::size_t>(sy) * static_cast<std::size_t>(img->width()) +
                static_cast<std::size_t>(sx);
            px_[di] = glass::blend_over(px_[di], px[si]);
        }
    }
}

bool RgbaCanvas::save_bmp(const std::string& path) const {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (f == nullptr) return false;

    const int row_bytes = w_ * 4;
    const int image_size = row_bytes * h_;
    unsigned char header[54] = {0};
    header[0] = 'B';
    header[1] = 'M';
    const std::uint32_t file_size = 54u + static_cast<std::uint32_t>(image_size);
    std::memcpy(header + 2, &file_size, 4);
    const std::uint32_t offset = 54;
    std::memcpy(header + 10, &offset, 4);
    const std::uint32_t dib = 40;
    std::memcpy(header + 14, &dib, 4);
    std::memcpy(header + 18, &w_, 4);
    std::memcpy(header + 22, &h_, 4);
    const std::uint16_t planes = 1;
    std::memcpy(header + 26, &planes, 2);
    const std::uint16_t bpp = 32;
    std::memcpy(header + 28, &bpp, 2);
    std::memcpy(header + 34, &image_size, 4);
    std::fwrite(header, 1, sizeof header, f);

    std::vector<std::uint8_t> row(static_cast<std::size_t>(row_bytes));
    for (int y = h_ - 1; y >= 0; --y) {  // BMP 自下而上
        for (int x = 0; x < w_; ++x) {
            const std::uint32_t p = px_[static_cast<std::size_t>(y) * static_cast<std::size_t>(w_) +
                                        static_cast<std::size_t>(x)];
            const auto a = static_cast<std::uint8_t>(p >> 24);
            auto r = static_cast<std::uint8_t>((p >> 16) & 0xFF);
            auto g = static_cast<std::uint8_t>((p >> 8) & 0xFF);
            auto b = static_cast<std::uint8_t>(p & 0xFF);
            if (a != 0 && a != 255) {  // 反预乘，BMP 要直通值
                r = static_cast<std::uint8_t>(std::min(255, r * 255 / a));
                g = static_cast<std::uint8_t>(std::min(255, g * 255 / a));
                b = static_cast<std::uint8_t>(std::min(255, b * 255 / a));
            }
            const std::size_t i = static_cast<std::size_t>(x) * 4;
            row[i + 0] = b;
            row[i + 1] = g;
            row[i + 2] = r;
            row[i + 3] = 255;
        }
        std::fwrite(row.data(), 1, row.size(), f);
    }
    std::fclose(f);
    return true;
}

}  // namespace m5sw::host
