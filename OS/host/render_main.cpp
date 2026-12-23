// render_main.cpp - Render all redesigned Material 3 watch screens to BMP
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "canvas_rgba.hpp"
#include "core/glass.hpp"
#include "ui/shell.hpp"
#include "ui/state.hpp"

namespace {

using m5sw::ui::Snapshot;

void copy_str(char* dst, std::size_t cap, const char* src) {
    if (!cap) return;
    std::size_t i = 0;
    for (; src[i] != '\0' && i + 1 < cap; ++i) dst[i] = src[i];
    dst[i] = '\0';
}

struct MockHost final : m5sw::ui::Host {
    void perform(const m5sw::ui::Action&) override {}
};

Snapshot make_snapshot() {
    Snapshot s;
    s.hour = 21; s.minute = 47; s.second = 32;
    s.month = 12; s.day = 23; s.wday = 3;
    s.battery = 87; s.charging = true;
    s.wifi_connected = true;
    copy_str(s.wifi_ssid, sizeof s.wifi_ssid, "Pixel-Home-5G");
    copy_str(s.wifi_ip, sizeof s.wifi_ip, "192.168.1.42");

    s.phone_paired = true;
    s.phone_online = true;
    copy_str(s.phone_name, sizeof s.phone_name, "Pixel 9 Pro");
    copy_str(s.phone_ip, sizeof s.phone_ip, "192.168.1.18");
    s.phone_battery = 82;
    s.phone_charging = false;

    // Weather
    s.weather_valid = true;
    s.weather_code = 1;
    s.weather_temp = 22;
    s.weather_feels = 21;
    s.weather_high = 26;
    s.weather_low = 16;
    s.weather_humidity = 55;
    s.weather_wind = 12;
    s.weather_aqi = 28;
    copy_str(s.weather_city, sizeof s.weather_city, "Shenzhen");
    s.forecast[0] = {"", 0, 25, 16};
    s.forecast[1] = {"", 3, 20, 14};
    s.forecast[2] = {"", 1, 23, 15};

    // Messages
    s.msg_count = 3;
    s.msg_unread = 2;
    s.msgs[0] = {1, "WeChat", "Alex", "See you at 7pm near the park!", "21:44", true, false, true};
    s.msgs[1] = {2, "SMS", "Mom", "Did you grab dinner yet?", "21:20", true, false, true};
    s.msgs[2] = {3, "Watch", "Alex", "OK", "21:45", false, true, false};

    // Wi-Fi APs
    s.ap_count = 4;
    s.aps[0] = {"Pixel-Home-5G", -46, true, true, true};
    s.aps[1] = {"Office-WiFi", -61, true, false, true};
    s.aps[2] = {"Cafe-Guest", -72, false, false, false};
    s.aps[3] = {"Xiaomi_AX3000", -81, true, false, false};

    // BT devices
    s.bt_on = true;
    s.bt_count = 3;
    s.bt[0] = {"Pixel Buds Pro", -50, true};
    s.bt[1] = {"MX Master 3S", -64, true};
    s.bt[2] = {"Pixel 9 Pro", -75, false};

    // Music
    s.media_from_phone = true;
    s.playing = true;
    s.track_count = 1;
    s.track_index = 0;
    s.position_s = 78;
    s.tracks[0] = {"Night Drive", "Lumen", 214};

    // Browser
    s.page_state = 4;
    copy_str(s.url, sizeof s.url, "m5stack.com/stopwatch");
    copy_str(s.page_title, sizeof s.page_title, "StopWatch");
    s.line_count = 5;
    copy_str(s.lines[0], m5sw::ui::kPageLineLen, "M5Stack StopWatch (Fly OS 2.0)");
    copy_str(s.lines[1], m5sw::ui::kPageLineLen, "1.75\" round AMOLED 466x466");
    copy_str(s.lines[2], m5sw::ui::kPageLineLen, "ESP32-S3 / 16MB flash / 8MB PSRAM");
    copy_str(s.lines[3], m5sw::ui::kPageLineLen, "Wi-Fi QR Pairing + Weather + Chat");
    copy_str(s.lines[4], m5sw::ui::kPageLineLen, "Google Material 3 Dark UI");

    s.sw_elapsed_ms = 18430;
    s.sw_running = true;
    return s;
}

}  // namespace

int main(int argc, char** argv) {
    const std::string dir = argc > 1 ? argv[1] : ".";
    Snapshot base = make_snapshot();
    const int n = m5sw::glass::kScreenSize;
    std::vector<std::uint32_t> black(static_cast<std::size_t>(n) * n, 0xFF000000u);
    m5sw::host::ImageBackdrop backdrop(std::move(black), n, n);

    struct Job { const char* name; m5sw::ui::ScreenId id; int var; };
    const Job jobs[] = {
        {"01_home",           m5sw::ui::ScreenId::Home,      0},
        {"02_weather",        m5sw::ui::ScreenId::Weather,   0},
        {"03_messages",       m5sw::ui::ScreenId::Messages,  0},
        {"04_msg_detail",     m5sw::ui::ScreenId::Messages,  1},
        {"05_clock",          m5sw::ui::ScreenId::Clock,     0},
        {"06_timer",          m5sw::ui::ScreenId::Timer,     0},
        {"07_music",          m5sw::ui::ScreenId::Music,     0},
        {"08_gallery",        m5sw::ui::ScreenId::Gallery,   0},
        {"09_browser",        m5sw::ui::ScreenId::Browser,   0},
        {"10_settings",       m5sw::ui::ScreenId::Settings,  0},
        {"11_settings_more",  m5sw::ui::ScreenId::Settings,  2},
        {"12_pairing_qr",     m5sw::ui::ScreenId::Pairing,   3},
        {"13_pairing_paired", m5sw::ui::ScreenId::Pairing,   0},
        {"14_wifi",           m5sw::ui::ScreenId::Wifi,      0},
        {"15_bluetooth",      m5sw::ui::ScreenId::Bluetooth, 0},
        {"16_cover_weather",  m5sw::ui::ScreenId::Home,      4},
    };

    for (const auto& j : jobs) {
        m5sw::host::RgbaCanvas cv(n, n);
        cv.clear(m5sw::render::rgba(0, 0, 0));
        MockHost host;
        m5sw::ui::Shell shell(host);
        Snapshot s = base;
        if (j.var == 4) {
            shell.show(m5sw::ui::ScreenId::Home);
            shell.swipe(1);
        } else {
            shell.show(j.id);
            if (j.var == 1) shell.tap(233, 140, s);         // open first message
            if (j.var == 2) shell.scroll_vertical(4, s);    // scroll settings
            if (j.var == 3) { s.phone_paired = false; shell.set_pair_force_qr(true); }
        }
        shell.draw(cv, backdrop, s);
        cv.save_bmp(dir + "/" + j.name + ".bmp");
        std::printf("ok %s\n", j.name);
    }
    return 0;
}
