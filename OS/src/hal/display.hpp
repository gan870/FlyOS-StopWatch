// display.hpp - 设备端的渲染后端
//
// 关键教训（踩了很多轮）：pushImage(x,y,w,h,const T* data) 是按 **数据类型** 决定源格式的。
// 传 uint16_t* 会被当成 rgb565_2Byte（2 字节、位序与原生 uint16 不同），
// 而传 lgfx::rgb565_t* 才是 M5GFX 的原生 565。我们自己的打包本来就是原生 565
// （r 在高位、g 居中、b 在低位），所以只要推屏时用对类型即可。
// 之前整屏彩色色带就是因为类型没交代清楚，库按另一套位序去解读了同一块内存。
#pragma once

#include <cstdint>

#include "core/canvas.hpp"

namespace m5sw::hal {

class SpriteBackdrop final : public render::Backdrop {
public:
    std::uint16_t* pixels = nullptr;  // 原生 RGB565
    int w = 0;
    int h = 0;
    bool ready() const { return pixels != nullptr; }
};

class DisplayCanvas final : public render::Canvas {
public:
    bool begin();
    int width() const override { return kSize; }
    int height() const override { return kSize; }

    void clear(render::Color c) override;
    void blend_pixel(int x, int y, render::Color c) override;

    void fill_rect(const glass::Rect& r, render::Color c) override;
    void fill_round_rect(const glass::Rect& r, int radius, render::Color c) override;
    void stroke_round_rect(const glass::Rect& r, int radius, int thickness, render::Color c) override;
    void fill_circle(int cx, int cy, int radius, render::Color c) override;
    bool load_cover(const char* name) override;
    bool load_image(const char* path) override;
    // Copy an already-decoded 466x466 native RGB565 buffer from PSRAM straight to framebuffer
    bool blit_raw_565(const std::uint16_t* pixels);
    // 强制下一帧整屏推送。唤醒/切页后必须调用：
    // 面板 sleep 过之后内容不可信，只推局部会留下大片残影（用户实测到的"点一下才全出来"）。
    void mark_full() {
        d_x0_ = 0;
        d_y0_ = 0;
        d_x1_ = kSize - 1;
        d_y1_ = kSize - 1;
    }
    // 分条带推屏，形成"自上而下揭开"的转场动画（每条都是局部推，不重绘）
    void present_wiped(int steps);
    void present_wiped_h(int steps);
    void present_slide(int dir);  // 整页左右滑入（连贯过渡）  // 横向条带（左右滑动切页用）
    // 开机动画：播放 data/boot/fNNN.565（233x233，2 倍放样铺满）。没有文件返回 false。
    bool play_boot_frames(int max_frames);
    void stroke_circle(int cx, int cy, int radius, int thickness, render::Color c) override;
    void arc(int cx, int cy, int radius, float start_deg, float end_deg, int thickness,
             render::Color c) override;
    void line(int x0, int y0, int x1, int y1, int thickness, render::Color c) override;
    void blit_backdrop(const render::Backdrop& bg, const glass::Rect& src, int dst_x,
                       int dst_y) override;

    bool rebuild_backdrop(std::uint8_t wallpaper);
    const render::Backdrop& backdrop() const { return *backdrop_; }

    void present();

    // 最近一次 present() 里推屏实际耗时（毫秒），用于判断瓶颈在渲染还是总线
    std::uint32_t last_push_ms = 0;

private:
    static constexpr int kSize = glass::kScreenSize;

    // 脏矩形：只有像素真的变了才记录，present() 只推这块区域。
    // QSPI 一帧 434KB 在 40MHz 上要 80ms+，只推变化区就能把交互帧降到 10~30ms。
    void mark_dirty(int x, int y, int w, int h) {
        if (x < d_x0_) d_x0_ = x;
        if (y < d_y0_) d_y0_ = y;
        if (x + w - 1 > d_x1_) d_x1_ = x + w - 1;
        if (y + h - 1 > d_y1_) d_y1_ = y + h - 1;
    }

    int d_x0_ = kSize;
    int d_y0_ = kSize;
    int d_x1_ = -1;
    int d_y1_ = -1;
    unsigned orbit_slot_ = 0xFFFFFFFFu;
    int orbit_x_ = 0;
    std::uint16_t* linebuf_ = nullptr;
    std::uint16_t* cover_cache_[8] = {};  // 封面图缓存（放在 PSRAM，避免每次读文件）
    // 缓存键必须按值保存：load_cover() 里的路径是栈上临时缓冲，
    // 存指针会悬空，导致 strcmp 随机命中同一张图（表现为"永远只显示设置"和残留色块）。
    char cover_cache_key_[8][40] = {};
    int cover_cache_count_ = 0;

    std::uint16_t* fb_ = nullptr;       // 原生 RGB565 帧缓冲（PSRAM）
    std::uint32_t* blur_ = nullptr;     // box_blur 用的 8888 中间缓冲
    std::uint32_t* scratch_ = nullptr;  // 模糊的行/列缓冲
    SpriteBackdrop* backdrop_ = nullptr;
};

}  // namespace m5sw::hal
