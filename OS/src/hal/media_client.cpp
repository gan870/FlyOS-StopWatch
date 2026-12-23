#include "hal/media_client.hpp"

#include <Arduino.h>
#include <LittleFS.h>
#include <M5Unified.h>
#include <WiFi.h>
#include <WiFiClient.h>
#include <esp_heap_caps.h>

#include <cstdio>
#include <cstring>

#include "core/glass.hpp"

namespace m5sw::hal {
namespace {

constexpr std::size_t kPhotoPixels = static_cast<std::size_t>(glass::kScreenSize) * glass::kScreenSize;
constexpr std::size_t kPhotoBytes = kPhotoPixels * sizeof(std::uint16_t);
constexpr std::size_t kPcmChunkSamples = 4096;  // 8KB per ping-pong chunk (~256ms @ 16kHz)
constexpr std::uint32_t kPcmSampleRate = 16000u;

void copy_str(char* dst, std::size_t cap, const char* src) {
    if (!dst || cap == 0) return;
    std::size_t i = 0;
    if (src) {
        for (; i + 1 < cap && src[i] != '\0'; ++i) dst[i] = src[i];
    }
    dst[i] = '\0';
}

// Parse HTTP response header end ("\r\n\r\n") and return HTTP status code.
int read_http_headers(WiFiClient& cli, int& content_len, bool& chunked, std::uint32_t timeout_ms) {
    content_len = -1;
    chunked = false;
    const std::uint32_t start = millis();
    char line[256];
    int status = -1;
    bool first = true;

    while (millis() - start < timeout_ms) {
        if (!cli.connected() && !cli.available()) break;
        if (!cli.available()) { delay(4); continue; }
        const std::size_t n = cli.readBytesUntil('\n', line, sizeof(line) - 1);
        line[n] = '\0';
        // trim trailing \r
        if (n > 0 && line[n - 1] == '\r') line[n - 1] = '\0';
        if (first) {
            first = false;
            const char* sp = std::strchr(line, ' ');
            if (sp) status = std::atoi(sp + 1);
            continue;
        }
        if (line[0] == '\0') return status;  // end of headers
        if (strncasecmp(line, "Content-Length:", 15) == 0) {
            content_len = std::atoi(line + 15);
        } else if (strncasecmp(line, "Transfer-Encoding:", 18) == 0 &&
                   strcasestr(line + 18, "chunked") != nullptr) {
            chunked = true;
        }
    }
    return status;
}

// Read exact bytes from WiFiClient (supports both Content-Length & raw stream close).
std::size_t read_exact(WiFiClient& cli, std::uint8_t* dst, std::size_t want,
                       std::uint32_t timeout_ms, volatile bool* stop_flag) {
    std::size_t got = 0;
    std::uint32_t last_rx = millis();
    while (got < want) {
        if (stop_flag && *stop_flag) break;
        const int avail = cli.available();
        if (avail > 0) {
            const std::size_t ask = (static_cast<std::size_t>(avail) < want - got)
                                        ? static_cast<std::size_t>(avail)
                                        : (want - got);
            const int r = cli.read(dst + got, ask);
            if (r > 0) {
                got += static_cast<std::size_t>(r);
                last_rx = millis();
                continue;
            }
        }
        if (!cli.connected() && !cli.available()) break;
        if (millis() - last_rx > timeout_ms) break;
        delay(2);
    }
    return got;
}

}  // namespace

bool MediaClient::begin() {
    live_photo_buf_ = static_cast<std::uint16_t*>(
        heap_caps_malloc(kPhotoBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    pcm_buf_[0] = static_cast<std::int16_t*>(
        heap_caps_malloc(kPcmChunkSamples * sizeof(std::int16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    pcm_buf_[1] = static_cast<std::int16_t*>(
        heap_caps_malloc(kPcmChunkSamples * sizeof(std::int16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    Serial.printf("[m5sw] media_client PSRAM photo=%p pcm0=%p pcm1=%p\n",
                  live_photo_buf_, pcm_buf_[0], pcm_buf_[1]);
    return live_photo_buf_ != nullptr;
}

void MediaClient::set_endpoint(const char* phone_ip, std::uint16_t phone_port, const char* token) {
    copy_str(phone_ip_, sizeof phone_ip_, phone_ip);
    phone_port_ = phone_port > 0 ? phone_port : 8766;
    copy_str(token_, sizeof token_, token);
}

void MediaClient::set_volume(std::uint8_t vol_0_100) {
    volume_ = vol_0_100 > 100 ? 100 : vol_0_100;
    M5.Speaker.setVolume(static_cast<std::uint8_t>(static_cast<int>(volume_) * 255 / 100));
}

std::uint16_t MediaClient::stream_pos_s() const {
    if (!streaming_ || stream_start_ms_ == 0) return 0;
    return static_cast<std::uint16_t>((millis() - stream_start_ms_) / 1000u);
}

void MediaClient::start_audio_stream(std::uint32_t track_id, const char* title, const char* artist,
                                     std::uint16_t dur_s) {
    (void)title;
    (void)artist;
    (void)dur_s;
    if (phone_ip_[0] == '\0' || !pcm_buf_[0] || !pcm_buf_[1]) return;

    stop_audio_stream();
    // Wait briefly if previous task is winding down
    for (int i = 0; i < 40 && audio_task_alive_; ++i) delay(15);

    stream_track_id_ = track_id;
    stop_req_ = false;
    streaming_ = true;
    buffering_ = true;
    stream_start_ms_ = millis();
    audio_task_alive_ = true;

    xTaskCreatePinnedToCore(audio_task_trampoline, "m5sw_audio", 6144, this, 2, nullptr, 0);
}

void MediaClient::stop_audio_stream() {
    stop_req_ = true;
    streaming_ = false;
    buffering_ = false;
    M5.Speaker.stop();
}

void MediaClient::audio_task_trampoline(void* arg) {
    static_cast<MediaClient*>(arg)->audio_task_run();
    vTaskDelete(nullptr);
}

void MediaClient::audio_task_run() {
    Serial.printf("[m5sw] audio stream start id=%u -> %s:%u\n",
                  static_cast<unsigned>(stream_track_id_), phone_ip_,
                  static_cast<unsigned>(phone_port_));
    if (!M5.Speaker.isEnabled()) M5.Speaker.begin();
    M5.Speaker.setVolume(static_cast<std::uint8_t>(static_cast<int>(volume_) * 255 / 100));

    WiFiClient cli;
    cli.setTimeout(5000);
    if (!cli.connect(phone_ip_, phone_port_)) {
        Serial.println("[m5sw] audio connect failed");
        streaming_ = false;
        buffering_ = false;
        audio_task_alive_ = false;
        return;
    }

    char req[256];
    std::snprintf(req, sizeof req,
                  "GET /media/audio/%u/pcm?token=%s HTTP/1.0\r\n"
                  "Host: %s:%u\r\n"
                  "Connection: close\r\n\r\n",
                  static_cast<unsigned>(stream_track_id_), token_, phone_ip_,
                  static_cast<unsigned>(phone_port_));
    cli.print(req);

    int content_len = -1;
    bool chunked = false;
    const int status = read_http_headers(cli, content_len, chunked, 6000u);
    if (status != 200) {
        Serial.printf("[m5sw] audio HTTP status=%d\n", status);
        cli.stop();
        streaming_ = false;
        buffering_ = false;
        audio_task_alive_ = false;
        return;
    }

    stream_start_ms_ = millis();
    int bank = 0;
    bool logged_first = false;
    while (!stop_req_) {
        std::int16_t* dst = pcm_buf_[bank];
        const std::size_t bytes =
            read_exact(cli, reinterpret_cast<std::uint8_t*>(dst),
                       kPcmChunkSamples * sizeof(std::int16_t), 6000u, &stop_req_);
        const std::size_t samples = bytes / sizeof(std::int16_t);
        if (samples == 0 || stop_req_) break;
        buffering_ = false;

        // Wait until at most 1 chunk is queued in M5.Speaker (smooth double-buffered playback)
        while (!stop_req_ && M5.Speaker.isPlaying(0) > 1) {
            delay(10);
        }
        if (stop_req_) break;
        const bool ok = M5.Speaker.playRaw(dst, samples, kPcmSampleRate, false, 1, 0);
        if (!logged_first) {
            logged_first = true;
            Serial.printf("[m5sw] audio first chunk samples=%u ok=%d spk_en=%d vol=%u\n",
                          static_cast<unsigned>(samples), ok ? 1 : 0,
                          M5.Speaker.isEnabled() ? 1 : 0, static_cast<unsigned>(volume_));
        }
        bank ^= 1;
    }

    cli.stop();
    while (!stop_req_ && M5.Speaker.isPlaying(0) > 0) delay(20);
    streaming_ = false;
    buffering_ = false;
    audio_task_alive_ = false;
    Serial.println("[m5sw] audio stream ended");
}

void MediaClient::request_photo(std::uint32_t image_id, bool save_to_flash) {
    // Always check if endpoint is empty (helps debug silent failures)
    if (phone_ip_[0] == '\0' || !live_photo_buf_) {
        Serial.printf("[m5sw] photo skip ip='%s' buf=%p\n", phone_ip_, live_photo_buf_);
        return;
    }
    pending_photo_id_ = image_id;
    pending_photo_save_ = save_to_flash;
    if (photo_task_alive_) return;  // task will pick up latest request
    photo_loading_ = true;
    photo_task_alive_ = true;
    xTaskCreatePinnedToCore(photo_task_trampoline, "m5sw_photo", 6144, this, 1, nullptr, 0);
}

void MediaClient::photo_task_trampoline(void* arg) {
    static_cast<MediaClient*>(arg)->photo_task_run();
    vTaskDelete(nullptr);
}

void MediaClient::photo_task_run() {
    while (true) {
        const std::uint32_t img_id = pending_photo_id_;
        const bool do_save = pending_photo_save_;
        pending_photo_id_ = 0;
        pending_photo_save_ = false;
        photo_loading_ = true;

        Serial.printf("[m5sw] photo fetch id=%u from %s:%u\n",
                      static_cast<unsigned>(img_id), phone_ip_,
                      static_cast<unsigned>(phone_port_));
        WiFiClient cli;
        cli.setTimeout(8000);
        if (cli.connect(phone_ip_, phone_port_)) {
            char req[256];
            std::snprintf(req, sizeof req,
                          "GET /media/images/%u/rgb565?size=%d&token=%s HTTP/1.0\r\n"
                          "Host: %s:%u\r\n"
                          "Connection: close\r\n\r\n",
                          static_cast<unsigned>(img_id), glass::kScreenSize, token_,
                          phone_ip_, static_cast<unsigned>(phone_port_));
            cli.print(req);
            int content_len = -1;
            bool chunked = false;
            const int status = read_http_headers(cli, content_len, chunked, 8000u);
            if (status == 200) {
                const std::size_t got = read_exact(
                    cli, reinterpret_cast<std::uint8_t*>(live_photo_buf_), kPhotoBytes,
                    12000u, nullptr);
                if (got == kPhotoBytes) {
                    live_photo_id_ = img_id;
                    live_photo_ready_ = true;
                    ++live_photo_ver_;
                    Serial.printf("[m5sw] photo loaded id=%u (%u bytes)\n",
                                  static_cast<unsigned>(img_id), static_cast<unsigned>(got));
                    if (do_save && save_live_photo_to_flash()) {
                        photo_saved_flag_ = true;
                    }
                } else {
                    Serial.printf("[m5sw] photo short read %u/%u\n",
                                  static_cast<unsigned>(got), static_cast<unsigned>(kPhotoBytes));
                }
            } else {
                Serial.printf("[m5sw] photo HTTP status=%d\n", status);
            }
            cli.stop();
        }
        photo_loading_ = false;
        if (pending_photo_id_ == 0) break;
    }
    photo_task_alive_ = false;
}

bool MediaClient::save_live_photo_to_flash() {
    if (!live_photo_ready_ || !live_photo_buf_) return false;
    LittleFS.mkdir("/photos");
    // Find next unused slot photo1..photo12 (overwrite photo12 if full)
    int slot = 1;
    for (int i = 1; i <= 12; ++i) {
        char p[32];
        std::snprintf(p, sizeof p, "/photos/photo%d.565", i);
        if (!LittleFS.exists(p)) { slot = i; break; }
        slot = (i == 12) ? 1 : i;
    }
    char path[32];
    std::snprintf(path, sizeof path, "/photos/photo%d.565", slot);
    File f = LittleFS.open(path, "w");
    if (!f) return false;
    const std::size_t wrote = f.write(reinterpret_cast<const std::uint8_t*>(live_photo_buf_), kPhotoBytes);
    f.close();
    Serial.printf("[m5sw] saved photo -> %s (%u bytes)\n", path, static_cast<unsigned>(wrote));
    return wrote == kPhotoBytes;
}

}  // namespace m5sw::hal
