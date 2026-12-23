// media_client.hpp - Streams phone audio (16kHz mono PCM) to M5.Speaker & fetches 466x466 RGB565 photos
#pragma once

#include <cstdint>

namespace m5sw::hal {

class MediaClient {
public:
    bool begin();

    // Update paired phone media endpoint (e.g. 192.168.1.18:8766) + auth token
    void set_endpoint(const char* phone_ip, std::uint16_t phone_port, const char* token);

    // Watch-speaker direct PCM streaming from phone audio file ID
    void start_audio_stream(std::uint32_t track_id, const char* title, const char* artist,
                            std::uint16_t dur_s);
    void stop_audio_stream();
    void set_volume(std::uint8_t vol_0_100);
    bool is_streaming() const { return streaming_; }
    bool is_buffering() const { return buffering_; }
    std::uint16_t stream_pos_s() const;
    std::uint32_t stream_track_id() const { return stream_track_id_; }

    // Fetch a 466x466 little-endian RGB565 photo from phone into PSRAM buffer (async task).
    void request_photo(std::uint32_t image_id, bool save_to_flash);
    bool photo_loading() const { return photo_loading_; }
    bool has_live_photo() const { return live_photo_ready_; }
    std::uint32_t live_photo_id() const { return live_photo_id_; }
    const std::uint16_t* live_photo_pixels() const { return live_photo_buf_; }
    std::uint32_t live_photo_version() const { return live_photo_ver_; }
    bool consume_photo_saved_flag() {
        const bool v = photo_saved_flag_;
        photo_saved_flag_ = false;
        return v;
    }

    // Save currently loaded live photo permanently to LittleFS /photos/photoN.565
    bool save_live_photo_to_flash();

private:
    static void audio_task_trampoline(void* arg);
    static void photo_task_trampoline(void* arg);
    void audio_task_run();
    void photo_task_run();

    char phone_ip_[20] = "";
    std::uint16_t phone_port_ = 8766;
    char token_[12] = "";

    // Audio streaming state
    volatile bool streaming_ = false;
    volatile bool stop_req_ = false;
    volatile bool buffering_ = false;
    volatile bool audio_task_alive_ = false;
    std::uint32_t stream_track_id_ = 0;
    std::uint32_t stream_start_ms_ = 0;
    std::uint8_t volume_ = 70;
    std::int16_t* pcm_buf_[2] = {nullptr, nullptr};

    // Live phone photo state (PSRAM 466*466*2 bytes = 434,312 bytes)
    std::uint16_t* live_photo_buf_ = nullptr;
    volatile bool photo_loading_ = false;
    volatile bool live_photo_ready_ = false;
    volatile bool photo_saved_flag_ = false;
    volatile std::uint32_t live_photo_ver_ = 0;
    std::uint32_t live_photo_id_ = 0;
    std::uint32_t pending_photo_id_ = 0;
    bool pending_photo_save_ = false;
    volatile bool photo_task_alive_ = false;
};

}  // namespace m5sw::hal
