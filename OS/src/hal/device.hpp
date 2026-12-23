// device.hpp - 设备侧实现：把 Snapshot 灌满真实数据，把 Action 变成真实动作
//
// 硬件对应关系（见 docs: M5Stack StopWatch / C152）：
//   * 显示/触摸/扬声器/按键/电池：M5Unified（内部 M5GFX 已有该板驱动）
//   * Wi-Fi：ESP32-S3 内置，Arduino WiFi 库
//   * 蓝牙：BLE（S3 无经典蓝牙），BLEDevice + BLEScan
//   * RTC：RX8130CE @ SYS_I2C(SCL48/SDA47) 0x32
//   * 音频编解码：ES8311（由 M5Unified 配好，这里只用 Speaker 接口）
#pragma once

#include <cstdint>

#include "hal/companion.hpp"
#include "ui/state.hpp"

namespace m5sw::hal {

class DisplayCanvas;

class Device final : public ui::Host {
public:
    bool begin(DisplayCanvas& canvas);
    void refresh(ui::Snapshot& st, std::uint32_t now_ms);
    void poll_network(std::uint32_t now_ms);

    void perform(const ui::Action& a) override;

    // 主循环里按需调用（秒表/音乐进度需要跟着时间走）
    void tick(std::uint32_t now_ms);

    bool consume_wake_request() {
        const bool r = wake_requested_;
        wake_requested_ = false;
        return r;
    }
    bool consume_paired_event() { return companion_.consume_just_paired(); }
    bool consume_open_gallery() {
        const bool r = open_gallery_requested_;
        open_gallery_requested_ = false;
        return r;
    }

private:
    void load_settings();
    void save_settings();

    void wifi_scan_start();
    void wifi_connect(int index);
    void bt_scan_start();
    void bt_toggle(bool on);
    void browser_fetch(const char* url);
    void music_apply_track();
    void sync_clock_from_rtc();
    void ntp_sync();
    void apply_time_from_phone(std::int64_t epoch_sec, std::int32_t tz_offset_sec);

    DisplayCanvas* canvas_ = nullptr;
    Companion companion_;
    bool wake_requested_ = false;
    bool open_gallery_requested_ = false;
    bool rescan_photos_ = false;
    bool phone_paired_ = false;

    i18n::Lang lang_ = i18n::Lang::ZhHans;
    std::uint8_t brightness_ = 70;
    std::uint8_t wallpaper_ = 0;

    // Wi-Fi
    bool wifi_on_ = true;
    bool wifi_scanning_ = false;
    std::uint32_t wifi_scan_at_ = 0;
    bool wifi_connecting_ = false;
    bool wifi_failed_ = false;   // 上一次连接尝试是否失败（界面显示"连接失败"）
    std::uint32_t wifi_failed_at_ = 0;  // 连接失败的时刻（用于保留失败横幅）
    std::uint8_t photo_count_ = 0;           // 相册照片总数（refresh 扫描后写入）
    std::uint8_t photo_index_override_ = 0;  // 相册当前显示第几张
    bool ntp_pending_ = false;   // NTP 已请求、尚未确认成功
    std::uint32_t wifi_connect_at_ = 0;
    int wifi_target_ = -1;
    std::uint32_t ntp_requested_at_ = 0;

    // 蓝牙 (BLE GATT companion always available alongside Wi-Fi!)
    bool bt_on_ = true;
    bool bt_scanning_ = false;
    std::uint32_t bt_scan_at_ = 0;

    // 秒表
    bool sw_running_ = false;
    std::uint32_t sw_accum_ms_ = 0;
    std::uint32_t sw_started_at_ = 0;

    // 音乐（无解码库时是"界面 + 进度"，有库时接 I2S）
    bool playing_ = false;
    std::uint32_t music_started_at_ = 0;
    std::uint16_t music_position_at_start_ = 0;
    std::uint8_t volume_ = 64;
    std::uint8_t track_count_ = 0;
    std::uint8_t track_index_ = 0;
    ui::Track tracks_[ui::kMaxTracks] = {};

    // 浏览器
    std::uint8_t page_state_ = 0;
    char page_url_[64] = "lite.duckduckgo.com/lite/";  // 文本浏览器可用的搜索入口（Google/抖音 都要 JS）
    char page_title_[48] = "";
    char page_lines_[ui::kMaxPageLines][ui::kPageLineLen] = {};
    std::uint8_t page_line_count_ = 0;

    // 缓存给 Snapshot 的列表
    ui::AccessPoint aps_[ui::kMaxAccessPoints] = {};
    std::uint8_t ap_count_ = 0;
    ui::BtDevice bts_[ui::kMaxBtDevices] = {};
    std::uint8_t bt_count_ = 0;
};

}  // namespace m5sw::hal
