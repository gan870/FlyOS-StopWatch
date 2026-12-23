#include "ui/widgets.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "core/glass.hpp"
#if defined(ARDUINO)
#include <lgfx/utility/lgfx_qrcode.h>
#else
#include "core/qr_encode.hpp"
#endif

namespace m5sw::ui {
namespace {

constexpr float kPi = 3.14159265358979f;

inline render::Color card_color() { return theme::kCard; }

}  // namespace

int round_rect_inset_at(int radius, int rect_height, int dy) {
    if (radius <= 0 || rect_height <= 0) return 0;
    const int half_h = std::max(1, (rect_height - 1) / 2);
    const int from_center = dy - (rect_height - 1) / 2;
    const int k = std::abs(from_center) - (half_h - radius);
    if (k <= 0) return 0;
    const int rad = std::min(radius, half_h);
    if (k >= rad) return rad;
    const float r = static_cast<float>(rad);
    const float kk = static_cast<float>(k);
    return static_cast<int>(std::lround(r - std::sqrt(r * r - kk * kk)));
}

void glass_shadow(const Ui& ui, const glass::Rect& r, int radius) {
    (void)ui;
    (void)r;
    (void)radius;
}

void tonal_card(const Ui& ui, const glass::Rect& r, int radius, render::Color fill) {
    ui.cv.fill_round_rect(r, radius, fill);
}

void glass_panel(const Ui& ui, const glass::Rect& r, int radius, render::Color tint) {
    // Authentic Material 3 Dark: clean opaque tonal elevation, NO harsh grey border!
    render::Color base = card_color();
    if (tint.a > 0) {
        base = render::mix(base, render::rgba(tint.r, tint.g, tint.b), tint.a);
    }
    ui.cv.fill_round_rect(r, radius, base);
}

void accent_panel(const Ui& ui, const glass::Rect& r, int radius, render::Color accent) {
    ui.cv.fill_round_rect(r, radius, render::mix(theme::kCardHigh, accent, 80));
}

void draw_battery(const Ui& ui, int x, int y, int h, std::uint8_t pct, bool charging) {
    const int w = h * 2;
    const render::Color col =
        charging ? theme::kGood : (pct <= 20 ? theme::kDanger : theme::kTextPrimary);
    ui.cv.stroke_round_rect(glass::Rect{x, y, w, h}, 3, 2, render::alpha(col, 210));
    ui.cv.fill_round_rect(glass::Rect{x + w + 1, y + h / 3, 2, std::max(2, h / 3)}, 1,
                          render::alpha(col, 210));
    const int inner_w = std::max(0, w - 6);
    const int fill = inner_w * std::min<int>(100, pct) / 100;
    if (fill > 0) {
        ui.cv.fill_round_rect(glass::Rect{x + 3, y + 3, fill, std::max(2, h - 6)}, 1, col);
    }
}

void draw_signal_bars(const Ui& ui, int x, int y, int h, std::int16_t rssi) {
    int level = 0;
    if (rssi >= -55) level = 4;
    else if (rssi >= -67) level = 3;
    else if (rssi >= -78) level = 2;
    else if (rssi >= -88) level = 1;
    for (int i = 0; i < 4; ++i) {
        const int bh = std::max(4, h * (i + 1) / 4);
        const render::Color col =
            i < level ? theme::kAccent : render::alpha(theme::kTextMuted, 80);
        ui.cv.fill_round_rect(glass::Rect{x + i * 5, y + h - bh, 3, bh}, 1, col);
    }
}

void draw_weather_icon(const Ui& ui, int cx, int cy, int size, std::uint8_t code) {
    auto& cv = ui.cv;
    const int r = size / 2;
    const render::Color sun_col = render::rgba(255, 210, 82);
    const render::Color cloud_light = render::rgba(222, 229, 238);
    const render::Color cloud_mid = render::rgba(176, 188, 204);
    const render::Color rain_col = render::rgba(116, 198, 255);
    const render::Color bolt_col = render::rgba(255, 224, 102);

    auto draw_cloud = [&](int ox, int oy, int cw, render::Color c) {
        const int base_h = std::max(6, cw * 34 / 100);
        cv.fill_round_rect(glass::Rect{ox - cw / 2, oy, cw, base_h}, base_h / 2, c);
        cv.fill_circle(ox - cw / 6, oy, cw * 24 / 100, c);
        cv.fill_circle(ox + cw / 8, oy - cw * 4 / 100, cw * 28 / 100, c);
    };

    switch (code) {
        case 0: {  // Sunny
            const int core = std::max(6, r * 48 / 100);
            cv.fill_circle(cx, cy, core, sun_col);
            const int th = std::max(2, size / 14);
            for (int i = 0; i < 8; ++i) {
                const float a = static_cast<float>(i) * 45.0f * kPi / 180.0f;
                cv.line(cx + static_cast<int>(std::cos(a) * (r * 0.68f)),
                        cy + static_cast<int>(std::sin(a) * (r * 0.68f)),
                        cx + static_cast<int>(std::cos(a) * (r * 0.94f)),
                        cy + static_cast<int>(std::sin(a) * (r * 0.94f)), th, sun_col);
            }
            break;
        }
        case 1: {  // Partly cloudy
            const int sx = cx + r * 30 / 100;
            const int sy = cy - r * 28 / 100;
            cv.fill_circle(sx, sy, std::max(5, r * 38 / 100), sun_col);
            draw_cloud(cx - r * 6 / 100, cy + r * 2 / 100, size * 74 / 100, cloud_light);
            break;
        }
        case 2: {  // Cloudy
            draw_cloud(cx + r * 14 / 100, cy - r * 16 / 100, size * 56 / 100, cloud_mid);
            draw_cloud(cx - r * 6 / 100, cy + r * 6 / 100, size * 74 / 100, cloud_light);
            break;
        }
        case 3: {  // Rain
            draw_cloud(cx, cy - r * 12 / 100, size * 76 / 100, cloud_mid);
            const int th = std::max(2, size / 16);
            for (int i = -1; i <= 1; ++i) {
                const int rx = cx + i * (r * 34 / 100);
                cv.line(rx, cy + r * 34 / 100, rx - r * 14 / 100, cy + r * 74 / 100, th, rain_col);
            }
            break;
        }
        case 4: {  // Storm
            draw_cloud(cx, cy - r * 16 / 100, size * 76 / 100, cloud_mid);
            const int th = std::max(2, size / 14);
            cv.line(cx + 2, cy + r * 20 / 100, cx - r * 16 / 100, cy + r * 52 / 100, th, bolt_col);
            cv.line(cx - r * 16 / 100, cy + r * 52 / 100, cx + r * 10 / 100, cy + r * 52 / 100, th, bolt_col);
            cv.line(cx + r * 10 / 100, cy + r * 52 / 100, cx - r * 10 / 100, cy + r * 86 / 100, th, bolt_col);
            break;
        }
        case 5: {  // Snow
            draw_cloud(cx, cy - r * 12 / 100, size * 76 / 100, cloud_light);
            const int dot_r = std::max(2, size / 16);
            for (int i = -1; i <= 1; ++i) {
                cv.fill_circle(cx + i * (r * 34 / 100), cy + r * (i == 0 ? 64 : 44) / 100,
                               dot_r, render::rgba(235, 245, 255));
            }
            break;
        }
        case 6: {  // Fog
            const int th = std::max(2, size / 11);
            for (int i = -1; i <= 1; ++i) {
                const int w = i == 0 ? r * 82 / 100 : r * 62 / 100;
                const int y = cy + i * (r * 36 / 100);
                cv.line(cx - w, y, cx + w, y, th, cloud_mid);
            }
            break;
        }
        default: {  // Night clear crescent
            cv.fill_circle(cx, cy, r * 64 / 100, render::rgba(218, 228, 255));
            cv.fill_circle(cx + r * 28 / 100, cy - r * 20 / 100, r * 56 / 100, theme::kBg);
            break;
        }
    }
}

void draw_icon(const Ui& ui, int cx, int cy, int size, IconId id, render::Color col) {
    auto& cv = ui.cv;
    const int h = size / 2;
    const int th = std::max(2, size / 10);
    switch (id) {
        case IconId::Clock: {
            cv.stroke_circle(cx, cy, h, th, col);
            cv.line(cx, cy, cx, cy - h * 58 / 100, th, col);
            cv.line(cx, cy, cx + h * 46 / 100, cy + h * 24 / 100, th, col);
            break;
        }
        case IconId::Timer: {
            cv.stroke_circle(cx, cy + h / 8, h * 80 / 100, th, col);
            cv.line(cx - h / 3, cy - h * 88 / 100, cx + h / 3, cy - h * 88 / 100, th, col);
            cv.line(cx, cy + h / 8, cx + h * 36 / 100, cy - h * 24 / 100, th, col);
            break;
        }
        case IconId::Wifi: {
            const int base_y = cy + h * 65 / 100;
            for (int i = 0; i < 3; ++i) {
                const int rr = h * (3 - i) / 2 - (i == 0 ? 1 : 0);
                if (rr <= 2) break;
                cv.arc(cx, base_y, rr, 220.0f, 320.0f, std::max(2, th - 1), col);
            }
            cv.fill_circle(cx, base_y, std::max(2, size / 12), col);
            break;
        }
        case IconId::Bluetooth: {
            const int w = h * 54 / 100;
            cv.line(cx, cy - h, cx, cy + h, th, col);
            cv.line(cx, cy - h, cx + w, cy - h / 2, th, col);
            cv.line(cx + w, cy - h / 2, cx - w, cy + h / 2, th, col);
            cv.line(cx - w, cy - h / 2, cx + w, cy + h / 2, th, col);
            cv.line(cx + w, cy + h / 2, cx, cy + h, th, col);
            break;
        }
        case IconId::Gallery: {
            cv.stroke_round_rect(glass::Rect{cx - h, cy - h + 1, h * 2, h * 2 - 2},
                                 std::max(3, size / 7), th, col);
            cv.fill_circle(cx - h * 38 / 100, cy - h * 32 / 100, std::max(2, size / 11), col);
            cv.line(cx - h + 4, cy + h - 5, cx - h / 6, cy - h / 8, th, col);
            cv.line(cx - h / 6, cy - h / 8, cx + h - 4, cy + h - 5, th, col);
            break;
        }
        case IconId::Music: {
            const int nr = std::max(3, size / 6);
            cv.fill_circle(cx - h * 42 / 100, cy + h * 46 / 100, nr, col);
            cv.fill_circle(cx + h * 46 / 100, cy + h * 26 / 100, nr, col);
            cv.line(cx - h * 42 / 100 + nr - 1, cy + h * 42 / 100,
                    cx - h * 42 / 100 + nr - 1, cy - h * 52 / 100, th, col);
            cv.line(cx + h * 46 / 100 + nr - 1, cy + h * 22 / 100,
                    cx + h * 46 / 100 + nr - 1, cy - h * 72 / 100, th, col);
            cv.line(cx - h * 42 / 100 + nr - 1, cy - h * 52 / 100,
                    cx + h * 46 / 100 + nr - 1, cy - h * 72 / 100, std::max(2, th + 1), col);
            break;
        }
        case IconId::Browser: {
            cv.stroke_circle(cx, cy, h, th, col);
            cv.line(cx - h + 2, cy, cx + h - 2, cy, std::max(1, th - 1), col);
            cv.line(cx, cy - h + 2, cx, cy + h - 2, std::max(1, th - 1), col);
            cv.arc(cx - h / 2, cy, h, -52.0f, 52.0f, std::max(1, th - 1), col);
            cv.arc(cx + h / 2, cy, h, 128.0f, 232.0f, std::max(1, th - 1), col);
            break;
        }
        case IconId::Settings: {
            for (int i = 0; i < 3; ++i) {
                const int y = cy - h * 62 / 100 + i * (h * 62 / 100);
                cv.line(cx - h, y, cx + h, y, std::max(2, th - 1), render::alpha(col, 200));
                const int knob_x = cx + h * (i == 0 ? 45 : (i == 1 ? -40 : 25)) / 100;
                cv.fill_circle(knob_x, y, std::max(3, size / 8), col);
            }
            break;
        }
        case IconId::Weather: {
            draw_weather_icon(ui, cx, cy, size, 1);
            break;
        }
        case IconId::Messages: {
            const int bw = h * 2;
            const int bh = h * 150 / 100;
            const int y0 = cy - h * 85 / 100;
            cv.stroke_round_rect(glass::Rect{cx - bw / 2, y0, bw, bh},
                                 std::max(4, size / 5), th, col);
            cv.line(cx - h * 35 / 100, y0 + bh - 2, cx - h * 65 / 100, cy + h, th, col);
            cv.line(cx - h * 65 / 100, cy + h, cx - h * 4 / 100, y0 + bh - 2, th, col);
            cv.line(cx - h * 48 / 100, y0 + bh * 42 / 100, cx + h * 48 / 100,
                    y0 + bh * 42 / 100, std::max(2, th - 1), col);
            cv.line(cx - h * 48 / 100, y0 + bh * 66 / 100, cx + h * 18 / 100,
                    y0 + bh * 66 / 100, std::max(2, th - 1), col);
            break;
        }
        case IconId::QrCode: {
            const int s = std::max(4, h * 72 / 100);
            const int g = std::max(2, h * 16 / 100);
            cv.stroke_round_rect(glass::Rect{cx - s - g / 2, cy - s - g / 2, s, s}, 2, th, col);
            cv.stroke_round_rect(glass::Rect{cx + g / 2, cy - s - g / 2, s, s}, 2, th, col);
            cv.stroke_round_rect(glass::Rect{cx - s - g / 2, cy + g / 2, s, s}, 2, th, col);
            cv.fill_round_rect(glass::Rect{cx + g / 2, cy + g / 2, std::max(2, s / 2), std::max(2, s / 2)}, 1, col);
            cv.fill_round_rect(glass::Rect{cx + g / 2 + s / 2, cy + g / 2 + s / 2,
                                           std::max(2, s / 2), std::max(2, s / 2)}, 1, col);
            break;
        }
        case IconId::Phone: {
            const int pw = std::max(8, h * 116 / 100);
            const int ph = h * 2;
            cv.stroke_round_rect(glass::Rect{cx - pw / 2, cy - ph / 2, pw, ph},
                                 std::max(3, size / 7), th, col);
            cv.fill_circle(cx, cy + ph / 2 - std::max(3, ph / 6), std::max(1, th / 2 + 1), col);
            break;
        }
        case IconId::Send: {
            cv.line(cx - h, cy - h * 65 / 100, cx + h, cy, th, col);
            cv.line(cx + h, cy, cx - h, cy + h * 65 / 100, th, col);
            cv.line(cx - h, cy - h * 65 / 100, cx - h * 45 / 100, cy, th, col);
            cv.line(cx - h, cy + h * 65 / 100, cx - h * 45 / 100, cy, th, col);
            break;
        }
        case IconId::Bell: {
            cv.arc(cx, cy - h / 8, h * 60 / 100, 180.0f, 360.0f, th, col);
            cv.line(cx - h * 60 / 100, cy - h / 8, cx - h * 78 / 100, cy + h * 48 / 100, th, col);
            cv.line(cx + h * 60 / 100, cy - h / 8, cx + h * 78 / 100, cy + h * 48 / 100, th, col);
            cv.line(cx - h * 85 / 100, cy + h * 48 / 100, cx + h * 85 / 100, cy + h * 48 / 100, th, col);
            cv.fill_circle(cx, cy + h * 78 / 100, std::max(2, size / 11), col);
            break;
        }
        case IconId::Refresh: {
            cv.arc(cx, cy, h * 76 / 100, 35.0f, 320.0f, th, col);
            cv.line(cx + h * 55 / 100, cy - h * 56 / 100, cx + h * 78 / 100, cy - h * 18 / 100, th, col);
            cv.line(cx + h * 78 / 100, cy - h * 18 / 100, cx + h * 36 / 100, cy - h * 14 / 100, th, col);
            break;
        }
        case IconId::Back: {
            cv.line(cx + h / 2, cy - h / 2, cx - h / 3, cy, th, col);
            cv.line(cx - h / 3, cy, cx + h / 2, cy + h / 2, th, col);
            break;
        }
        case IconId::Chevron: {
            cv.line(cx - h / 4, cy - h / 2, cx + h / 3, cy, th, col);
            cv.line(cx + h / 3, cy, cx - h / 4, cy + h / 2, th, col);
            break;
        }
        case IconId::Battery: {
            draw_battery(ui, cx - h, cy - h / 3, h * 2 / 3, 85, false);
            break;
        }
        case IconId::Play:
        case IconId::Next:
        case IconId::Prev: {
            const int dir = (id == IconId::Prev) ? -1 : 1;
            const int span = std::max(6, h * 92 / 100);
            const int base = cx - dir * (span / 2) - (id == IconId::Play ? -dir * 2 : 0);
            for (int i = 0; i <= span; ++i) {
                const int x = base + dir * i;
                const int half = std::max(0, (h * 84 / 100) * (span - i) / span);
                if (half <= 0) break;
                cv.line(x, cy - half, x, cy + half, 2, col);
            }
            if (id != IconId::Play) {
                cv.fill_round_rect(
                    glass::Rect{cx + dir * (span / 2) + (dir > 0 ? 2 : -5), cy - h * 80 / 100, 3,
                                h * 160 / 100},
                    1, col);
            }
            break;
        }
        case IconId::Pause: {
            const int bw = std::max(4, size / 5);
            const int bh = h * 148 / 100;
            cv.fill_round_rect(glass::Rect{cx - bw - 3, cy - bh / 2, bw, bh}, bw / 2, col);
            cv.fill_round_rect(glass::Rect{cx + 3, cy - bh / 2, bw, bh}, bw / 2, col);
            break;
        }
        case IconId::Check: {
            cv.line(cx - h * 60 / 100, cy + h * 6 / 100, cx - h * 16 / 100, cy + h * 50 / 100, th, col);
            cv.line(cx - h * 16 / 100, cy + h * 50 / 100, cx + h * 65 / 100, cy - h * 45 / 100, th, col);
            break;
        }
        case IconId::Sun: {
            cv.fill_circle(cx, cy, h * 46 / 100, col);
            for (int i = 0; i < 8; ++i) {
                const float a = static_cast<float>(i) * 45.0f * kPi / 180.0f;
                cv.line(cx + static_cast<int>(std::cos(a) * (h * 0.72f)),
                        cy + static_cast<int>(std::sin(a) * (h * 0.72f)),
                        cx + static_cast<int>(std::cos(a) * h),
                        cy + static_cast<int>(std::sin(a) * h), std::max(2, th - 1), col);
            }
            break;
        }
        case IconId::Plus: {
            cv.line(cx - h * 65 / 100, cy, cx + h * 65 / 100, cy, th, col);
            cv.line(cx, cy - h * 65 / 100, cx, cy + h * 65 / 100, th, col);
            break;
        }
        case IconId::Lock: {
            const int body_w = std::max(8, h * 130 / 100);
            const int body_h = std::max(6, h * 92 / 100);
            cv.fill_round_rect(glass::Rect{cx - body_w / 2, cy - body_h / 6, body_w, body_h}, 3, col);
            cv.arc(cx, cy - body_h / 6, h * 46 / 100, 180.0f, 360.0f, std::max(2, th - 1), col);
            cv.fill_circle(cx, cy + body_h / 3, std::max(1, h / 6), theme::kCard);
            break;
        }
        case IconId::Trash: {
            cv.line(cx - h * 65 / 100, cy - h * 48 / 100, cx + h * 65 / 100, cy - h * 48 / 100, th, col);
            cv.line(cx - h * 26 / 100, cy - h * 76 / 100, cx + h * 26 / 100, cy - h * 76 / 100, th, col);
            cv.stroke_round_rect(glass::Rect{cx - h * 52 / 100, cy - h * 40 / 100,
                                             h * 104 / 100, h * 116 / 100}, 2, std::max(1, th - 1), col);
            break;
        }
        case IconId::Unlink: {
            cv.line(cx - h * 65 / 100, cy - h * 65 / 100, cx + h * 65 / 100, cy + h * 65 / 100, th, col);
            cv.line(cx + h * 65 / 100, cy - h * 65 / 100, cx - h * 65 / 100, cy + h * 65 / 100, th, col);
            break;
        }
        case IconId::Dot: {
            cv.fill_circle(cx, cy, std::max(2, size / 7), col);
            break;
        }
    }
}

void draw_icon_tile(const Ui& ui, const glass::Rect& r, IconId id, render::Color accent) {
    tonal_card(ui, r, r.h / 2, render::mix(theme::kCard, accent, 52));
    draw_icon(ui, r.x + r.w / 2, r.y + r.h / 2, r.w * 48 / 100, id, accent);
}

void status_pill(const Ui& ui, const glass::Rect& r) {
    const auto& st = ui.st;
    tonal_card(ui, r, r.h / 2, theme::kCard);

    char buf[16];
    std::snprintf(buf, sizeof buf, "%02u:%02u", static_cast<unsigned>(st.hour),
                  static_cast<unsigned>(st.minute));
    font::draw_text_in(ui.cv, glass::Rect{r.x + 14, r.y, 70, r.h}, buf, font::Size::Caption,
                       theme::kTextPrimary, font::HAlign::Left, font::VAlign::Middle);

    int x = r.x + r.w - 14;
    draw_battery(ui, x - 22, r.y + r.h / 2 - 5, 10, st.battery, st.charging);
    x -= 30;
    draw_icon(ui, x - 6, r.y + r.h / 2, 14, IconId::Wifi,
              st.wifi_connected ? theme::kTextPrimary : theme::kTextMuted);
    if (st.phone_paired) {
        x -= 20;
        ui.cv.fill_circle(x - 4, r.y + r.h / 2, 4,
                          st.phone_online ? theme::kGood : theme::kWarm);
    }
}

void page_header(const Ui& ui, const glass::Rect& back_rect, i18n::Key title,
                 std::string_view subtitle, render::Color accent) {
    (void)back_rect;
    // Generous Wear OS centered title inside top safe chord.
    font::draw_text_in(ui.cv, glass::Rect{64, 34, glass::kScreenSize - 128, 38},
                       ui.t(title), font::Size::Title, accent, font::HAlign::Center,
                       font::VAlign::Middle);
    if (!subtitle.empty()) {
        font::draw_text_in(ui.cv, glass::Rect{72, 72, glass::kScreenSize - 144, 24},
                           subtitle, font::Size::Caption, theme::kTextSecondary,
                           font::HAlign::Center, font::VAlign::Middle);
    }
}

void toggle_switch(const Ui& ui, const glass::Rect& r, bool on, render::Color on_color) {
    const int rad = r.h / 2;
    if (on) {
        ui.cv.fill_round_rect(r, rad, on_color);
        const int knob = r.h - 8;
        const int kx = r.x + r.w - knob - 4;
        ui.cv.fill_circle(kx + knob / 2, r.y + r.h / 2, knob / 2, theme::kOnAccent);
    } else {
        ui.cv.fill_round_rect(r, rad, theme::kCardHighest);
        ui.cv.stroke_round_rect(r, rad, 2, theme::kTextMuted);
        const int knob = r.h - 12;
        const int kx = r.x + 6;
        ui.cv.fill_circle(kx + knob / 2, r.y + r.h / 2, knob / 2, theme::kTextSecondary);
    }
}

void slider_bar(const Ui& ui, const glass::Rect& r, float t, render::Color accent) {
    const float clamped = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
    const int rad = r.h / 2;
    ui.cv.fill_round_rect(r, rad, theme::kCardHighest);
    const int w = static_cast<int>(static_cast<float>(r.w) * clamped);
    if (w > rad) {
        ui.cv.fill_round_rect(glass::Rect{r.x, r.y, w, r.h}, rad, accent);
    } else if (w > 0) {
        ui.cv.fill_circle(r.x + rad, r.y + rad, rad, accent);
    }
    const int kx = r.x + std::max(rad, std::min(r.w - rad, w));
    ui.cv.fill_circle(kx, r.y + rad, rad + 4, theme::kTextPrimary);
    ui.cv.fill_circle(kx, r.y + rad, std::max(2, rad), accent);
}

void progress_ring(const Ui& ui, int cx, int cy, int radius, int thickness, float t,
                   render::Color accent) {
    ui.cv.stroke_circle(cx, cy, radius, thickness, theme::kCardHigh);
    const float sweep = 360.0f * (t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t));
    if (sweep > 0.5f) ui.cv.arc(cx, cy, radius, -90.0f, -90.0f + sweep, thickness, accent);
}

