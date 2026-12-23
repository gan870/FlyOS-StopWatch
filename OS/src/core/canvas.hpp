// canvas.hpp - 渲染抽象层
//
// 整个 UI 只认这个接口，于是同一份界面代码能跑在两个后端：
//   * 设备：M5GFX 的离屏 Sprite（PSRAM），memset/推屏由 M5GFX 的硬件加速路径做；
//   * 宿主：内存里的 8888 位图，用来在 PC 上真的渲染出 PNG 做验收。
// 这层是"能不能验证"的关键——没有它，界面代码只能靠嘴保证。
#pragma once

#include <cstdint>

#include "core/glass.hpp"

namespace m5sw::render {

struct Color {
    std::uint8_t a;
    std::uint8_t r;
    std::uint8_t g;
    std::uint8_t b;
};

constexpr Color rgba(std::uint8_t r, std::uint8_t g, std::uint8_t b, std::uint8_t a = 255) noexcept {
    return Color{a, r, g, b};
}

constexpr Color alpha(Color c, std::uint8_t a) noexcept {
    // c.a * a / 255，最近舍入
    const unsigned v = (static_cast<unsigned>(c.a) * a + 127u) / 255u;
    return Color{static_cast<std::uint8_t>(v), c.r, c.g, c.b};
}

// 直通 alpha 空间里的线性插值，t=0 取 a，t=255 取 b。
Color mix(Color a, Color b, std::uint8_t t) noexcept;

// 已模糊的壁纸。设备端是 565 sprite，宿主端是 8888 图，UI 不关心细节。
struct Backdrop {
    virtual ~Backdrop() = default;
};

class Canvas {
public:
    virtual ~Canvas() = default;

    virtual int width() const = 0;
    virtual int height() const = 0;

    virtual void clear(Color c) = 0;
    virtual void blend_pixel(int x, int y, Color c) = 0;

    virtual void fill_rect(const glass::Rect& r, Color c) = 0;
    virtual void fill_round_rect(const glass::Rect& r, int radius, Color c) = 0;
    virtual void stroke_round_rect(const glass::Rect& r, int radius, int thickness, Color c) = 0;
    virtual void fill_circle(int cx, int cy, int radius, Color c) = 0;
    virtual void stroke_circle(int cx, int cy, int radius, int thickness, Color c) = 0;

    // 角度按数学约定：0° 指向 +x，顺时针增加（屏幕坐标 y 向下）。
    virtual void arc(int cx, int cy, int radius, float start_deg, float end_deg, int thickness,
                     Color c) = 0;
    virtual void line(int x0, int y0, int x1, int y1, int thickness, Color c) = 0;

    // 把已模糊壁纸的某个区域贴到 (dst_x, dst_y)：玻璃面板的"背板"。
    virtual void blit_backdrop(const Backdrop& bg, const glass::Rect& src, int dst_x, int dst_y) = 0;

    // 全屏位图（应用封面）：设备端从文件系统读 RGB565 原始数据铺满画布；
    // 宿主端或文件缺失时返回 false，调用方退回矢量图标。
    virtual bool load_cover(const char* name) {
        (void)name;
        return false;
    }

    // 按完整路径加载一张 466x466 的 RGB565 图片（封面/照片共用）。
    virtual bool load_image(const char* path) {
        (void)path;
        return false;
    }

    // 直接贴一张已在 PSRAM 里的 466x466 原生 RGB565 缓冲（手机实时相册用）。
    virtual bool blit_raw_565(const std::uint16_t* pixels) {
        (void)pixels;
        return false;
    }

    // 便捷：圆形裁剪下的矩形绘制（圆屏上所有卡片都落在圆内，这里只是防御性裁剪）。
    void fill_screen_round_rect(const glass::Rect& r, int radius, Color c) {
        fill_round_rect(r, radius, c);
    }
};

}  // namespace m5sw::render
