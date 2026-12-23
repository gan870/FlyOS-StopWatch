// main.cpp - 固件入口
//
// 启动顺序刻意这样排：
//   1. Serial 先开、先打日志      —— 只有这样才能区分"没启动"和"启动了但画错了"
//   2. M5.begin() + 打印板型      —— 板型不是 board_M5StopWatch 就说明库没认出这块表
//   3. 开机动画（走我们自己的帧缓冲）—— 用同一套字体渲染，能出字就证明画布+推屏都对
//   4. 建模糊背板，进主循环
#include <M5Unified.h>

#include <Arduino.h>
#include <LittleFS.h>

SET_LOOP_TASK_STACK_SIZE(16 * 1024);

#include "core/canvas.hpp"
#include "core/dyn_glyphs.hpp"
#include "core/font.hpp"
#include "hal/device.hpp"
#include "hal/display.hpp"
#include "ui/screens.hpp"
#include "ui/shell.hpp"
#include "ui/state.hpp"
#include "ui/theme.hpp"

namespace {

m5sw::hal::DisplayCanvas g_canvas;
m5sw::hal::Device g_device;
m5sw::ui::Snapshot g_snapshot;
m5sw::ui::Shell* g_shell = nullptr;

int g_last_x = -1;
int g_last_y = -1;
constexpr int kTouchIntPin = 13;  // 触摸中断脚（按下为低）
constexpr int kBtnBluePin = 1;    // 蓝色按键
constexpr int kBtnYellowPin = 2;  // 黄色按键
bool g_swallow_gesture = false;   // 熄屏点亮的那一下不当作点击

// 带 25ms 去抖的"刚按下"检测（物理按键）
struct ButtonState {
    bool stable = false;
    std::uint32_t changed = 0;
    bool reported = false;
};
bool button_pressed(int pin, ButtonState& s) {
    const bool raw = (digitalRead(pin) == LOW);
    const std::uint32_t now = millis();
    if (raw != s.stable) {
        s.stable = raw;
        s.changed = now;
        s.reported = false;
        return false;
    }
    if (s.stable && !s.reported && now - s.changed > 25u) {
        s.reported = true;
        return true;
    }
    return false;
}
bool g_touch_down = false;
std::uint32_t g_last_beat = 0;
std::uint32_t g_last_touch_log = 0;
int g_down_x = 0;
int g_down_y = 0;
int g_max_move = 0;          // 按下后手指移动过的最远距离（区分"点"和"滑"的关键）
std::uint32_t g_down_ms = 0;
std::uint32_t g_last_activity = 0;
std::uint8_t g_applied_brightness = 0xFF;
std::uint32_t g_frame_count = 0;
std::uint32_t g_fps_window_start = 0;
std::uint16_t g_frames_per_sec = 0;
std::uint32_t g_last_frame_ms = 0;
std::uint32_t g_last_push_ms = 0;
bool g_screen_sleeping = false;   // 真正关屏（面板 sleep，最省电）
bool g_animate_wipe = false;
int g_anim_dir = 1;            // 过渡方向（+1 从右推入，-1 从左推入）
bool g_swipe_dir = false;  // 上一次滑动方向（占位，保持状态简单）

// 防烧屏 ②③：闲置变暗 + 自动熄屏。AMOLED 上静态高亮内容必然会烧屏，
// 所以不用的时候必须让像素休息；任何触摸都会立刻唤醒。
void update_power(const m5sw::ui::Snapshot& st, std::uint32_t now) {
    const std::uint32_t idle = now - g_last_activity;
    const int base = static_cast<int>(st.brightness) * 255 / 100;
    const bool keep_awake = (g_shell != nullptr && g_shell->in_app() &&
                             g_shell->current() == m5sw::ui::ScreenId::Pairing);
    int want = base;
    if (!keep_awake && idle > 60000u) {
        if (!g_screen_sleeping) {
            g_screen_sleeping = true;
            M5.Display.sleep();
            return;
        }
        return;
    }
    if (g_screen_sleeping) {
        g_screen_sleeping = false;
        M5.Display.wakeup();
        M5.Display.setBrightness(static_cast<std::uint8_t>(base > 255 ? 255 : base));
        g_applied_brightness = static_cast<std::uint8_t>(base > 255 ? 255 : base);
        g_canvas.mark_full();
        return;
    }
    if (!keep_awake && idle > 20000u) {
        want = base * 35 / 100;
    }
    if (want > 255) want = 255;
    if (want < 8) want = 8;
    const auto b = static_cast<std::uint8_t>(want);
    if (b != g_applied_brightness) {
        const bool waking = (g_applied_brightness <= 16 && b > 16);
        g_applied_brightness = b;
        if (waking) M5.Display.wakeup();
        M5.Display.setBrightness(b);
    }
}

void log_line(const char* s) {
    Serial.println(s);
    Serial.flush();
}

// 开机动画：黑底上让「欢迎来到新世界」淡入，停一会儿再交给主界面。
void boot_animation(m5sw::hal::DisplayCanvas& cv) {
    using namespace m5sw;
    // 只在中间一块区域里画，present() 就只推这一小块（几毫秒），动画才跑得动。
    // 之前是每帧 clear 整屏 + 整帧推屏（41ms/帧），既慢又像卡住。
    constexpr int kArea = 240;
    const int ax = (glass::kScreenSize - kArea) / 2;
    const int ay = (glass::kScreenSize - kArea) / 2;
    const int cx = glass::kScreenSize / 2;
    const int cy = glass::kScreenSize / 2;
    constexpr int kSteps = 24;
    for (int step = 0; step <= kSteps; ++step) {
        cv.fill_rect(glass::Rect{ax, ay, kArea, kArea}, render::rgba(0, 0, 0));
        cv.stroke_circle(cx, cy, 72, 3, render::rgba(56, 62, 76));
        const float end = -90.0f + 360.0f * static_cast<float>(step) / kSteps;
        cv.arc(cx, cy, 72, -90.0f, end, 7, ui::theme::kAccent);
        const auto a = static_cast<std::uint8_t>(step * 255 / kSteps);
        font::draw_text_in(cv, glass::Rect{ax, cy - 16, kArea, 32}, "Fly OS", font::Size::Title,
                           render::alpha(ui::theme::kTextPrimary, a), font::HAlign::Center,
                           font::VAlign::Middle);
        cv.present();
        delay(16);
    }
}

// CST820B 触摸（SYS_I2C = Wire1，SDA47/SCL48，地址 0x15）。
// M5Unified 0.3.0 没给这块板配触摸驱动（Touch_CSTxxx 也不含 CST820B），
// 所以这里直接读寄存器，绕开 M5.Touch。
// 寄存器（Hynitron CST8xx 家族）：
//   [0]=手势 [1]=手指数 [2]=X高4位 [3]=X低8位 [4]=Y高4位 [5]=Y低8位
// 注意：必须走 M5.In_I2C，不能用 Arduino 的 Wire1 —— M5GFX 已经用 ESP-IDF 的
// legacy I2C 驱动占了 SYS_I2C 这个口，再用 Wire 抢同一个外设会直接挂死（已实测）。
bool touch_read(std::uint16_t& x, std::uint16_t& y, bool& pressed) {
    pressed = false;
    std::uint8_t buf[6];
    // 完全按 M5Stack 官方驱动 (hal/drivers/cst820) 的协议来：
    //   从 0x02 起 6 字节： [0]=手指数 [1]=X_H [2]=X_L [3]=Y_H [4]=Y_L [5]=其它
    //   X_H 高 2 位是事件类型：0=Down, 1=Up, 2=Contact
    //   按下判定 = 手指数 > 0 且 事件是 Down/Contact（这才是官方的做法，别看坐标猜）
    // 官方用的是 100kHz，我们也用 100kHz（400kHz 可能读不稳）。
    if (!M5.In_I2C.readRegister(0x15, 0x02, buf, 6, 100000)) return false;
    const std::uint8_t fingers = buf[0];
    const std::uint8_t event = static_cast<std::uint8_t>((buf[1] & 0xC0) >> 6);
    x = static_cast<std::uint16_t>(((buf[1] & 0x0F) << 8) | buf[2]);
    y = static_cast<std::uint16_t>(((buf[3] & 0x0F) << 8) | buf[4]);
    pressed = fingers > 0 && (event == 0 || event == 2);

    if (pressed && millis() - g_last_touch_log > 1000) {
        g_last_touch_log = millis();
        Serial.printf("[m5sw] touch raw=%02X %02X %02X %02X %02X %02X -> (%u,%u) int=%d\n", buf[0],
                      buf[1], buf[2], buf[3], buf[4], buf[5], x, y, digitalRead(kTouchIntPin));
    }
    return true;
}

// 触摸自检：寄存器块有任何变化就打印一次。
// 有了它，用户摸一下屏幕，串口就能看出坐标到底落在哪几个寄存器里。
void touch_dump_if_changed() {
    static std::uint8_t prev[16] = {0xFF};
    static bool prev_valid = false;
    std::uint8_t cur[16] = {0};
    if (!M5.In_I2C.readRegister(0x15, 0x00, cur, 16, 400000)) return;
    bool changed = !prev_valid;
    for (int i = 0; i < 16 && !changed; ++i) {
        if (cur[i] != prev[i]) changed = true;
    }
    if (!changed) return;
    prev_valid = true;
    for (int i = 0; i < 16; ++i) prev[i] = cur[i];
    Serial.print("[m5sw] touchregs:");
    for (int i = 0; i < 16; ++i) Serial.printf(" %02X", cur[i]);
    Serial.printf("  int=%d\n", digitalRead(13));
    Serial.flush();
}

void show_panic(const char* msg) {
    auto& d = M5.Display;
    d.fillScreen(TFT_BLACK);
    d.setTextDatum(middle_center);
    d.setFont(&fonts::Font2);
    d.setTextColor(TFT_RED, TFT_BLACK);
    d.drawString("M5SW boot failed", d.width() / 2, d.height() / 2 - 14);
    d.setTextColor(TFT_WHITE, TFT_BLACK);
    d.drawString(msg, d.width() / 2, d.height() / 2 + 12);
}

// 启动自检：扫 SYS_I2C(Wire1) 上有哪些器件，并试读触摸芯片 0x15。
// 触摸的复位脚挂在 M5IOE1 扩展器上，如果扩展器没放复位，这里就会扫不到 0x15。
void i2c_probe_log() {
    // 只探这块板上的几个已知器件，别全量扫描（失败地址要等超时，很慢）
    struct Entry {
        std::uint8_t addr;
        const char* name;
    };
    static constexpr Entry kEntries[] = {
        {0x15, "touch/CST820B"}, {0x18, "codec/ES8311"}, {0x32, "rtc/RX8130CE"},
        {0x4F, "ioe/M5IOE1"},    {0x6E, "pmic/M5PM1"},
    };
    Serial.print("[m5sw] SYS_I2C:");
    for (const auto& e : kEntries) {
        const bool ok = M5.In_I2C.scanID(e.addr, 100000);
        Serial.printf(" %s=0x%02X:%s", e.name, e.addr, ok ? "OK" : "NO");
    }
    Serial.println();

    std::uint8_t buf[6] = {0};
    if (M5.In_I2C.readRegister(0x15, 0x00, buf, 6, 400000)) {
        Serial.printf("[m5sw] touch read: %02X %02X %02X %02X %02X %02X\n", buf[0], buf[1],
                      buf[2], buf[3], buf[4], buf[5]);
    } else {
        Serial.println("[m5sw] touch 0x15 read FAILED");
    }
    Serial.flush();
}

}  // namespace

