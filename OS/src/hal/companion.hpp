// companion.hpp - Local Wi-Fi companion bridge between M5StopWatch and Android app
//
// Runs a lightweight HTTP JSON server on port 8765 with mDNS advertisement (_m5sw._tcp).
// Both directions work cleanly even behind phone NAT:
//   - Phone -> Watch: HTTP POST /api/weather, /api/messages, /api/media, /api/time, /api/glyphs, ...
//   - Watch -> Phone: Watch queues events (reply, message, find_phone, media, weather_refresh)
//                     and Phone polls GET /api/events?ack=<last_seq>.
#pragma once

#include <cstdint>

#include "hal/media_client.hpp"
#include "ui/state.hpp"

namespace m5sw::hal {

struct CompanionCallbacks {
    void (*on_settings_change)(int brightness, int volume, int lang, void* ctx) = nullptr;
    void (*on_find_watch)(void* ctx) = nullptr;
    void (*on_time_sync)(std::int64_t epoch_sec, std::int32_t tz_offset_sec, void* ctx) = nullptr;
    void (*on_notify_chime)(void* ctx) = nullptr;
    void (*on_wake_screen)(void* ctx) = nullptr;
    void (*on_paired_event)(void* ctx) = nullptr;
    void (*on_open_gallery)(void* ctx) = nullptr;
    void (*on_photo_saved)(void* ctx) = nullptr;
    void (*on_lang_query)(int& brightness, int& volume, int& lang, bool& sw_running,
                          std::uint32_t& sw_elapsed_ms, void* ctx) = nullptr;
    void* ctx = nullptr;
};

class Companion {
public:
    bool begin(const CompanionCallbacks& cb);
    void loop(std::uint32_t now_ms, bool wifi_connected, const char* wifi_ip, const char* wifi_ssid,
              std::int16_t wifi_rssi, std::uint8_t battery, bool charging);

    // Fill Snapshot fields owned by Companion.
    void fill_snapshot(ui::Snapshot& st, std::uint32_t now_ms) const;

    // Watch-originated actions
    void refresh_qr_token();
    void unpair();
    void trigger_find_phone();
    void request_weather_refresh();
    void send_media_cmd(const char* cmd);
    void send_reply(int msg_index, const char* text);
    void mark_message_read(int msg_index);
    void clear_messages();
    void set_volume(std::uint8_t vol_0_100);
    void music_toggle_output();
    void music_play_track(int index);
    void music_step_track(int delta);
    bool music_toggle_play();
    bool music_output_watch() const { return music_output_watch_; }
    void gallery_toggle_source();
    void gallery_step_photo(int delta);
    void gallery_save_current();
    bool gallery_phone_mode() const { return gallery_phone_mode_; }
    void set_ble_enabled(bool on);
    bool ble_connected() const { return ble_connected_; }

    // Called from BLE callback (buffered safely) or loop
    void handle_ble_rx_bytes(const char* data, std::size_t len);
    void set_ble_connected(bool connected);

    // True once if a new pairing just completed (used by main.cpp to drop forced-QR mode).
    bool consume_just_paired();

private:
    void load_state();
    void save_state();
    void rebuild_pair_url(const char* ip);
    void push_event(const char* type, const char* text = nullptr, std::uint32_t msg_id = 0,
                    const char* cmd = nullptr);
    void add_message(std::uint32_t id, const char* app, const char* sender, const char* text,
                     const char* time_str, bool can_reply, bool from_watch);
    void show_toast(const char* title, const char* body, std::uint32_t duration_ms = 5000u);
    void start_server_if_needed();
    void start_ble_if_needed();
    void process_ble_line(const char* line);
    void ble_notify_json(const char* json);
    void apply_weather_json(const char* b, const char* end_obj);
    void apply_message_json(const char* b, const char* end_obj);
    void apply_media_json(const char* b, const char* end_obj);
    void apply_time_json(const char* b, const char* end_obj);
    void apply_phone_json(const char* b, const char* end_obj);
    void apply_settings_json(const char* b, const char* end_obj);

