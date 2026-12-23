// state.hpp - UI input/output (Snapshot data + Action commands)
#pragma once

#include <cstdint>

#include "core/i18n.hpp"

namespace m5sw::ui {

inline constexpr int kMaxAccessPoints = 10;
inline constexpr int kMaxBtDevices = 8;
inline constexpr int kMaxTracks = 8;
inline constexpr int kMaxPhotos = 12;
inline constexpr int kMaxPageLines = 8;
inline constexpr int kPageLineLen = 52;
inline constexpr int kMaxMessages = 12;
inline constexpr int kMsgTextLen = 128;
inline constexpr int kMaxPhoneTracks = 16;
inline constexpr int kMaxPhonePhotos = 24;

struct PhoneTrack {
    std::uint32_t id;
    char title[40];
    char artist[28];
    std::uint16_t seconds;
};

struct PhonePhoto {
    std::uint32_t id;
    char name[28];
};

struct AccessPoint {
    char ssid[33];
    std::int16_t rssi;
    bool secure;
    bool connected;
    bool saved;
};

struct BtDevice {
    char name[32];
    std::int8_t rssi;
    bool paired;
};

struct Track {
    char title[40];
    char artist[28];
    std::uint16_t seconds;
};

struct ForecastDay {
    char label[12];
    std::uint8_t code;  // 0=sun 1=partly 2=cloud 3=rain 4=storm 5=snow 6=fog 7=night
    std::int8_t high;
    std::int8_t low;
};

struct WatchMessage {
    std::uint32_t id;
    char app[20];
    char sender[28];
    char text[kMsgTextLen];
    char time[8];  // "21:47"
    bool can_reply;
    bool from_watch;
    bool unread;
};

enum class ScreenId : std::uint8_t {
    Home = 0,
    Launcher,
    Weather,
    Messages,
    Clock,
    Timer,
    Wifi,
    Bluetooth,
    Gallery,
    Music,
    Browser,
    Settings,
    Pairing,
    Count
};

enum class Act : std::uint8_t {
    None = 0,
    OpenApp,
    Back,
    Home,
    OpenLauncher,
    WifiToggle,
    WifiScan,
    WifiConnect,
    WifiForget,
    BtToggle,
    BtScan,
    BtPair,
    BtUnpair,
    MusicToggle,
    MusicNext,
    MusicPrev,
    MusicSeek,
    SetVolume,
    SetBrightness,
    SetLanguage,
    ResetDefaults,
    SetWallpaper,
    PhotoOpen,
    PhotoNext,
    PhotoPrev,
    PhotoClose,
    BrowserSubmit,
    BrowserReload,
    BrowserHome,
    StopwatchToggle,
    StopwatchLap,
    StopwatchReset,
    ClockModeToggle,
    SyncTime,
    SetText,       // index: 0 = Wi-Fi password, 1 = browser URL, 2 = message reply/compose
    WifiPassword,  // request password for AP index
    // Companion phone actions
    OpenPairing,
    PairRefresh,
    PairUnpair,
    FindPhone,
    WeatherRefresh,
    MsgOpen,
    MsgClose,
    MsgReply,      // index = message index, text = reply text
    MsgCompose,    // open keyboard to send message to phone
    MsgClear,
    // Phone audio library & gallery viewing
    MusicToggleOutput,
    MusicOpenLibrary,
    MusicCloseLibrary,
    MusicPlayTrack,   // index = phone_tracks index
    GalleryToggleSource,
    GallerySavePhoto,
    GalleryRefresh,
};

inline constexpr int kTextTargetWifiPassword = 0;
inline constexpr int kTextTargetBrowserUrl = 1;
inline constexpr int kTextTargetMessage = 2;

struct Action {
    Act act = Act::None;
    std::int16_t index = -1;
    float value = 0.0f;
    char text[64] = {};
};

class Host {
public:
    virtual ~Host() = default;
    virtual void perform(const Action& a) = 0;
};

struct Snapshot {
    // Time & power
    std::uint8_t hour = 21, minute = 47, second = 6;
    std::uint8_t wday = 3, day = 23, month = 12;  // wday: 0=Sun
    std::uint16_t year = 2026;
    std::uint8_t battery = 87;
    bool charging = true;

    i18n::Lang lang = i18n::Lang::ZhHans;
    std::uint8_t wallpaper = 0;
    std::uint8_t brightness = 75;

    // Wi-Fi
    bool wifi_on = true;
    bool wifi_connected = true;
    bool wifi_scanning = false;
    char wifi_ssid[33] = "M5-Office";
    char wifi_ip[16] = "192.168.1.42";
    std::int16_t wifi_rssi = -54;
    std::uint8_t wifi_link = 0;  // 0=idle 1=connecting 2=failed
    std::uint8_t ap_count = 0;
    AccessPoint aps[kMaxAccessPoints] = {};