void scroll_indicator(const Ui& ui, float offset_frac, float visible_frac) {
    const float vf = std::min(1.0f, std::max(0.18f, visible_frac));
    const float of = std::min(1.0f - vf, std::max(0.0f, offset_frac));
    constexpr float kStart = -28.0f;
    constexpr float kSpan = 56.0f;
    const float a0 = kStart + kSpan * of;
    const float a1 = a0 + kSpan * vf;
    ui.cv.arc(glass::kScreenRadius, glass::kScreenRadius, 222, kStart, kStart + kSpan, 3,
              theme::kCardHigh);
    ui.cv.arc(glass::kScreenRadius, glass::kScreenRadius, 222, a0, a1, 4, theme::kTextSecondary);
}

bool draw_qr_card(const Ui& ui, int cx, int cy, int max_card_size, const char* payload) {
    if (!payload || payload[0] == '\0') return false;

    static char last_payload[96] = {};
    static bool last_ok = false;
    static int qr_size = 0;
#if defined(ARDUINO)
    // Battle-tested ricmoo/lovyan03 ISO 18004 encoder built into M5GFX.
    // Static storage keeps ESP32 loopTask stack usage near zero!
    static QRCode qr_code;
    static uint8_t qr_buf[2048];
    if (std::strcmp(last_payload, payload) != 0) {
        std::snprintf(last_payload, sizeof last_payload, "%s", payload);
        const std::size_t len = std::strlen(payload);
        // Byte-mode EC-M max lengths: V1=14, V2=26, V3=42, V4=62, V5=84, V6=106
        uint8_t ver = 6;
        if (len <= 14) ver = 1;
        else if (len <= 26) ver = 2;
        else if (len <= 42) ver = 3;
        else if (len <= 62) ver = 4;
        else if (len <= 84) ver = 5;
        last_ok = false;
        while (ver <= 6 && !last_ok) {
            if (lgfx_qrcode_getBufferSize(ver) <= sizeof(qr_buf)) {
                const int8_t rc = lgfx_qrcode_initText(&qr_code, qr_buf, ver, ECC_MEDIUM, payload);
                if (rc == 0) {
                    last_ok = true;
                    qr_size = static_cast<int>(qr_code.size);
                    break;
                }
            }
            ++ver;
        }
    }
    auto mod_at = [](int x, int y) -> bool {
        return lgfx_qrcode_getModule(&qr_code, static_cast<uint_fast8_t>(x),
                                     static_cast<uint_fast8_t>(y));
    };
#else
    static qr::Code code;
    if (std::strcmp(last_payload, payload) != 0) {
        std::snprintf(last_payload, sizeof last_payload, "%s", payload);
        last_ok = qr::encode(payload, code);
        qr_size = code.size;
    }
    auto mod_at = [](int x, int y) -> bool { return code.at(x, y); };
#endif
    if (!last_ok || qr_size <= 0) return false;

    // Enforce ISO/IEC 18004 full 4-module pure white quiet zone on every side!
    const int min_total_mods = qr_size + 8;
    int scale = max_card_size / min_total_mods;
    if (scale < 2) scale = 2;
    const int qr_px = qr_size * scale;
    const int quiet_px = scale * 4;
    const int card_w = qr_px + quiet_px * 2;
    const int x0 = cx - card_w / 2;
    const int y0 = cy - card_w / 2;

    // Crisp pure white card with modest radius so rounded corners never encroach finder patterns.
    ui.cv.fill_round_rect(glass::Rect{x0, y0, card_w, card_w}, 10, render::rgba(255, 255, 255));

    const int qx0 = x0 + quiet_px;
    const int qy0 = y0 + quiet_px;
    const render::Color ink = render::rgba(0, 0, 0);
    // Batch contiguous horizontal dark runs for fast, razor-sharp edges.
    for (int my = 0; my < qr_size; ++my) {
        int run_start = -1;
        for (int mx = 0; mx <= qr_size; ++mx) {
            const bool dark = (mx < qr_size) && mod_at(mx, my);
            if (dark && run_start < 0) {
                run_start = mx;
            } else if (!dark && run_start >= 0) {
                ui.cv.fill_rect(glass::Rect{qx0 + run_start * scale, qy0 + my * scale,
                                            (mx - run_start) * scale, scale},
                                ink);
                run_start = -1;
            }
        }
    }
    return true;
}

void draw_wallpaper(render::Canvas& cv, std::uint8_t index) {
    (void)index;
    cv.fill_rect(glass::Rect{0, 0, glass::kScreenSize, glass::kScreenSize}, theme::kBg);
}

void mask_round(render::Canvas& cv, render::Color outside) {
    for (int y = 0; y < glass::kScreenSize; ++y) {
        const int half = glass::half_width_at_row(y);
        const int cx = static_cast<int>(glass::kScreenCenter);
        const int x0 = cx - half;
        const int x1 = cx + half;
        if (x0 > 0) cv.fill_rect(glass::Rect{0, y, x0, 1}, outside);
        if (x1 < glass::kScreenSize - 1) {
            cv.fill_rect(glass::Rect{x1 + 1, y, glass::kScreenSize - x1 - 1, 1}, outside);
        }
    }
}

}  // namespace m5sw::ui
