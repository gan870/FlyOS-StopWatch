#include "hal/companion.hpp"

#include <Arduino.h>
#include <ESPmDNS.h>
#include <M5Unified.h>
#include <Preferences.h>
#include <WebServer.h>
#include <WiFi.h>
#include <esp_random.h>
#if defined(M5SW_BLE)
#include <BLE.h>
#endif

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "core/dyn_glyphs.hpp"

namespace m5sw::hal {
namespace {

WebServer g_http(8765);
Companion* g_self = nullptr;

#if defined(M5SW_BLE)
constexpr const char* kBleServiceUuid = "6E400001-B5A3-F393-E0A9-E50E24DCCA9E";
constexpr const char* kBleRxUuid      = "6E400002-B5A3-F393-E0A9-E50E24DCCA9E";
constexpr const char* kBleTxUuid      = "6E400003-B5A3-F393-E0A9-E50E24DCCA9E";
BLECharacteristic g_ble_tx;
portMUX_TYPE g_ble_mux = portMUX_INITIALIZER_UNLOCKED;
char g_ble_rx_buf[1024];
std::size_t g_ble_rx_len = 0;
char g_ble_line_queue[4][512];
int g_ble_line_head = 0;
int g_ble_line_tail = 0;
int g_ble_line_count = 0;
#endif

void copy_str(char* dst, std::size_t cap, const char* src) {
    if (!dst || cap == 0) return;
    std::size_t i = 0;
    if (src) {
        for (; i + 1 < cap && src[i] != '\0'; ++i) dst[i] = src[i];
    }
    dst[i] = '\0';
}

// ---------------------------------------------------------------- Minimal JSON helpers

void json_escape(const char* src, char* dst, std::size_t cap) {
    if (!dst || cap == 0) return;
    std::size_t o = 0;
    for (std::size_t i = 0; src && src[i] != '\0' && o + 2 < cap; ++i) {
        const unsigned char c = static_cast<unsigned char>(src[i]);
        if (c == '"' || c == '\\') {
            if (o + 3 >= cap) break;
            dst[o++] = '\\';
            dst[o++] = static_cast<char>(c);
        } else if (c == '\n') {
            if (o + 3 >= cap) break;
            dst[o++] = '\\';
            dst[o++] = 'n';
        } else if (c == '\r') {
            continue;
        } else if (c == '\t') {
            dst[o++] = ' ';
        } else if (c >= 0x20) {
            dst[o++] = static_cast<char>(c);
        }
    }
    dst[o] = '\0';
}

int hex_val(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

void append_utf8(std::uint32_t cp, char* dst, std::size_t& o, std::size_t cap) {
    if (cp < 0x80) {
        if (o + 1 < cap) dst[o++] = static_cast<char>(cp);
    } else if (cp < 0x800) {
        if (o + 2 < cap) {
            dst[o++] = static_cast<char>(0xC0 | (cp >> 6));
            dst[o++] = static_cast<char>(0x80 | (cp & 0x3F));
        }
    } else if (cp < 0x10000) {
        if (o + 3 < cap) {
            dst[o++] = static_cast<char>(0xE0 | (cp >> 12));
            dst[o++] = static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            dst[o++] = static_cast<char>(0x80 | (cp & 0x3F));
        }
    } else if (o + 4 < cap) {
        dst[o++] = static_cast<char>(0xF0 | (cp >> 18));
        dst[o++] = static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
        dst[o++] = static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        dst[o++] = static_cast<char>(0x80 | (cp & 0x3F));
    }
}

const char* skip_ws(const char* p) {
    while (p && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) ++p;
    return p;
}

// Find `"key":` within a JSON object slice `[begin, end)` at top level (depth 0).
const char* find_key_value(const char* begin, const char* end, const char* key) {
    if (!begin || !key) return nullptr;
    const std::size_t klen = std::strlen(key);
    int depth = 0;
    bool in_str = false;
    for (const char* p = begin; p < end && *p != '\0'; ++p) {
        if (in_str) {
            if (*p == '\\' && p + 1 < end) { ++p; continue; }
            if (*p == '"') in_str = false;
            continue;
        }
        if (*p == '{' || *p == '[') { ++depth; continue; }
        if (*p == '}' || *p == ']') { --depth; if (depth < 0) return nullptr; continue; }
        if (*p == '"') {
            if (depth == 0 && (p + 1 + klen + 1) < end && std::strncmp(p + 1, key, klen) == 0 &&
                p[1 + klen] == '"') {
                const char* after = skip_ws(p + 2 + klen);
                if (after < end && *after == ':') return skip_ws(after + 1);
            }
            in_str = true;
        }
    }
    return nullptr;
}

// Parse JSON string starting at opening `"`. Returns pointer right after closing `"`.
const char* parse_json_string(const char* p, char* out, std::size_t cap) {
    if (!p || *p != '"') {
        if (out && cap > 0) out[0] = '\0';
        return nullptr;
    }
    ++p;
    std::size_t o = 0;
    while (*p && *p != '"') {
        if (*p == '\\' && p[1] != '\0') {
            ++p;
            if (*p == '"' || *p == '\\' || *p == '/') {
                if (out && o + 1 < cap) out[o++] = *p;
            } else if (*p == 'n') {
                if (out && o + 1 < cap) out[o++] = '\n';
            } else if (*p == 'r') {
                // skip
            } else if (*p == 't') {
                if (out && o + 1 < cap) out[o++] = ' ';
            } else if (*p == 'u' && p[1] && p[2] && p[3] && p[4]) {
                const int h0 = hex_val(p[1]), h1 = hex_val(p[2]), h2 = hex_val(p[3]), h3 = hex_val(p[4]);
                if (h0 >= 0 && h1 >= 0 && h2 >= 0 && h3 >= 0) {
                    const std::uint32_t cp =
                        static_cast<std::uint32_t>((h0 << 12) | (h1 << 8) | (h2 << 4) | h3);
                    if (out) append_utf8(cp, out, o, cap);
                }
                p += 4;
            }
        } else {
            if (out && o + 1 < cap) out[o++] = *p;
        }
        ++p;
    }
    if (out && cap > 0) out[o < cap ? o : cap - 1] = '\0';
    return *p == '"' ? p + 1 : p;
}

bool json_get_str(const char* obj_start, const char* obj_end, const char* key,
                  char* out, std::size_t cap) {
    const char* v = find_key_value(obj_start, obj_end, key);
    if (!v || *v != '"') return false;
    return parse_json_string(v, out, cap) != nullptr;
}

bool json_get_long(const char* obj_start, const char* obj_end, const char* key, long& out) {
    const char* v = find_key_value(obj_start, obj_end, key);
    if (!v) return false;
    char* endp = nullptr;
    const long val = std::strtol(v, &endp, 10);
    if (endp == v) return false;
    out = val;
    return true;
}

bool json_get_bool(const char* obj_start, const char* obj_end, const char* key, bool& out) {
    const char* v = find_key_value(obj_start, obj_end, key);
    if (!v) return false;
    if (std::strncmp(v, "true", 4) == 0) { out = true; return true; }
    if (std::strncmp(v, "false", 5) == 0) { out = false; return true; }
    if (*v == '1') { out = true; return true; }
    if (*v == '0') { out = false; return true; }
    return false;
}

// Find matching closing '}' or ']' for opener at `open`.
const char* find_matching(const char* open, const char* end) {
    const char ch_open = *open;
    const char ch_close = (ch_open == '{') ? '}' : ']';
    int depth = 0;
    bool in_str = false;
    for (const char* p = open; p < end && *p; ++p) {
        if (in_str) {
            if (*p == '\\' && p + 1 < end) { ++p; continue; }
            if (*p == '"') in_str = false;
            continue;
        }
        if (*p == '"') in_str = true;
        else if (*p == ch_open) ++depth;
        else if (*p == ch_close) {
            --depth;
            if (depth == 0) return p;
        }
    }
    return nullptr;
}

std::size_t b64_decode(const char* src, std::uint8_t* dst, std::size_t max_out) {
    static const std::int8_t kLut[128] = {
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,62,-1,-1,-1,63,
        52,53,54,55,56,57,58,59,60,61,-1,-1,-1,-1,-1,-1,
        -1, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9,10,11,12,13,14,
        15,16,17,18,19,20,21,22,23,24,25,-1,-1,-1,-1,-1,
        -1,26,27,28,29,30,31,32,33,34,35,36,37,38,39,40,
        41,42,43,44,45,46,47,48,49,50,51,-1,-1,-1,-1,-1
    };
    std::size_t out = 0;
    std::uint32_t acc = 0;
    int bits = 0;
    for (const char* p = src; p && *p; ++p) {
        const unsigned char c = static_cast<unsigned char>(*p);
        if (c == '=') break;
        if (c >= 128) continue;
        const std::int8_t v = kLut[c];
        if (v < 0) continue;
        acc = (acc << 6) | static_cast<std::uint32_t>(v);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            if (out >= max_out) break;
            dst[out++] = static_cast<std::uint8_t>((acc >> bits) & 0xFFu);
        }
    }
    return out;
}

String build_missing_json() {
    std::uint8_t sizes[32];
    std::uint32_t cps[32];
    const std::size_t n = font::dyn_get_missing(sizes, cps, 32);
    String s = "[";
    for (std::size_t i = 0; i < n; ++i) {
        if (i > 0) s += ',';
        char item[32];
        std::snprintf(item, sizeof item, "{\"s\":%u,\"cp\":%u}",
                      static_cast<unsigned>(sizes[i]), static_cast<unsigned>(cps[i]));
        s += item;
    }
    s += "]";
    return s;
}

bool is_private_lan_ip(const IPAddress& ip) {
    const uint8_t a = ip[0], b = ip[1];
    return a == 10 || (a == 172 && b >= 16 && b <= 31) || (a == 192 && b == 168) ||
           (a == 169 && b == 254) || a == 127;
}

void send_json(int code, const String& body) {
    // No wildcard CORS header so browser websites on the LAN cannot access watch endpoints.
    g_http.sendHeader("Cache-Control", "no-store");
    g_http.sendHeader("X-Content-Type-Options", "nosniff");
    g_http.send(code, "application/json; charset=utf-8", body);
}

}  // namespace

bool Companion::begin(const CompanionCallbacks& cb) {
    cb_ = cb;
    g_self = this;

    // Derive stable 4-hex device ID from eFuse MAC
    const std::uint64_t mac = ESP.getEfuseMac();
    std::snprintf(device_id_, sizeof device_id_, "%04X",
                  static_cast<unsigned>((mac >> 32) & 0xFFFFu));

    load_state();
    if (pair_token_[0] == '\0') refresh_qr_token();
    media_client_.begin();
    media_client_.set_endpoint(phone_ip_, phone_media_port_, auth_token_[0] ? auth_token_ : pair_token_);
    start_ble_if_needed();
    return true;
}

void Companion::set_ble_enabled(bool on) {
    ble_enabled_ = on;
#if defined(M5SW_BLE)
    if (on) {
        start_ble_if_needed();
    } else if (ble_started_) {
        ble_connected_ = false;
        BLE.getAdvertising().stop();
    }
#endif
}

void Companion::set_ble_connected(bool connected) {
    ble_connected_ = connected;
    if (connected) last_ble_seen_ms_ = millis();
}

void Companion::handle_ble_rx_bytes(const char* data, std::size_t len) {
#if defined(M5SW_BLE)
    if (!data || len == 0) return;
    portENTER_CRITICAL(&g_ble_mux);
    for (std::size_t i = 0; i < len; ++i) {
        const char c = data[i];
        if (c == '\n' || c == '\r') {
            if (g_ble_rx_len > 0) {
                g_ble_rx_buf[g_ble_rx_len] = '\0';
                if (g_ble_line_count < 4 && g_ble_rx_len < sizeof(g_ble_line_queue[0])) {
                    std::memcpy(g_ble_line_queue[g_ble_line_tail], g_ble_rx_buf, g_ble_rx_len + 1);
                    g_ble_line_tail = (g_ble_line_tail + 1) % 4;
                    ++g_ble_line_count;
                }
                g_ble_rx_len = 0;
            }
        } else if (g_ble_rx_len + 1 < sizeof(g_ble_rx_buf)) {
            g_ble_rx_buf[g_ble_rx_len++] = c;
        }
    }
    portEXIT_CRITICAL(&g_ble_mux);
#else
    (void)data; (void)len;
#endif
}

void Companion::ble_notify_json(const char* json) {
#if defined(M5SW_BLE)
    if (!ble_started_ || !ble_connected_ || !json) return;
    const std::size_t total = std::strlen(json);
    char chunk[180];
    std::size_t pos = 0;
    while (pos < total) {
        const std::size_t n = std::min<std::size_t>(160, total - pos);
        std::memcpy(chunk, json + pos, n);
        pos += n;
        if (pos >= total && n < sizeof(chunk) - 1) {
            chunk[n] = '\n';
            g_ble_tx.notify(reinterpret_cast<const uint8_t*>(chunk), n + 1);
        } else {
            g_ble_tx.notify(reinterpret_cast<const uint8_t*>(chunk), n);
        }
        delay(8);
    }
#else
    (void)json;
#endif
}

void Companion::start_ble_if_needed() {
#if defined(M5SW_BLE)
    if (ble_started_ || !ble_enabled_) return;
    if (!BLE.isInitialized()) {
        if (BLE.begin("M5StopWatch") != BTStatus::OK) {
            Serial.println("[m5sw] BLE.begin failed");
            return;
        }
    }
    BLEServer server = BLE.createServer();
    server.advertiseOnDisconnect(true);
    server.onConnect([this](BLEServer&, const BLEConnInfo&) {
        set_ble_connected(true);
        Serial.println("[m5sw] BLE phone connected");
    });
    server.onDisconnect([this](BLEServer&, const BLEConnInfo&, uint8_t) {
        set_ble_connected(false);
        Serial.println("[m5sw] BLE phone disconnected");
    });

    BLEService svc = server.createService(BLEUUID(kBleServiceUuid));
    BLECharacteristic rx = svc.createCharacteristic(
        BLEUUID(kBleRxUuid),
        BLEProperty::Write | BLEProperty::WriteNR,
        BLEPermission::WriteOpen);
    rx.onWrite([this](BLECharacteristic& chr, const BLEConnInfo&) {
        std::size_t len = 0;
        const uint8_t* ptr = chr.getValue(&len);
        if (ptr && len > 0) handle_ble_rx_bytes(reinterpret_cast<const char*>(ptr), len);
    });

    g_ble_tx = svc.createCharacteristic(
        BLEUUID(kBleTxUuid),
        BLEProperty::Read | BLEProperty::Notify,
        BLEPermission::ReadOpen);
    g_ble_tx.setValue("{\"op\":\"hello\",\"name\":\"M5StopWatch\"}");

    server.start();
    BLEAdvertising adv = BLE.getAdvertising();
    adv.addServiceUUID(BLEUUID(kBleServiceUuid));
    adv.setScanResponse(true);
    adv.start();
    ble_started_ = true;
    Serial.println("[m5sw] BLE GATT companion advertising as M5StopWatch");
#endif
}

void Companion::apply_time_json(const char* b, const char* end_obj) {
    long epoch = 0, tz = 8 * 3600;
    if (json_get_long(b, end_obj, "epoch", epoch) && epoch > 1600000000L) {
        json_get_long(b, end_obj, "tzOffsetSec", tz);
        if (cb_.on_time_sync) cb_.on_time_sync(epoch, static_cast<std::int32_t>(tz), cb_.ctx);
    }
}

void Companion::apply_phone_json(const char* b, const char* end_obj) {
    long bat = phone_battery_, mport = phone_media_port_;
    bool chg = phone_charging_;
    char pname[32] = "";
    if (json_get_long(b, end_obj, "battery", bat)) {
        phone_battery_ = static_cast<std::uint8_t>(std::max<long>(0, std::min<long>(100, bat)));
    }
    if (json_get_long(b, end_obj, "mediaPort", mport) && mport > 0) {
        phone_media_port_ = static_cast<std::uint16_t>(mport);
    }
    if (json_get_bool(b, end_obj, "charging", chg)) phone_charging_ = chg;
    if (json_get_str(b, end_obj, "name", pname, sizeof pname) && pname[0]) {
        copy_str(phone_name_, sizeof phone_name_, pname);
    }
    media_client_.set_endpoint(phone_ip_, phone_media_port_, auth_token_[0] ? auth_token_ : pair_token_);
}

void Companion::apply_weather_json(const char* b, const char* end_obj) {
    char prev_warn_code[12] = "";
    std::uint8_t prev_warn_level = weather_warn_level_;
    copy_str(prev_warn_code, sizeof prev_warn_code, weather_warn_code_);

    long v = 0;
    if (json_get_long(b, end_obj, "code", v)) weather_code_ = static_cast<std::uint8_t>(v);
    if (json_get_long(b, end_obj, "temp", v)) weather_temp_ = static_cast<std::int8_t>(v);
    if (json_get_long(b, end_obj, "feels", v)) weather_feels_ = static_cast<std::int8_t>(v);
    if (json_get_long(b, end_obj, "high", v)) weather_high_ = static_cast<std::int8_t>(v);
    if (json_get_long(b, end_obj, "low", v)) weather_low_ = static_cast<std::int8_t>(v);
    if (json_get_long(b, end_obj, "humidity", v)) {
        weather_humidity_ = static_cast<std::uint8_t>(std::max<long>(0, std::min<long>(100, v)));
    }
    if (json_get_long(b, end_obj, "wind", v)) {
        weather_wind_ = static_cast<std::uint8_t>(std::max<long>(0, std::min<long>(250, v)));
    }
    if (json_get_long(b, end_obj, "aqi", v)) {
        weather_aqi_ = static_cast<std::uint16_t>(std::max<long>(0, std::min<long>(999, v)));
    }
    json_get_str(b, end_obj, "city", weather_city_, sizeof weather_city_);
    json_get_str(b, end_obj, "cond", weather_cond_, sizeof weather_cond_);
    json_get_str(b, end_obj, "updated", weather_updated_, sizeof weather_updated_);
    json_get_str(b, end_obj, "source", weather_source_, sizeof weather_source_);

    // Optional warning signal fields (Hong Kong Observatory warnings, etc.)
    char wc[12] = "";
    char wt[48] = "";
    long wl = 0, wcnt = 0;
    const bool has_warn_code = json_get_str(b, end_obj, "warnCode", wc, sizeof wc);
    const bool has_warn_text = json_get_str(b, end_obj, "warnText", wt, sizeof wt);
    const bool has_warn_lvl = json_get_long(b, end_obj, "warnLevel", wl);
    const bool has_warn_cnt = json_get_long(b, end_obj, "warnCount", wcnt);
    if (has_warn_code || has_warn_text || has_warn_lvl || has_warn_cnt) {
        copy_str(weather_warn_code_, sizeof weather_warn_code_, wc);
        copy_str(weather_warn_text_, sizeof weather_warn_text_, wt);
        weather_warn_level_ = static_cast<std::uint8_t>(std::max<long>(0, std::min<long>(3, wl)));
        weather_warn_count_ = static_cast<std::uint8_t>(std::max<long>(0, std::min<long>(15, wcnt)));
    }

    const char* arr = find_key_value(b, end_obj, "forecast");
    if (arr && *arr == '[') {
        const char* arr_end = find_matching(arr, end_obj);
        if (arr_end) {
            const char* p = arr + 1;
            for (int i = 0; i < 3 && p < arr_end; ++i) {
                p = skip_ws(p);
                if (*p != '{') break;
                const char* oe = find_matching(p, arr_end);
                if (!oe) break;
                json_get_str(p + 1, oe, "day", forecast_[i].label, sizeof forecast_[i].label);
                long fv = 0;
                if (json_get_long(p + 1, oe, "code", fv)) forecast_[i].code = static_cast<std::uint8_t>(fv);
                if (json_get_long(p + 1, oe, "high", fv)) forecast_[i].high = static_cast<std::int8_t>(fv);
                if (json_get_long(p + 1, oe, "low", fv)) forecast_[i].low = static_cast<std::int8_t>(fv);
                p = skip_ws(oe + 1);
                if (*p == ',') ++p;
            }
        }
    }
    weather_valid_ = true;

    // Alert user immediately on new or upgraded weather warning signals
    if (weather_warn_level_ > 0 && weather_warn_text_[0] &&
        (weather_warn_level_ != prev_warn_level ||
         std::strcmp(weather_warn_code_, prev_warn_code) != 0)) {
        show_toast("天气预警", weather_warn_text_, 6500u);
        if (cb_.on_wake_screen) cb_.on_wake_screen(cb_.ctx);
        if (cb_.on_notify_chime) cb_.on_notify_chime(cb_.ctx);
    }
}

void Companion::apply_message_json(const char* b, const char* end_obj) {
    long id = static_cast<long>(next_local_msg_id_++);
    bool can_reply = true;
    char app[20] = "Phone", sender[28] = "Message", text[ui::kMsgTextLen] = "", tstr[8] = "";
    json_get_long(b, end_obj, "id", id);
    json_get_bool(b, end_obj, "canReply", can_reply);
    json_get_str(b, end_obj, "app", app, sizeof app);
    json_get_str(b, end_obj, "sender", sender, sizeof sender);
    json_get_str(b, end_obj, "text", text, sizeof text);
    json_get_str(b, end_obj, "time", tstr, sizeof tstr);
    if (tstr[0] == '\0') {
        const time_t now = time(nullptr);
        struct tm t {};
        localtime_r(&now, &t);
        std::snprintf(tstr, sizeof tstr, "%02d:%02d", t.tm_hour, t.tm_min);
    }
    add_message(static_cast<std::uint32_t>(id), app, sender, text, tstr, can_reply, false);
    show_toast(sender, text, 5000u);
    if (cb_.on_wake_screen) cb_.on_wake_screen(cb_.ctx);
    if (cb_.on_notify_chime) cb_.on_notify_chime(cb_.ctx);
}

void Companion::apply_media_json(const char* b, const char* end_obj) {
    json_get_str(b, end_obj, "title", media_title_, sizeof media_title_);
    json_get_str(b, end_obj, "artist", media_artist_, sizeof media_artist_);
    json_get_bool(b, end_obj, "playing", media_playing_);
    long v = 0;
    if (json_get_long(b, end_obj, "durSec", v)) media_dur_s_ = static_cast<std::uint16_t>(std::max<long>(0, v));
    if (json_get_long(b, end_obj, "posSec", v)) media_pos_s_ = static_cast<std::uint16_t>(std::max<long>(0, v));
    media_active_ = (media_title_[0] != '\0');
    media_updated_ms_ = millis();
}

void Companion::apply_settings_json(const char* b, const char* end_obj) {
    long br = -1, vol = -1, lg = -1;
    bool find_w = false;
    json_get_long(b, end_obj, "brightness", br);
    json_get_long(b, end_obj, "volume", vol);
    json_get_long(b, end_obj, "lang", lg);
    json_get_bool(b, end_obj, "findWatch", find_w);
    if ((br >= 0 || vol >= 0 || lg >= 0) && cb_.on_settings_change) {
        cb_.on_settings_change(static_cast<int>(br), static_cast<int>(vol), static_cast<int>(lg), cb_.ctx);
    }
    if (find_w) {
        if (cb_.on_wake_screen) cb_.on_wake_screen(cb_.ctx);
        if (cb_.on_find_watch) cb_.on_find_watch(cb_.ctx);
        show_toast("查找手表", "我在这里！", 4000u);
    }
}

void Companion::process_ble_line(const char* line) {
    if (!line || line[0] == '\0') return;
    last_ble_seen_ms_ = millis();
    last_phone_seen_ms_ = millis();
    const char* b = skip_ws(line);
    const char* e = line + std::strlen(line);
    if (*b != '{') return;
    const char* end_obj = find_matching(b, e);
    if (!end_obj) end_obj = e;

    char op[20] = "";
    json_get_str(b + 1, end_obj, "op", op, sizeof op);
    if (std::strcmp(op, "time") == 0) {
        apply_time_json(b + 1, end_obj);
    } else if (std::strcmp(op, "phone") == 0) {
        apply_phone_json(b + 1, end_obj);
        if (!paired_) {
            paired_ = true;
            save_state();
        }
    } else if (std::strcmp(op, "weather") == 0) {
        apply_weather_json(b + 1, end_obj);
    } else if (std::strcmp(op, "msg") == 0) {
        apply_message_json(b + 1, end_obj);
    } else if (std::strcmp(op, "media") == 0) {
        apply_media_json(b + 1, end_obj);
    } else if (std::strcmp(op, "settings") == 0) {
        apply_settings_json(b + 1, end_obj);
    } else if (std::strcmp(op, "ping") == 0) {
        int br = 75, vol = 64, lg = 0;
        bool sw_r = false;
        std::uint32_t sw_ms = 0;
        if (cb_.on_lang_query) cb_.on_lang_query(br, vol, lg, sw_r, sw_ms, cb_.ctx);
        char resp[192];
        std::snprintf(resp, sizeof resp,
                      "{\"op\":\"status\",\"battery\":%u,\"charging\":%s,\"wifiIp\":\"%s\","
                      "\"brightness\":%d,\"volume\":%d,\"lang\":%d,\"deviceId\":\"%s\"}",
                      static_cast<unsigned>(last_battery_), last_charging_ ? "true" : "false",
                      last_ip_, br, vol, lg, device_id_);
        ble_notify_json(resp);
    }
}

void Companion::load_state() {
    Preferences p;
    if (!p.begin("m5pair", false)) return;
    paired_ = p.getBool("paired", false);
    copy_str(pair_token_, sizeof pair_token_, p.getString("ptok", "").c_str());
    copy_str(pair_code_, sizeof pair_code_, p.getString("pcode", "").c_str());
    copy_str(auth_token_, sizeof auth_token_, p.getString("atok", "").c_str());
    copy_str(phone_name_, sizeof phone_name_, p.getString("pname", "").c_str());
    copy_str(phone_ip_, sizeof phone_ip_, p.getString("pip", "").c_str());
    p.end();
}

void Companion::save_state() {
    Preferences p;
    if (!p.begin("m5pair", false)) return;
    p.putBool("paired", paired_);
    p.putString("ptok", pair_token_);
    p.putString("pcode", pair_code_);
    p.putString("atok", auth_token_);
    p.putString("pname", phone_name_);
    p.putString("pip", phone_ip_);
    p.end();
}

void Companion::rebuild_pair_url(const char* ip) {
    const char* use_ip = (ip && ip[0]) ? ip : "0.0.0.0";
    // Compact URL (<=38 bytes) keeps QR at Version 3 (29x29) with big crisp modules!
    std::snprintf(pair_url_, sizeof pair_url_, "m5sw://p?ip=%s&t=%s", use_ip, pair_token_);
}

void Companion::refresh_qr_token() {
    const std::uint32_t rnd = esp_random();
    std::snprintf(pair_token_, sizeof pair_token_, "%08X", static_cast<unsigned>(rnd));
    std::snprintf(pair_code_, sizeof pair_code_, "%04u",
                  static_cast<unsigned>(esp_random() % 10000u));
    rebuild_pair_url(last_ip_);
    save_state();
}

void Companion::unpair() {
    if (paired_) {
        push_event("unpair");
    }
    paired_ = false;
    phone_name_[0] = '\0';
    phone_ip_[0] = '\0';
    phone_battery_ = 0;
    auth_token_[0] = '\0';
    last_phone_seen_ms_ = 0;
    refresh_qr_token();
    show_toast("已断开配对", "可重新扫码连接");
}

void Companion::trigger_find_phone() {
    if (!paired_) return;
    find_phone_ringing_ = true;
    find_phone_until_ms_ = millis() + 8000u;
    push_event("find_phone");
    show_toast("查找手机", "已发送响铃指令");
}

void Companion::request_weather_refresh() {
    if (!paired_) return;
    push_event("weather_refresh");
    show_toast("天气", "正在向手机请求更新");
}

void Companion::send_media_cmd(const char* cmd) {
    if (!paired_ || !cmd) return;
    push_event("media", nullptr, 0, cmd);
}

void Companion::send_reply(int msg_index, const char* text) {
    if (!text || text[0] == '\0') return;
    std::uint32_t target_id = 0;
    char sender[28] = "手机";
    if (msg_index >= 0 && msg_index < msg_count_) {
        target_id = msgs_[msg_index].id;
        copy_str(sender, sizeof sender, msgs_[msg_index].sender);
    }
    // Format local HH:MM
    char tbuf[8] = "";
    const time_t now = time(nullptr);
    struct tm t {};
    localtime_r(&now, &t);
    std::snprintf(tbuf, sizeof tbuf, "%02d:%02d", t.tm_hour, t.tm_min);
    add_message(next_local_msg_id_++, "Watch", sender, text, tbuf, false, true);
    push_event("reply", text, target_id);
    show_toast("已发送", text, 2500u);
}

void Companion::mark_message_read(int msg_index) {
    if (msg_index >= 0 && msg_index < msg_count_) {
        msgs_[msg_index].unread = false;
    }
}

void Companion::clear_messages() {
    msg_count_ = 0;
    std::memset(msgs_, 0, sizeof msgs_);
}

void Companion::set_volume(std::uint8_t vol_0_100) {
    media_client_.set_volume(vol_0_100);
}

void Companion::music_toggle_output() {
    music_output_watch_ = !music_output_watch_;
    if (!music_output_watch_) {
        media_client_.stop_audio_stream();
        show_toast("音频输出", "切换到手机播放", 2500u);
    } else {
        show_toast("音频输出", "切换到手表外放", 2500u);
        if (active_track_id_ != 0 && media_playing_) {
            media_client_.set_endpoint(phone_ip_, phone_media_port_, auth_token_[0] ? auth_token_ : pair_token_);
            media_client_.start_audio_stream(active_track_id_, media_title_, media_artist_, media_dur_s_);
        }
    }
}

void Companion::music_play_track(int index) {
    if (index < 0 || index >= phone_track_count_) return;
    const ui::PhoneTrack& tr = phone_tracks_[index];
    active_track_id_ = tr.id;
    copy_str(media_title_, sizeof media_title_, tr.title);
    copy_str(media_artist_, sizeof media_artist_, tr.artist);
    media_dur_s_ = tr.seconds;
    media_pos_s_ = 0;
    media_active_ = true;
    media_playing_ = true;
    media_updated_ms_ = millis();

    if (music_output_watch_) {
        media_client_.set_endpoint(phone_ip_, phone_media_port_, auth_token_[0] ? auth_token_ : pair_token_);
        media_client_.start_audio_stream(tr.id, tr.title, tr.artist, tr.seconds);
        show_toast("手表播放", tr.title, 2500u);
    } else {
        char id_str[16];
        std::snprintf(id_str, sizeof id_str, "%u", static_cast<unsigned>(tr.id));
        push_event("play_track", tr.title, tr.id, id_str);
    }
}

void Companion::music_step_track(int delta) {
    if (phone_track_count_ == 0) {
        send_media_cmd(delta > 0 ? "next" : "prev");
        return;
    }
    int cur = 0;
    for (int i = 0; i < phone_track_count_; ++i) {
        if (phone_tracks_[i].id == active_track_id_) { cur = i; break; }
    }
    const int n = static_cast<int>(phone_track_count_);
    const int next = ((cur + delta) % n + n) % n;
    music_play_track(next);
}

bool Companion::music_toggle_play() {
    if (music_output_watch_) {
        if (media_client_.is_streaming()) {
            media_client_.stop_audio_stream();
            media_playing_ = false;
        } else if (active_track_id_ != 0) {
            media_client_.set_endpoint(phone_ip_, phone_media_port_, auth_token_[0] ? auth_token_ : pair_token_);
            media_client_.start_audio_stream(active_track_id_, media_title_, media_artist_, media_dur_s_);
            media_playing_ = true;
        } else if (phone_track_count_ > 0) {
            music_play_track(0);
        } else {
            // Confirm speaker works with a clean chord and prompt user to sync audio library
            M5.Speaker.tone(1046, 80);
            delay(90);
            M5.Speaker.tone(1318, 120);
            show_toast("手表扬声器", "请先在手机媒体页刷新歌曲", 3000u);
        }
        return true;
    }
    send_media_cmd("toggle");
    return false;
}

void Companion::gallery_toggle_source() {
    gallery_phone_mode_ = !gallery_phone_mode_;
    if (gallery_phone_mode_ && phone_photo_count_ > 0) {
        media_client_.set_endpoint(phone_ip_, phone_media_port_, auth_token_[0] ? auth_token_ : pair_token_);
        media_client_.request_photo(phone_photos_[phone_photo_index_ % phone_photo_count_].id, false);
    }
}

void Companion::gallery_step_photo(int delta) {
    if (phone_photo_count_ == 0) return;
    const int n = static_cast<int>(phone_photo_count_);
    phone_photo_index_ = static_cast<std::uint8_t>(((static_cast<int>(phone_photo_index_) + delta) % n + n) % n);
    media_client_.set_endpoint(phone_ip_, phone_media_port_, auth_token_[0] ? auth_token_ : pair_token_);
    media_client_.request_photo(phone_photos_[phone_photo_index_].id, false);
}

void Companion::gallery_save_current() {
    if (!media_client_.has_live_photo()) return;
    if (media_client_.save_live_photo_to_flash()) {
        if (cb_.on_photo_saved) cb_.on_photo_saved(cb_.ctx);
        show_toast("已保存", "已存入本地相册", 2500u);
    }
}

bool Companion::consume_just_paired() {
    const bool r = just_paired_;
    just_paired_ = false;
    return r;
}

void Companion::push_event(const char* type, const char* text, std::uint32_t msg_id,
                           const char* cmd) {
    if (event_count_ >= kMaxEvents) {
        std::memmove(events_, events_ + 1, sizeof(PendingEvent) * (kMaxEvents - 1));
        --event_count_;
    }
    PendingEvent& e = events_[event_count_++];
    e = PendingEvent{};
    e.seq = next_seq_++;
    copy_str(e.type, sizeof e.type, type);
    e.msg_id = msg_id;
    copy_str(e.cmd, sizeof e.cmd, cmd);
    copy_str(e.text, sizeof e.text, text);

    // Also push immediately over BLE GATT when phone is connected via Bluetooth!
    if (ble_connected_) {
        char esc_txt[160], out[240];
        json_escape(e.text, esc_txt, sizeof esc_txt);
        std::snprintf(out, sizeof out,
                      "{\"op\":\"event\",\"seq\":%u,\"type\":\"%s\",\"msgId\":%u,\"cmd\":\"%s\",\"text\":\"%s\"}",
                      static_cast<unsigned>(e.seq), e.type, static_cast<unsigned>(e.msg_id),
                      e.cmd, esc_txt);
        ble_notify_json(out);
    }
}

void Companion::add_message(std::uint32_t id, const char* app, const char* sender, const char* text,
                            const char* time_str, bool can_reply, bool from_watch) {
    // Deduplicate incoming notifications by id
    if (!from_watch && id != 0) {
        for (int i = 0; i < msg_count_; ++i) {
            if (msgs_[i].id == id && !msgs_[i].from_watch) return;
        }
    }
    // Shift older messages down (keep newest at index 0)
    const int keep = std::min<int>(msg_count_, ui::kMaxMessages - 1);
    for (int i = keep; i > 0; --i) msgs_[i] = msgs_[i - 1];
    ui::WatchMessage& m = msgs_[0];
    m = ui::WatchMessage{};
    m.id = id;
    copy_str(m.app, sizeof m.app, app);
    copy_str(m.sender, sizeof m.sender, sender);
    copy_str(m.text, sizeof m.text, text);
    copy_str(m.time, sizeof m.time, time_str);
    m.can_reply = can_reply;
    m.from_watch = from_watch;
    m.unread = !from_watch;
    if (msg_count_ < ui::kMaxMessages) ++msg_count_;
}

void Companion::show_toast(const char* title, const char* body, std::uint32_t duration_ms) {
    toast_active_ = true;
    toast_until_ms_ = millis() + duration_ms;
    copy_str(toast_title_, sizeof toast_title_, title);
    copy_str(toast_body_, sizeof toast_body_, body);
}

void Companion::start_server_if_needed() {
    if (server_started_) return;

    auto check_auth = [this]() -> bool {
        if (!is_private_lan_ip(g_http.client().remoteIP())) return false;
        String tok = g_http.header("X-M5SW-Token");
        if (tok.length() == 0 && g_http.hasArg("token")) tok = g_http.arg("token");
        if (tok.length() == 0) return false;
        // Once paired, strictly accept only the issued auth_token_ (never the QR pair_token_).
        if (paired_ && auth_token_[0] != '\0') return tok == auth_token_;
        if (pair_token_[0] != '\0' && tok == pair_token_) return true;
        return false;
    };

    const char* header_keys[] = {"X-M5SW-Token"};
    g_http.collectHeaders(header_keys, 1);

    // Unauthenticated discovery info
    g_http.on("/api/info", HTTP_GET, [this]() {
        char body[256];
        std::snprintf(body, sizeof body,
                      "{\"deviceId\":\"%s\",\"name\":\"M5StopWatch\",\"fw\":\"2.0\","
                      "\"port\":%u,\"paired\":%s,\"ip\":\"%s\",\"fontSizes\":[15,20,28]}",
                      device_id_, static_cast<unsigned>(port_), paired_ ? "true" : "false",
                      last_ip_);
        send_json(200, body);
    });

    // Pairing handshake (matches QR token or manual 4-digit code)
    g_http.on("/api/pair", HTTP_POST, [this]() {
        if (!is_private_lan_ip(g_http.client().remoteIP())) {
            send_json(403, "{\"ok\":false,\"err\":\"lan_only\"}");
            return;
        }
        const String raw = g_http.arg("plain");
        const char* b = raw.c_str();
        const char* e = b + raw.length();
        const char* obj = skip_ws(b);
        if (*obj != '{') { send_json(400, "{\"ok\":false,\"err\":\"bad_json\"}"); return; }
        const char* end_obj = find_matching(obj, e);
        if (!end_obj) end_obj = e;

        char tok[20] = "", code[12] = "", pname[32] = "Android";
        json_get_str(obj + 1, end_obj, "token", tok, sizeof tok);
        json_get_str(obj + 1, end_obj, "code", code, sizeof code);
        json_get_str(obj + 1, end_obj, "phoneName", pname, sizeof pname);
        long bat = 0, mport = 8766;
        bool chg = false;
        json_get_long(obj + 1, end_obj, "phoneBattery", bat);
        json_get_long(obj + 1, end_obj, "mediaPort", mport);
        json_get_bool(obj + 1, end_obj, "phoneCharging", chg);
        phone_media_port_ = static_cast<std::uint16_t>(mport > 0 ? mport : 8766);

        const bool tok_ok = (tok[0] != '\0' && std::strcmp(tok, pair_token_) == 0);
        const bool code_ok = (code[0] != '\0' && std::strcmp(code, pair_code_) == 0);
        if (!tok_ok && !code_ok) {
            send_json(403, "{\"ok\":false,\"err\":\"invalid_token\"}");
            return;
        }

        // Issue persistent auth token and rotate one-time QR pair token/code so old QR cannot be replayed
        std::snprintf(auth_token_, sizeof auth_token_, "%08X", static_cast<unsigned>(esp_random()));
        std::snprintf(pair_token_, sizeof pair_token_, "%08X", static_cast<unsigned>(esp_random()));
        std::snprintf(pair_code_, sizeof pair_code_, "%04u",
                      static_cast<unsigned>(esp_random() % 10000u));
        rebuild_pair_url(last_ip_);
        paired_ = true;
        just_paired_ = true;
        copy_str(phone_name_, sizeof phone_name_, pname);
        copy_str(phone_ip_, sizeof phone_ip_, g_http.client().remoteIP().toString().c_str());
        phone_battery_ = static_cast<std::uint8_t>(std::max<long>(0, std::min<long>(100, bat)));
        phone_charging_ = chg;
        last_phone_seen_ms_ = millis();
        media_client_.set_endpoint(phone_ip_, phone_media_port_, auth_token_);
        save_state();

        if (cb_.on_wake_screen) cb_.on_wake_screen(cb_.ctx);
        if (cb_.on_paired_event) cb_.on_paired_event(cb_.ctx);
        show_toast("配对成功", phone_name_, 4500u);

        char esc_name[64];
        json_escape(phone_name_, esc_name, sizeof esc_name);
        char resp[256];
        std::snprintf(resp, sizeof resp,
                      "{\"ok\":true,\"token\":\"%s\",\"deviceId\":\"%s\",\"name\":\"M5StopWatch\","
                      "\"fontSizes\":[15,20,28]}",
                      auth_token_, device_id_);
        send_json(200, resp);
    });

    // Status + missing glyphs
    g_http.on("/api/status", HTTP_GET, [this, check_auth]() {
        if (!check_auth()) { send_json(401, "{\"ok\":false,\"err\":\"unauth\"}"); return; }
        last_phone_seen_ms_ = millis();
        int br = 75, vol = 64, lg = 0;
        bool sw_run = false;
        std::uint32_t sw_ms = 0;
        if (cb_.on_lang_query) cb_.on_lang_query(br, vol, lg, sw_run, sw_ms, cb_.ctx);

        int unread = 0;
        for (int i = 0; i < msg_count_; ++i) if (msgs_[i].unread) ++unread;

        char esc_ssid[68], esc_pname[64];
        json_escape(last_ssid_, esc_ssid, sizeof esc_ssid);
        json_escape(phone_name_, esc_pname, sizeof esc_pname);
        const String missing = build_missing_json();
        char body[512];
        std::snprintf(body, sizeof body,
                      "{\"ok\":true,\"deviceId\":\"%s\",\"name\":\"M5StopWatch\",\"fw\":\"2.0\","
                      "\"battery\":%u,\"charging\":%s,\"wifiSsid\":\"%s\",\"ip\":\"%s\","
                      "\"rssi\":%d,\"paired\":%s,\"phoneName\":\"%s\",\"brightness\":%d,"
                      "\"volume\":%d,\"lang\":%d,\"swRunning\":%s,\"swElapsedMs\":%u,"
                      "\"uptimeSec\":%u,\"msgCount\":%u,\"msgUnread\":%d,\"missing\":%s}",
                      device_id_, static_cast<unsigned>(last_battery_),
                      last_charging_ ? "true" : "false", esc_ssid, last_ip_,
                      static_cast<int>(last_rssi_), paired_ ? "true" : "false", esc_pname,
                      br, vol, lg, sw_run ? "true" : "false", static_cast<unsigned>(sw_ms),
                      static_cast<unsigned>(millis() / 1000u), static_cast<unsigned>(msg_count_),
                      unread, missing.c_str());
        send_json(200, body);
    });

    // Unpair
    g_http.on("/api/unpair", HTTP_POST, [this, check_auth]() {
        if (!check_auth()) { send_json(401, "{\"ok\":false}"); return; }
        paired_ = false;
        phone_name_[0] = '\0';
        phone_ip_[0] = '\0';
        auth_token_[0] = '\0';
        last_phone_seen_ms_ = 0;
        refresh_qr_token();
        show_toast("已断开配对", "可重新扫码");
        send_json(200, "{\"ok\":true}");
    });

    // Time sync from phone
    g_http.on("/api/time", HTTP_POST, [this, check_auth]() {
        if (!check_auth()) { send_json(401, "{\"ok\":false}"); return; }
        last_phone_seen_ms_ = millis();
        if (!is_private_lan_ip(g_http.client().remoteIP())) {
            send_json(403, "{\"ok\":false,\"err\":\"lan_only\"}");
            return;
        }
        const String raw = g_http.arg("plain");
        const char* b = skip_ws(raw.c_str());
        const char* e = raw.c_str() + raw.length();
        const char* end_obj = (*b == '{') ? find_matching(b, e) : nullptr;
        if (!end_obj) { send_json(400, "{\"ok\":false}"); return; }
        long epoch = 0, tz = 8 * 3600;
        if (json_get_long(b + 1, end_obj, "epoch", epoch) && epoch > 1600000000L) {
            json_get_long(b + 1, end_obj, "tzOffsetSec", tz);
            if (cb_.on_time_sync) cb_.on_time_sync(epoch, static_cast<std::int32_t>(tz), cb_.ctx);
        }
        send_json(200, "{\"ok\":true}");
    });

    // Phone status heartbeat
    g_http.on("/api/phone", HTTP_POST, [this, check_auth]() {
        if (!check_auth()) { send_json(401, "{\"ok\":false}"); return; }
        last_phone_seen_ms_ = millis();
        copy_str(phone_ip_, sizeof phone_ip_, g_http.client().remoteIP().toString().c_str());
        if (!is_private_lan_ip(g_http.client().remoteIP())) {
            send_json(403, "{\"ok\":false,\"err\":\"lan_only\"}");
            return;
        }
        const String raw = g_http.arg("plain");
        const char* b = skip_ws(raw.c_str());
        const char* e = raw.c_str() + raw.length();
        const char* end_obj = (*b == '{') ? find_matching(b, e) : nullptr;
        if (end_obj) {
            long bat = phone_battery_, mport = phone_media_port_;
            bool chg = phone_charging_;
            char pname[32] = "";
            if (json_get_long(b + 1, end_obj, "battery", bat)) {
                phone_battery_ = static_cast<std::uint8_t>(std::max<long>(0, std::min<long>(100, bat)));
            }
            if (json_get_long(b + 1, end_obj, "mediaPort", mport) && mport > 0) {
                phone_media_port_ = static_cast<std::uint16_t>(mport);
            }
            if (json_get_bool(b + 1, end_obj, "charging", chg)) phone_charging_ = chg;
            if (json_get_str(b + 1, end_obj, "name", pname, sizeof pname) && pname[0]) {
                copy_str(phone_name_, sizeof phone_name_, pname);
            }
            media_client_.set_endpoint(phone_ip_, phone_media_port_, auth_token_[0] ? auth_token_ : pair_token_);
        }
        send_json(200, String("{\"ok\":true,\"missing\":") + build_missing_json() + "}");
    });

    // Weather update
    g_http.on("/api/weather", HTTP_POST, [this, check_auth]() {
        if (!check_auth()) { send_json(401, "{\"ok\":false}"); return; }
        last_phone_seen_ms_ = millis();
        if (!is_private_lan_ip(g_http.client().remoteIP())) {
            send_json(403, "{\"ok\":false,\"err\":\"lan_only\"}");
            return;
        }
        const String raw = g_http.arg("plain");
        const char* b = skip_ws(raw.c_str());
        const char* e = raw.c_str() + raw.length();
        const char* end_obj = (*b == '{') ? find_matching(b, e) : nullptr;
        if (!end_obj) { send_json(400, "{\"ok\":false}"); return; }

        long v = 0;
        if (json_get_long(b + 1, end_obj, "code", v)) weather_code_ = static_cast<std::uint8_t>(v);
        if (json_get_long(b + 1, end_obj, "temp", v)) weather_temp_ = static_cast<std::int8_t>(v);
        if (json_get_long(b + 1, end_obj, "feels", v)) weather_feels_ = static_cast<std::int8_t>(v);
        if (json_get_long(b + 1, end_obj, "high", v)) weather_high_ = static_cast<std::int8_t>(v);
        if (json_get_long(b + 1, end_obj, "low", v)) weather_low_ = static_cast<std::int8_t>(v);
        if (json_get_long(b + 1, end_obj, "humidity", v)) {
            weather_humidity_ = static_cast<std::uint8_t>(std::max<long>(0, std::min<long>(100, v)));
        }
        if (json_get_long(b + 1, end_obj, "wind", v)) {
            weather_wind_ = static_cast<std::uint8_t>(std::max<long>(0, std::min<long>(250, v)));
        }
        if (json_get_long(b + 1, end_obj, "aqi", v)) {
            weather_aqi_ = static_cast<std::uint16_t>(std::max<long>(0, std::min<long>(999, v)));
        }
        json_get_str(b + 1, end_obj, "city", weather_city_, sizeof weather_city_);
        json_get_str(b + 1, end_obj, "cond", weather_cond_, sizeof weather_cond_);
        json_get_str(b + 1, end_obj, "updated", weather_updated_, sizeof weather_updated_);

        // Parse optional forecast array of up to 3 days
        const char* arr = find_key_value(b + 1, end_obj, "forecast");
        if (arr && *arr == '[') {
            const char* arr_end = find_matching(arr, end_obj);
            if (arr_end) {
                const char* p = arr + 1;
                for (int i = 0; i < 3 && p < arr_end; ++i) {
                    p = skip_ws(p);
                    if (*p != '{') break;
                    const char* oe = find_matching(p, arr_end);
                    if (!oe) break;
                    json_get_str(p + 1, oe, "day", forecast_[i].label, sizeof forecast_[i].label);
                    long fv = 0;
                    if (json_get_long(p + 1, oe, "code", fv)) forecast_[i].code = static_cast<std::uint8_t>(fv);
                    if (json_get_long(p + 1, oe, "high", fv)) forecast_[i].high = static_cast<std::int8_t>(fv);
                    if (json_get_long(p + 1, oe, "low", fv)) forecast_[i].low = static_cast<std::int8_t>(fv);
                    p = skip_ws(oe + 1);
                    if (*p == ',') ++p;
                }
            }
        }
        weather_valid_ = true;
        send_json(200, String("{\"ok\":true,\"missing\":") + build_missing_json() + "}");
    });

    // Incoming message / notification
    g_http.on("/api/messages", HTTP_POST, [this, check_auth]() {
        if (!check_auth()) { send_json(401, "{\"ok\":false}"); return; }
        last_phone_seen_ms_ = millis();
        if (!is_private_lan_ip(g_http.client().remoteIP())) {
            send_json(403, "{\"ok\":false,\"err\":\"lan_only\"}");
            return;
        }
        const String raw = g_http.arg("plain");
        const char* b = skip_ws(raw.c_str());
        const char* e = raw.c_str() + raw.length();
        const char* end_obj = (*b == '{') ? find_matching(b, e) : nullptr;
        if (!end_obj) { send_json(400, "{\"ok\":false}"); return; }

        long id = static_cast<long>(next_local_msg_id_++);
        bool can_reply = true;
        char app[20] = "Phone", sender[28] = "Message", text[ui::kMsgTextLen] = "", tstr[8] = "";
        json_get_long(b + 1, end_obj, "id", id);
        json_get_bool(b + 1, end_obj, "canReply", can_reply);
        json_get_str(b + 1, end_obj, "app", app, sizeof app);
        json_get_str(b + 1, end_obj, "sender", sender, sizeof sender);
        json_get_str(b + 1, end_obj, "text", text, sizeof text);
        json_get_str(b + 1, end_obj, "time", tstr, sizeof tstr);
        if (tstr[0] == '\0') {
            const time_t now = time(nullptr);
            struct tm t {};
            localtime_r(&now, &t);
            std::snprintf(tstr, sizeof tstr, "%02d:%02d", t.tm_hour, t.tm_min);
        }

        add_message(static_cast<std::uint32_t>(id), app, sender, text, tstr, can_reply, false);
        show_toast(sender, text, 5000u);
        if (cb_.on_wake_screen) cb_.on_wake_screen(cb_.ctx);
        if (cb_.on_notify_chime) cb_.on_notify_chime(cb_.ctx);
        send_json(200, String("{\"ok\":true,\"missing\":") + build_missing_json() + "}");
    });

    g_http.on("/api/messages/clear", HTTP_POST, [this, check_auth]() {
        if (!check_auth()) { send_json(401, "{\"ok\":false}"); return; }
        clear_messages();
        send_json(200, "{\"ok\":true}");
    });

    // Media now playing from Android
    g_http.on("/api/media", HTTP_POST, [this, check_auth]() {
        if (!check_auth()) { send_json(401, "{\"ok\":false}"); return; }
        last_phone_seen_ms_ = millis();
        if (!is_private_lan_ip(g_http.client().remoteIP())) {
            send_json(403, "{\"ok\":false,\"err\":\"lan_only\"}");
            return;
        }
        const String raw = g_http.arg("plain");
        const char* b = skip_ws(raw.c_str());
        const char* e = raw.c_str() + raw.length();
        const char* end_obj = (*b == '{') ? find_matching(b, e) : nullptr;
        if (!end_obj) { send_json(400, "{\"ok\":false}"); return; }

        json_get_str(b + 1, end_obj, "title", media_title_, sizeof media_title_);
        json_get_str(b + 1, end_obj, "artist", media_artist_, sizeof media_artist_);
        json_get_bool(b + 1, end_obj, "playing", media_playing_);
        long v = 0;
        if (json_get_long(b + 1, end_obj, "durSec", v)) media_dur_s_ = static_cast<std::uint16_t>(std::max<long>(0, v));
        if (json_get_long(b + 1, end_obj, "posSec", v)) media_pos_s_ = static_cast<std::uint16_t>(std::max<long>(0, v));
        media_active_ = (media_title_[0] != '\0');
        media_updated_ms_ = millis();
        send_json(200, String("{\"ok\":true,\"missing\":") + build_missing_json() + "}");
    });

    // Remote watch settings & find watch
    g_http.on("/api/settings", HTTP_POST, [this, check_auth]() {
        if (!check_auth()) { send_json(401, "{\"ok\":false}"); return; }
        last_phone_seen_ms_ = millis();
        if (!is_private_lan_ip(g_http.client().remoteIP())) {
            send_json(403, "{\"ok\":false,\"err\":\"lan_only\"}");
            return;
        }
        const String raw = g_http.arg("plain");
        const char* b = skip_ws(raw.c_str());
        const char* e = raw.c_str() + raw.length();
        const char* end_obj = (*b == '{') ? find_matching(b, e) : nullptr;
        if (!end_obj) { send_json(400, "{\"ok\":false}"); return; }

        long br = -1, vol = -1, lg = -1;
        bool find_w = false;
        json_get_long(b + 1, end_obj, "brightness", br);
        json_get_long(b + 1, end_obj, "volume", vol);
        json_get_long(b + 1, end_obj, "lang", lg);
        json_get_bool(b + 1, end_obj, "findWatch", find_w);
        if ((br >= 0 || vol >= 0 || lg >= 0) && cb_.on_settings_change) {
            cb_.on_settings_change(static_cast<int>(br), static_cast<int>(vol), static_cast<int>(lg), cb_.ctx);
        }
        if (find_w) {
            if (cb_.on_wake_screen) cb_.on_wake_screen(cb_.ctx);
            if (cb_.on_find_watch) cb_.on_find_watch(cb_.ctx);
            show_toast("查找手表", "我在这里！", 4000u);
        }
        send_json(200, "{\"ok\":true}");
    });

    // Dynamic 4bpp CJK/Unicode glyph upload from Android Paint
    g_http.on("/api/glyphs", HTTP_POST, [this, check_auth]() {
        if (!check_auth()) { send_json(401, "{\"ok\":false}"); return; }
        last_phone_seen_ms_ = millis();
        if (!is_private_lan_ip(g_http.client().remoteIP())) {
            send_json(403, "{\"ok\":false,\"err\":\"lan_only\"}");
            return;
        }
        const String raw = g_http.arg("plain");
        const char* b = skip_ws(raw.c_str());
        const char* e = raw.c_str() + raw.length();
        const char* end_obj = (*b == '{') ? find_matching(b, e) : nullptr;
        if (!end_obj) { send_json(400, "{\"ok\":false}"); return; }

        int loaded = 0;
        const char* arr = find_key_value(b + 1, end_obj, "glyphs");
        if (arr && *arr == '[') {
            const char* arr_end = find_matching(arr, end_obj);
            const char* p = arr + 1;
            std::uint8_t dec_buf[1024];
            char b64[1500];
            while (arr_end && p < arr_end) {
                p = skip_ws(p);
                if (*p != '{') break;
                const char* oe = find_matching(p, arr_end);
                if (!oe) break;
                long si = 1, cp = 0, gw = 0, gh = 0, bx = 0, yt = 0, adv = 0;
                json_get_long(p + 1, oe, "s", si);
                json_get_long(p + 1, oe, "cp", cp);
                json_get_long(p + 1, oe, "w", gw);
                json_get_long(p + 1, oe, "h", gh);
                json_get_long(p + 1, oe, "bx", bx);
                json_get_long(p + 1, oe, "yt", yt);
                json_get_long(p + 1, oe, "adv", adv);
                b64[0] = '\0';
                json_get_str(p + 1, oe, "b64", b64, sizeof b64);
                const std::size_t bytes = b64_decode(b64, dec_buf, sizeof dec_buf);
                if (cp > 0 && font::dyn_put(static_cast<std::uint8_t>(si),
                                            static_cast<std::uint32_t>(cp),
                                            static_cast<std::uint8_t>(gw),
                                            static_cast<std::uint8_t>(gh),
                                            static_cast<std::int8_t>(bx),
                                            static_cast<std::int8_t>(yt),
                                            static_cast<std::uint8_t>(adv),
                                            dec_buf, bytes)) {
                    ++loaded;
                }
                p = skip_ws(oe + 1);
                if (*p == ',') ++p;
            }
        }
        char resp[64];
        std::snprintf(resp, sizeof resp, "{\"ok\":true,\"loaded\":%d}", loaded);
        send_json(200, resp);
    });

    // Phone audio track library push
    g_http.on("/api/library/audio", HTTP_POST, [this, check_auth]() {
        if (!check_auth()) { send_json(401, "{\"ok\":false}"); return; }
        last_phone_seen_ms_ = millis();
        copy_str(phone_ip_, sizeof phone_ip_, g_http.client().remoteIP().toString().c_str());
        if (!is_private_lan_ip(g_http.client().remoteIP())) {
            send_json(403, "{\"ok\":false,\"err\":\"lan_only\"}");
            return;
        }
        const String raw = g_http.arg("plain");
        const char* b = skip_ws(raw.c_str());
        const char* e = raw.c_str() + raw.length();
        const char* end_obj = (*b == '{') ? find_matching(b, e) : nullptr;
        if (!end_obj) { send_json(400, "{\"ok\":false}"); return; }
        long mport = phone_media_port_;
        if (json_get_long(b + 1, end_obj, "mediaPort", mport) && mport > 0) {
            phone_media_port_ = static_cast<std::uint16_t>(mport);
        }
        media_client_.set_endpoint(phone_ip_, phone_media_port_, auth_token_[0] ? auth_token_ : pair_token_);
        phone_track_count_ = 0;
        const char* arr = find_key_value(b + 1, end_obj, "tracks");
        if (arr && *arr == '[') {
            const char* arr_end = find_matching(arr, end_obj);
            const char* p = arr + 1;
            while (arr_end && p < arr_end && phone_track_count_ < ui::kMaxPhoneTracks) {
                p = skip_ws(p);
                if (*p != '{') break;
                const char* oe = find_matching(p, arr_end);
                if (!oe) break;
                ui::PhoneTrack& tr = phone_tracks_[phone_track_count_];
                tr = ui::PhoneTrack{};
                long id = 0, dur = 0;
                json_get_long(p + 1, oe, "id", id);
                json_get_long(p + 1, oe, "dur", dur);
                json_get_str(p + 1, oe, "title", tr.title, sizeof tr.title);
                json_get_str(p + 1, oe, "artist", tr.artist, sizeof tr.artist);
                tr.id = static_cast<std::uint32_t>(id);
                tr.seconds = static_cast<std::uint16_t>(std::max<long>(0, dur));
                ++phone_track_count_;
                p = skip_ws(oe + 1);
                if (*p == ',') ++p;
            }
        }
        Serial.printf("[m5sw] audio library synced count=%u endpoint=%s:%u\n",
                      static_cast<unsigned>(phone_track_count_), phone_ip_,
                      static_cast<unsigned>(phone_media_port_));
        send_json(200, String("{\"ok\":true,\"missing\":") + build_missing_json() + "}");
    });

    // Phone image library push
    g_http.on("/api/library/images", HTTP_POST, [this, check_auth]() {
        if (!check_auth()) { send_json(401, "{\"ok\":false}"); return; }
        last_phone_seen_ms_ = millis();
        copy_str(phone_ip_, sizeof phone_ip_, g_http.client().remoteIP().toString().c_str());
        if (!is_private_lan_ip(g_http.client().remoteIP())) {
            send_json(403, "{\"ok\":false,\"err\":\"lan_only\"}");
            return;
        }
        const String raw = g_http.arg("plain");
        const char* b = skip_ws(raw.c_str());
        const char* e = raw.c_str() + raw.length();
        const char* end_obj = (*b == '{') ? find_matching(b, e) : nullptr;
        if (!end_obj) { send_json(400, "{\"ok\":false}"); return; }
        long mport = phone_media_port_;
        if (json_get_long(b + 1, end_obj, "mediaPort", mport) && mport > 0) {
            phone_media_port_ = static_cast<std::uint16_t>(mport);
        }
        media_client_.set_endpoint(phone_ip_, phone_media_port_, auth_token_[0] ? auth_token_ : pair_token_);
        phone_photo_count_ = 0;
        const char* arr = find_key_value(b + 1, end_obj, "images");
        if (arr && *arr == '[') {
            const char* arr_end = find_matching(arr, end_obj);
            const char* p = arr + 1;
            while (arr_end && p < arr_end && phone_photo_count_ < ui::kMaxPhonePhotos) {
                p = skip_ws(p);
                if (*p != '{') break;
                const char* oe = find_matching(p, arr_end);
                if (!oe) break;
                ui::PhonePhoto& ph = phone_photos_[phone_photo_count_];
                ph = ui::PhonePhoto{};
                long id = 0;
                json_get_long(p + 1, oe, "id", id);
                json_get_str(p + 1, oe, "name", ph.name, sizeof ph.name);
                ph.id = static_cast<std::uint32_t>(id);
                ++phone_photo_count_;
                p = skip_ws(oe + 1);
                if (*p == ',') ++p;
            }
        }
        Serial.printf("[m5sw] image library synced count=%u endpoint=%s:%u\n",
                      static_cast<unsigned>(phone_photo_count_), phone_ip_,
                      static_cast<unsigned>(phone_media_port_));
        if (phone_photo_count_ > 0 && !gallery_auto_switched_) {
            gallery_auto_switched_ = true;
            gallery_phone_mode_ = true;
        }
        if (gallery_phone_mode_ && phone_photo_count_ > 0 && !media_client_.has_live_photo()) {
            media_client_.set_endpoint(phone_ip_, phone_media_port_, auth_token_[0] ? auth_token_ : pair_token_);
            media_client_.request_photo(phone_photos_[phone_photo_index_ % phone_photo_count_].id, false);
        }
        send_json(200, "{\"ok\":true}");
    });

    // Phone asks watch to immediately pull & view (and optionally save) a photo
    g_http.on("/api/photo_pull", HTTP_POST, [this, check_auth]() {
        if (!check_auth()) { send_json(401, "{\"ok\":false}"); return; }
        last_phone_seen_ms_ = millis();
        copy_str(phone_ip_, sizeof phone_ip_, g_http.client().remoteIP().toString().c_str());
        if (!is_private_lan_ip(g_http.client().remoteIP())) {
            send_json(403, "{\"ok\":false,\"err\":\"lan_only\"}");
            return;
        }
        const String raw = g_http.arg("plain");
        const char* b = skip_ws(raw.c_str());
        const char* e = raw.c_str() + raw.length();
        const char* end_obj = (*b == '{') ? find_matching(b, e) : nullptr;
        if (!end_obj) { send_json(400, "{\"ok\":false}"); return; }
        long id = 0, mport = phone_media_port_;
        bool do_save = false;
        json_get_long(b + 1, end_obj, "id", id);
        json_get_long(b + 1, end_obj, "mediaPort", mport);
        json_get_bool(b + 1, end_obj, "save", do_save);
        if (mport > 0) phone_media_port_ = static_cast<std::uint16_t>(mport);
        media_client_.set_endpoint(phone_ip_, phone_media_port_, auth_token_[0] ? auth_token_ : pair_token_);
        gallery_phone_mode_ = true;
        for (int i = 0; i < phone_photo_count_; ++i) {
            if (phone_photos_[i].id == static_cast<std::uint32_t>(id)) {
                phone_photo_index_ = static_cast<std::uint8_t>(i);
                break;
            }
        }
        media_client_.request_photo(static_cast<std::uint32_t>(id), do_save);
        if (cb_.on_wake_screen) cb_.on_wake_screen(cb_.ctx);
        if (cb_.on_open_gallery) cb_.on_open_gallery(cb_.ctx);
        send_json(200, "{\"ok\":true}");
    });

    // Phone asks watch to directly stream & play an audio track on watch speaker!
    g_http.on("/api/audio_play", HTTP_POST, [this, check_auth]() {
        if (!check_auth()) { send_json(401, "{\"ok\":false}"); return; }
        last_phone_seen_ms_ = millis();
        copy_str(phone_ip_, sizeof phone_ip_, g_http.client().remoteIP().toString().c_str());
        if (!is_private_lan_ip(g_http.client().remoteIP())) {
            send_json(403, "{\"ok\":false,\"err\":\"lan_only\"}");
            return;
        }
        const String raw = g_http.arg("plain");
        const char* b = skip_ws(raw.c_str());
        const char* e = raw.c_str() + raw.length();
        const char* end_obj = (*b == '{') ? find_matching(b, e) : nullptr;
        if (!end_obj) { send_json(400, "{\"ok\":false}"); return; }
        long id = 0, dur = 0, mport = phone_media_port_;
        bool stop = false;
        json_get_long(b + 1, end_obj, "id", id);
        json_get_long(b + 1, end_obj, "dur", dur);
        json_get_long(b + 1, end_obj, "mediaPort", mport);
        json_get_bool(b + 1, end_obj, "stop", stop);
        if (mport > 0) phone_media_port_ = static_cast<std::uint16_t>(mport);
        if (stop) {
            media_client_.stop_audio_stream();
            media_playing_ = false;
            send_json(200, "{\"ok\":true}");
            return;
        }
        json_get_str(b + 1, end_obj, "title", media_title_, sizeof media_title_);
        json_get_str(b + 1, end_obj, "artist", media_artist_, sizeof media_artist_);
        active_track_id_ = static_cast<std::uint32_t>(id);
        media_dur_s_ = static_cast<std::uint16_t>(std::max<long>(0, dur));
        media_active_ = true;
        media_playing_ = true;
        music_output_watch_ = true;
        media_client_.set_endpoint(phone_ip_, phone_media_port_, auth_token_[0] ? auth_token_ : pair_token_);
        media_client_.start_audio_stream(active_track_id_, media_title_, media_artist_, media_dur_s_);
        if (cb_.on_wake_screen) cb_.on_wake_screen(cb_.ctx);
        show_toast("手表播放", media_title_, 3000u);
        send_json(200, String("{\"ok\":true,\"missing\":") + build_missing_json() + "}");
    });

    // Event poll queue (Watch -> Phone)
    g_http.on("/api/events", HTTP_GET, [this, check_auth]() {
        if (!check_auth()) { send_json(401, "{\"ok\":false}"); return; }
        last_phone_seen_ms_ = millis();
        if (g_http.hasArg("ack")) {
            const std::uint32_t ack = static_cast<std::uint32_t>(std::strtoul(g_http.arg("ack").c_str(), nullptr, 10));
            int dst = 0;
            for (int i = 0; i < event_count_; ++i) {
                if (events_[i].seq > ack) events_[dst++] = events_[i];
            }
            event_count_ = dst;
        }
        String out = "{\"ok\":true,\"events\":[";
        for (int i = 0; i < event_count_; ++i) {
            if (i > 0) out += ',';
            char esc_txt[180], item[260];
            json_escape(events_[i].text, esc_txt, sizeof esc_txt);
            std::snprintf(item, sizeof item,
                          "{\"seq\":%u,\"type\":\"%s\",\"msgId\":%u,\"cmd\":\"%s\",\"text\":\"%s\"}",
                          static_cast<unsigned>(events_[i].seq), events_[i].type,
                          static_cast<unsigned>(events_[i].msg_id), events_[i].cmd, esc_txt);
            out += item;
        }
        out += "],\"missing\":";
        out += build_missing_json();
        out += "}";
        send_json(200, out);
    });

    g_http.begin();
    server_started_ = true;
    Serial.printf("[m5sw] companion HTTP server started on :%u\n", static_cast<unsigned>(port_));
}

void Companion::loop(std::uint32_t now_ms, bool wifi_connected, const char* wifi_ip,
                     const char* wifi_ssid, std::int16_t wifi_rssi, std::uint8_t battery,
                     bool charging) {
    last_rssi_ = wifi_rssi;
    last_battery_ = battery;
    last_charging_ = charging;
    copy_str(last_ssid_, sizeof last_ssid_, wifi_ssid);

    if (toast_active_ && static_cast<std::int32_t>(now_ms - toast_until_ms_) >= 0) {
        toast_active_ = false;
    }
    if (find_phone_ringing_ && static_cast<std::int32_t>(now_ms - find_phone_until_ms_) >= 0) {
        find_phone_ringing_ = false;
    }
    if (media_client_.consume_photo_saved_flag()) {
        if (cb_.on_photo_saved) cb_.on_photo_saved(cb_.ctx);
        show_toast("已保存", "已存入本地相册", 2500u);
    }

#if defined(M5SW_BLE)
    // Drain BLE RX JSON lines on loopTask (safe, zero BLE callback blocking)
    while (true) {
        char line[512];
        bool have = false;
        portENTER_CRITICAL(&g_ble_mux);
        if (g_ble_line_count > 0) {
            std::memcpy(line, g_ble_line_queue[g_ble_line_head], sizeof(line));
            g_ble_line_head = (g_ble_line_head + 1) % 4;
            --g_ble_line_count;
            have = true;
        }
        portEXIT_CRITICAL(&g_ble_mux);
        if (!have) break;
        process_ble_line(line);
    }
#endif

    if (wifi_connected && wifi_ip && wifi_ip[0]) {
        if (std::strcmp(last_ip_, wifi_ip) != 0) {
            copy_str(last_ip_, sizeof last_ip_, wifi_ip);
            rebuild_pair_url(last_ip_);
        }
        start_server_if_needed();
        if (!mdns_started_) {
            char host[24];
            std::snprintf(host, sizeof host, "m5sw-%s", device_id_);
            if (MDNS.begin(host)) {
                MDNS.addService("m5sw", "tcp", port_);
                MDNS.addServiceTxt("m5sw", "tcp", "id", static_cast<const char*>(device_id_));
                mdns_started_ = true;
                Serial.printf("[m5sw] mDNS advertised %s.local:%u\n", host, static_cast<unsigned>(port_));
            }
        }
        g_http.handleClient();
    }
}

void Companion::fill_snapshot(ui::Snapshot& st, std::uint32_t now_ms) const {
    st.phone_paired = paired_ || ble_connected_;
    st.phone_online = (paired_ && last_phone_seen_ms_ != 0 && (now_ms - last_phone_seen_ms_ < 15000u)) ||
                      ble_connected_;
    st.find_phone_ringing = find_phone_ringing_;
    copy_str(st.phone_name, sizeof st.phone_name, phone_name_);
    copy_str(st.phone_ip, sizeof st.phone_ip, phone_ip_);
    st.phone_battery = phone_battery_;
    st.phone_charging = phone_charging_;
    st.pair_port = port_;
    copy_str(st.pair_token, sizeof st.pair_token, pair_token_);
    copy_str(st.pair_code, sizeof st.pair_code, pair_code_);
    copy_str(st.device_id, sizeof st.device_id, device_id_);
    copy_str(st.pair_url, sizeof st.pair_url, pair_url_);

    st.weather_valid = weather_valid_;
    st.weather_code = weather_code_;
    st.weather_temp = weather_temp_;
    st.weather_feels = weather_feels_;
    st.weather_high = weather_high_;
    st.weather_low = weather_low_;
    st.weather_humidity = weather_humidity_;
    st.weather_wind = weather_wind_;
    st.weather_aqi = weather_aqi_;
    copy_str(st.weather_city, sizeof st.weather_city, weather_city_);
    copy_str(st.weather_cond, sizeof st.weather_cond, weather_cond_);
    copy_str(st.weather_updated, sizeof st.weather_updated, weather_updated_);
    copy_str(st.weather_source, sizeof st.weather_source, weather_source_);
    copy_str(st.weather_warn_code, sizeof st.weather_warn_code, weather_warn_code_);
    copy_str(st.weather_warn_text, sizeof st.weather_warn_text, weather_warn_text_);
    st.weather_warn_level = weather_warn_level_;
    st.weather_warn_count = weather_warn_count_;
    for (int i = 0; i < 3; ++i) st.forecast[i] = forecast_[i];

    st.msg_count = msg_count_;
    std::uint8_t unread = 0;
    for (int i = 0; i < msg_count_; ++i) {
        st.msgs[i] = msgs_[i];
        if (msgs_[i].unread) ++unread;
    }
    st.msg_unread = unread;

    if (media_active_) {
        st.media_from_phone = true;
        st.music_output_watch = music_output_watch_;
        st.music_buffering = media_client_.is_buffering();
        st.playing = music_output_watch_ ? media_client_.is_streaming() : media_playing_;
        st.track_count = 1;
        st.track_index = 0;
        copy_str(st.tracks[0].title, sizeof st.tracks[0].title, media_title_);
        copy_str(st.tracks[0].artist, sizeof st.tracks[0].artist, media_artist_);
        st.tracks[0].seconds = media_dur_s_;
        std::uint32_t pos = music_output_watch_ ? media_client_.stream_pos_s() : media_pos_s_;
        if (!music_output_watch_ && media_playing_) pos += (now_ms - media_updated_ms_) / 1000u;
        st.position_s = static_cast<std::uint16_t>(
            media_dur_s_ > 0 ? std::min<std::uint32_t>(pos, media_dur_s_) : pos);
    } else {
        st.media_from_phone = false;
        st.music_output_watch = music_output_watch_;
        st.music_buffering = media_client_.is_buffering();
    }
    st.active_track_id = active_track_id_;
    st.phone_track_count = phone_track_count_;
    for (int i = 0; i < phone_track_count_; ++i) st.phone_tracks[i] = phone_tracks_[i];

    st.gallery_phone_mode = gallery_phone_mode_;
    st.gallery_loading = media_client_.photo_loading();
    st.phone_photo_count = phone_photo_count_;
    st.phone_photo_index = phone_photo_index_;
    for (int i = 0; i < phone_photo_count_; ++i) st.phone_photos[i] = phone_photos_[i];
    if (media_client_.has_live_photo()) {
        st.gallery_live_photo_id = media_client_.live_photo_id();
        st.gallery_live_pixels = media_client_.live_photo_pixels();
    } else {
        st.gallery_live_photo_id = 0;
        st.gallery_live_pixels = nullptr;
    }

    st.toast_active = toast_active_;
    copy_str(st.toast_title, sizeof st.toast_title, toast_title_);
    copy_str(st.toast_body, sizeof st.toast_body, toast_body_);
}

}  // namespace m5sw::hal
