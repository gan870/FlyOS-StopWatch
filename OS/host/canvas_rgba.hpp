// canvas_rgba.hpp - 宿主的 Canvas 实现：内存 8888 位图 + 有符号距离场抗锯齿
//
// 只用于 PC 上渲染验收图（host/），不进固件。设备端的实现在 hal/canvas_m5gfx.cpp，
// 两边画出来应当基本一致 —— 因为形状/颜色/排版都来自同一份 ui/ 代码。
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "core/canvas.hpp"

namespace m5sw::host {

class RgbaCanvas final : public render::Canvas {
public:
    RgbaCanvas(int w, int h);

    int width() const override { return w_; }
    int height() const override { return h_; }

    void clear(render::Color c) override;
    void blend_pixel(int x, int y, render::Color c) override;

    void fill_rect(const glass::Rect& r, render::Color c) override;
    void fill_round_rect(const glass::Rect& r, int radius, render::Color c) override;
    void stroke_round_rect(const glass::Rect& r, int radius, int thickness, render::Color c) override;
    void fill_circle(int cx, int cy, int radius, render::Color c) override;
    void stroke_circle(int cx, int cy, int radius, int thickness, render::Color c) override;
    void arc(int cx, int cy, int radius, float start_deg, float end_deg, int thickness,
             render::Color c) override;
    void line(int x0, int y0, int x1, int y1, int thickness, render::Color c) override;
    void blit_backdrop(const render::Backdrop& bg, const glass::Rect& src, int dst_x, int dst_y) override;

    // 把已合成的画面写成 32bpp BMP（不压缩，PowerShell 可直接转 PNG）。
    bool save_bmp(const std::string& path) const;

    // 直接取像素（供背板构造用）。
    std::vector<std::uint32_t>& pixels() { return px_; }

private:
    int w_;
    int h_;
    std::vector<std::uint32_t> px_;  // 预乘 ARGB8888
};

// 宿主端的"已模糊壁纸"。
class ImageBackdrop final : public render::Backdrop {
public:
    ImageBackdrop(std::vector<std::uint32_t> px, int w, int h)
        : px_(std::move(px)), w_(w), h_(h) {}
    const std::vector<std::uint32_t>& pixels() const { return px_; }
    int width() const { return w_; }
    int height() const { return h_; }

private:
    std::vector<std::uint32_t> px_;
    int w_;
    int h_;
};

}  // namespace m5sw::host
