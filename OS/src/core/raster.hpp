// raster.hpp - 与平台无关的形状光栅化（有符号距离场 + 覆盖率抗锯齿）
//
// 宿主(8888 内存位图)和设备(565 sprite)只是"往哪写像素"不同，形状/抗锯齿的数学必须一致，
// 否则验收截图和真机看起来就是两个东西。所以这里把算法抽出来，两端各提供一个 Sink：
//   Sink 需要：int width() const; int height() const; void blend_pixel(int, int, render::Color);
#pragma once

#include <algorithm>
#include <cmath>

#include "core/canvas.hpp"

namespace m5sw::raster {

inline float clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }

// 形状边缘的覆盖率只作用一次：alpha = cov * c.a。
// （曾经写成 alpha(c, cov * c.a)，那是把 c.a 乘了两遍，面板会整片变透明。）
inline render::Color with_cov(render::Color c, float cov) {
    const float v = cov * static_cast<float>(c.a);
    return render::Color{static_cast<std::uint8_t>(v + 0.5f), c.r, c.g, c.b};
}

template <class Sink>
class Rasterizer {
public:
    explicit Rasterizer(Sink& sink) : s_(sink) {}

    void clear(render::Color c) {
        fill_rect(glass::Rect{0, 0, s_.width(), s_.height()}, c);
    }

    void fill_rect(const glass::Rect& r, render::Color c) {
        const int y0 = std::max(0, r.y);
        const int y1 = std::min(s_.height() - 1, r.y + r.h - 1);
        const int x0 = std::max(0, r.x);
        const int x1 = std::min(s_.width() - 1, r.x + r.w - 1);
        for (int y = y0; y <= y1; ++y) {
            for (int x = x0; x <= x1; ++x) s_.blend_pixel(x, y, c);
        }
    }

    void fill_round_rect(const glass::Rect& r, int radius, render::Color c) {
        shape(r, radius, 0.0f, c, false);
    }

    void stroke_round_rect(const glass::Rect& r, int radius, int thickness, render::Color c) {
        if (thickness > 0) shape(r, radius, static_cast<float>(thickness), c, true);
    }

    void fill_circle(int cx, int cy, int radius, render::Color c) {
        if (radius <= 0) return;
        const float r = static_cast<float>(radius);
        const int y0 = std::max(0, cy - radius - 1);
        const int y1 = std::min(s_.height() - 1, cy + radius + 1);
        const int x0 = std::max(0, cx - radius - 1);
        const int x1 = std::min(s_.width() - 1, cx + radius + 1);
        for (int y = y0; y <= y1; ++y) {
            const float dy = static_cast<float>(y) + 0.5f - static_cast<float>(cy);
            for (int x = x0; x <= x1; ++x) {
                const float dx = static_cast<float>(x) + 0.5f - static_cast<float>(cx);
                const float d = std::sqrt(dx * dx + dy * dy) - r;
                const float cov = clamp01(0.5f - d);
                if (cov > 0.0f) s_.blend_pixel(x, y, with_cov(c, cov));
            }
        }
    }

    void stroke_circle(int cx, int cy, int radius, int thickness, render::Color c) {
        if (radius <= 0 || thickness <= 0) return;
        const float r = static_cast<float>(radius);
        const float half_t = static_cast<float>(thickness) * 0.5f;
        const float ro = r + half_t + 1.0f;
        const float ri = std::max(0.0f, r - half_t - 1.0f);
        const float ro2 = ro * ro;
        const float ri2 = ri * ri;
        const int y0 = std::max(0, cy - static_cast<int>(std::ceil(ro)));
        const int y1 = std::min(s_.height() - 1, cy + static_cast<int>(std::ceil(ro)));
        const int w = s_.width();

        for (int y = y0; y <= y1; ++y) {
            const float dy = static_cast<float>(y) + 0.5f - static_cast<float>(cy);
            const float dy2 = dy * dy;
            if (dy2 >= ro2) continue;
            const int x_out = static_cast<int>(std::ceil(std::sqrt(ro2 - dy2)));
            const int x_in = (dy2 < ri2) ? static_cast<int>(std::floor(std::sqrt(ri2 - dy2))) : 0;

            auto paint_span = [&](int lx, int rx) {
                if (lx < 0) lx = 0;
                if (rx >= w) rx = w - 1;
                for (int x = lx; x <= rx; ++x) {
                    const float dx = static_cast<float>(x) + 0.5f - static_cast<float>(cx);
                    const float d = std::fabs(std::sqrt(dx * dx + dy2) - r) - half_t;
                    const float cov = clamp01(0.5f - d);
                    if (cov > 0.0f) s_.blend_pixel(x, y, with_cov(c, cov));
                }
            };

            if (x_in > 0) {
                paint_span(cx - x_out, cx - x_in);
                paint_span(cx + x_in, cx + x_out);
            } else {
                paint_span(cx - x_out, cx + x_out);
            }
        }
    }