    struct PendingEvent {
        std::uint32_t seq = 0;
        char type[20] = {};
        std::uint32_t msg_id = 0;
        char cmd[16] = {};
        char text[80] = {};
    };

    CompanionCallbacks cb_{};
    bool server_started_ = false;
    bool mdns_started_ = false;
    bool ble_started_ = false;
    bool ble_enabled_ = true;
    volatile bool ble_connected_ = false;
    std::uint32_t last_ble_seen_ms_ = 0;

    bool paired_ = false;
    bool just_paired_ = false;
    char device_id_[12] = "0000";
    char pair_token_[12] = "";
    char pair_code_[8] = "";
    char auth_token_[12] = "";
    char phone_name_[32] = "";
    char phone_ip_[20] = "";
    std::uint16_t phone_media_port_ = 8766;
    std::uint8_t phone_battery_ = 0;
    bool phone_charging_ = false;
    std::uint32_t last_phone_seen_ms_ = 0;
    std::uint16_t port_ = 8765;
    char pair_url_[96] = "";
    char last_ip_[16] = "";
    char last_ssid_[33] = "";
    std::int16_t last_rssi_ = 0;
    std::uint8_t last_battery_ = 0;
    bool last_charging_ = false;

    bool find_phone_ringing_ = false;
    std::uint32_t find_phone_until_ms_ = 0;

    // Weather cache
    bool weather_valid_ = false;
    std::uint8_t weather_code_ = 0;
    std::int8_t weather_temp_ = 0;
    std::int8_t weather_feels_ = 0;
    std::int8_t weather_high_ = 0;
    std::int8_t weather_low_ = 0;
    std::uint8_t weather_humidity_ = 0;
    std::uint8_t weather_wind_ = 0;
    std::uint16_t weather_aqi_ = 0;
    char weather_city_[28] = "";
    char weather_cond_[20] = "";
    char weather_updated_[8] = "";
    char weather_source_[12] = "";
    char weather_warn_code_[12] = "";
    char weather_warn_text_[48] = "";
    std::uint8_t weather_warn_level_ = 0;
    std::uint8_t weather_warn_count_ = 0;
    ui::ForecastDay forecast_[3] = {};

    // Media synced from Android MediaSession + local phone library
    MediaClient media_client_;
    bool music_output_watch_ = true;  // Default to watch speaker playback!
    bool media_active_ = false;
    bool media_playing_ = false;
    char media_title_[40] = "";
    char media_artist_[28] = "";
    std::uint16_t media_dur_s_ = 0;
    std::uint16_t media_pos_s_ = 0;
    std::uint32_t media_updated_ms_ = 0;
    std::uint32_t active_track_id_ = 0;
    ui::PhoneTrack phone_tracks_[ui::kMaxPhoneTracks] = {};
    std::uint8_t phone_track_count_ = 0;

    // Phone gallery list
    bool gallery_phone_mode_ = false;
    bool gallery_auto_switched_ = false;
    ui::PhonePhoto phone_photos_[ui::kMaxPhonePhotos] = {};
    std::uint8_t phone_photo_count_ = 0;
    std::uint8_t phone_photo_index_ = 0;

    // Messages ring buffer (newest at index 0)
    ui::WatchMessage msgs_[ui::kMaxMessages] = {};
    std::uint8_t msg_count_ = 0;
    std::uint32_t next_local_msg_id_ = 100000u;

    // Outgoing event queue (watch -> phone)
    static constexpr int kMaxEvents = 16;
    PendingEvent events_[kMaxEvents] = {};
    int event_count_ = 0;
    std::uint32_t next_seq_ = 1;

    // Toast overlay
    bool toast_active_ = false;
    std::uint32_t toast_until_ms_ = 0;
    char toast_title_[24] = "";
    char toast_body_[44] = "";
};

}  // namespace m5sw::hal