void setup() {
    // ① 先把串口立起来：后面每一步都要能在串口里看到
    Serial.begin(115200);
    delay(150);
    log_line("");
    log_line("[m5sw] ===== boot =====");

    auto cfg = M5.config();
    cfg.internal_rtc = true;
    cfg.internal_spk = true;
    cfg.internal_mic = false;
    log_line("[m5sw] calling M5.begin()");
    M5.begin(cfg);
    // 应用封面图（RGB565 原始数据）存在 littlefs 分区，标签在 partitions.csv 里叫 littlefs
    if (!LittleFS.begin(true, "/littlefs", 10, "littlefs")) {
        log_line("[m5sw] littlefs mount failed (封面图将退回矢量图标)");
    } else {
        // 自检：把 7 张封面图的尺寸打出来，确认真的写进了文件系统
        const char* kIcons[] = {"clock", "wifi", "bluetooth", "gallery",
                                "music", "browser", "settings"};
        for (const char* n : kIcons) {
            char p[40];
            snprintf(p, sizeof p, "/icons/%s.565", n);
            File f = LittleFS.open(p, "r");
            Serial.printf("[m5sw] icon %-9s %s\n", n, f ? String((int)f.size()).c_str() : "MISSING");
            if (f) f.close();
        }
    }
    pinMode(kTouchIntPin, INPUT_PULLUP);  // 触摸 INT（按下拉低）
    pinMode(kBtnBluePin, INPUT_PULLUP);   // 蓝色按键
    pinMode(kBtnYellowPin, INPUT_PULLUP); // 黄色按键

    // ② 板型是这块表能不能画对的关键：board_M5StopWatch = 30
    Serial.printf("[m5sw] board=%d (30=StopWatch)  panel=%dx%d  psram=%u\n",
                  static_cast<int>(M5.Display.getBoard()), M5.Display.width(),
                  M5.Display.height(), static_cast<unsigned>(ESP.getPsramSize()));
    Serial.flush();
    i2c_probe_log();

    // ③ 渲染后端必须比动画更早就绪（动画也走它）
    if (!g_canvas.begin()) {
        log_line("[m5sw] ERROR: canvas alloc failed");
        show_panic("canvas alloc failed");
        while (true) delay(1000);
    }

    // ④ 开机动画
    log_line("[m5sw] boot animation");
    // 开机画面：只显示 "Fly OS"（不播放视频）
    {
        using namespace m5sw;
        const int kAlpha[3] = {90, 170, 255};
        for (int i = 0; i < 3; ++i) {
            g_canvas.clear(render::rgba(0, 0, 0));
            font::draw_text_in(g_canvas, glass::Rect{0, 168, glass::kScreenSize, 130}, "Fly OS",
                               font::Size::Hero,
                               render::alpha(ui::theme::kTextPrimary,
                                             static_cast<std::uint8_t>(kAlpha[i])),
                               font::HAlign::Center, font::VAlign::Middle);
            g_canvas.present();
            delay(i == 2 ? 280 : 80);
        }
    }    log_line("[m5sw] boot animation done");

    // ⑤ 硬件与主界面
    g_device.begin(g_canvas);
    g_canvas.rebuild_backdrop(g_snapshot.wallpaper);

    static m5sw::ui::Shell shell(g_device);
    g_shell = &shell;
    g_shell->show(m5sw::ui::ScreenId::Home);

    // ⑥ 先把主界面渲好推上去，再进主循环 —— 动画结束到 UI 出图之间没有空档。
    // 注意必须在 g_shell/g_device 都就绪之后，否则会空指针崩溃（上版就栽在这）。
    g_device.refresh(g_snapshot, millis());
    g_shell->draw(g_canvas, g_canvas.backdrop(), g_snapshot);
    g_canvas.present();

    M5.Display.setBrightness(200);
    log_line("[m5sw] ready");
}