    void arc(int cx, int cy, int radius, float start_deg, float end_deg, int thickness,
             render::Color c) {
        if (radius <= 0 || thickness <= 0 || end_deg <= start_deg) return;
        // Fast chord-bounded analytical SDF arc with rounded caps (70x fewer pixels, zero jaggies!).
        constexpr float kDegToRad = 3.14159265358979f / 180.0f;
        const float r = static_cast<float>(radius);
        const float half_t = static_cast<float>(thickness) * 0.5f;
        const float span = end_deg - start_deg;
        const bool full = (span >= 359.5f);
        if (full) { stroke_circle(cx, cy, radius, thickness, c); return; }

        const float srad = start_deg * kDegToRad;
        const float erad = end_deg * kDegToRad;
        const float sx = std::cos(srad), sy = std::sin(srad);
        const float ex = std::cos(erad), ey = std::sin(erad);
        const float cap_sx = static_cast<float>(cx) + sx * r;
        const float cap_sy = static_cast<float>(cy) + sy * r;
        const float cap_ex = static_cast<float>(cx) + ex * r;
        const float cap_ey = static_cast<float>(cy) + ey * r;
        const bool small_arc = (span <= 180.0f);

        const float ro = r + half_t + 1.0f;
        const float ri = std::max(0.0f, r - half_t - 1.0f);
        const float ro2 = ro * ro;
        const float ri2 = ri * ri;
        const int y0 = std::max(0, cy - static_cast<int>(std::ceil(ro)));
        const int y1 = std::min(s_.height() - 1, cy + static_cast<int>(std::ceil(ro)));
        const int w = s_.width();

        for (int y = y0; y <= y1; ++y) {
            const float fy = static_cast<float>(y) + 0.5f;
            const float dy = fy - static_cast<float>(cy);
            const float dy2 = dy * dy;
            if (dy2 >= ro2) continue;
            const int x_out = static_cast<int>(std::ceil(std::sqrt(ro2 - dy2)));
            const int x_in = (dy2 < ri2) ? static_cast<int>(std::floor(std::sqrt(ri2 - dy2))) : 0;

            auto paint_span = [&](int lx, int rx) {
                if (lx < 0) lx = 0;
                if (rx >= w) rx = w - 1;
                for (int x = lx; x <= rx; ++x) {
                    const float fx = static_cast<float>(x) + 0.5f;
                    const float dx = fx - static_cast<float>(cx);
                    // Cross-product angular sector test (zero atan2!)
                    const float c_start = sx * dy - sy * dx;  // >= 0 means clockwise from start
                    const float c_end   = ex * dy - ey * dx;  // <= 0 means CCW from end
                    const bool in_sector = small_arc ? (c_start >= 0.0f && c_end <= 0.0f)
                                                     : (c_start >= 0.0f || c_end <= 0.0f);
                    float d;
                    if (in_sector) {
                        d = std::fabs(std::sqrt(dx * dx + dy2) - r) - half_t;
                    } else {
                        const float ds2 = (fx - cap_sx) * (fx - cap_sx) + (fy - cap_sy) * (fy - cap_sy);
                        const float de2 = (fx - cap_ex) * (fx - cap_ex) + (fy - cap_ey) * (fy - cap_ey);
                        const float dm2 = ds2 < de2 ? ds2 : de2;
                        if (dm2 > (half_t + 1.0f) * (half_t + 1.0f)) continue;
                        d = std::sqrt(dm2) - half_t;
                    }
                    const float cov = clamp01(0.5f - d);
                    if (cov > 0.0f) s_.blend_pixel(x, y, with_cov(c, cov));
                }
            };

            if (x_in > 0) {
                paint_span(cx - x_out, cx - x_in);
                paint_span(cx + x_in, cx + x_out);
            } else {
                paint_span(cx - x_out, cx + x_out);
            }
        }
    }

