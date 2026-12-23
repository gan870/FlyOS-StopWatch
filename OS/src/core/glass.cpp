#include "core/glass.hpp"

#include <algorithm>
#include <cmath>

namespace m5sw::glass {
namespace {

inline std::uint32_t div_round(std::uint32_t sum, std::uint32_t n) noexcept {
    return (sum + n / 2u) / n;
}

inline int clamp_index(int i, int n) noexcept { return i < 0 ? 0 : (i >= n ? n - 1 : i); }

struct Accum {
    std::uint32_t a = 0, r = 0, g = 0, b = 0;

    void add(Pixel p) noexcept {
        a += p >> 24;
        r += (p >> 16) & 0xFFu;
        g += (p >> 8) & 0xFFu;
        b += p & 0xFFu;
    }
    void sub(Pixel p) noexcept {
        a -= p >> 24;
        r -= (p >> 16) & 0xFFu;
        g -= (p >> 8) & 0xFFu;
        b -= p & 0xFFu;
    }
    Pixel average(std::uint32_t n) const noexcept {
        return (div_round(a, n) << 24) | (div_round(r, n) << 16) | (div_round(g, n) << 8) |
               div_round(b, n);
    }
};

// 单行滑窗模糊：in/out 不重叠使用（调用方用 scratch 做 in）。
void blur_row(const Pixel* in, Pixel* out, int w, int radius) noexcept {
    const auto n = static_cast<std::uint32_t>(2 * radius + 1);
    Accum acc;
    for (int k = -radius; k <= radius; ++k) acc.add(in[clamp_index(k, w)]);

    for (int x = 0; x < w; ++x) {
        out[x] = acc.average(n);
        acc.sub(in[clamp_index(x - radius, w)]);
        acc.add(in[clamp_index(x + radius + 1, w)]);
    }
}

}  // namespace

int half_width_at_row(int y) noexcept {
    const double dy = static_cast<double>(y) - kScreenCenter;
    const double sq = static_cast<double>(kScreenRadius) * kScreenRadius - dy * dy;
    if (sq <= 0.0) return 0;
    return static_cast<int>(std::floor(std::sqrt(sq)));
}

int max_width_for_rows(int y0, int y1) noexcept {
    if (y0 > y1) std::swap(y0, y1);
    // 半宽关于屏心单峰，区间内最小值必在端点。
    const int half = std::min(half_width_at_row(y0), half_width_at_row(y1));
    return half * 2;
}

bool fits_in_circle(const Rect& r, int corner_radius) noexcept {
    if (is_empty(r)) return true;

    const int short_side = std::min(r.w, r.h);
    int cr = corner_radius;
    if (cr < 0) cr = 0;
    if (cr * 2 > short_side) cr = short_side / 2;

    const double x0 = r.x + cr;
    const double x1 = r.x + r.w - 1 - cr;
    const double y0 = r.y + cr;
    const double y1 = r.y + r.h - 1 - cr;
    const double xs[2] = {x0, x1};
    const double ys[2] = {y0, y1};

    for (const double x : xs) {
        for (const double y : ys) {
            const double dx = x - kScreenCenter;
            const double dy = y - kScreenCenter;
            if (std::sqrt(dx * dx + dy * dy) + static_cast<double>(cr) >
                static_cast<double>(kScreenRadius) + 1e-9) {
                return false;
            }
        }
    }
    return true;
}

std::uint32_t mul_unorm(std::uint32_t a, std::uint32_t b) noexcept {
    return (a * b + 127u) / 255u;
}

Pixel premultiply(std::uint8_t a, std::uint8_t r, std::uint8_t g, std::uint8_t b) noexcept {
    const std::uint32_t am = a;
    return (am << 24) | (mul_unorm(r, am) << 16) | (mul_unorm(g, am) << 8) | mul_unorm(b, am);
}

Pixel alpha_scale(Pixel px, std::uint8_t a) noexcept {
    const std::uint32_t m = a;
    return (mul_unorm(px >> 24, m) << 24) | (mul_unorm((px >> 16) & 0xFFu, m) << 16) |
           (mul_unorm((px >> 8) & 0xFFu, m) << 8) | mul_unorm(px & 0xFFu, m);
}

Pixel blend_over(Pixel dst, Pixel src) noexcept {
    const std::uint32_t sa = src >> 24;
    const std::uint32_t ia = 255u - sa;
    auto ch = [ia](std::uint32_t s, std::uint32_t d) noexcept {
        const std::uint32_t v = s + mul_unorm(d, ia);
        return v > 255u ? 255u : v;
    };
    const std::uint32_t a = ch(sa, dst >> 24);
    const std::uint32_t r = ch((src >> 16) & 0xFFu, (dst >> 16) & 0xFFu);
    const std::uint32_t g = ch((src >> 8) & 0xFFu, (dst >> 8) & 0xFFu);
    const std::uint32_t b = ch(src & 0xFFu, dst & 0xFFu);
    return (a << 24) | (r << 16) | (g << 8) | b;
}

bool box_blur(Image img, int radius, Pixel* scratch, int scratch_len) noexcept {
    if (img.px == nullptr || img.w <= 0 || img.h <= 0) return false;
    if (radius <= 0) return true;

    const int need = std::max(img.w, img.h) * 2;
    if (scratch == nullptr || scratch_len < need) return false;

    // 竖直方向的半径不能超过图高；窗口覆盖整图时结果仍是常数，没必要遍历。
    const int rx = std::min(radius, std::max(1, img.w - 1));
    const int ry = std::min(radius, std::max(1, img.h - 1));

    for (int y = 0; y < img.h; ++y) {
        Pixel* row = img.px + static_cast<std::size_t>(y) * static_cast<std::size_t>(img.w);
        std::copy(row, row + img.w, scratch);
        blur_row(scratch, row, img.w, rx);
    }

    for (int x = 0; x < img.w; ++x) {
        for (int y = 0; y < img.h; ++y) {
            scratch[y] = img.px[static_cast<std::size_t>(y) * static_cast<std::size_t>(img.w) +
                                static_cast<std::size_t>(x)];
        }
        blur_row(scratch, scratch + img.h, img.h, ry);  // 临时写到 scratch 后半段
        for (int y = 0; y < img.h; ++y) {
            img.px[static_cast<std::size_t>(y) * static_cast<std::size_t>(img.w) +
                   static_cast<std::size_t>(x)] = scratch[img.h + y];
        }
    }
    return true;
}

bool blur_copy(Image dst, const Image& src, int radius, Pixel* scratch, int scratch_len) noexcept {
    if (dst.px == nullptr || src.px == nullptr) return false;
    if (dst.w != src.w || dst.h != src.h) return false;
    const std::size_t count = static_cast<std::size_t>(src.w) * static_cast<std::size_t>(src.h);
    std::copy(src.px, src.px + count, dst.px);
    return box_blur(dst, radius, scratch, scratch_len);
}

}  // namespace m5sw::glass
