#include "hal/display.hpp"

#include <M5Unified.h>

#include <LittleFS.h>

#include <algorithm>
#include <cstring>
#include <cstdio>

#include "core/glass.hpp"
#include "core/raster.hpp"
#include "ui/theme.hpp"
#include "ui/widgets.hpp"

namespace m5sw::hal {
namespace {

// 面板比 UI 大一圈（实测 468x468，UI 圆 466）。
// x 起点取偶数：QSPI 面板按 32 位（2 像素）为单位写，奇数起点会整行错位。
constexpr int kPanelOffsetX = 0;
int panel_offset_y() {
    const int dy = (M5.Display.height() - glass::kScreenSize) / 2;
    return dy < 0 ? 0 : dy;
}

inline std::uint32_t expand565(std::uint16_t v) {
    const std::uint32_t r = (v >> 11) & 0x1F;
    const std::uint32_t g = (v >> 5) & 0x3F;
    const std::uint32_t b = v & 0x1F;
    return 0xFF000000u | (((r << 3) | (r >> 2)) << 16) | (((g << 2) | (g >> 4)) << 8) |
           ((b << 3) | (b >> 2));
}
inline std::uint16_t pack565(std::uint32_t p) {
    return static_cast<std::uint16_t>((((p >> 19) & 0x1F) << 11) | (((p >> 10) & 0x3F) << 5) |
                                      ((p >> 3) & 0x1F));
}

}  // namespace

bool DisplayCanvas::begin() {
    fb_ = static_cast<std::uint16_t*>(ps_malloc(sizeof(std::uint16_t) * kSize * kSize));
    backdrop_ = new SpriteBackdrop();
    backdrop_->w = kSize;
    backdrop_->h = kSize;
    if (!fb_) {
        Serial.printf("[m5sw] canvas alloc failed fb=%p\n", fb_);
        return false;
    }
    memset(fb_, 0, sizeof(std::uint16_t) * kSize * kSize);
    return true;
}

void DisplayCanvas::clear(render::Color c) {
    // 不透明整屏填充走标准库批量写：逐像素虚调用是帧率大头
    if (c.a >= 255) {
        const auto px =
            static_cast<std::uint16_t>(((c.r >> 3) << 11) | ((c.g >> 2) << 5) | (c.b >> 3));
        bool changed = false;
        for (std::size_t i = 0; i < static_cast<std::size_t>(kSize) * kSize; ++i) {
            if (fb_[i] != px) {
                fb_[i] = px;
                changed = true;
            }
        }
        if (changed) mark_dirty(0, 0, kSize, kSize);
        return;
    }
    raster::Rasterizer<DisplayCanvas>(*this).clear(c);
}

void DisplayCanvas::blend_pixel(int x, int y, render::Color c) {
    if (c.a == 0 || x < 0 || y < 0 || x >= kSize || y >= kSize) return;
    std::uint16_t& dst = fb_[y * kSize + x];
    std::uint16_t next = dst;
    if (c.a >= 255) {
        next = static_cast<std::uint16_t>(((c.r >> 3) << 11) | ((c.g >> 2) << 5) | (c.b >> 3));
    } else {
        const int a = c.a;
        const int ia = 255 - a;
        const int dr = (((dst >> 11) & 0x1F) * 255) / 31;
        const int dg = (((dst >> 5) & 0x3F) * 255) / 63;
        const int db = ((dst & 0x1F) * 255) / 31;
        const int r = (c.r * a + dr * ia) / 255;
        const int g = (c.g * a + dg * ia) / 255;
        const int b = (c.b * a + db * ia) / 255;
        next = static_cast<std::uint16_t>(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
    }
    if (next != dst) {
        dst = next;
        mark_dirty(x, y, 1, 1);
    }
}

void DisplayCanvas::fill_rect(const glass::Rect& r, render::Color c) {
    if (c.a >= 255) {  // 不透明矩形同样走快路径（整屏背景就是这一条）
        const int y0 = std::max(0, r.y);
        const int y1 = std::min(kSize - 1, r.y + r.h - 1);
        const int x0 = std::max(0, r.x);
        const int x1 = std::min(kSize - 1, r.x + r.w - 1);
        if (x1 < x0 || y1 < y0) return;
        const auto px =
            static_cast<std::uint16_t>(((c.r >> 3) << 11) | ((c.g >> 2) << 5) | (c.b >> 3));
        for (int y = y0; y <= y1; ++y) {
            std::uint16_t* row = fb_ + static_cast<std::size_t>(y) * kSize;
            bool changed = false;
            for (int x = x0; x <= x1; ++x) {
                if (row[x] != px) {
                    row[x] = px;
                    changed = true;
                }
            }
            if (changed) mark_dirty(x0, y, x1 - x0 + 1, 1);
        }
        return;
    }
    raster::Rasterizer<DisplayCanvas>(*this).fill_rect(r, c);
}
void DisplayCanvas::fill_round_rect(const glass::Rect& r, int radius, render::Color c) {
    // Hybrid fast path: interior flat rows write solid RGB565 spans; rounded corner rows apply
    // sub-pixel SDF anti-aliasing ONLY on the corner arcs (silky smooth corners + blazing fast!).
    if (c.a >= 255 && r.w > 0 && r.h > 0) {
        const auto px =
            static_cast<std::uint16_t>(((c.r >> 3) << 11) | ((c.g >> 2) << 5) | (c.b >> 3));
        const int rad = std::max(0, std::min(radius, std::min(r.w, r.h) / 2));
        const float frad = static_cast<float>(rad);
        const float fcx = static_cast<float>(r.x) + static_cast<float>(r.w) * 0.5f;
        const float fcy = static_cast<float>(r.y) + static_cast<float>(r.h) * 0.5f;
        const float hw = static_cast<float>(r.w) * 0.5f;
        const float hh = static_cast<float>(r.h) * 0.5f;

        const int y0 = std::max(0, r.y);
        const int y1 = std::min(kSize - 1, r.y + r.h - 1);
        for (int y = y0; y <= y1; ++y) {
            const int dy = y - r.y;
            const bool in_corner = (dy <= rad) || (dy >= r.h - rad - 1);
            std::uint16_t* row = fb_ + static_cast<std::size_t>(y) * kSize;

            if (!in_corner) {
                const int x0 = std::max(0, r.x);
                const int x1 = std::min(kSize - 1, r.x + r.w - 1);
                if (x1 < x0) continue;
                bool changed = false;
                for (int x = x0; x <= x1; ++x) {
                    if (row[x] != px) { row[x] = px; changed = true; }
                }
                if (changed) mark_dirty(x0, y, x1 - x0 + 1, 1);
                continue;
            }

            // Corner band: anti-alias left & right corner edges (~rad+2 px), solid fill in middle.
            const float py = static_cast<float>(y) + 0.5f;
            const float qy = std::fabs(py - fcy) - (hh - frad);
            const int span_x0 = std::max(0, r.x - 1);
            const int span_x1 = std::min(kSize - 1, r.x + r.w);
            const int mid_l = std::max(span_x0, r.x + rad + 1);
            const int mid_r = std::min(span_x1, r.x + r.w - rad - 2);

            auto aa_pixel = [&](int x) {
                const float qx = std::fabs(static_cast<float>(x) + 0.5f - fcx) - (hw - frad);
                const float bx = std::max(qx, 0.0f);
                const float by = std::max(qy, 0.0f);
                const float d = std::sqrt(bx * bx + by * by) + std::min(std::max(qx, qy), 0.0f) - frad;
                const float cov = raster::clamp01(0.5f - d);
                if (cov >= 0.996f) {
                    if (row[x] != px) { row[x] = px; mark_dirty(x, y, 1, 1); }
                } else if (cov > 0.004f) {
                    blend_pixel(x, y, raster::with_cov(c, cov));
                }
            };

            if (mid_l <= mid_r) {
                for (int x = span_x0; x < mid_l; ++x) aa_pixel(x);
                bool changed = false;
                for (int x = mid_l; x <= mid_r; ++x) {
                    if (row[x] != px) { row[x] = px; changed = true; }
                }
                if (changed) mark_dirty(mid_l, y, mid_r - mid_l + 1, 1);
                for (int x = mid_r + 1; x <= span_x1; ++x) aa_pixel(x);
            } else {
                for (int x = span_x0; x <= span_x1; ++x) aa_pixel(x);
            }
        }
        return;
    }
    raster::Rasterizer<DisplayCanvas>(*this).fill_round_rect(r, radius, c);
}
void DisplayCanvas::stroke_round_rect(const glass::Rect& r, int radius, int thickness,
                                      render::Color c) {
    raster::Rasterizer<DisplayCanvas>(*this).stroke_round_rect(r, radius, thickness, c);
}
void DisplayCanvas::fill_circle(int cx, int cy, int radius, render::Color c) {
    if (c.a >= 255 && radius > 0) {
        // Fast anti-aliased solid circle: solid interior span + 2px AA edge pixels only!
        const auto px =
            static_cast<std::uint16_t>(((c.r >> 3) << 11) | ((c.g >> 2) << 5) | (c.b >> 3));
        const float fr = static_cast<float>(radius);
        const int y0 = std::max(0, cy - radius - 1);
        const int y1 = std::min(kSize - 1, cy + radius + 1);
        for (int y = y0; y <= y1; ++y) {
            const float dy = static_cast<float>(y) + 0.5f - static_cast<float>(cy);
            const float ady = std::fabs(dy);
            std::uint16_t* row = fb_ + static_cast<std::size_t>(y) * kSize;
            if (ady >= fr + 1.0f) continue;
            const float span = ady < fr ? std::sqrt(fr * fr - dy * dy) : 0.0f;
            const int inner = (ady < fr - 1.0f) ? static_cast<int>(std::sqrt((fr - 1.0f) * (fr - 1.0f) - dy * dy)) : -1;
            const int outer_l = std::max(0, cx - static_cast<int>(std::ceil(span)) - 2);
            const int outer_r = std::min(kSize - 1, cx + static_cast<int>(std::ceil(span)) + 2);
            auto aa = [&](int x) {
                const float dx = static_cast<float>(x) + 0.5f - static_cast<float>(cx);
                const float cov = raster::clamp01(0.5f - (std::sqrt(dx * dx + dy * dy) - fr));
                if (cov >= 0.996f) {
                    if (row[x] != px) { row[x] = px; mark_dirty(x, y, 1, 1); }
                } else if (cov > 0.004f) {
                    blend_pixel(x, y, raster::with_cov(c, cov));
                }
            };
            if (inner > 1) {
                const int il = std::max(outer_l, cx - inner);
                const int ir = std::min(outer_r, cx + inner);
                for (int x = outer_l; x < il; ++x) aa(x);
                bool changed = false;
                for (int x = il; x <= ir; ++x) {
                    if (row[x] != px) { row[x] = px; changed = true; }
                }
                if (changed) mark_dirty(il, y, ir - il + 1, 1);
                for (int x = ir + 1; x <= outer_r; ++x) aa(x);
            } else {
                for (int x = outer_l; x <= outer_r; ++x) aa(x);
            }
        }
        return;
    }
    raster::Rasterizer<DisplayCanvas>(*this).fill_circle(cx, cy, radius, c);
}
void DisplayCanvas::stroke_circle(int cx, int cy, int radius, int thickness, render::Color c) {
    raster::Rasterizer<DisplayCanvas>(*this).stroke_circle(cx, cy, radius, thickness, c);
}
void DisplayCanvas::arc(int cx, int cy, int radius, float start_deg, float end_deg, int thickness,
                        render::Color c) {
    raster::Rasterizer<DisplayCanvas>(*this).arc(cx, cy, radius, start_deg, end_deg, thickness, c);
}
void DisplayCanvas::line(int x0, int y0, int x1, int y1, int thickness, render::Color c) {
    raster::Rasterizer<DisplayCanvas>(*this).line(x0, y0, x1, y1, thickness, c);
}

void DisplayCanvas::blit_backdrop(const render::Backdrop& bg, const glass::Rect& src, int dst_x,
                                  int dst_y) {
    const auto* bd = static_cast<const SpriteBackdrop*>(&bg);
    if (bd->pixels == nullptr) return;
    for (int y = 0; y < src.h; ++y) {
        const int sy = src.y + y;
        const int dy = dst_y + y;
        if (sy < 0 || sy >= kSize || dy < 0 || dy >= kSize) continue;
        int x0 = src.x;
        int dx0 = dst_x;
        int w = src.w;
        if (x0 < 0) {
            dx0 -= x0;
            w += x0;
            x0 = 0;
        }
        if (dx0 < 0) {
            x0 -= dx0;
            w += dx0;
            dx0 = 0;
        }
        w = std::min(w, std::min(kSize - x0, kSize - dx0));
        if (w <= 0) continue;
        memcpy(fb_ + static_cast<std::size_t>(dy) * kSize + dx0,
               bd->pixels + static_cast<std::size_t>(sy) * kSize + x0,
               static_cast<std::size_t>(w) * sizeof(std::uint16_t));
    }
}

// 开机动画：把 233x233 的 RGB565 帧按 2 倍最近邻放大铺满屏幕。
// 视频是离线转好的原始像素，设备端零解码 —— 这是唯一能在 S3 上跑动的做法。
bool DisplayCanvas::play_boot_frames(int max_frames) {
    static std::uint16_t row[233];
    bool drew_any = false;
    for (int i = 0; i < max_frames; ++i) {
        char path[32];
        snprintf(path, sizeof path, "/boot/f%03d.565", i);
        File f = LittleFS.open(path, "r");
        if (!f) break;
        bool ok = true;
        for (int sy = 0; sy < 233 && ok; ++sy) {
            if (f.read(reinterpret_cast<std::uint8_t*>(row), sizeof row) != sizeof row) {
                ok = false;
                break;
            }
            std::uint16_t* d0 = fb_ + static_cast<std::size_t>(sy * 2) * kSize;
            std::uint16_t* d1 = d0 + kSize;
            for (int sx = 0; sx < 233; ++sx) {
                const std::uint16_t v = row[sx];
                d0[sx * 2] = v;
                d0[sx * 2 + 1] = v;
                d1[sx * 2] = v;
                d1[sx * 2 + 1] = v;
            }
        }
        f.close();
        if (!ok) break;
        d_x0_ = 0;
        d_y0_ = 0;
        d_x1_ = kSize - 1;
        d_y1_ = kSize - 1;
        present();
        drew_any = true;
    }
    return drew_any;
}

// 横向条带推屏：左右滑动切页时产生"擦除揭开"的过渡，比硬切顺
void DisplayCanvas::present_wiped_h(int steps) {
    if (steps < 2) {
        present();
        return;
    }
    const int band = (kSize + steps - 1) / steps;
    for (int i = 0; i < steps; ++i) {
        int x0 = i * band;
        int w = std::min(band, kSize - x0);
        if (w <= 0) break;
        if (x0 & 1) {  // QSPI 需要偶数 x
            --x0;
            ++w;
            if (x0 + w > kSize) w = kSize - x0;
        }
        if (w & 1) --w;
        if (w <= 0) continue;
        for (int y = 0; y < kSize; ++y) {
            memcpy(linebuf_ + static_cast<std::size_t>(y) * w,
                   fb_ + static_cast<std::size_t>(y) * kSize + x0,
                   static_cast<std::size_t>(w) * sizeof(std::uint16_t));
        }
        M5.Display.startWrite();
        M5.Display.pushImage(kPanelOffsetX + x0, panel_offset_y(), w, kSize,
                             reinterpret_cast<const lgfx::rgb565_t*>(linebuf_));
        M5.Display.endWrite();
    }
    d_x0_ = kSize;
    d_y0_ = kSize;
    d_x1_ = -1;
    d_y1_ = -1;
}

// 整页滑入过渡：把已画好的这一帧按水平偏移依次推出去，
// 观感是"新页面从一侧推进来"，是一段连贯动画（而不是分条擦除）。
void DisplayCanvas::present_slide(int dir) {
    constexpr size_t kBytes = static_cast<size_t>(kSize) * kSize * sizeof(std::uint16_t);
    if (linebuf_ == nullptr) {
        linebuf_ = static_cast<std::uint16_t*>(ps_malloc(kBytes));
    }
    if (linebuf_ == nullptr) {
        mark_full();
        present();
        return;
    }
    // 备份当前帧（linebuf_ 此时没被占用）
    memcpy(linebuf_, fb_, kBytes);

    // 偏移序列：越靠前越偏，最后一帧归位
    // 缓出曲线 4 帧（≈165ms）：整页滑动必然每帧全屏更新，帧数太多反而显慢。
    // 起步大位移制造"快速滑入"感，最后一帧贴位，主观上比 6 帧更利落。
    // 8 帧二次缓出（总位移 220px）：帧数多一档，观感明显更连续
    // Snappy 3-frame ease-out slide (~85ms total instead of 320ms!)
    static constexpr int kOffsets[] = {140, 36, 0};
    for (int off : kOffsets) {
        const int dx = (dir > 0) ? off : -off;
        for (int y = 0; y < kSize; ++y) {
            const std::uint16_t* src = linebuf_ + static_cast<size_t>(y) * kSize;
            std::uint16_t* dst = fb_ + static_cast<size_t>(y) * kSize;
            const int lead = dx >= 0 ? dx : 0;                 // 右侧空出的列
            const int head = dx >= 0 ? 0 : -dx;                // 左侧空出的列
            const int span = kSize - (dx >= 0 ? dx : -dx);
            if (span <= 0) {
                memset(dst, 0, kSize * sizeof(std::uint16_t));
                continue;
            }
            if (lead > 0) memset(dst, 0, static_cast<size_t>(lead) * sizeof(std::uint16_t));
            memcpy(dst + lead, src + head, static_cast<size_t>(span) * sizeof(std::uint16_t));
            if (head > 0) memset(dst + kSize - head, 0, static_cast<size_t>(head) * sizeof(std::uint16_t));
        }
        mark_full();
        present();
    }
}
bool DisplayCanvas::blit_raw_565(const std::uint16_t* pixels) {
    if (!pixels || !fb_) return false;
    constexpr size_t kBytes = static_cast<size_t>(kSize) * kSize * sizeof(std::uint16_t);
    memcpy(fb_, pixels, kBytes);
    mark_full();
    return true;
}

bool DisplayCanvas::load_cover(const char* name) {
    if (name == nullptr || name[0] == '\0') return false;
    char path[40];
    snprintf(path, sizeof path, "/icons/%s.565", name);
    return load_image(path);
}

bool DisplayCanvas::load_image(const char* path) {
    if (path == nullptr || path[0] == '\0') return false;
    constexpr size_t kBytes = static_cast<size_t>(kSize) * kSize * sizeof(std::uint16_t);

    // 1) 先查缓存：第一次从 flash 读要 ~150ms（用户能明显感到卡），之后必须命中
    for (int i = 0; i < cover_cache_count_; ++i) {
        if (cover_cache_key_[i][0] == '\0') continue;
        if (strcmp(cover_cache_key_[i], path) != 0) continue;
        memcpy(fb_, cover_cache_[i], kBytes);
        d_x0_ = 0;
        d_y0_ = 0;
        d_x1_ = kSize - 1;
        d_y1_ = kSize - 1;
        return true;
    }

    // 2) 未命中：读文件，顺带存进缓存
    File f = LittleFS.open(path, "r");
    if (!f) return false;
    if (static_cast<size_t>(f.size()) != kBytes) {
        f.close();
        return false;
    }
    // 先读到 fb_（必然成功），再决定是否额外拷一份到缓存
    const size_t got = f.read(reinterpret_cast<std::uint8_t*>(fb_), kBytes);
    f.close();
    if (got != kBytes) return false;

    if (cover_cache_count_ < 8) {
        auto* slot = static_cast<std::uint16_t*>(ps_malloc(kBytes));
        if (slot != nullptr) {
            memcpy(slot, fb_, kBytes);
            cover_cache_[cover_cache_count_] = slot;
            snprintf(cover_cache_key_[cover_cache_count_],
                     sizeof cover_cache_key_[cover_cache_count_], "%s", path);
            ++cover_cache_count_;
        }
    }
    // 整屏换图：标记全屏脏，present() 整帧推出去
    d_x0_ = 0;
    d_y0_ = 0;
    d_x1_ = kSize - 1;
    d_y1_ = kSize - 1;
    return true;
}

void DisplayCanvas::present_wiped(int steps) {
    if (steps < 2) {
        present();
        return;
    }
    // 整帧已被画好，这里只是分条带推进去 —— 每条都是局部推，很便宜
    const int band = (kSize + steps - 1) / steps;
    for (int i = 0; i < steps; ++i) {
        const int y0 = i * band;
        const int h = std::min(band, kSize - y0);
        if (h <= 0) break;
        M5.Display.startWrite();
        M5.Display.pushImage(kPanelOffsetX, panel_offset_y() + y0, kSize, h,
                             reinterpret_cast<const lgfx::rgb565_t*>(
                                 fb_ + static_cast<std::size_t>(y0) * kSize));
        M5.Display.endWrite();
        delay(2);
    }
    d_x0_ = kSize;
    d_y0_ = kSize;
    d_x1_ = -1;
    d_y1_ = -1;
}

bool DisplayCanvas::rebuild_backdrop(std::uint8_t wallpaper) {
    // 纯色扁平风格不再需要"模糊背板"，这里保留接口但什么都不用做
    (void)wallpaper;
    return true;
}

void DisplayCanvas::present() {
    // 局部推屏：只把"真的有像素变化"的矩形发给面板。
    // 坐标必须严格：x 偶数（QSPI 2 像素对齐），且不允许任何 clamp ——
    // 上一版就是因为对 y 做了 clamp，画面整体错位，才出现"显示严重问题"。
    if (d_x1_ < d_x0_ || d_y1_ < d_y0_) {
        last_push_ms = 0;
        return;  // 没有任何像素变化，不占总线
    }

    int x0 = d_x0_ & ~1;
    int w = d_x1_ - x0 + 1;
    if (w & 1) ++w;
    if (x0 + w > kSize) w = kSize - x0;
    int y0 = d_y0_;
    int h = d_y1_ - y0 + 1;
    if (y0 + h > kSize) h = kSize - y0;
    if (w <= 0 || h <= 0) {
        last_push_ms = 0;
        return;
    }

    const bool full = (x0 == 0 && w == kSize && y0 == 0 && h == kSize);
    const std::uint16_t* src = nullptr;
    if (full) {
        src = fb_;  // 整帧直接用原缓冲，省一次拷贝
    } else {
        if (linebuf_ == nullptr) {
            linebuf_ =
                static_cast<std::uint16_t*>(ps_malloc(sizeof(std::uint16_t) * kSize * kSize));
            if (linebuf_ == nullptr) return;
        }
        for (int y = 0; y < h; ++y) {
            memcpy(linebuf_ + static_cast<std::size_t>(y) * w,
                   fb_ + static_cast<std::size_t>(y0 + y) * kSize + x0,
                   static_cast<std::size_t>(w) * sizeof(std::uint16_t));
        }
        src = linebuf_;
    }

    d_x0_ = kSize;
    d_y0_ = kSize;
    d_x1_ = -1;
    d_y1_ = -1;

    // 类型必须是 lgfx::rgb565_t（uint16_t* 会被当成另一种位序 → 整屏彩色色带）。
    const std::uint32_t t0 = millis();
    M5.Display.startWrite();
    M5.Display.pushImage(kPanelOffsetX + x0, panel_offset_y() + y0, w, h,
                         reinterpret_cast<const lgfx::rgb565_t*>(src));
    M5.Display.endWrite();
    last_push_ms = millis() - t0;
}

}  // namespace m5sw::hal