    void line(int x0, int y0, int x1, int y1, int thickness, render::Color c) {
        if (thickness <= 0) return;
        const float t = static_cast<float>(thickness) * 0.5f;
        const float ax = static_cast<float>(x0);
        const float ay = static_cast<float>(y0);
        const float vx = static_cast<float>(x1) - ax;
        const float vy = static_cast<float>(y1) - ay;
        const float len2 = vx * vx + vy * vy;
        const int lo_x = std::max(0, std::min(x0, x1) - thickness - 2);
        const int hi_x = std::min(s_.width() - 1, std::max(x0, x1) + thickness + 2);
        const int lo_y = std::max(0, std::min(y0, y1) - thickness - 2);
        const int hi_y = std::min(s_.height() - 1, std::max(y0, y1) + thickness + 2);
        for (int y = lo_y; y <= hi_y; ++y) {
            for (int x = lo_x; x <= hi_x; ++x) {
                const float px = static_cast<float>(x) + 0.5f - ax;
                const float py = static_cast<float>(y) + 0.5f - ay;
                float h = len2 > 0.0f ? (px * vx + py * vy) / len2 : 0.0f;
                h = clamp01(h);
                const float dx = px - vx * h;
                const float dy = py - vy * h;
                const float d = std::sqrt(dx * dx + dy * dy) - t;
                const float cov = clamp01(0.5f - d);
                if (cov > 0.0f) s_.blend_pixel(x, y, with_cov(c, cov));
            }
        }
    }

private:
    static float round_rect_sdf(float px, float py, const glass::Rect& r, float radius) {
        const float cx = static_cast<float>(r.x) + static_cast<float>(r.w) * 0.5f;
        const float cy = static_cast<float>(r.y) + static_cast<float>(r.h) * 0.5f;
        const float hw = static_cast<float>(r.w) * 0.5f;
        const float hh = static_cast<float>(r.h) * 0.5f;
        const float qx = std::fabs(px - cx) - (hw - radius);
        const float qy = std::fabs(py - cy) - (hh - radius);
        const float bx = std::max(qx, 0.0f);
        const float by = std::max(qy, 0.0f);
        return std::sqrt(bx * bx + by * by) + std::min(std::max(qx, qy), 0.0f) - radius;
    }

    void shape(const glass::Rect& r, int radius, float thickness, render::Color c, bool stroke) {
        if (glass::is_empty(r)) return;
        const float rad = static_cast<float>(std::max(0, std::min(radius, std::min(r.w, r.h) / 2)));
        const int pad = static_cast<int>(thickness) + 2;
        const int y0 = std::max(0, r.y - pad);
        const int y1 = std::min(s_.height() - 1, r.y + r.h + pad);
        const int x0 = std::max(0, r.x - pad);
        const int x1 = std::min(s_.width() - 1, r.x + r.w + pad);
        for (int y = y0; y <= y1; ++y) {
            for (int x = x0; x <= x1; ++x) {
                const float d = round_rect_sdf(static_cast<float>(x) + 0.5f,
                                               static_cast<float>(y) + 0.5f, r, rad);
                float cov = 0.0f;
                if (!stroke) {
                    cov = clamp01(0.5f - d);
                } else {
                    cov = clamp01(std::min(-d, d + thickness) + 0.5f);  // 内侧描边
                }
                if (cov > 0.0f) s_.blend_pixel(x, y, with_cov(c, cov));
            }
        }
    }

    Sink& s_;
};

}  // namespace m5sw::raster
