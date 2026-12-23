#include "hal/device.hpp"
#include "core/html_text.hpp"
#include "hal/display.hpp"

#include <LittleFS.h>
#include <cstring>

#include <M5Unified.h>
#include <Preferences.h>
#include <WiFi.h>
#include <Wire.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <ctime>
#if defined(M5SW_BLE)
#include <BLE.h>
#endif


namespace m5sw::hal {
namespace {

// RX8130CE（RTC，I2C 0x32）：0x10 秒 / 0x11 分 / 0x12 时 / 0x13 日 / 0x14 周 / 0x15 月 / 0x16 年（BCD）
std::uint8_t to_bcd(int v) { return static_cast<std::uint8_t>(((v / 10) << 4) | (v % 10)); }
int from_bcd(std::uint8_t v) { return ((v >> 4) & 0x0F) * 10 + (v & 0x0F); }

bool rtc_read(struct tm& t) {
    std::uint8_t b[7] = {0};
    if (!M5.In_I2C.readRegister(0x32, 0x10, b, 7, 100000)) return false;
    t.tm_sec = from_bcd(b[0] & 0x7F);
    t.tm_min = from_bcd(b[1] & 0x7F);
    t.tm_hour = from_bcd(b[2] & 0x3F);
    t.tm_mday = from_bcd(b[3] & 0x3F);
    t.tm_wday = b[4] & 0x07;
    t.tm_mon = from_bcd(b[5] & 0x1F) - 1;
    t.tm_year = from_bcd(b[6]) + 100;  // 2000 年起
    return t.tm_year > 100;
}

bool rtc_write(const struct tm& t) {
    const std::uint8_t b[7] = {to_bcd(t.tm_sec),  to_bcd(t.tm_min),  to_bcd(t.tm_hour),
                               to_bcd(t.tm_mday), static_cast<std::uint8_t>(t.tm_wday),
                               to_bcd(t.tm_mon + 1), to_bcd(t.tm_year % 100)};
    return M5.In_I2C.writeRegister(0x32, 0x10, b, 7, 100000);
}
}  // namespace
namespace {

// SYS_I2C 引脚（触摸/RTC/IOE/PMIC 都挂在这条总线上）
constexpr int kSysSda = 47;
constexpr int kSysScl = 48;

// 安全字符串拷贝（源可为 nullptr）
void copy_str(char* dst, std::size_t cap, const char* src) {
    if (dst == nullptr || cap == 0) return;
    std::size_t i = 0;
    if (src != nullptr) {
        for (; i + 1 < cap && src[i] != 0; ++i) dst[i] = src[i];
    }
    dst[i] = 0;
}

// 必须用 M5.In_I2C（M5GFX 已占用 SYS_I2C，用 Wire1 会死锁）
m5::I2C_Class& sys_i2c() { return M5.In_I2C; }

// 时钟页模式：0 = 刻度（表盘），1 = 计时（秒表）
std::uint8_t g_clock_mode = 0;

// 1-cell Li-Po OCV -> % curve + charging IR compensation + EMA & rate limiter.
// Prevents naive voltage-only instant jumps (e.g. 92% -> 100%) when plugging/unplugging USB.
int lipo_mv_to_pct(float mv) {
    struct Pt { float mv; int pct; };
    static constexpr Pt kCurve[] = {
        {3300.0f, 0},  {3500.0f, 5},  {3650.0f, 12}, {3720.0f, 22},
        {3760.0f, 32}, {3800.0f, 44}, {3850.0f, 55}, {3910.0f, 66},
        {3970.0f, 76}, {4030.0f, 84}, {4090.0f, 91}, {4140.0f, 96},
        {4185.0f, 99}, {4200.0f, 100},
    };
    constexpr int kN = static_cast<int>(sizeof(kCurve) / sizeof(kCurve[0]));
    if (mv <= kCurve[0].mv) return 0;
    if (mv >= kCurve[kN - 1].mv) return 100;
    for (int i = 1; i < kN; ++i) {
        if (mv <= kCurve[i].mv) {
            const float t = (mv - kCurve[i - 1].mv) / (kCurve[i].mv - kCurve[i - 1].mv);
            return static_cast<int>(kCurve[i - 1].pct + t * (kCurve[i].pct - kCurve[i - 1].pct) + 0.5f);
        }
    }
    return 100;
}

void sample_battery(std::uint32_t now_ms, std::uint8_t& out_pct, bool& out_chg) {
    static bool inited = false;
    static std::uint32_t last_sample_ms = 0;
    static std::uint32_t last_step_ms = 0;
    static std::uint32_t last_log_ms = 0;
    static float ema_mv = 0.0f;
    static int disp_pct = 100;
    static bool cached_chg = false;
    static int prev_chg = -1;
    static int prev_logged_pct = -1;

    if (!inited || now_ms - last_sample_ms >= 3000u) {
        last_sample_ms = now_ms;
        const int16_t raw_mv = M5.Power.getBatteryVoltage();
        const auto cstate = M5.Power.getChargeState();
        const bool chg = M5.Power.isCharging();
        const bool is_full = (cstate == m5::charge_state_t::full);
        cached_chg = chg;

        if (raw_mv > 2500 && raw_mv < 4600) {
            // Compensate terminal voltage rise from charging current (~85 mV) unless CV tail is full.
            float comp_mv = static_cast<float>(raw_mv);
            if (chg && !is_full && raw_mv < 4185) {
                comp_mv -= 85.0f;
            }
            if (!inited) {
                inited = true;
                ema_mv = comp_mv;
                disp_pct = is_full ? 100 : lipo_mv_to_pct(ema_mv);
                last_step_ms = now_ms;
            } else {
                // Smooth voltage bounce on load/plug transients
                ema_mv = ema_mv * 0.78f + comp_mv * 0.22f;
                const int target = is_full ? 100 : lipo_mv_to_pct(ema_mv);
                if (target > disp_pct) {
                    const std::uint32_t min_interval = (chg || is_full) ? 10000u : 18000u;
                    if (now_ms - last_step_ms >= min_interval) {
                        ++disp_pct;
                        last_step_ms = now_ms;
                    }
                } else if (target < disp_pct) {
                    const std::uint32_t min_interval = chg ? 20000u : 10000u;
                    if (now_ms - last_step_ms >= min_interval) {
                        --disp_pct;
                        last_step_ms = now_ms;
                    }
                }
            }

            if (now_ms - last_log_ms >= 10000u || prev_chg != (chg ? 1 : 0) ||
                prev_logged_pct != disp_pct) {
                last_log_ms = now_ms;
                prev_chg = chg ? 1 : 0;
                prev_logged_pct = disp_pct;
                Serial.printf("[m5sw] bat raw=%dmV comp=%.0fmV ema=%.0fmV chg=%d state=%d pct=%d%%\n",
                              static_cast<int>(raw_mv), comp_mv, ema_mv, chg ? 1 : 0,
                              static_cast<int>(cstate), disp_pct);
            }
        }
    }

    out_pct = static_cast<std::uint8_t>(std::max(0, std::min(100, disp_pct)));
    out_chg = cached_chg;
}

// WiFi 凭据持久化（开机自动重连上次成功的网络）
void save_wifi_creds(const char* ssid, const char* pwd) {
    Preferences p;
    p.begin("m5sw", false);
    p.putString("wifi_ssid", ssid != nullptr ? ssid : "");
    p.putString("wifi_pwd", pwd != nullptr ? pwd : "");
    p.end();
}

}  // namespace

bool Device::begin(DisplayCanvas& canvas) {
    canvas_ = &canvas;
    load_settings();

    M5.Display.setBrightness(static_cast<std::uint8_t>(brightness_ * 255 / 100));

    // ---- 音频硬件使能 ----
    // M5IOE1（PY32 IO 扩展器，I2C 0x4F）寄存器：
    //   0x03/0x04 = GPIO 模式（P1~P8 / P9~P14）  0x05/0x06 = 输出电平
    //   PIN_3(P3) = 音频总使能     PIN_10(P10) = 喇叭功放
    pinMode(14, OUTPUT);
    digitalWrite(14, HIGH);
    {
        auto ioe_read = [](std::uint8_t reg) -> std::uint8_t {
            std::uint8_t v = 0;
            M5.In_I2C.readRegister(0x4F, reg, &v, 1, 100000);
            return v;
        };
        auto ioe_write = [](std::uint8_t reg, std::uint8_t val) {
            M5.In_I2C.writeRegister8(0x4F, reg, val, 100000);
        };
        ioe_write(0x03, static_cast<std::uint8_t>(ioe_read(0x03) | (1u << 2)));
        ioe_write(0x04, static_cast<std::uint8_t>(ioe_read(0x04) | (1u << 1)));
        ioe_write(0x05, static_cast<std::uint8_t>(ioe_read(0x05) | (1u << 2)));
        ioe_write(0x06, static_cast<std::uint8_t>(ioe_read(0x06) | (1u << 1)));
        delay(40);
        Serial.printf("[m5sw] ioe audio: MODE_L=%02X MODE_H=%02X OUT_L=%02X OUT_H=%02X\n",
                      ioe_read(0x03), ioe_read(0x04), ioe_read(0x05), ioe_read(0x06));
    }
    Serial.printf("[m5sw] codec 0x18 -> %s\n", M5.In_I2C.scanID(0x18) ? "OK" : "NO");
    // Re-init M5.Speaker AFTER M5IOE1 powers up ES8311 so codec init regs (DAC/HP/gain) actually apply!
    M5.Speaker.end();
    delay(15);
    M5.Speaker.begin();
    M5.Speaker.setVolume(static_cast<std::uint8_t>(static_cast<int>(volume_) * 255 / 100));
    {
        std::uint8_t r12 = 0xFF, r13 = 0xFF, r32 = 0xFF;
        M5.In_I2C.readRegister(0x18, 0x12, &r12, 1, 100000);
        M5.In_I2C.readRegister(0x18, 0x13, &r13, 1, 100000);
        M5.In_I2C.readRegister(0x18, 0x32, &r32, 1, 100000);
        Serial.printf("[m5sw] spk re-init enabled=%d vol=%u/100 es8311(12=%02X 13=%02X 32=%02X)\n",
                      M5.Speaker.isEnabled() ? 1 : 0, static_cast<unsigned>(volume_), r12, r13, r32);
    }

    // SYS_I2C 已由 M5GFX/M5Unified 初始化，这里不再重复 begin
    sync_clock_from_rtc();

    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(true);
    WiFi.setSleep(false);  // Modem sleep 会让关联超时/丢包，官方配置也是常开
    // 按官方做法：凭据存 NVS，开机自动连接上次成功的网络
    {
        Preferences p;
        p.begin("m5sw", false);
        const String ssid = p.getString("wifi_ssid", "");
        const String pwd = p.getString("wifi_pwd", "");
        p.end();
        if (ssid.length() > 0) {
            Serial.printf("[m5sw] wifi auto-connect to saved '%s'\n", ssid.c_str());
            WiFi.begin(ssid.c_str(), pwd.length() > 0 ? pwd.c_str() : nullptr);
            wifi_connecting_ = true;
            wifi_connect_at_ = millis();
        }
    }

    // 曲库：/music 下的 mp3（有解码库时才会真的出声）
    track_count_ = 1;
    copy_str(tracks_[0].title, sizeof tracks_[0].title, "Night Drive");
    copy_str(tracks_[0].artist, sizeof tracks_[0].artist, "Lumen");
    tracks_[0].seconds = 214;

    CompanionCallbacks cb{};
    cb.ctx = this;
    cb.on_settings_change = [](int br, int vol, int lg, void* ctx) {
        auto* self = static_cast<Device*>(ctx);
        if (br >= 0) {
            self->brightness_ = static_cast<std::uint8_t>(std::max(10, std::min(100, br)));
            M5.Display.setBrightness(static_cast<std::uint8_t>(self->brightness_ * 255 / 100));
        }
        if (vol >= 0) {
            self->volume_ = static_cast<std::uint8_t>(std::max(0, std::min(100, vol)));
            self->companion_.set_volume(self->volume_);
        }
        if (lg >= 0 && lg < static_cast<int>(i18n::kLangCount)) {
            self->lang_ = static_cast<i18n::Lang>(lg);
        }
        self->save_settings();
    };
    cb.on_find_watch = [](void* ctx) {
        (void)ctx;
        M5.Speaker.tone(1760, 120);
        delay(140);
        M5.Speaker.tone(2093, 180);
    };
    cb.on_time_sync = [](std::int64_t epoch, std::int32_t tz, void* ctx) {
        static_cast<Device*>(ctx)->apply_time_from_phone(epoch, tz);
    };
    cb.on_notify_chime = [](void* ctx) {
        (void)ctx;
        M5.Speaker.tone(1318, 45);
    };
    cb.on_wake_screen = [](void* ctx) {
        static_cast<Device*>(ctx)->wake_requested_ = true;
    };
    cb.on_paired_event = [](void* ctx) {
        (void)ctx;
        M5.Speaker.tone(1046, 50);
        delay(60);
        M5.Speaker.tone(1568, 80);
    };
    cb.on_open_gallery = [](void* ctx) {
        static_cast<Device*>(ctx)->open_gallery_requested_ = true;
    };
    cb.on_photo_saved = [](void* ctx) {
        static_cast<Device*>(ctx)->rescan_photos_ = true;
    };
    cb.on_lang_query = [](int& br, int& vol, int& lg, bool& sw_r, std::uint32_t& sw_ms, void* ctx) {
        auto* self = static_cast<Device*>(ctx);
        br = self->brightness_;
        vol = self->volume_;
        lg = static_cast<int>(self->lang_);
        sw_r = self->sw_running_;
        sw_ms = self->sw_accum_ms_ + (self->sw_running_ ? millis() - self->sw_started_at_ : 0u);
    };
    companion_.begin(cb);
    companion_.set_volume(volume_);

    return true;
}

void Device::apply_time_from_phone(std::int64_t epoch_sec, std::int32_t tz_offset_sec) {
    // Store local-shifted epoch so localtime_r returns local wall time consistently with configTime.
    struct timeval tv {};
    tv.tv_sec = static_cast<time_t>(epoch_sec);
    settimeofday(&tv, nullptr);
    char tz_buf[24];
    const int hours = -(tz_offset_sec / 3600);
    std::snprintf(tz_buf, sizeof tz_buf, "UTC%+d", hours);
    setenv("TZ", tz_buf, 1);
    tzset();
    struct tm t {};
    const time_t now = time(nullptr);
    localtime_r(&now, &t);
    rtc_write(t);
    Serial.printf("[m5sw] time synced from phone %04d-%02d-%02d %02d:%02d:%02d (%s)\n",
                  t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, t.tm_hour, t.tm_min, t.tm_sec, tz_buf);
}

void Device::poll_network(std::uint32_t now_ms) {
    const bool connected = (WiFi.status() == WL_CONNECTED);
    char ip[16] = "";
    char ssid[33] = "";
    std::int16_t rssi = 0;
    if (connected) {
        copy_str(ip, sizeof ip, WiFi.localIP().toString().c_str());
        copy_str(ssid, sizeof ssid, WiFi.SSID().c_str());
        rssi = static_cast<std::int16_t>(WiFi.RSSI());
    }
    std::uint8_t bat = 100;
    bool chg = false;
    sample_battery(now_ms, bat, chg);
    companion_.loop(now_ms, connected, ip, ssid, rssi, bat, chg);
}

void Device::load_settings() {
    Preferences p;
    // 首次开机会话 nvs 里还没有这个命名空间：用可写模式打开让它自动创建，
    // 否则每次启动都会刷一行 "nvs_open failed: NOT_FOUND"。
    if (!p.begin("m5sw", false)) return;
    lang_ = static_cast<i18n::Lang>(p.getUChar("lang", 0));
    brightness_ = p.getUChar("bright", 70);
    wallpaper_ = p.getUChar("wall", 0);
    volume_ = p.getUChar("vol", 64);
    p.end();
    if (static_cast<std::size_t>(lang_) >= i18n::kLangCount) lang_ = i18n::Lang::ZhHans;
    if (brightness_ < 10) brightness_ = 10;
    if (brightness_ > 100) brightness_ = 100;
}

void Device::save_settings() {
    Preferences p;
    if (!p.begin("m5sw", false)) return;
    p.putUChar("lang", static_cast<std::uint8_t>(lang_));
    p.putUChar("bright", brightness_);
    p.putUChar("wall", wallpaper_);
    p.putUChar("vol", volume_);
    p.end();
}

void Device::sync_clock_from_rtc() {
    struct tm t {};
    if (!rtc_read(t)) return;
    const time_t epoch = mktime(&t);
    if (epoch > 1600000000) {
        struct timeval tv {};
        tv.tv_sec = epoch;
        settimeofday(&tv, nullptr);
    }
}

// 联网对时：Wi-Fi 连着的时候请求 NTP（国内优先阿里云，其次 pool.ntp.org）。
void Device::ntp_sync() {
    if (WiFi.status() != WL_CONNECTED) return;
    // 东八区。三个服务器依次尝试（国内优先，失败自动落到 pool/cloudflare）
    configTime(8 * 3600, 0, "ntp.aliyun.com", "pool.ntp.org", "time.cloudflare.com");
    ntp_requested_at_ = millis();
    Serial.printf("[m5sw] ntp requested (tz=+8)\n");
    // 同步结果无法立刻知道，标记为"待确认"，由 tick() 里校验并打印
    ntp_pending_ = true;
}

void Device::refresh(ui::Snapshot& st, std::uint32_t now_ms) {
    tick(now_ms);

    // 时间
    const time_t now = time(nullptr);
    // 校验 NTP 是否真的生效：年份 >= 2024 说明已经对时成功（否则是 1970）
    static bool ntp_reported = false;
    if (ntp_pending_ && now > 1700000000) {
        ntp_pending_ = false;
        ntp_reported = true;
        Serial.printf("[m5sw] ntp OK %04d-%02d-%02d %02d:%02d:%02d\n",
                      static_cast<int>(st.year), static_cast<int>(st.month),
                      static_cast<int>(st.day), static_cast<int>(st.hour),
                      static_cast<int>(st.minute), static_cast<int>(st.second));
    }
    struct tm t {};
    localtime_r(&now, &t);
    st.hour = static_cast<std::uint8_t>(t.tm_hour);
    st.minute = static_cast<std::uint8_t>(t.tm_min);
    st.second = static_cast<std::uint8_t>(t.tm_sec);
    st.wday = static_cast<std::uint8_t>(t.tm_wday);
    st.day = static_cast<std::uint8_t>(t.tm_mday);
    st.month = static_cast<std::uint8_t>(t.tm_mon + 1);
    st.year = static_cast<std::uint16_t>(t.tm_year + 1900);

    // 电量/充电状态：统一走带 Li-Po 曲线、充电补偿和限速滤波的 sample_battery()
    std::uint8_t bat_pct = 100;
    bool bat_chg = false;
    sample_battery(now_ms, bat_pct, bat_chg);
    st.battery = bat_pct;
    st.charging = bat_chg;

    st.lang = lang_;
    st.brightness = brightness_;
    st.wallpaper = wallpaper_;

    // Wi-Fi
    if (wifi_scanning_) {
    const int found = WiFi.scanComplete();
    static int last_found = -2;
    if (found >= 0 && found != last_found) {
        last_found = found;
        Serial.printf("[m5sw] wifi scan done: %d networks\n", found);
    }
        if (found >= 0) {
            ap_count_ = 0;
            const bool connected = WiFi.status() == WL_CONNECTED;
            for (int i = 0; i < found && ap_count_ < ui::kMaxAccessPoints; ++i) {
                auto& ap = aps_[ap_count_];
                copy_str(ap.ssid, sizeof ap.ssid, WiFi.SSID(i).c_str());
                if (ap.ssid[0] == '\0') continue;
                // 去重
                bool dup = false;
                for (int k = 0; k < ap_count_; ++k) {
                    if (std::strcmp(aps_[k].ssid, ap.ssid) == 0) dup = true;
                }
                if (dup) continue;
                ap.rssi = static_cast<std::int16_t>(WiFi.RSSI(i));
                ap.secure = WiFi.encryptionType(i) != WIFI_AUTH_OPEN;
                ap.connected = connected && WiFi.SSID() == WiFi.SSID(i);
                ap.saved = ap.connected;
                ++ap_count_;
            }
            WiFi.scanDelete();
            wifi_scanning_ = false;
        } else if (now_ms - wifi_scan_at_ > 15000) {
            wifi_scanning_ = false;  // 扫描卡死要有退路
        }
    }

    // WiFi 页开着却没连上时，每 20 秒自动重扫一次：
    // 上电瞬间扫描经常扫不到东西，列表空 ⇒ 界面没有任何可点的行（之前"啥也没显示"就是这个）
    if (!wifi_scanning_ && !wifi_connecting_ && WiFi.status() != WL_CONNECTED &&
        now_ms - wifi_scan_at_ > 20000u) {
        wifi_scan_start();
    }
    if (wifi_connecting_ && (WiFi.status() == WL_CONNECTED || now_ms - wifi_connect_at_ > 30000)) {
        wifi_connecting_ = false;
        if (WiFi.status() == WL_CONNECTED) {
            Serial.printf("[m5sw] wifi connected ip=%s\n", WiFi.localIP().toString().c_str());
            wifi_failed_ = false;
            ntp_sync();
        } else {
            // status 码含义：1=NO_SSID 4=CONNECT_FAILED 6=DISCONNECTED 等
            Serial.printf("[m5sw] wifi FAILED status=%d\n", static_cast<int>(WiFi.status()));
            wifi_failed_ = true;
            wifi_failed_at_ = now_ms;
        }
    }

    // 连接状态一变化就打一行，方便判断到底卡在扫描/握手/还是密码错
    static int last_status = -1;
    const int cur_status = static_cast<int>(WiFi.status());
    if (cur_status != last_status) {
        last_status = cur_status;
        Serial.printf("[m5sw] wifi status -> %d\n", cur_status);
    }

    st.wifi_on = wifi_on_;
    st.wifi_connected = WiFi.status() == WL_CONNECTED;
    st.wifi_link = wifi_connecting_ ? 1 : (wifi_failed_ ? 2 : 0);
    st.wifi_scanning = wifi_scanning_;
    st.ap_count = ap_count_;
    std::memcpy(st.aps, aps_, sizeof aps_);
    if (st.wifi_connected) {
        copy_str(st.wifi_ssid, sizeof st.wifi_ssid, WiFi.SSID().c_str());
        copy_str(st.wifi_ip, sizeof st.wifi_ip, WiFi.localIP().toString().c_str());
        st.wifi_rssi = static_cast<std::int16_t>(WiFi.RSSI());
    }

    // 蓝牙
    st.bt_on = bt_on_;
    st.bt_scanning = bt_scanning_;
    st.bt_count = bt_count_;
    std::memcpy(st.bt, bts_, sizeof bts_);
    if (bt_scanning_ && now_ms - bt_scan_at_ > 8000) {
        // 扫描窗口结束（结果在回调里已经收集）
        bt_scanning_ = false;
    }

    // 音乐
    st.playing = playing_;
    st.track_count = track_count_;
    st.track_index = track_index_;
    std::memcpy(st.tracks, tracks_, sizeof tracks_);
    st.volume = volume_;
    if (track_count_ > 0) {
        const std::uint32_t base = music_position_at_start_;
        const std::uint32_t extra = playing_ ? (millis() - music_started_at_) / 1000u : 0;
        const std::uint16_t total = tracks_[track_index_].seconds;
        std::uint32_t pos = base + extra;
        st.position_s = static_cast<std::uint16_t>(total > 0 ? pos % total : pos);
    }

    // 图库（程序化图形，所以只需要数量）
    // 图库：只显示 littlefs /photos 里真实存在的照片（*.565）。
    // 目录扫描只做一次，结果缓存；没有照片就是 0，界面显示"无照片"。
    static bool photos_scanned = false;
    static char photo_paths[8][28] = {};
    static std::uint8_t photo_total = 0;
    photo_count_ = photo_total;
    if (!photos_scanned || rescan_photos_) {
        photos_scanned = true;
        rescan_photos_ = false;
        photo_total = 0;
        // 3.x 下目录遍历（openNextFile）不可靠，改成直接探测 photo1..photoN 是否存在
        for (int i = 1; i <= 12; ++i) {
            char probe[40];
            std::snprintf(probe, sizeof probe, "/photos/photo%d.565", i);
            if (!LittleFS.exists(probe)) continue;
            std::snprintf(photo_paths[photo_total], sizeof photo_paths[0], "%s", probe);
            Serial.printf("[m5sw] photo %u: %s\n", static_cast<unsigned>(photo_total + 1),
                          photo_paths[photo_total]);
            ++photo_total;
        }
        Serial.printf("[m5sw] photos found: %u\n", static_cast<unsigned>(photo_total));
    }
    st.photo_count = photo_total;
    st.photo_index = (photo_total > 0) ? photo_index_override_ : 0;
    st.clock_mode = g_clock_mode;
    for (std::uint8_t i = 0; i < photo_total; ++i) {
        std::snprintf(st.photos[i], sizeof st.photos[i], "%s", photo_paths[i]);
    }
    st.photo_fullscreen = false;

    // 浏览器
    st.page_state = page_state_;
    copy_str(st.url, sizeof st.url, page_url_);
    copy_str(st.page_title, sizeof st.page_title, page_title_);
    st.line_count = page_line_count_;
    for (int i = 0; i < ui::kMaxPageLines; ++i) {
        std::memcpy(st.lines[i], page_lines_[i], ui::kPageLineLen);
    }

    // 秒表
    st.sw_running = sw_running_;
    st.sw_elapsed_ms = sw_accum_ms_ + (sw_running_ ? now_ms - sw_started_at_ : 0);

    // Phone companion state (pairing QR, weather, messages, media, toast)
    companion_.fill_snapshot(st, now_ms);
    phone_paired_ = st.phone_paired;
}

void Device::tick(std::uint32_t now_ms) {
    // 联网时每 10 分钟校一次时间（configTime 是幂等的，重复调用只是重新请求）
    if (wifi_on_ && WiFi.status() == WL_CONNECTED && now_ms - ntp_requested_at_ > 600000u) {
        ntp_sync();
    }
    // 每 60 秒把系统时间写回 RTC（拔电池后时间不丢）
    static std::uint32_t last_rtc = 0;
    if (millis() - last_rtc > 60000) {
        last_rtc = millis();
        const time_t now = time(nullptr);
        if (now > 1600000000) {
            struct tm t {};
            localtime_r(&now, &t);
            rtc_write(t);
        }
    }
}

void Device::wifi_scan_start() {
    if (WiFi.status() == WL_CONNECTED) return;      // 已连上就不用扫
    // 扫描被拒（返回 -1/-2）几乎都是因为射频正忙于"自动重连"。
    // 所以扫描前把连接尝试彻底停掉：关自动重连 -> 断开 -> 稍等射频稳定 -> 再扫。
    WiFi.setAutoReconnect(false);
    WiFi.disconnect(true, false);
    delay(120);
    wifi_connecting_ = false;
    WiFi.scanDelete();
    WiFi.mode(WIFI_STA);
    WiFi.setSleep(false);
    // 阻塞式扫描：连接中的异步扫描经常返回空列表，这里一次拿到结果（上限约 4 秒）
    const int n = WiFi.scanNetworks(false /*blocking*/, false);
    Serial.printf("[m5sw] wifi scan(blocking) -> %d\\n", n);
    wifi_scanning_ = true;
    wifi_scan_at_ = millis();
    Serial.printf("[m5sw] wifi scan start\n");
}

void Device::wifi_connect(int index) {
    if (index < 0 || index >= ap_count_) return;
    // 每次连接前都清一遍状态：扫描/上次失败会留下残留，直接 begin() 会假连不上
    WiFi.persistent(false);
    // 用 wifioff=false：只断开不清空射频，否则紧接着 begin() 容易直接失败
    WiFi.disconnect(false, false);
    WiFi.mode(WIFI_STA);
    const bool ok = WiFi.begin(aps_[index].ssid);  // 开放网络
    Serial.printf("[m5sw] wifi begin(%s) -> %d\n", aps_[index].ssid, ok ? 1 : 0);
    // 开放网络没有密码：存个空密码，下次开机自动连
    save_wifi_creds(aps_[index].ssid, "");
    wifi_connecting_ = true;
    wifi_connect_at_ = millis();
    wifi_target_ = index;
    wifi_failed_ = false;
    aps_[index].saved = true;
}

void Device::bt_toggle(bool on) {
#if defined(M5SW_BLE)
    bt_on_ = on;
    companion_.set_ble_enabled(on);
    Serial.printf("[m5sw] bt_toggle(%d) heap=%u\n", on ? 1 : 0,
                  static_cast<unsigned>(ESP.getFreeHeap()));
#else
    (void)on;
    bt_on_ = false;
    bt_scanning_ = false;
    bt_count_ = 0;
    Serial.println("[m5sw] bt disabled in this build");
#endif
}

void Device::bt_scan_start() {
#if defined(M5SW_BLE)
    if (!bt_on_) return;
    bt_scanning_ = true;
    bt_scan_at_ = millis();
    bt_count_ = 0;
    if (!BLE.isInitialized()) BLE.begin("M5StopWatch");
    xTaskCreate(
        [](void* arg) {
            auto* self = static_cast<Device*>(arg);
            BLEScan scan = BLE.getScan();
            scan.setActiveScan(true);
            // 3.x API：startBlocking(毫秒) 阻塞扫描并返回 Results 容器
            BLEScan::Results results = scan.startBlocking(3000);
            const int n = static_cast<int>(results.size());  // 3.x: Results::size()
            Serial.printf("[m5sw] bt scan found %d\n", n);
            for (int i = 0; i < n && self->bt_count_ < ui::kMaxBtDevices; ++i) {
                BLEAdvertisedDevice d = results.getDevice(i);
                // 过滤掉自己：我们自己在广播 "M5StopWatch"，会出现在扫描结果里
                if (d.haveName() && d.getName() == "M5StopWatch") continue;
                auto& out = self->bts_[self->bt_count_];
                copy_str(out.name, sizeof out.name, d.haveName() ? d.getName().c_str() : "(BLE)");
                out.rssi = static_cast<std::int8_t>(d.getRSSI());
                out.paired = false;
                ++self->bt_count_;
            }
            self->bt_scanning_ = false;
            vTaskDelete(nullptr);
        },
        "bt_scan", 4096, this, 1, nullptr);
#else
    bt_scanning_ = false;
    bt_count_ = 0;
    Serial.println("[m5sw] bt scan skipped (disabled)");
#endif
}

void Device::browser_fetch(const char* url) {
    page_state_ = 1;  // loading
    page_line_count_ = 0;
    page_title_[0] = '\0';
    copy_str(page_url_, sizeof page_url_, url);

    if (WiFi.status() != WL_CONNECTED) {
        page_state_ = 2;  // offline
        return;
    }

    HTTPClient http;
    String u = url;
    if (!u.startsWith("http://") && !u.startsWith("https://")) u = "http://" + u;
    http.setTimeout(8000);
    // TLS 的"不校验证书"是客户端的能力，HTTPClient 本身没有 setInsecure()。
    // 公开站点这样够用；真要看 https 页面时再换成 CA 证书。
    bool begun = false;
    if (u.startsWith("https://")) {
        static WiFiClientSecure tls;
        static bool tls_ready = false;
        if (!tls_ready) {
            tls.setInsecure();
            tls_ready = true;
        }
        begun = http.begin(tls, u);
    } else {
        begun = http.begin(u);
    }
    if (!begun) {
        page_state_ = 3;
        return;
    }
    const int code = http.GET();
    if (code != 200) {
        page_state_ = 3;
        http.end();
        return;
    }
    const String payload = http.getString();
    http.end();

    if (!html::extract_title(payload.c_str(), payload.length(), page_title_, sizeof page_title_)) {
        copy_str(page_title_, sizeof page_title_, "Page");
    }
    const html::Result r = html::extract(payload.c_str(), payload.length(), page_lines_,
                                         ui::kMaxPageLines);
    page_line_count_ = static_cast<std::uint8_t>(r.lines);
    page_state_ = 4;  // done
}

void Device::music_apply_track() {
    music_started_at_ = millis();
    music_position_at_start_ = 0;
    M5.Speaker.setVolume(static_cast<std::uint8_t>(static_cast<int>(volume_) * 255 / 100));
}

void Device::perform(const ui::Action& a) {
    switch (a.act) {
        case ui::Act::WifiToggle:
            wifi_on_ = !wifi_on_;
            WiFi.mode(wifi_on_ ? WIFI_STA : WIFI_OFF);
            break;
        case ui::Act::WifiScan:
            wifi_scan_start();
            break;
        case ui::Act::WifiConnect:
            wifi_connect(a.index);
            break;
        case ui::Act::WifiForget:
            WiFi.disconnect(true);
            break;
        case ui::Act::BtToggle:
            bt_toggle(!bt_on_);
            break;
        case ui::Act::BtScan:
            bt_scan_start();
            break;
        case ui::Act::BtPair:
            // 简化：点击即记住该设备（真正的 GATT 连接留给后续）
            if (a.index >= 0 && a.index < bt_count_) bts_[a.index].paired = true;
            break;
        case ui::Act::MusicToggle:
            if (companion_.music_output_watch()) {
                companion_.music_toggle_play();
                break;
            }
            if (phone_paired_) {
                companion_.send_media_cmd("toggle");
            }
            playing_ = !playing_;
            if (playing_) {
                music_started_at_ = millis();
                M5.Speaker.tone(880, 25);
            } else {
                music_position_at_start_ = static_cast<std::uint16_t>(
                    music_position_at_start_ + (millis() - music_started_at_) / 1000u);
                M5.Speaker.stop();
            }
            break;
        case ui::Act::MusicNext:
            if (phone_paired_ || companion_.music_output_watch()) {
                companion_.music_step_track(+1);
                break;
            }
            if (track_count_ > 0) track_index_ = static_cast<std::uint8_t>((track_index_ + 1) % track_count_);
            music_apply_track();
            break;
        case ui::Act::MusicPrev:
            if (phone_paired_ || companion_.music_output_watch()) {
                companion_.music_step_track(-1);
                break;
            }
            if (track_count_ > 0) {
                track_index_ = static_cast<std::uint8_t>((track_index_ + track_count_ - 1) % track_count_);
            }
            music_apply_track();
            break;
        case ui::Act::MusicToggleOutput:
            companion_.music_toggle_output();
            break;
        case ui::Act::MusicPlayTrack:
            companion_.music_play_track(a.index);
            break;
        case ui::Act::GalleryToggleSource:
            companion_.gallery_toggle_source();
            break;
        case ui::Act::GallerySavePhoto:
            companion_.gallery_save_current();
            break;
        case ui::Act::MusicSeek:
            if (track_count_ > 0) {
                music_position_at_start_ =
                    static_cast<std::uint16_t>(a.value * tracks_[track_index_].seconds);
                music_started_at_ = millis();
            }
            break;
        case ui::Act::SetVolume:
            volume_ = static_cast<std::uint8_t>(std::max(0, std::min(100, static_cast<int>(a.value * 100))));
            companion_.set_volume(volume_);
            save_settings();
            break;
        case ui::Act::SetBrightness:
            brightness_ = static_cast<std::uint8_t>(std::max(10, std::min(100, static_cast<int>(a.value * 100))));
            M5.Display.setBrightness(static_cast<std::uint8_t>(brightness_ * 255 / 100));
            save_settings();
            break;
        case ui::Act::PhotoNext:
            if (companion_.gallery_phone_mode()) {
                companion_.gallery_step_photo(+1);
                break;
            }
            if (photo_count_ > 0) {
                photo_index_override_ =
                    static_cast<std::uint8_t>((photo_index_override_ + 1) % photo_count_);
                Serial.printf("[m5sw] photo -> %u/%u\n",
                              static_cast<unsigned>(photo_index_override_ + 1),
                              static_cast<unsigned>(photo_count_));
            }
            break;
        case ui::Act::PhotoPrev:
            if (companion_.gallery_phone_mode()) {
                companion_.gallery_step_photo(-1);
                break;
            }
            if (photo_count_ > 0) {
                photo_index_override_ = static_cast<std::uint8_t>(
                    (photo_index_override_ + photo_count_ - 1) % photo_count_);
                Serial.printf("[m5sw] photo -> %u/%u\n",
                              static_cast<unsigned>(photo_index_override_ + 1),
                              static_cast<unsigned>(photo_count_));
            }
            break;        case ui::Act::ResetDefaults:
            brightness_ = 78;
            volume_ = 80;
            lang_ = i18n::Lang::ZhHans;
            wallpaper_ = 0;
            save_settings();
            M5.Display.setBrightness(static_cast<std::uint8_t>(brightness_ * 255 / 100));
            companion_.set_volume(volume_);
            break;
        case ui::Act::SetLanguage:
            lang_ = static_cast<i18n::Lang>(a.index);
            save_settings();
            break;
        case ui::Act::SetWallpaper:
            wallpaper_ = static_cast<std::uint8_t>(a.index);
            if (canvas_ != nullptr) canvas_->rebuild_backdrop(wallpaper_);
            save_settings();
            break;
        case ui::Act::PhotoOpen:
            // 全屏由 UI 自己维护，这里不用做硬件动作
            break;
        case ui::Act::BrowserSubmit:
            browser_fetch(page_url_);
            break;
        case ui::Act::BrowserReload:
            browser_fetch(page_url_);
            break;
        case ui::Act::BrowserHome:
            browser_fetch("m5stack.com");
            break;
        case ui::Act::StopwatchToggle:
            if (sw_running_) {
                sw_accum_ms_ += millis() - sw_started_at_;
                sw_running_ = false;
            } else {
                sw_started_at_ = millis();
                sw_running_ = true;
            }
            break;
        case ui::Act::StopwatchLap:
            M5.Speaker.tone(1320, 20);
            break;
        case ui::Act::StopwatchReset:
            sw_running_ = false;
            sw_accum_ms_ = 0;
            break;
        case ui::Act::SyncTime:
            ntp_sync();
            M5.Speaker.tone(1568, 25);
            break;
        case ui::Act::ClockModeToggle:
            g_clock_mode ^= 1u;  // 刻度 <-> 计时
            M5.Speaker.tone(1318, 20);
            break;
        case ui::Act::OpenPairing:
            break;
        case ui::Act::PairRefresh:
            companion_.refresh_qr_token();
            break;
        case ui::Act::PairUnpair:
            companion_.unpair();
            break;
        case ui::Act::FindPhone:
            companion_.trigger_find_phone();
            M5.Speaker.tone(1175, 30);
            break;
        case ui::Act::WeatherRefresh:
            companion_.request_weather_refresh();
            break;
        case ui::Act::MsgOpen:
            companion_.mark_message_read(a.index);
            break;
        case ui::Act::MsgReply:
            companion_.send_reply(a.index, a.text);
            M5.Speaker.tone(1480, 25);
            break;
        case ui::Act::MsgClear:
            companion_.clear_messages();
            break;
        case ui::Act::WifiPassword:
            wifi_target_ = a.index;  // 记住要给哪个 AP 输密码
            break;
        case ui::Act::SetText:
            if (a.index == ui::kTextTargetBrowserUrl) {
                copy_str(page_url_, sizeof page_url_, a.text);
                browser_fetch(page_url_);
            } else if (wifi_target_ >= 0 && wifi_target_ < ap_count_) {
                WiFi.persistent(false);
                WiFi.disconnect(false, false);
                WiFi.mode(WIFI_STA);
                const bool ok = WiFi.begin(aps_[wifi_target_].ssid, a.text);
                Serial.printf("[m5sw] wifi begin(%s, pwd len=%u) -> %d\n",
                              aps_[wifi_target_].ssid, static_cast<unsigned>(strlen(a.text)),
                              ok ? 1 : 0);
                save_wifi_creds(aps_[wifi_target_].ssid, a.text);
                wifi_connecting_ = true;
                wifi_connect_at_ = millis();
                wifi_failed_ = false;
            }
            break;
        default:
            break;
    }
}

}  // namespace m5sw::hal