void loop() {
    M5.update();
    const std::uint32_t now = millis();
    bool dirty = false;

    // Poll companion HTTP server every loop iteration for snappy phone pairing & sync
    g_device.poll_network(now);
    if (g_device.consume_wake_request()) {
        g_last_activity = now;
        dirty = true;
    }
    if (g_device.consume_paired_event()) {
        g_shell->set_pair_force_qr(false);
        g_last_activity = now;
        dirty = true;
    }
    if (g_device.consume_open_gallery()) {
        g_shell->show(m5sw::ui::ScreenId::Gallery);
        g_last_activity = now;
        dirty = true;
    }

    // 状态刷新节流到 4Hz：refresh() 里有 I2C 读与整块 memcpy，每帧都做是主要卡顿源之一
    static std::uint32_t last_refresh = 0;
    static int last_minute = -1;
    static int last_second = -1;
    if (last_refresh == 0 || now - last_refresh >= 250u) {
        last_refresh = now;
        g_device.refresh(g_snapshot, now);
        if (static_cast<int>(g_snapshot.minute) != last_minute) {
            last_minute = g_snapshot.minute;
            dirty = true;
        }
        if (static_cast<int>(g_snapshot.second) != last_second) {
            last_second = g_snapshot.second;
            // Tick second bar/hand on Home & Clock smoothly
            if (g_shell->current() == m5sw::ui::ScreenId::Home ||
                g_shell->current() == m5sw::ui::ScreenId::Clock) {
                dirty = true;
            }
        }
    }

    // Signature mix triggers redraw whenever async network/companion/glyph state changes
    static std::uint32_t last_sig = 0xFFFFFFFFu;
    std::uint32_t sig = 2166136261u;
    auto mix = [&sig](std::uint32_t v) { sig = (sig ^ v) * 16777619u; };
    mix(g_snapshot.battery);
    mix(g_snapshot.charging ? 1u : 0u);
    mix(g_snapshot.wifi_link);
    mix(g_snapshot.wifi_connected ? 1u : 0u);
    mix(g_snapshot.wifi_scanning ? 1u : 0u);
    mix(g_snapshot.ap_count);
    mix(g_snapshot.clock_mode);
    mix(g_snapshot.sw_running ? 1u : 0u);
    mix(g_snapshot.sw_elapsed_ms / 100u);
    mix(g_snapshot.bt_scanning ? 1u : 0u);
    mix(g_snapshot.bt_on ? 1u : 0u);
    mix(g_snapshot.photo_index);
    mix(g_snapshot.page_state);
    mix(g_snapshot.phone_paired ? 1u : 0u);
    mix(g_snapshot.phone_online ? 1u : 0u);
    mix(g_snapshot.find_phone_ringing ? 1u : 0u);
    mix(g_snapshot.weather_valid ? 1u : 0u);
    mix(static_cast<std::uint32_t>(g_snapshot.weather_temp) + 128u);
    mix(g_snapshot.weather_code);
    mix(g_snapshot.weather_warn_level);
    mix(g_snapshot.weather_warn_count);
    mix(static_cast<std::uint32_t>(g_snapshot.weather_warn_code[0]) ^
        (static_cast<std::uint32_t>(g_snapshot.weather_warn_code[1]) << 8));
    mix(g_snapshot.msg_count);
    mix(g_snapshot.msg_unread);
    mix(g_snapshot.toast_active ? 1u : 0u);
    mix(static_cast<std::uint32_t>(g_snapshot.playing ? 1u : 0u));
    mix(g_snapshot.media_from_phone ? g_snapshot.position_s : 0u);
    mix(g_snapshot.music_output_watch ? 1u : 0u);
    mix(g_snapshot.music_buffering ? 1u : 0u);
    mix(g_snapshot.phone_track_count);
    mix(g_snapshot.gallery_phone_mode ? 1u : 0u);
    mix(g_snapshot.gallery_loading ? 1u : 0u);
    mix(g_snapshot.phone_photo_count);
    mix(g_snapshot.phone_photo_index);
    mix(g_snapshot.gallery_live_photo_id);
    mix(reinterpret_cast<std::uintptr_t>(g_snapshot.gallery_live_pixels) & 0xFFFFu);
    mix(m5sw::font::dyn_version());
    mix(static_cast<std::uint32_t>(g_snapshot.pair_token[0]) ^
        (static_cast<std::uint32_t>(g_snapshot.pair_token[1]) << 8));
    if (sig != last_sig) {
        last_sig = sig;
        dirty = true;
    }

    if (M5.BtnA.wasHold()) g_shell->show(m5sw::ui::ScreenId::Home);

    // 物理按键：黄色 = 控制中心开关，蓝色 = 下一个轮播应用 / 回主界面
    static ButtonState btn_blue;
    static ButtonState btn_yellow;
    if (button_pressed(kBtnYellowPin, btn_yellow)) {
        g_last_activity = now;
        if (g_shell->kb_open()) {
            // 键盘打开时：黄键 = 确认（替代屏幕上的 OK 键，圆屏底部边角不好点）
            g_shell->keyboard_confirm();
        } else if (g_shell->current() == m5sw::ui::ScreenId::Clock ||
                   g_shell->current() == m5sw::ui::ScreenId::Timer) {
            // 表盘/秒表页：黄键 = 秒表 开始/停止
            g_device.perform(m5sw::ui::Action{m5sw::ui::Act::StopwatchToggle});
        } else {
            g_shell->show(m5sw::ui::ScreenId::Home);  // 黄键（左）= 直接回主界面
        }
        dirty = true;
    }
    if (button_pressed(kBtnBluePin, btn_blue)) {
        g_last_activity = now;
        if (g_shell->kb_open()) {
            g_shell->keyboard_backspace();  // 键盘打开时：蓝键 = 退格
        } else if (g_shell->current() == m5sw::ui::ScreenId::Clock ||
                   g_shell->current() == m5sw::ui::ScreenId::Timer) {
            // 表盘/秒表页：蓝键 = 计次
            g_device.perform(m5sw::ui::Action{m5sw::ui::Act::StopwatchLap});
        } else if (g_shell->in_app()) {
            g_shell->back_to_cover();  // 应用内 -> 退回该应用的封面（上一级）
        } else if (g_shell->current() == m5sw::ui::ScreenId::Home) {
            g_shell->swipe(1);  // 主界面：蓝键切到下一个应用
        } else {
            g_shell->show(m5sw::ui::ScreenId::Home);  // 封面/其它页 -> 回主界面
        }
        dirty = true;
    }

    const std::uint8_t prev_brightness = g_applied_brightness;
    const bool prev_sleeping = g_screen_sleeping;
    update_power(g_snapshot, now);
    // 唤醒/熄屏状态变化必须重绘一帧
    if (g_applied_brightness != prev_brightness || g_screen_sleeping != prev_sleeping) dirty = true;

    std::uint16_t tx = 0;
    std::uint16_t ty = 0;
    bool tp = false;
    if (touch_read(tx, ty, tp)) {
        const int x = tx > 465 ? 465 : static_cast<int>(tx);
        const int y = ty > 465 ? 465 : static_cast<int>(ty);
        if (tp) {
            g_last_activity = now;  // 有触摸 = 活跃，唤醒屏幕
            // 熄屏时第一下触摸只用来点亮屏幕，不当作点击（否则会误触进应用）
            if (g_screen_sleeping || g_applied_brightness <= 16) {
                g_swallow_gesture = true;
                dirty = true;
            }
            if (!g_touch_down) {  // 按下
                g_touch_down = true;
                g_snapshot.press_x = static_cast<std::int16_t>(x);
                g_snapshot.press_y = static_cast<std::int16_t>(y);
                g_down_x = x;
                g_down_y = y;
                g_last_x = x;
                g_last_y = y;
                g_max_move = 0;
                g_down_ms = now;
            } else {  // Hold: DO NOT trigger full-screen redraw while dragging (freezes swipes!)
                g_last_x = x;
                g_last_y = y;
                const int mdx = x - g_down_x;
                const int mdy = y - g_down_y;
                const int mm = (mdx < 0 ? -mdx : mdx) + (mdy < 0 ? -mdy : mdy);
                if (mm > g_max_move) g_max_move = mm;
                // Only live-redraw when actively sliding brightness/volume bars inside Settings
                if (g_shell->in_app() && g_shell->current() == m5sw::ui::ScreenId::Settings &&
                    std::abs(mdx) > std::abs(mdy) && std::abs(mdx) > 10) {
                    static std::uint32_t last_drag_ms = 0;
                    if (now - last_drag_ms > 50u) {
                        last_drag_ms = now;
                        g_shell->drag(x, y, g_snapshot);
                        dirty = true;
                    }
                }
            }
        } else if (g_touch_down) {  // 抬起：判定手势
            g_touch_down = false;
            g_snapshot.press_x = -1;
            g_snapshot.press_y = -1;
            if (g_swallow_gesture) {
                g_swallow_gesture = false;
                dirty = true;
            } else {
            const int dx = g_last_x - g_down_x;
            const int dy = g_last_y - g_down_y;
            const int adx = dx < 0 ? -dx : dx;
            const int ady = dy < 0 ? -dy : dy;

            const std::uint32_t held_ms = now - g_down_ms;
            if (g_shell->pull_open()) {
                if (dy < -40 || ady > 70) {
                    g_shell->set_pull(false);
                } else if (g_max_move < 30) {
                    g_shell->tap(g_down_x, g_down_y, g_snapshot);
                } else {
                    g_shell->set_pull(false);
                }
            } else if (g_shell->in_app() &&
                       (g_shell->current() == m5sw::ui::ScreenId::Settings ||
                        g_shell->current() == m5sw::ui::ScreenId::Messages ||
                        (g_shell->current() == m5sw::ui::ScreenId::Music &&
                         g_shell->music_library_open())) &&
                       ady > 30 && ady > adx) {
                g_shell->scroll_vertical(dy < 0 ? +1 : -1, g_snapshot);
            } else if (adx > 26 && adx > ady &&
                       !(g_shell->in_app() && g_shell->current() == m5sw::ui::ScreenId::Settings)) {
                g_shell->swipe(dx < 0 ? +1 : -1);
                g_animate_wipe = true;
                g_anim_dir = (dx < 0) ? +1 : -1;
            } else if (g_max_move < 26 && held_ms < 700) {
                g_shell->tap(g_down_x, g_down_y, g_snapshot);
            }
            dirty = true;
            }
        }
    }

    // 只在需要时重绘：空闲时 CPU 几乎不干活，触摸响应立刻上来
    if (dirty && !g_screen_sleeping && g_applied_brightness > 16) {
        const std::uint32_t t0 = millis();
        g_shell->draw(g_canvas, g_canvas.backdrop(), g_snapshot);
        // 翻到封面页时用条带揭开动画；其它情况正常整帧/局部推屏
        if (g_animate_wipe) {
            // 切页：整页滑入，一段连贯动画
            g_canvas.present_slide(g_anim_dir);
        } else {
            g_canvas.present();
        }
        g_animate_wipe = false;
        g_last_frame_ms = millis() - t0;
        g_last_push_ms = g_canvas.last_push_ms;
        ++g_frame_count;
    }

    // 每秒统计一次帧率
    if (now - g_fps_window_start >= 1000u) {
        g_frames_per_sec = static_cast<std::uint16_t>(g_frame_count);
        g_frame_count = 0;
        g_fps_window_start = now;
    }

    // 心跳：每 2 秒一行。串口读者打开得晚也能确认程序在跑。
    if (now - g_last_beat > 2000) {
        g_last_beat = now;
        Serial.printf("[m5sw] hb board=%d screen=%d int=%d touch=%d fps=%u frame=%ums push=%ums\n",
                      static_cast<int>(M5.Display.getBoard()), static_cast<int>(g_shell->current()),
                      digitalRead(kTouchIntPin), g_touch_down ? 1 : 0,
                      static_cast<unsigned>(g_frames_per_sec),
                      static_cast<unsigned>(g_last_frame_ms),
                      static_cast<unsigned>(g_last_push_ms));
    }

    // 触摸轮询：拖动时几乎不睡（榨响应速度），空闲时 8ms 一次
    delay(g_touch_down ? 1 : 6);  // 触摸期间几乎不睡，响应最快
}
