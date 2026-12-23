// glass.hpp - 液态玻璃渲染内核（与平台无关，可在 PC 上单元测试）
//
// 目标屏幕：1.75" 圆形 AMOLED，466x466（CO5300, QSPI），触摸 CST820B。
// 液态玻璃不是"半透明色块"：面板必须模糊其背后的壁纸，再叠色、加高光和描边。
// 所以这里提供三件事：
//   1. 圆形屏几何约束（卡片必须落在圆里，否则四角被切掉）；
//   2. 可分离盒式模糊（O(1)/像素，滑窗），用来生成面板背板；
//   3. 预乘 alpha 合成（正确的叠加数学，避免边缘发灰）。
#pragma once

#include <cstddef>
#include <cstdint>

namespace m5sw::glass {

inline constexpr int kScreenSize = 466;
inline constexpr int kScreenRadius = 233;                         // 466 / 2
inline constexpr double kScreenCenter = (kScreenSize - 1) / 2.0;  // 232.5

struct Rect {
    int x, y, w, h;
};

constexpr bool is_empty(const Rect& r) noexcept { return r.w <= 0 || r.h <= 0; }
constexpr bool contains(const Rect& r, int x, int y) noexcept {
    return x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h;
}
constexpr Rect inset(const Rect& r, int d) noexcept { return {r.x + d, r.y + d, r.w - 2 * d, r.h - 2 * d}; }

// 该扫描行上圆内可用的半宽（像素）。圆外返回 0。
int half_width_at_row(int y) noexcept;

// [y0, y1] 这段行里最窄处决定的可用整宽：卡片横跨这些行时必须不超过它。
int max_width_for_rows(int y0, int y1) noexcept;

// 水平居中放置一个宽 w 的元素。
constexpr int center_horizontally(int w) noexcept { return (kScreenSize - w) / 2; }

// 圆角矩形是否完整落在圆屏内。
// 圆角矩形的边界由 4 段圆弧组成，所以只需检查 4 个圆角圆心到屏心的距离 + 圆角半径；
// 这比"检查 4 个直角点"严谨，直角点在内接方形的对角处会误判。
bool fits_in_circle(const Rect& r, int corner_radius) noexcept;

// 预乘 alpha 的 ARGB8888。
using Pixel = std::uint32_t;

struct Image {
    Pixel* px;
    int w;
    int h;
};

// 乘后按最近舍入：round(a * b / 255)。位运算取近似会在玻璃描边上显出阶梯。
std::uint32_t mul_unorm(std::uint32_t a, std::uint32_t b) noexcept;

Pixel premultiply(std::uint8_t a, std::uint8_t r, std::uint8_t g, std::uint8_t b) noexcept;
Pixel alpha_scale(Pixel px, std::uint8_t a) noexcept;
Pixel blend_over(Pixel dst, Pixel src) noexcept;

// 可分离盒式模糊，边缘像素做边缘延拓（clamp），保证面板四角不出现黑边。
// scratch 由调用方提供（长度需 >= max(w, h) * 2），设备上复用 PSRAM 里的一行/一列缓冲。
// 返回 false 表示参数非法或 scratch 不足。
bool box_blur(Image img, int radius, Pixel* scratch, int scratch_len) noexcept;

// 把 src 拷进 dst（尺寸需一致）再模糊，得到玻璃面板的背板。
bool blur_copy(Image dst, const Image& src, int radius, Pixel* scratch, int scratch_len) noexcept;

}  // namespace m5sw::glass