    // Bluetooth
    bool bt_on = true;
    bool bt_scanning = false;
    bool bt_connected = false;
    std::uint8_t bt_count = 0;
    char bt_local_name[32] = "M5StopWatch";
    BtDevice bt[kMaxBtDevices] = {};

    // Companion phone pairing
    bool phone_paired = false;
    bool phone_online = false;
    bool find_phone_ringing = false;
    char phone_name[32] = "";
    char phone_ip[20] = "";
    std::uint8_t phone_battery = 0;
    bool phone_charging = false;
    std::uint16_t pair_port = 8765;
    char pair_token[12] = "A7F3C219";
    char pair_code[8] = "4821";
    char device_id[12] = "0000";
    char pair_url[96] = "m5sw://p?ip=192.168.1.100&t=00000000";

    // Weather (synced from Android phone via Hong Kong Observatory / Open-Meteo)
    bool weather_valid = false;
    std::uint8_t weather_code = 0;  // 0=sun 1=partly 2=cloud 3=rain 4=storm 5=snow 6=fog 7=night
    std::int8_t weather_temp = 22;
    std::int8_t weather_feels = 21;
    std::int8_t weather_high = 26;
    std::int8_t weather_low = 16;
    std::uint8_t weather_humidity = 55;
    std::uint8_t weather_wind = 12;
    std::uint16_t weather_aqi = 32;
    char weather_city[28] = "";
    char weather_cond[20] = "";
    char weather_updated[8] = "";
    char weather_source[12] = "";      // "HKO" or "OpenMeteo"
    char weather_warn_code[12] = "";   // e.g. "TC8NE", "WRAINA", "WRAINB"
    char weather_warn_text[48] = "";   // e.g. "黄色暴雨警告信号"
    std::uint8_t weather_warn_level = 0;  // 0=none, 1=amber/info, 2=red/high, 3=extreme/black/TC8+
    std::uint8_t weather_warn_count = 0;
    ForecastDay forecast[3] = {};

    // Messages / Notifications
    std::uint8_t msg_count = 0;
    std::uint8_t msg_unread = 0;
    std::int8_t msg_open_index = -1;  // -1 = list, >=0 = detail view
    WatchMessage msgs[kMaxMessages] = {};

    // Music (phone MediaSession / phone audio library / watch speaker direct stream)
    bool playing = false;
    bool media_from_phone = false;
    bool music_output_watch = false;  // false = phone speaker/BT, true = watch speaker PCM stream
    bool music_buffering = false;
    bool music_library_open = false;
    std::uint8_t track_count = 0;
    std::uint8_t track_index = 0;
    std::uint16_t position_s = 0;
    std::uint8_t volume = 64;
    Track tracks[kMaxTracks] = {};
    std::uint8_t phone_track_count = 0;
    std::uint32_t active_track_id = 0;
    PhoneTrack phone_tracks[kMaxPhoneTracks] = {};

    // Gallery (local LittleFS photos + live phone photos)
    std::uint8_t photo_count = 0;
    std::uint8_t photo_index = 0;
    char photos[kMaxPhotos][28] = {};
    bool photo_fullscreen = false;
    bool gallery_phone_mode = false;
    bool gallery_loading = false;
    std::uint8_t phone_photo_count = 0;
    std::uint8_t phone_photo_index = 0;
    std::uint32_t gallery_live_photo_id = 0;
    const std::uint16_t* gallery_live_pixels = nullptr;
    PhonePhoto phone_photos[kMaxPhonePhotos] = {};

    // Browser
    std::uint8_t page_state = 0;  // 0 idle 1 loading 2 offline 3 fail 4 done
    char url[64] = "m5stack.com";
    char page_title[48] = "";
    std::uint8_t line_count = 0;
    char lines[kMaxPageLines][kPageLineLen] = {};

    // Stopwatch
    bool sw_running = false;
    std::uint32_t sw_elapsed_ms = 0;
    std::uint8_t sw_laps = 0;
    std::uint32_t sw_lap_ms[5] = {0, 0, 0, 0, 0};

    // Touch feedback & scroll state
    std::int16_t press_x = -1;
    std::int16_t press_y = -1;
    std::uint8_t clock_mode = 0;
    std::int16_t focus = 0;
    std::int16_t scroll = 0;  // UI-controlled vertical offset (Settings/Messages)

    // Brief floating toast overlay (incoming message / action confirmation)
    bool toast_active = false;
    char toast_title[24] = "";
    char toast_body[44] = "";
};

}  // namespace m5sw::ui
