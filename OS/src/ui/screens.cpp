#include "ui/screens.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "core/glass.hpp"

namespace m5sw::ui {
namespace {

using render::alpha;
using render::rgba;
using theme::kAccent;
using theme::kAccentContainer;
using theme::kBg;
using theme::kCard;
using theme::kCardHigh;
using theme::kCardHighest;
using theme::kDanger;
using theme::kDangerContainer;
using theme::kGood;
using theme::kGoodContainer;
using theme::kOnAccent;
using theme::kOnGood;
using theme::kOnPink;
using theme::kOnSky;
using theme::kOrange;
using theme::kOrangeStrong;
using theme::kPink;
using theme::kSky;
using theme::kSkyContainer;
using theme::kTeal;
using theme::kTextMuted;
using theme::kTextPrimary;
using theme::kTextSecondary;
using theme::kWarm;

constexpr int kScreen = glass::kScreenSize;
constexpr int kCenter = glass::kScreenRadius;
constexpr float kPi = 3.14159265358979f;
constexpr glass::Rect kBack{86, 40, 40, 40};

inline bool hit(const glass::Rect& r, int x, int y) { return glass::contains(r, x, y); }

inline void fmt_hhmm(char* buf, std::size_t cap, int h, int m) {
    std::snprintf(buf, cap, "%02d:%02d", h, m);
}

inline void fmt_mmss(char* buf, std::size_t cap, std::uint32_t s) {
    std::snprintf(buf, cap, "%u:%02u", static_cast<unsigned>(s / 60u),
                  static_cast<unsigned>(s % 60u));
}

inline void label(const Ui& ui, const glass::Rect& box, std::string_view text, font::Size sz,
                  render::Color col, font::HAlign h = font::HAlign::Left) {
    font::draw_text_in(ui.cv, box, text, sz, col, h, font::VAlign::Middle);
}

// Truncated single-line label using fit_text so strings never bleed out of pills.
void fit_label(const Ui& ui, const glass::Rect& box, const char* text, font::Size sz,
               render::Color col, font::HAlign h = font::HAlign::Left) {
    char buf[96];
    font::fit_text(buf, sizeof buf, text != nullptr ? text : "", sz, box.w);
    label(ui, box, buf, sz, col, h);
}

// Wrap UTF-8 text cleanly across up to max_lines inside a width, respecting CJK & spaces.
int draw_wrapped_text(const Ui& ui, int x, int y, int w, int line_h, int max_lines,
                      const char* utf8, font::Size sz, render::Color col) {
    if (utf8 == nullptr || utf8[0] == '\0' || max_lines <= 0) return 0;
    const std::size_t len = std::strlen(utf8);
    std::size_t pos = 0;
    int line_idx = 0;
    while (pos < len && line_idx < max_lines) {
        std::size_t line_start = pos;
        std::size_t last_fit = pos;
        std::size_t last_space = static_cast<std::size_t>(-1);
        while (pos < len) {
            if (utf8[pos] == '\n') {
                last_fit = pos;
                ++pos;
                break;
            }
            const auto c = static_cast<unsigned char>(utf8[pos]);
            std::size_t clen = 1;
            if ((c & 0xE0) == 0xC0) clen = 2;
            else if ((c & 0xF0) == 0xE0) clen = 3;
            else if ((c & 0xF8) == 0xF0) clen = 4;
            if (pos + clen > len) clen = len - pos;

            const std::string_view candidate(utf8 + line_start, (pos + clen) - line_start);
            if (font::text_width(candidate, sz) > w && pos > line_start) {
                if (last_space != static_cast<std::size_t>(-1) && last_space > line_start) {
                    last_fit = last_space;
                    pos = last_space + 1;
                } else {
                    last_fit = pos;
                }
                break;
            }
            if (utf8[pos] == ' ') last_space = pos;
            pos += clen;
            last_fit = pos;
        }
        // Ellipsize final line if text remains.
        if (line_idx == max_lines - 1 && pos < len) {
            char buf[128];
            font::fit_text(buf, sizeof buf, std::string_view(utf8 + line_start, len - line_start),
                           sz, w);
            label(ui, glass::Rect{x, y + line_idx * line_h, w, line_h}, buf, sz, col);
        } else {
            label(ui, glass::Rect{x, y + line_idx * line_h, w, line_h},
                  std::string_view(utf8 + line_start, last_fit - line_start), sz, col);
        }
        ++line_idx;
    }
    return line_idx;
}

std::string_view weather_cond_key(const Ui& ui, std::uint8_t code) {
    switch (code) {
        case 0: return ui.t(i18n::Key::WeatherSunny);
        case 1: return ui.t(i18n::Key::WeatherPartly);
        case 2: return ui.t(i18n::Key::WeatherCloudy);
        case 3: return ui.t(i18n::Key::WeatherRain);
        case 4: return ui.t(i18n::Key::WeatherStorm);
        case 5: return ui.t(i18n::Key::WeatherSnow);
        case 6: return ui.t(i18n::Key::WeatherFog);
        default: return ui.t(i18n::Key::WeatherSunny);
    }
}

void list_row(const Ui& ui, const glass::Rect& r, IconId icon, std::string_view title,
              std::string_view subtitle, bool selected, render::Color accent) {
    if (selected) {
        tonal_card(ui, r, r.h / 2, render::mix(kCard, accent, 58));
    } else {
        tonal_card(ui, r, r.h / 2, kCard);
    }
    // Small tonal icon circle inside left side of pill.
    const int icx = r.x + 28;
    const int icy = r.y + r.h / 2;
    ui.cv.fill_circle(icx, icy, 17, selected ? accent : kCardHigh);
    draw_icon(ui, icx, icy, 18, icon, selected ? kOnAccent : accent);

    const glass::Rect text{r.x + 54, r.y, r.w - 92, r.h};
    if (subtitle.empty()) {
        char buf[64];
        font::fit_text(buf, sizeof buf, title, font::Size::Body, text.w);
        label(ui, text, buf, font::Size::Body, kTextPrimary);
    } else {
        char buf[64];
        font::fit_text(buf, sizeof buf, title, font::Size::Body, text.w);
        label(ui, glass::Rect{text.x, text.y + 4, text.w, text.h / 2}, buf, font::Size::Body,
              kTextPrimary);
        label(ui, glass::Rect{text.x, text.y + text.h / 2 - 1, text.w, text.h / 2 - 2}, subtitle,
              font::Size::Caption, selected ? accent : kTextMuted);
    }
}

// ============================================================ Launcher (ring grid)

struct AppEntry {
    ScreenId screen;
    i18n::Key name;
    IconId icon;
    render::Color accent;
};

constexpr AppEntry kApps[] = {
    {ScreenId::Clock,     i18n::Key::AppClock,     IconId::Clock,     kOrange},
    {ScreenId::Wifi,      i18n::Key::AppWifi,      IconId::Wifi,      rgba(138, 180, 248)},
    {ScreenId::Bluetooth, i18n::Key::AppBluetooth, IconId::Bluetooth, kTeal},
    {ScreenId::Gallery,   i18n::Key::AppGallery,   IconId::Gallery,   theme::kCoral},
    {ScreenId::Music,     i18n::Key::AppMusic,     IconId::Music,     kPink},
    {ScreenId::Browser,   i18n::Key::AppBrowser,   IconId::Browser,   theme::kAqua},
    {ScreenId::Settings,  i18n::Key::AppSettings,  IconId::Settings,  kAccent},
};
constexpr int kAppCount = static_cast<int>(sizeof(kApps) / sizeof(kApps[0]));

glass::Rect app_tile(int i) {
    const float deg = -90.0f + static_cast<float>(i) * (360.0f / static_cast<float>(kAppCount));
    const float rad = deg * kPi / 180.0f;
    constexpr int radius = 152;
    constexpr int tile = theme::kIconTile;
    const int cx = kCenter + static_cast<int>(std::lround(std::cos(rad) * radius));
    const int cy = kCenter + static_cast<int>(std::lround(std::sin(rad) * radius));
    return glass::Rect{cx - tile / 2, cy - tile / 2, tile, tile};
}

void draw_launcher(const Ui& ui) {
    ui.cv.fill_circle(kCenter, kCenter, 54, kCard);
    char t[16];
    fmt_hhmm(t, sizeof t, ui.st.hour, ui.st.minute);
    label(ui, glass::Rect{kCenter - 54, kCenter - 20, 108, 40}, t, font::Size::Title,
          kTextPrimary, font::HAlign::Center);
    for (int i = 0; i < kAppCount; ++i) {
        draw_icon_tile(ui, app_tile(i), kApps[i].icon, kApps[i].accent);
    }
}

// ============================================================ Weather (synced from Android phone)

void draw_weather(const Ui& ui) {
    const Snapshot& s = ui.st;
    char sub_buf[48] = "";
    std::string_view sub;
    if (!s.weather_valid) {
        sub = ui.t(i18n::Key::WeatherPairHint);
    } else if (std::strcmp(s.weather_source, "HKO") == 0) {
        std::snprintf(sub_buf, sizeof sub_buf, "%s · 香港天文台",
                      s.weather_city[0] ? s.weather_city : "香港");
        sub = sub_buf;
    } else {
        sub = s.weather_city[0] ? std::string_view(s.weather_city)
                              : ui.t(i18n::Key::StatusPhoneOn);
    }
    page_header(ui, kBack, i18n::Key::AppWeather, sub, kSky);

    if (!s.weather_valid) {
        tonal_card(ui, glass::Rect{68, 128, 330, 166}, 32, kCard);
        draw_weather_icon(ui, kCenter, 182, 64, 1);
        label(ui, glass::Rect{80, 224, 306, 30}, ui.t(i18n::Key::WeatherNoData),
              font::Size::Body, kTextPrimary, font::HAlign::Center);
        label(ui, glass::Rect{80, 254, 306, 26}, ui.t(i18n::Key::WeatherPairHint),
              font::Size::Caption, kTextMuted, font::HAlign::Center);

        const glass::Rect btn{143, 326, 180, 48};
        tonal_card(ui, btn, 24, kAccent);
        label(ui, btn, ui.t(i18n::Key::AppPair), font::Size::Body, kOnAccent,
              font::HAlign::Center);
        return;
    }

    const bool has_warn = (s.weather_warn_level > 0 && s.weather_warn_text[0] != '\0');
    const int dy = has_warn ? 18 : 0;

    // Prominent color-coded warning signal banner (HKO Typhoon / Rainstorm / Thunderstorm / etc.)
    if (has_warn) {
        const render::Color w_bg = (s.weather_warn_level >= 3)
                                       ? rgba(82, 18, 28)
                                       : ((s.weather_warn_level == 2) ? kDangerContainer
                                                                      : rgba(74, 56, 12));
        const render::Color w_fg = (s.weather_warn_level >= 3)
                                       ? rgba(255, 110, 120)
                                       : ((s.weather_warn_level == 2) ? kDanger : kWarm);
        const glass::Rect wb{78, 96, 310, 28};
        tonal_card(ui, wb, 14, w_bg);
        ui.cv.stroke_round_rect(wb, 14, 1, w_fg);
        char wtxt[64];
        if (s.weather_warn_count > 1) {
            std::snprintf(wtxt, sizeof wtxt, "⚠ %s (+%u)", s.weather_warn_text,
                          static_cast<unsigned>(s.weather_warn_count - 1));
        } else {
            std::snprintf(wtxt, sizeof wtxt, "⚠ %s", s.weather_warn_text);
        }
        fit_label(ui, glass::Rect{wb.x + 10, wb.y, wb.w - 20, wb.h}, wtxt, font::Size::Caption,
                  w_fg, font::HAlign::Center);
    }

    // Hero weather row: crisp icon + big temperature + condition & H/L
    draw_weather_icon(ui, 146, 152 + dy, has_warn ? 66 : 76, s.weather_code);
    char tmp[16];
    std::snprintf(tmp, sizeof tmp, "%d°", static_cast<int>(s.weather_temp));
    font::draw_text_in(ui.cv, glass::Rect{194, 108 + dy, 160, 42}, tmp, font::Size::Title,
                       kTextPrimary, font::HAlign::Left, font::VAlign::Middle);
    // Secondary readout: condition + high/low
    char hl[40];
    const std::string_view cond =
        s.weather_cond[0] ? std::string_view(s.weather_cond) : weather_cond_key(ui, s.weather_code);
    std::snprintf(hl, sizeof hl, "%.*s  ↑%d° ↓%d°", static_cast<int>(cond.size()), cond.data(),
                  static_cast<int>(s.weather_high), static_cast<int>(s.weather_low));
    fit_label(ui, glass::Rect{194, 150 + dy, 196, 26}, hl, font::Size::Caption, kSky);
    char fl[32];
    const std::string_view fkey = ui.t(i18n::Key::WeatherFeels);
    std::snprintf(fl, sizeof fl, "%.*s %d°", static_cast<int>(fkey.size()), fkey.data(),
                  static_cast<int>(s.weather_feels));
    label(ui, glass::Rect{194, 174 + dy, 180, 22}, fl, font::Size::Caption, kTextMuted);

    // 3 metric tonal cards: Humidity / Wind / AQI
    struct Metric {
        i18n::Key key;
        char val[16];
        render::Color col;
    };
    Metric ms[3];
    ms[0].key = i18n::Key::WeatherHumidity;
    std::snprintf(ms[0].val, sizeof ms[0].val, "%u%%", static_cast<unsigned>(s.weather_humidity));
    ms[0].col = kSky;
    ms[1].key = i18n::Key::WeatherWind;
    std::snprintf(ms[1].val, sizeof ms[1].val, "%ukm", static_cast<unsigned>(s.weather_wind));
    ms[1].col = kTeal;
    ms[2].key = i18n::Key::WeatherAqi;
    if (s.weather_aqi == 0) {
        std::snprintf(ms[2].val, sizeof ms[2].val, "—");
        ms[2].col = kTextMuted;
    } else {
        const i18n::Key aqik = s.weather_aqi <= 50 ? i18n::Key::WeatherGood
                               : (s.weather_aqi <= 100 ? i18n::Key::WeatherFair : i18n::Key::WeatherPoor);
        std::snprintf(ms[2].val, sizeof ms[2].val, "%.*s %u", static_cast<int>(ui.t(aqik).size()),
                      ui.t(aqik).data(), static_cast<unsigned>(s.weather_aqi));
        ms[2].col = s.weather_aqi <= 50 ? kGood : (s.weather_aqi <= 100 ? kWarm : kDanger);
    }

    const int my = has_warn ? 224 : 222;
    for (int i = 0; i < 3; ++i) {
        const glass::Rect c{54 + i * 122, my, 114, has_warn ? 52 : 58};
        tonal_card(ui, c, 20, kCard);
        label(ui, glass::Rect{c.x + 4, c.y + 4, c.w - 8, 22}, ui.t(ms[i].key),
              font::Size::Caption, kTextMuted, font::HAlign::Center);
        label(ui, glass::Rect{c.x + 4, c.y + (has_warn ? 24 : 28), c.w - 8, 24}, ms[i].val,
              font::Size::Caption, ms[i].col, font::HAlign::Center);
    }

    // 3-day outlook pills
    const i18n::Key day_keys[3] = {i18n::Key::WeatherTomorrow, i18n::Key::WeatherDay2,
                                   i18n::Key::WeatherDay3};
    const int fy = has_warn ? 286 : 294;
    for (int i = 0; i < 3; ++i) {
        const ForecastDay& d = s.forecast[i];
        const glass::Rect f{68 + i * 113, fy, 104, has_warn ? 60 : 64};
        tonal_card(ui, f, 20, kCard);
        const std::string_view dl = d.label[0] ? std::string_view(d.label) : ui.t(day_keys[i]);
        label(ui, glass::Rect{f.x + 2, f.y + 4, f.w - 4, 22}, dl, font::Size::Caption,
              kTextSecondary, font::HAlign::Center);
        draw_weather_icon(ui, f.x + 26, f.y + (has_warn ? 40 : 44), 24, d.code);
        char range[16];
        std::snprintf(range, sizeof range, "%d/%d°", static_cast<int>(d.high),
                      static_cast<int>(d.low));
        label(ui, glass::Rect{f.x + 42, f.y + (has_warn ? 27 : 30), 58, 28}, range,
              font::Size::Caption, kTextPrimary, font::HAlign::Center);
    }

    // Bottom refresh pill
    const glass::Rect rf{163, has_warn ? 358 : 372, 140, 40};
    tonal_card(ui, rf, 20, kSkyContainer);
    draw_icon(ui, rf.x + 30, rf.y + 20, 16, IconId::Refresh, kSky);
    label(ui, glass::Rect{rf.x + 42, rf.y, rf.w - 50, rf.h}, ui.t(i18n::Key::WeatherRefresh),
          font::Size::Caption, kSky, font::HAlign::Center);
}

// ============================================================ Messages (two-way via Android)

glass::Rect msg_row(int vis_i) {
    // Slightly narrower top & bottom rows to hug the round bezel gracefully.
    if (vis_i == 1) return glass::Rect{50, 188, 366, 72};
    return glass::Rect{68, vis_i == 0 ? 108 : 268, 330, 72};
}

glass::Rect msg_quick_btn(int idx) {
    const int col = idx % 2;
    const int row = idx / 2;
    return glass::Rect{76 + col * 162, 256 + row * 50, 152, 42};
}

void draw_messages_detail(const Ui& ui, int idx) {
    const Snapshot& s = ui.st;
    const WatchMessage& m = s.msgs[idx];
    const render::Color acc = m.from_watch ? kAccent : kGood;

    // Sender & metadata header
    fit_label(ui, glass::Rect{72, 34, 322, 36},
              m.from_watch ? ui.t(i18n::Key::MsgPhone).data() : m.sender, font::Size::Title,
              acc, font::HAlign::Center);
    char meta[48];
    if (m.app[0] && m.time[0]) {
        std::snprintf(meta, sizeof meta, "%s  ·  %s", m.app, m.time);
    } else if (m.time[0]) {
        std::snprintf(meta, sizeof meta, "%s", m.time);
    } else {
        std::snprintf(meta, sizeof meta, "%s", m.from_watch ? ui.t(i18n::Key::MsgSent).data() : "");
    }
    label(ui, glass::Rect{72, 72, 322, 24}, meta, font::Size::Caption, kTextMuted,
          font::HAlign::Center);

    // Message bubble
    const glass::Rect bubble{56, 108, 354, 136};
    tonal_card(ui, bubble, 26, m.from_watch ? kAccentContainer : kCard);
    if (!m.from_watch) {
        ui.cv.fill_round_rect(glass::Rect{bubble.x + 12, bubble.y + 20, 4, bubble.h - 40}, 2, kGood);
    }
    draw_wrapped_text(ui, bubble.x + 26, bubble.y + 12, bubble.w - 42, 28, 4, m.text,
                      font::Size::Body, kTextPrimary);

    // 2x2 Quick reply pills
    const i18n::Key qk[4] = {i18n::Key::MsgQuickOk, i18n::Key::MsgQuickGotIt,
                             i18n::Key::MsgQuickLater, i18n::Key::MsgQuickBusy};
    for (int i = 0; i < 4; ++i) {
        const glass::Rect b = msg_quick_btn(i);
        tonal_card(ui, b, 21, kCardHigh);
        label(ui, b, ui.t(qk[i]), font::Size::Caption, kTextPrimary, font::HAlign::Center);
    }

    // Bottom back + custom keyboard reply
    const glass::Rect back_b{108, 366, 114, 42};
    const glass::Rect reply_b{236, 366, 122, 42};
    tonal_card(ui, back_b, 21, kCard);
    label(ui, back_b, ui.t(i18n::Key::CommonBack), font::Size::Caption, kTextSecondary,
          font::HAlign::Center);
    tonal_card(ui, reply_b, 21, kGood);
    draw_icon(ui, reply_b.x + 28, reply_b.y + 21, 16, IconId::Send, kOnGood);
    label(ui, glass::Rect{reply_b.x + 38, reply_b.y, reply_b.w - 44, reply_b.h},
          ui.t(i18n::Key::MsgReply), font::Size::Caption, kOnGood, font::HAlign::Center);
}

void draw_messages(const Ui& ui) {
    const Snapshot& s = ui.st;
    if (s.msg_open_index >= 0 && s.msg_open_index < s.msg_count) {
        draw_messages_detail(ui, s.msg_open_index);
        return;
    }

    char sub[32];
    if (s.msg_unread > 0) {
        char nb[8];
        std::snprintf(nb, sizeof nb, "%u", static_cast<unsigned>(s.msg_unread));
        const std::string_view args[1] = {nb};
        const auto fr = i18n::format(sub, sizeof sub, ui.t(i18n::Key::MsgUnread), args, 1);
        page_header(ui, kBack, i18n::Key::AppMessages, fr.text, kGood);
    } else if (s.phone_paired) {
        page_header(ui, kBack, i18n::Key::AppMessages,
                    s.phone_name[0] ? std::string_view(s.phone_name)
                                    : ui.t(i18n::Key::StatusPhoneOn),
                    kGood);
    } else {
        page_header(ui, kBack, i18n::Key::AppMessages, ui.t(i18n::Key::MsgPairHint), kGood);
    }

    if (s.msg_count == 0) {
        tonal_card(ui, glass::Rect{68, 128, 330, 166}, 32, kCard);
        draw_icon(ui, kCenter, 184, 52, IconId::Messages, kGood);
        label(ui, glass::Rect{80, 224, 306, 30}, ui.t(i18n::Key::MsgEmpty),
              font::Size::Body, kTextPrimary, font::HAlign::Center);
        label(ui, glass::Rect{80, 254, 306, 26}, ui.t(i18n::Key::MsgPairHint),
              font::Size::Caption, kTextMuted, font::HAlign::Center);

        const glass::Rect btn{143, 326, 180, 48};
        tonal_card(ui, btn, 24, s.phone_paired ? kGood : kAccent);
        label(ui, btn,
              ui.t(s.phone_paired ? i18n::Key::MsgCompose : i18n::Key::AppPair),
              font::Size::Body, s.phone_paired ? kOnGood : kOnAccent, font::HAlign::Center);
        return;
    }

    const int max_off = std::max(0, static_cast<int>(s.msg_count) - 3);
    const int off = std::max(0, std::min(max_off, static_cast<int>(s.scroll)));
    const int shown = std::min(3, static_cast<int>(s.msg_count) - off);

    for (int i = 0; i < shown; ++i) {
        const WatchMessage& m = s.msgs[off + i];
        const glass::Rect r = msg_row(i);
        tonal_card(ui, r, 24, m.unread ? render::mix(kCard, kGood, 28) : kCard);

        // Left avatar dot/initial circle
        const int ax = r.x + 28;
        const int ay = r.y + r.h / 2;
        ui.cv.fill_circle(ax, ay, 18, m.from_watch ? kAccentContainer : kGoodContainer);
        draw_icon(ui, ax, ay, 18, m.from_watch ? IconId::Send : IconId::Messages,
                  m.from_watch ? kAccent : kGood);

        if (m.unread) {
            ui.cv.fill_circle(r.x + r.w - 18, r.y + 20, 4, kGood);
        }

        const char* who = m.from_watch ? ui.t(i18n::Key::MsgPhone).data() : m.sender;
        fit_label(ui, glass::Rect{r.x + 56, r.y + 8, r.w - 142, 28}, who, font::Size::Body,
                  kTextPrimary);
        label(ui, glass::Rect{r.x + r.w - 88, r.y + 10, 58, 22}, m.time, font::Size::Caption,
              kTextMuted, font::HAlign::Right);
        fit_label(ui, glass::Rect{r.x + 56, r.y + 38, r.w - 76, 24}, m.text, font::Size::Caption,
                  kTextSecondary);
    }

    if (s.msg_count > 3) {
        scroll_indicator(ui, static_cast<float>(off) / static_cast<float>(s.msg_count),
                         3.0f / static_cast<float>(s.msg_count));
    }

    // Bottom compose pill
    const glass::Rect comp{158, 362, 150, 44};
    tonal_card(ui, comp, 22, kGood);
    draw_icon(ui, comp.x + 28, comp.y + 22, 16, IconId::Send, kOnGood);
    label(ui, glass::Rect{comp.x + 42, comp.y, comp.w - 50, comp.h},
          ui.t(i18n::Key::MsgCompose), font::Size::Caption, kOnGood, font::HAlign::Center);
}

// ============================================================ Clock (Pixel Watch minimal dial)

void draw_clock(const Ui& ui) {
    const Snapshot& s = ui.st;
    const int cx = kCenter;
    const int cy = kCenter;
    const auto deg2rad = [](float d) { return d * kPi / 180.0f; };

    // Subtle deep outer dial ring
    ui.cv.stroke_circle(cx, cy, 214, 2, rgba(36, 40, 48));

    // Precision 60 ticks (pill majors every 5, subtle minors between)
    const int r_outer = 206;
    for (int i = 0; i < 60; ++i) {
        const float a = deg2rad(static_cast<float>(i) * 6.0f - 90.0f);
        const bool major = (i % 5) == 0;
        const bool cardinal = (i % 15) == 0;
        const int r0 = r_outer - (cardinal ? 24 : (major ? 18 : 9));
        const render::Color c =
            cardinal ? kTextPrimary : (major ? rgba(168, 174, 186) : rgba(64, 70, 82));
        ui.cv.line(cx + static_cast<int>(std::cos(a) * r0), cy + static_cast<int>(std::sin(a) * r0),
                   cx + static_cast<int>(std::cos(a) * r_outer),
                   cy + static_cast<int>(std::sin(a) * r_outer), cardinal ? 6 : (major ? 4 : 2), c);
    }

    // Minimal cardinal numbers 12 / 3 / 6 / 9
    static constexpr const char* kCardinals[4] = {"12", "3", "6", "9"};
    for (int i = 0; i < 4; ++i) {
        const float a = deg2rad(static_cast<float>(i) * 90.0f - 90.0f);
        const int nx = cx + static_cast<int>(std::cos(a) * 148);
        const int ny = cy + static_cast<int>(std::sin(a) * 148);
        label(ui, glass::Rect{nx - 28, ny - 20, 56, 40}, kCardinals[i], font::Size::Title,
              kTextPrimary, font::HAlign::Center);
    }

    // Top date complication pill
    char dbuf[20];
    std::snprintf(dbuf, sizeof dbuf, "%u/%u", static_cast<unsigned>(s.month),
                  static_cast<unsigned>(s.day));
    const glass::Rect dp{cx - 38, cy - 82, 76, 26};
    tonal_card(ui, dp, 13, kCard);
    label(ui, dp, dbuf, font::Size::Caption, kTextSecondary, font::HAlign::Center);

    // Bottom digital time pill
    char t[16];
    fmt_hhmm(t, sizeof t, s.hour, s.minute);
    const glass::Rect tp{cx - 42, cy + 56, 84, 28};
    tonal_card(ui, tp, 14, kCard);
    label(ui, tp, t, font::Size::Caption, kOrange, font::HAlign::Center);

    // Bold Pixel Watch baton hands (rounded white + dark inner accent slot)
    const float hour_a =
        deg2rad(((static_cast<float>(s.hour % 12) + static_cast<float>(s.minute) / 60.0f) * 30.0f) -
                90.0f);
    const float min_a =
        deg2rad(((static_cast<float>(s.minute) + static_cast<float>(s.second) / 60.0f) * 6.0f) -
                90.0f);
    const float sec_a = deg2rad(static_cast<float>(s.second) * 6.0f - 90.0f);

    // Hour hand
    const int hx1 = cx + static_cast<int>(std::cos(hour_a) * 98);
    const int hy1 = cy + static_cast<int>(std::sin(hour_a) * 98);
    ui.cv.line(cx, cy, hx1, hy1, 14, kTextPrimary);
    ui.cv.line(cx + static_cast<int>(std::cos(hour_a) * 26),
               cy + static_cast<int>(std::sin(hour_a) * 26),
               cx + static_cast<int>(std::cos(hour_a) * 84),
               cy + static_cast<int>(std::sin(hour_a) * 84), 6, kBg);

    // Minute hand
    const int mx1 = cx + static_cast<int>(std::cos(min_a) * 144);
    const int my1 = cy + static_cast<int>(std::sin(min_a) * 144);
    ui.cv.line(cx, cy, mx1, my1, 10, kTextPrimary);
    ui.cv.line(cx + static_cast<int>(std::cos(min_a) * 28),
               cy + static_cast<int>(std::sin(min_a) * 28),
               cx + static_cast<int>(std::cos(min_a) * 130),
               cy + static_cast<int>(std::sin(min_a) * 130), 4, kBg);

    // Sweeping coral second hand + counterweight + hollow cap
    ui.cv.line(cx - static_cast<int>(std::cos(sec_a) * 28),
               cy - static_cast<int>(std::sin(sec_a) * 28),
               cx + static_cast<int>(std::cos(sec_a) * 168),
               cy + static_cast<int>(std::sin(sec_a) * 168), 3, kOrangeStrong);
    ui.cv.fill_circle(cx, cy, 10, kOrangeStrong);
    ui.cv.fill_circle(cx, cy, 4, kBg);
}

// ============================================================ Stopwatch

void draw_stopwatch_page_impl(const Ui& ui) {
    const Snapshot& s = ui.st;
    const int cx = kCenter;
    const int cy = kCenter;
    const auto deg2rad = [](float d) { return d * kPi / 180.0f; };
    const int r = 208;

    const float sec_frac = static_cast<float>(s.sw_elapsed_ms % 60000u) / 1000.0f;
    const int lit = static_cast<int>(sec_frac);
    for (int i = 0; i < 60; ++i) {
        const float a = deg2rad(static_cast<float>(i) * 6.0f - 90.0f);
        const bool major = (i % 5) == 0;
        const int r0 = r - (major ? 22 : 12);
        const render::Color c =
            (s.sw_elapsed_ms > 0 && i <= lit) ? kOrangeStrong : (major ? rgba(82, 88, 98) : rgba(42, 46, 54));
        ui.cv.line(cx + static_cast<int>(std::cos(a) * r0), cy + static_cast<int>(std::sin(a) * r0),
                   cx + static_cast<int>(std::cos(a) * r), cy + static_cast<int>(std::sin(a) * r),
                   major ? 5 : 3, c);
    }

    label(ui, glass::Rect{100, 74, 266, 26}, ui.t(i18n::Key::ClockStopwatch), font::Size::Caption,
          kOrange, font::HAlign::Center);

    const unsigned total_s = s.sw_elapsed_ms / 1000u;
    char big[16];
    std::snprintf(big, sizeof big, "%02u:%02u", total_s / 60u, total_s % 60u);
    label(ui, glass::Rect{0, 126, kScreen, 130}, big, font::Size::Hero, kTextPrimary,
          font::HAlign::Center);

    char cs[12];
    std::snprintf(cs, sizeof cs, ".%02u", (s.sw_elapsed_ms % 1000u) / 10u);
    label(ui, glass::Rect{0, 256, kScreen, 34}, cs, font::Size::Title, kOrange,
          font::HAlign::Center);

    // Touch controls: Reset / Start-Stop / Lap
    const glass::Rect b_reset{82, 316, 90, 48};
    const glass::Rect b_toggle{184, 308, 98, 62};
    const glass::Rect b_lap{294, 316, 90, 48};

    tonal_card(ui, b_reset, 24, kCard);
    label(ui, b_reset, ui.t(i18n::Key::ClockReset), font::Size::Caption, kTextSecondary,
          font::HAlign::Center);

    tonal_card(ui, b_toggle, 31, s.sw_running ? kCardHigh : kOrangeStrong);
    label(ui, b_toggle, ui.t(s.sw_running ? i18n::Key::ClockStop : i18n::Key::ClockStart),
          font::Size::Body, s.sw_running ? kOrange : rgba(58, 22, 0), font::HAlign::Center);

    tonal_card(ui, b_lap, 24, kCard);
    label(ui, b_lap, ui.t(i18n::Key::ClockLap), font::Size::Caption, kTextPrimary,
          font::HAlign::Center);
}

// ============================================================ Wi-Fi

namespace {
glass::Rect ap_row(int i) { return glass::Rect{68, 110 + i * 62, 330, 54}; }
}  // namespace

void draw_wifi(const Ui& ui) {
    const Snapshot& s = ui.st;
    std::string_view sub = ui.t(i18n::Key::NetDisconnected);
    if (s.wifi_scanning) sub = ui.t(i18n::Key::NetScanning);
    else if (s.wifi_link == 1) sub = ui.t(i18n::Key::NetLinkBusy);
    else if (s.wifi_link == 2) sub = ui.t(i18n::Key::NetLinkFail);
    else if (s.wifi_connected) sub = s.wifi_ssid;

    const render::Color tone =
        (s.wifi_link == 2) ? kDanger : (s.wifi_connected ? kAccent : rgba(138, 180, 248));
    page_header(ui, kBack, i18n::Key::AppWifi, sub, tone);

    const int shown = std::min<int>(s.ap_count, 4);
    for (int i = 0; i < shown; ++i) {
        const auto& ap = s.aps[i];
        const glass::Rect r = ap_row(i);
        list_row(ui, r, ap.secure ? IconId::Lock : IconId::Wifi, ap.ssid,
                 ap.connected ? ui.t(i18n::Key::NetConnected)
                              : (ap.saved ? ui.t(i18n::Key::NetSaved) : std::string_view()),
                 ap.connected, kAccent);
        draw_signal_bars(ui, r.x + r.w - 38, r.y + r.h / 2 - 9, 18, ap.rssi);
    }
    if (shown == 0) {
        tonal_card(ui, glass::Rect{68, 156, 330, 120}, 28, kCard);
        draw_icon(ui, kCenter, 198, 36, IconId::Wifi, kAccent);
        label(ui, glass::Rect{80, 224, 306, 32},
              ui.t(s.wifi_scanning ? i18n::Key::NetScanning : i18n::Key::NetNoNetworks),
              font::Size::Body, kTextSecondary, font::HAlign::Center);
    }

    const glass::Rect scan{158, 364, 150, 42};
    tonal_card(ui, scan, 21, kAccentContainer);
    label(ui, scan, ui.t(i18n::Key::NetScan), font::Size::Caption, kAccent, font::HAlign::Center);

    if (s.wifi_connected) {
        label(ui, glass::Rect{100, 412, 266, 22}, s.wifi_ip, font::Size::Caption, kTextMuted,
              font::HAlign::Center);
    }
}

// ============================================================ Bluetooth (ZERO OVERLAP)

glass::Rect bt_toggle_card() { return glass::Rect{68, 112, 330, 56}; }
glass::Rect bt_row(int i) { return glass::Rect{68, 180 + i * 58, 330, 52}; }
glass::Rect bt_scan_button() { return glass::Rect{158, 366, 150, 42}; }

void draw_bluetooth(const Ui& ui) {
    const Snapshot& s = ui.st;
    page_header(ui, kBack, i18n::Key::AppBluetooth,
                s.bt_scanning ? ui.t(i18n::Key::BtSearching)
                              : ui.t(s.bt_on ? i18n::Key::BtOn : i18n::Key::BtOff),
                kTeal);

    const glass::Rect sw = bt_toggle_card();
    tonal_card(ui, sw, 28, s.bt_on ? render::mix(kCard, kTeal, 40) : kCard);
    ui.cv.fill_circle(sw.x + 28, sw.y + sw.h / 2, 17, s.bt_on ? kTeal : kCardHigh);
    draw_icon(ui, sw.x + 28, sw.y + sw.h / 2, 18, IconId::Bluetooth,
              s.bt_on ? rgba(0, 55, 55) : kTextSecondary);
    fit_label(ui, glass::Rect{sw.x + 54, sw.y, 190, sw.h}, s.bt_local_name, font::Size::Body,
              kTextPrimary);
    toggle_switch(ui, glass::Rect{sw.x + sw.w - 70, sw.y + 12, 54, 32}, s.bt_on, kTeal);

    const int shown = std::min<int>(s.bt_count, 3);
    for (int i = 0; i < shown; ++i) {
        const auto& d = s.bt[i];
        list_row(ui, bt_row(i), IconId::Bluetooth, d.name,
                 d.paired ? ui.t(i18n::Key::BtPaired) : ui.t(i18n::Key::BtAvailable), d.paired,
                 kTeal);
    }
    if (shown == 0) {
        tonal_card(ui, glass::Rect{68, 196, 330, 112}, 28, kCard);
        draw_icon(ui, kCenter, 234, 34, IconId::Bluetooth, kTextMuted);
        label(ui, glass::Rect{80, 260, 306, 28},
              ui.t(s.bt_scanning ? i18n::Key::BtSearching : i18n::Key::BtNoDevices),
              font::Size::Caption, kTextSecondary, font::HAlign::Center);
    }

    const glass::Rect scan = bt_scan_button();
    tonal_card(ui, scan, 21, render::mix(kCard, kTeal, 52));
    label(ui, scan, ui.t(i18n::Key::NetScan), font::Size::Caption, kTeal, font::HAlign::Center);
}

// ============================================================ Gallery

glass::Rect gallery_tile(int i) {
    const int col = i % 2;
    const int row = i / 2;
    return glass::Rect{95 + col * 144, 132 + row * 144, 132, 132};
}

void draw_gallery(const Ui& ui) {
    const Snapshot& s = ui.st;
    const bool use_phone = s.gallery_phone_mode || (s.photo_count == 0 && s.phone_photo_count > 0);

    if (use_phone) {
        if (s.phone_photo_count == 0) {
            page_header(ui, kBack, i18n::Key::AppGallery, ui.t(i18n::Key::GalleryPhoneTab),
                        theme::kCoral);
            tonal_card(ui, glass::Rect{76, 134, 314, 154}, 32, kCard);
            draw_icon(ui, kCenter, 190, 48, IconId::Gallery, theme::kCoral);
            label(ui, glass::Rect{86, 228, 294, 30}, ui.t(i18n::Key::GalleryNoPhone),
                  font::Size::Caption, kTextSecondary, font::HAlign::Center);
            const glass::Rect sw{158, 344, 150, 44};
            tonal_card(ui, sw, 22, kCardHigh);
            label(ui, sw, ui.t(i18n::Key::GalleryLocalTab), font::Size::Caption, kTextPrimary,
                  font::HAlign::Center);
            return;
        }

        const int idx = std::max(0, std::min(static_cast<int>(s.phone_photo_count) - 1,
                                             static_cast<int>(s.phone_photo_index)));
        if (s.gallery_live_pixels != nullptr) {
            ui.cv.blit_raw_565(s.gallery_live_pixels);
        } else {
            tonal_card(ui, glass::Rect{88, 156, 290, 150}, 32, kCard);
            draw_icon(ui, kCenter, 206, 44, IconId::Gallery, theme::kCoral);
            label(ui, glass::Rect{96, 244, 274, 30}, ui.t(i18n::Key::GalleryLoading),
                  font::Size::Body, kTextSecondary, font::HAlign::Center);
        }

        // Top floating page pill
        char page[20];
        std::snprintf(page, sizeof page, "%d / %d", idx + 1, static_cast<int>(s.phone_photo_count));
        const glass::Rect badge{178, 32, 110, 30};
        tonal_card(ui, badge, 15, rgba(16, 18, 22, 225));
        label(ui, badge, s.gallery_loading ? ui.t(i18n::Key::GalleryLoading) : std::string_view(page),
              font::Size::Caption, kTextPrimary, font::HAlign::Center);

        // Bottom floating action pills: Save to watch + Switch Local
        const glass::Rect save_b{112, 360, 118, 44};
        const glass::Rect src_b{238, 360, 118, 44};
        tonal_card(ui, save_b, 22, rgba(16, 18, 22, 232));
        label(ui, save_b, ui.t(i18n::Key::GallerySaveBtn), font::Size::Caption, theme::kCoral,
              font::HAlign::Center);
        tonal_card(ui, src_b, 22, rgba(16, 18, 22, 232));
        label(ui, src_b, ui.t(i18n::Key::GalleryLocalTab), font::Size::Caption, kTextPrimary,
              font::HAlign::Center);
        return;
    }

    if (s.photo_count == 0) {
        tonal_card(ui, glass::Rect{88, 144, 290, 166}, 32, kCard);
        draw_icon(ui, kCenter, 200, 50, IconId::Gallery, theme::kCoral);
        label(ui, glass::Rect{96, 242, 274, 34}, ui.t(i18n::Key::GalleryEmpty),
              font::Size::Body, kTextPrimary, font::HAlign::Center);
        if (s.phone_paired || s.phone_photo_count > 0) {
            const glass::Rect ph_b{143, 336, 180, 44};
            tonal_card(ui, ph_b, 22, render::mix(kCard, theme::kCoral, 55));
            label(ui, ph_b, ui.t(i18n::Key::GalleryPhoneTab), font::Size::Caption, theme::kCoral,
                  font::HAlign::Center);
        }
        return;
    }

    int idx = std::max(0, std::min(static_cast<int>(s.photo_count) - 1,
                                   static_cast<int>(s.photo_index)));
    if (ui.cv.load_image(s.photos[idx])) {
        char page[16];
        std::snprintf(page, sizeof page, "%d / %d", idx + 1, static_cast<int>(s.photo_count));
        const glass::Rect badge{188, 32, 90, 30};
        tonal_card(ui, badge, 15, rgba(16, 18, 22, 220));
        label(ui, badge, page, font::Size::Caption, kTextPrimary, font::HAlign::Center);
        if (s.phone_paired || s.phone_photo_count > 0) {
            const glass::Rect ph_b{133, 358, 200, 46};
            tonal_card(ui, ph_b, 23, rgba(16, 18, 22, 232));
            char lbl[32];
            if (s.phone_photo_count > 0) {
                std::snprintf(lbl, sizeof lbl, "手机相册 (%u)", static_cast<unsigned>(s.phone_photo_count));
            } else {
                std::snprintf(lbl, sizeof lbl, "%s", ui.t(i18n::Key::GalleryPhoneTab).data());
            }
            label(ui, ph_b, lbl, font::Size::Caption, theme::kCoral, font::HAlign::Center);
        }
        return;
    }

    page_header(ui, kBack, i18n::Key::AppGallery, std::string_view(), theme::kCoral);
    if (s.photo_fullscreen) {
        const glass::Rect full{70, 128, 326, 232};
        draw_photo(ui.cv, full, 32, static_cast<std::uint8_t>(s.photo_index));
        return;
    }
    const int shown = std::min<int>(s.photo_count, 4);
    for (int i = 0; i < shown; ++i) {
        draw_photo(ui.cv, gallery_tile(i), theme::kTileRadius, static_cast<std::uint8_t>(i));
    }
}

// ============================================================ Music (Now Playing + Phone Audio Library + Output Switch)

glass::Rect music_controls(int i) {
    switch (i) {
        case 0: return glass::Rect{106, 316, 52, 52};
        case 1: return glass::Rect{198, 308, 70, 70};
        default: return glass::Rect{308, 316, 52, 52};
    }
}

glass::Rect music_track_row(int vis_i) {
    return glass::Rect{64, 108 + vis_i * 60, 338, 52};
}

void draw_music(const Ui& ui) {
    const Snapshot& s = ui.st;

    if (s.music_library_open) {
        char sub[32];
        std::snprintf(sub, sizeof sub, "%u  ·  %.*s",
                      static_cast<unsigned>(s.phone_track_count),
                      static_cast<int>(ui.t(s.music_output_watch ? i18n::Key::MusicOutWatch
                                                                 : i18n::Key::MusicOutPhone).size()),
                      ui.t(s.music_output_watch ? i18n::Key::MusicOutWatch
                                                : i18n::Key::MusicOutPhone).data());
        page_header(ui, kBack, i18n::Key::MusicLibraryBtn, sub, kPink);

        if (s.phone_track_count == 0) {
            tonal_card(ui, glass::Rect{68, 138, 330, 148}, 28, kCard);
            draw_icon(ui, kCenter, 190, 44, IconId::Music, kPink);
            label(ui, glass::Rect{80, 224, 306, 32}, ui.t(i18n::Key::MusicEmpty),
                  font::Size::Body, kTextSecondary, font::HAlign::Center);
        } else {
            const int max_off = std::max(0, static_cast<int>(s.phone_track_count) - 4);
            const int off = std::max(0, std::min(max_off, static_cast<int>(s.scroll)));
            const int shown = std::min(4, static_cast<int>(s.phone_track_count) - off);
            for (int vi = 0; vi < shown; ++vi) {
                const PhoneTrack& tr = s.phone_tracks[off + vi];
                const bool active = (s.active_track_id != 0 && tr.id == s.active_track_id);
                const glass::Rect r = music_track_row(vi);
                tonal_card(ui, r, 26, active ? render::mix(kCard, kPink, 55) : kCard);
                ui.cv.fill_circle(r.x + 26, r.y + r.h / 2, 16, active ? kPink : kCardHigh);
                draw_icon(ui, r.x + 26, r.y + r.h / 2, 16, IconId::Music,
                          active ? kOnPink : kPink);
                fit_label(ui, glass::Rect{r.x + 50, r.y + 4, r.w - 110, 24}, tr.title,
                          font::Size::Caption, kTextPrimary);
                fit_label(ui, glass::Rect{r.x + 50, r.y + 26, r.w - 110, 20}, tr.artist,
                          font::Size::Caption, active ? kPink : kTextMuted);
                char dur[10];
                fmt_mmss(dur, sizeof dur, tr.seconds);
                label(ui, glass::Rect{r.x + r.w - 60, r.y, 46, r.h}, dur, font::Size::Caption,
                      kTextMuted, font::HAlign::Right);
            }
            if (s.phone_track_count > 4) {
                scroll_indicator(ui, static_cast<float>(off) / static_cast<float>(s.phone_track_count),
                                 4.0f / static_cast<float>(s.phone_track_count));
            }
        }

        const glass::Rect back_b{112, 362, 114, 42};
        const glass::Rect out_b{236, 362, 120, 42};
        tonal_card(ui, back_b, 21, kCardHigh);
        label(ui, back_b, ui.t(i18n::Key::CommonBack), font::Size::Caption, kTextPrimary,
              font::HAlign::Center);
        tonal_card(ui, out_b, 21, s.music_output_watch ? kPink : kAccentContainer);
        label(ui, out_b,
              ui.t(s.music_output_watch ? i18n::Key::MusicOutWatch : i18n::Key::MusicOutPhone),
              font::Size::Caption, s.music_output_watch ? kOnPink : kAccent, font::HAlign::Center);
        return;
    }

    const std::string_view sub = s.music_buffering
                                     ? ui.t(i18n::Key::MusicLoading)
                                     : (s.music_output_watch
                                            ? ui.t(i18n::Key::MusicOutWatch)
                                            : (s.media_from_phone ? ui.t(i18n::Key::MusicOutPhone)
                                                                  : std::string_view()));
    page_header(ui, kBack, i18n::Key::AppMusic, sub, kPink);

    const glass::Rect art{173, 92, 120, 120};
    tonal_card(ui, art, 28, render::mix(kCard, kPink, 38));
    draw_icon(ui, art.x + art.w / 2, art.y + art.h / 2, 50, IconId::Music, kPink);

    if (s.track_count == 0) {
        label(ui, glass::Rect{68, 232, 330, 32}, ui.t(i18n::Key::MusicNoTrack), font::Size::Body,
              kTextSecondary, font::HAlign::Center);
    } else {
        const Track& tr = s.tracks[s.track_index % s.track_count];
        fit_label(ui, glass::Rect{68, 220, 330, 26}, tr.title, font::Size::Body, kTextPrimary,
                  font::HAlign::Center);
        fit_label(ui, glass::Rect{68, 246, 330, 20}, tr.artist, font::Size::Caption, kTextMuted,
                  font::HAlign::Center);

        char cur[8], total[8];
        fmt_mmss(cur, sizeof cur, s.position_s);
        fmt_mmss(total, sizeof total, tr.seconds);
        const glass::Rect bar{96, 274, 274, 8};
        slider_bar(ui, bar, tr.seconds > 0 ? static_cast<float>(s.position_s) / tr.seconds : 0.0f,
                   kPink);
        label(ui, glass::Rect{96, 284, 60, 18}, cur, font::Size::Caption, kTextMuted);
        label(ui, glass::Rect{310, 284, 60, 18}, total, font::Size::Caption, kTextMuted,
              font::HAlign::Right);
    }

    for (int i = 0; i < 3; ++i) {
        const glass::Rect r = music_controls(i);
        const bool primary = (i == 1);
        tonal_card(ui, r, r.h / 2, primary ? kPink : kCardHigh);
        draw_icon(ui, r.x + r.w / 2, r.y + r.h / 2, primary ? 26 : 20,
                  i == 0 ? IconId::Prev
                         : (i == 1 ? (s.playing ? IconId::Pause : IconId::Play) : IconId::Next),
                  primary ? kOnPink : kTextPrimary);
    }

    // Bottom reachable pills: Track Library + Output target (Watch / Phone)
    const glass::Rect lib_b{112, 384, 114, 38};
    const glass::Rect out_b{240, 384, 114, 38};
    tonal_card(ui, lib_b, 19, kCardHigh);
    label(ui, lib_b, ui.t(i18n::Key::MusicLibraryBtn), font::Size::Caption, kTextPrimary,
          font::HAlign::Center);
    tonal_card(ui, out_b, 19, s.music_output_watch ? render::mix(kCard, kPink, 64) : kCardHigh);
    label(ui, out_b,
          ui.t(s.music_output_watch ? i18n::Key::MusicOutWatch : i18n::Key::MusicOutPhone),
          font::Size::Caption, s.music_output_watch ? kPink : kAccent, font::HAlign::Center);
}

// ============================================================ Browser

void draw_browser(const Ui& ui) {
    const Snapshot& s = ui.st;
    std::string_view sub = ui.t(i18n::Key::BrowserEmptyPage);
    if (s.page_state == 1) sub = ui.t(i18n::Key::BrowserLoading);
    else if (s.page_state == 2) sub = ui.t(i18n::Key::BrowserOffline);
    else if (s.page_state == 3) sub = ui.t(i18n::Key::BrowserError);
    else if (s.page_state == 4) sub = std::string_view(s.page_title);
    page_header(ui, kBack, i18n::Key::AppBrowser, sub, theme::kAqua);

    const glass::Rect url{68, 108, 330, 42};
    tonal_card(ui, url, 21, kCardHigh);
    draw_icon(ui, url.x + 22, url.y + 21, 14, IconId::Lock, theme::kAqua);
    fit_label(ui, glass::Rect{url.x + 40, url.y, url.w - 54, url.h}, s.url, font::Size::Caption,
              kTextPrimary);

    const glass::Rect page{54, 160, 358, 188};
    tonal_card(ui, page, 26, kCard);
    if (s.line_count > 0) {
        int y = page.y + 14;
        for (int i = 0; i < std::min<int>(s.line_count, 6); ++i) {
            fit_label(ui, glass::Rect{page.x + 18, y, page.w - 36, 24}, s.lines[i],
                      font::Size::Caption, i == 0 ? kTextPrimary : kTextSecondary);
            y += 27;
        }
    } else {
        label(ui, page, sub, font::Size::Body, kTextMuted, font::HAlign::Center);
    }

    const glass::Rect reload{118, 362, 108, 44};
    const glass::Rect home{240, 362, 108, 44};
    tonal_card(ui, reload, 22, kCardHigh);
    tonal_card(ui, home, 22, render::mix(kCard, theme::kAqua, 55));
    label(ui, reload, ui.t(i18n::Key::BrowserReload), font::Size::Caption, kTextPrimary,
          font::HAlign::Center);
    label(ui, home, ui.t(i18n::Key::BrowserHome), font::Size::Caption, theme::kAqua,
          font::HAlign::Center);
}

// ============================================================ Settings (Scrollable, 8 items)

namespace {
constexpr int kSettingsCount = 8;
constexpr int kSettingsVisible = 4;

glass::Rect settings_vis_row(int vis_i) {
    return glass::Rect{68, 108 + vis_i * 66, 330, 56};
}

glass::Rect settings_slider_track(const glass::Rect& row) {
    return glass::Rect{row.x + 144, row.y + row.h / 2 - 4, 162, 8};
}

i18n::Key language_key(i18n::Lang lang) {
    switch (lang) {
        case i18n::Lang::ZhHant: return i18n::Key::LangZhHant;
        case i18n::Lang::En:     return i18n::Key::LangEn;
        case i18n::Lang::ZhHans: break;
    }
    return i18n::Key::LangZhHans;
}
}  // namespace

void draw_settings(const Ui& ui) {
    const Snapshot& s = ui.st;
    page_header(ui, kBack, i18n::Key::AppSettings,
                s.phone_paired ? ui.t(i18n::Key::PairPaired) : ui.t(i18n::Key::SettingsAboutVal),
                kAccent);

    const int max_off = kSettingsCount - kSettingsVisible;
    const int off = std::max(0, std::min(max_off, static_cast<int>(s.scroll)));

    for (int vi = 0; vi < kSettingsVisible; ++vi) {
        const int idx = off + vi;
        const glass::Rect r = settings_vis_row(vi);
        switch (idx) {
            case 0: {  // Featured: Phone Pairing (QR Code)
                const render::Color bg = s.phone_paired ? kGoodContainer : kAccentContainer;
                const render::Color ac = s.phone_paired ? kGood : kAccent;
                tonal_card(ui, r, 28, bg);
                ui.cv.fill_circle(r.x + 28, r.y + r.h / 2, 18, ac);
                draw_icon(ui, r.x + 28, r.y + r.h / 2, 18,
                          s.phone_paired ? IconId::Phone : IconId::QrCode,
                          s.phone_paired ? kOnGood : kOnAccent);
                label(ui, glass::Rect{r.x + 56, r.y, 160, r.h}, ui.t(i18n::Key::AppPair),
                      font::Size::Body, kTextPrimary);
                label(ui, glass::Rect{r.x + r.w - 118, r.y, 100, r.h},
                      ui.t(s.phone_paired ? i18n::Key::PairPaired : i18n::Key::PairScanHint),
                      font::Size::Caption, ac, font::HAlign::Right);
                break;
            }
            case 1: {  // Wi-Fi
                tonal_card(ui, r, 28, kCard);
                ui.cv.fill_circle(r.x + 28, r.y + r.h / 2, 17, kCardHigh);
                draw_icon(ui, r.x + 28, r.y + r.h / 2, 18, IconId::Wifi, rgba(138, 180, 248));
                label(ui, glass::Rect{r.x + 56, r.y, 140, r.h}, ui.t(i18n::Key::AppWifi),
                      font::Size::Body, kTextPrimary);
                fit_label(ui, glass::Rect{r.x + r.w - 134, r.y, 114, r.h},
                          s.wifi_connected ? s.wifi_ssid : ui.t(i18n::Key::NetDisconnected).data(),
                          font::Size::Caption, s.wifi_connected ? kGood : kTextMuted,
                          font::HAlign::Right);
                break;
            }
            case 2: {  // Bluetooth
                tonal_card(ui, r, 28, kCard);
                ui.cv.fill_circle(r.x + 28, r.y + r.h / 2, 17, kCardHigh);
                draw_icon(ui, r.x + 28, r.y + r.h / 2, 18, IconId::Bluetooth, kTeal);
                label(ui, glass::Rect{r.x + 56, r.y, 140, r.h}, ui.t(i18n::Key::AppBluetooth),
                      font::Size::Body, kTextPrimary);
                label(ui, glass::Rect{r.x + r.w - 120, r.y, 100, r.h},
                      ui.t(s.bt_on ? i18n::Key::BtOn : i18n::Key::BtOff), font::Size::Caption,
                      s.bt_on ? kTeal : kTextMuted, font::HAlign::Right);
                break;
            }
            case 3: {  // Language
                tonal_card(ui, r, 28, kCard);
                ui.cv.fill_circle(r.x + 28, r.y + r.h / 2, 17, kCardHigh);
                draw_icon(ui, r.x + 28, r.y + r.h / 2, 18, IconId::Settings, kAccent);
                label(ui, glass::Rect{r.x + 56, r.y, 120, r.h}, ui.t(i18n::Key::SettingsLanguage),
                      font::Size::Body, kTextPrimary);
                label(ui, glass::Rect{r.x + r.w - 134, r.y, 114, r.h}, ui.t(language_key(s.lang)),
                      font::Size::Caption, kAccent, font::HAlign::Right);
                break;
            }
            case 4: {  // Brightness slider
                tonal_card(ui, r, 28, kCard);
                ui.cv.fill_circle(r.x + 28, r.y + r.h / 2, 17, kCardHigh);
                draw_icon(ui, r.x + 28, r.y + r.h / 2, 18, IconId::Sun, kWarm);
                label(ui, glass::Rect{r.x + 56, r.y, 82, r.h}, ui.t(i18n::Key::SettingsBrightness),
                      font::Size::Caption, kTextPrimary);
                slider_bar(ui, settings_slider_track(r), static_cast<float>(s.brightness) / 100.0f,
                           kWarm);
                break;
            }
            case 5: {  // Volume slider
                tonal_card(ui, r, 28, kCard);
                ui.cv.fill_circle(r.x + 28, r.y + r.h / 2, 17, kCardHigh);
                draw_icon(ui, r.x + 28, r.y + r.h / 2, 18, IconId::Music, kPink);
                label(ui, glass::Rect{r.x + 56, r.y, 82, r.h}, ui.t(i18n::Key::SettingsVolume),
                      font::Size::Caption, kTextPrimary);
                slider_bar(ui, settings_slider_track(r), static_cast<float>(s.volume) / 100.0f,
                           kPink);
                break;
            }
            case 6: {  // Find phone
                tonal_card(ui, r, 28, kCard);
                ui.cv.fill_circle(r.x + 28, r.y + r.h / 2, 17, kCardHigh);
                draw_icon(ui, r.x + 28, r.y + r.h / 2, 18, IconId::Bell, kSky);
                label(ui, glass::Rect{r.x + 56, r.y, 160, r.h}, ui.t(i18n::Key::PairFindPhone),
                      font::Size::Body, kTextPrimary);
                if (s.find_phone_ringing) {
                    label(ui, glass::Rect{r.x + r.w - 110, r.y, 92, r.h},
                          ui.t(i18n::Key::PairRinging), font::Size::Caption, kSky,
                          font::HAlign::Right);
                }
                break;
            }
            case 7: {  // Reset defaults
                tonal_card(ui, r, 28, kDangerContainer);
                draw_icon(ui, r.x + 30, r.y + r.h / 2, 18, IconId::Trash, kDanger);
                label(ui, glass::Rect{r.x + 56, r.y, 220, r.h}, ui.t(i18n::Key::SettingsReset),
                      font::Size::Body, kDanger);
                break;
            }
        }
    }

    scroll_indicator(ui, static_cast<float>(off) / static_cast<float>(kSettingsCount),
                     static_cast<float>(kSettingsVisible) / static_cast<float>(kSettingsCount));
    label(ui, glass::Rect{130, 386, 206, 24}, ui.t(i18n::Key::ScrollHint), font::Size::Caption,
          kTextMuted, font::HAlign::Center);
}

// ============================================================ Pairing (QR Code)

void draw_pairing(const Ui& ui) {
    const Snapshot& s = ui.st;

    if (!s.wifi_connected) {
        page_header(ui, kBack, i18n::Key::AppPair, ui.t(i18n::Key::PairNeedWifi), kAccent);
        tonal_card(ui, glass::Rect{76, 134, 314, 152}, 32, kCard);
        draw_icon(ui, kCenter, 192, 50, IconId::Wifi, kWarm);
        label(ui, glass::Rect{86, 232, 294, 34}, ui.t(i18n::Key::PairNeedWifi),
              font::Size::Body, kTextPrimary, font::HAlign::Center);

        const glass::Rect btn{138, 320, 190, 48};
        tonal_card(ui, btn, 24, kAccent);
        label(ui, btn, ui.t(i18n::Key::PairConnectWifi), font::Size::Body, kOnAccent,
              font::HAlign::Center);
        return;
    }

    // Paired overview mode (when paired and not forcing QR refresh via scroll==1).
    if (s.phone_paired && s.scroll == 0) {
        page_header(ui, kBack, i18n::Key::PairPaired,
                    s.phone_name[0] ? std::string_view(s.phone_name)
                                    : ui.t(i18n::Key::StatusPhoneOn),
                    kGood);
        ui.cv.fill_circle(kCenter, 156, 46, kGoodContainer);
        draw_icon(ui, kCenter, 156, 46, IconId::Phone, kGood);
        ui.cv.fill_circle(kCenter + 32, 188, 14, kGood);
        draw_icon(ui, kCenter + 32, 188, 16, IconId::Check, kOnGood);

        char info[48];
        if (s.phone_battery > 0) {
            std::snprintf(info, sizeof info, "%s  ·  %u%%%s", s.phone_ip,
                          static_cast<unsigned>(s.phone_battery), s.phone_charging ? " ⚡" : "");
        } else {
            std::snprintf(info, sizeof info, "%s", s.phone_ip);
        }
        label(ui, glass::Rect{80, 218, 306, 28}, info, font::Size::Caption, kTextSecondary,
              font::HAlign::Center);

        const glass::Rect find_b{82, 266, 144, 48};
        const glass::Rect qr_b{240, 266, 144, 48};
        tonal_card(ui, find_b, 24, kAccentContainer);
        draw_icon(ui, find_b.x + 26, find_b.y + 24, 16, IconId::Bell, kAccent);
        label(ui, glass::Rect{find_b.x + 36, find_b.y, find_b.w - 42, find_b.h},
              ui.t(i18n::Key::PairFindPhone), font::Size::Caption, kAccent, font::HAlign::Center);

        tonal_card(ui, qr_b, 24, kCardHigh);
        draw_icon(ui, qr_b.x + 26, qr_b.y + 24, 16, IconId::QrCode, kTextPrimary);
        label(ui, glass::Rect{qr_b.x + 36, qr_b.y, qr_b.w - 42, qr_b.h},
              ui.t(i18n::Key::PairNewCode), font::Size::Caption, kTextPrimary, font::HAlign::Center);

        const glass::Rect unpair_b{148, 336, 170, 44};
        tonal_card(ui, unpair_b, 22, kDangerContainer);
        label(ui, unpair_b, ui.t(i18n::Key::PairUnpair), font::Size::Caption, kDanger,
              font::HAlign::Center);
        return;
    }

    // Active QR code view (pure white quiet zone card for fast phone scanning).
    font::draw_text_in(ui.cv, glass::Rect{90, 28, 286, 36}, ui.t(i18n::Key::AppPair),
                       font::Size::Title, kAccent, font::HAlign::Center, font::VAlign::Middle);
    label(ui, glass::Rect{90, 62, 286, 22}, ui.t(i18n::Key::PairScanHint), font::Size::Caption,
          kTextSecondary, font::HAlign::Center);

    if (!draw_qr_card(ui, kCenter, 194, 228, s.pair_url)) {
        tonal_card(ui, glass::Rect{130, 100, 206, 192}, 22, kCard);
        label(ui, glass::Rect{130, 100, 206, 192}, "QR ERR", font::Size::Body, kDanger,
              font::HAlign::Center);
    }

    // Manual fallback address + short code right under QR
    char meta[64];
    const std::string_view ck = ui.t(i18n::Key::PairCode);
    std::snprintf(meta, sizeof meta, "%s:%u  ·  %.*s %s", s.wifi_ip,
                  static_cast<unsigned>(s.pair_port), static_cast<int>(ck.size()), ck.data(),
                  s.pair_code);
    label(ui, glass::Rect{68, 312, 330, 24}, meta, font::Size::Caption, kTextPrimary,
          font::HAlign::Center);

    // Bottom buttons: Refresh QR + Back
    const glass::Rect ref_b{104, 348, 128, 42};
    const glass::Rect bk_b{242, 348, 120, 42};
    tonal_card(ui, ref_b, 21, kAccentContainer);
    label(ui, ref_b, ui.t(i18n::Key::PairNewCode), font::Size::Caption, kAccent,
          font::HAlign::Center);
    tonal_card(ui, bk_b, 21, kCard);
    label(ui, bk_b, ui.t(i18n::Key::CommonBack), font::Size::Caption, kTextSecondary,
          font::HAlign::Center);

    // Subtle status dot
    ui.cv.fill_circle(194, 412, 4, kAccent);
    label(ui, glass::Rect{202, 400, 120, 24}, ui.t(i18n::Key::PairWaiting), font::Size::Caption,
          kTextMuted, font::HAlign::Left);
}

}  // namespace

// ============================================================ Public exports

glass::Rect app_tile_rect(int index) {
    if (index < 0) index = 0;
    if (index >= kAppCount) index = kAppCount - 1;
    return app_tile(index);
}

int app_count() { return kAppCount; }

// Ring navigation: Home -> Weather -> Messages -> Clock -> Timer -> Music -> Gallery -> Browser -> Settings
ScreenId ring_page(int index) {
    constexpr ScreenId kRing[] = {ScreenId::Home,    ScreenId::Weather, ScreenId::Messages,
                                  ScreenId::Clock,   ScreenId::Timer,   ScreenId::Music,
                                  ScreenId::Gallery, ScreenId::Browser, ScreenId::Settings};
    constexpr int kCount = static_cast<int>(sizeof(kRing) / sizeof(kRing[0]));
    return kRing[((index % kCount) + kCount) % kCount];
}

int ring_count() { return 9; }

int ring_index(ScreenId id) {
    for (int i = 0; i < ring_count(); ++i) {
        if (ring_page(i) == id) return i;
    }
    return 0;
}

render::Color app_accent(ScreenId id) {
    for (int i = 0; i < kHomeAppCount; ++i) {
        if (kHomeApps[i].screen == id) return kHomeApps[i].accent;
    }
    return kAccent;
}

i18n::Key app_name_key(ScreenId id) {
    for (int i = 0; i < kHomeAppCount; ++i) {
        if (kHomeApps[i].screen == id) return kHomeApps[i].name;
    }
    return i18n::Key::HomeApps;
}

// ============================================================ Home (Pixel Watch 3 style)

void draw_home(const Ui& ui, int page) {
    (void)page;
    const Snapshot& s = ui.st;

    // Subtle outer battery arc along upper rim (signature Pixel Watch complication!)
    const float pct = std::min(1.0f, std::max(0.0f, static_cast<float>(s.battery) / 100.0f));
    const render::Color bat_col =
        s.charging ? kGood : (s.battery <= 20 ? kDanger : kAccent);
    ui.cv.arc(kCenter, kCenter, 221, -135.0f, -45.0f, 4, kCardHigh);
    if (pct > 0.01f) {
        ui.cv.arc(kCenter, kCenter, 221, -135.0f, -135.0f + 90.0f * pct, 4, bat_col);
    }

    // Dark tonal top status pill (replaces the harsh white capsule!)
    const glass::Rect pill{143, 56, 180, 34};
    tonal_card(ui, pill, 17, kCard);
    int px = pill.x + 18;
    draw_battery(ui, px, pill.y + 11, 12, s.battery, s.charging);
    px += 30;
    char pct_buf[24];
    std::snprintf(pct_buf, sizeof pct_buf, "%u%%", static_cast<unsigned>(s.battery));
    label(ui, glass::Rect{px, pill.y, 48, pill.h}, pct_buf, font::Size::Caption,
          s.charging ? kGood : kTextPrimary);
    // Phone / Wi-Fi indicator dot on right side of top pill
    draw_icon(ui, pill.x + pill.w - 42, pill.y + 17, 14, IconId::Wifi,
              s.wifi_connected ? kTextSecondary : kTextMuted);
    ui.cv.fill_circle(pill.x + pill.w - 20, pill.y + 17, 5,
                      s.phone_paired ? (s.phone_online ? kGood : kWarm) : kCardHighest);

    // Hero time (clean centered 108px bold Noto Sans SC)
    char hh[8], mm[8];
    std::snprintf(hh, sizeof hh, "%02u", static_cast<unsigned>(s.hour));
    std::snprintf(mm, sizeof mm, "%02u", static_cast<unsigned>(s.minute));
    char full_t[16];
    fmt_hhmm(full_t, sizeof full_t, s.hour, s.minute);
    label(ui, glass::Rect{0, 128, kScreen, 136}, full_t, font::Size::Hero, kTextPrimary,
          font::HAlign::Center);

    // Subtle colored seconds progress bar under clock (6px wide accent pill)
    const int bar_w = 128;
    const int bar_x = kCenter - bar_w / 2;
    ui.cv.fill_round_rect(glass::Rect{bar_x, 272, bar_w, 4}, 2, kCardHigh);
    const int fill_w = std::max(6, bar_w * static_cast<int>(s.second) / 59);
    ui.cv.fill_round_rect(glass::Rect{bar_x, 272, fill_w, 4}, 2, kOrangeStrong);

    // Bottom dual Wear OS tonal complication chips: Date + Weather
    const glass::Rect c_date{78, 298, 148, 52};
    tonal_card(ui, c_date, 26, kCard);
    char dbuf[28];
    const std::string_view wk = ui.t(i18n::day_key(s.wday));
    std::snprintf(dbuf, sizeof dbuf, "%u/%u %.*s", static_cast<unsigned>(s.month),
                  static_cast<unsigned>(s.day), static_cast<int>(wk.size()), wk.data());
    label(ui, c_date, dbuf, font::Size::Caption, kTextPrimary, font::HAlign::Center);

    const glass::Rect c_wx{240, 298, 148, 52};
    tonal_card(ui, c_wx, 26, s.weather_valid ? kSkyContainer : kCard);
    draw_weather_icon(ui, c_wx.x + 36, c_wx.y + 26, 26, s.weather_valid ? s.weather_code : 1);
    char wbuf[16];
    if (s.weather_valid) {
        std::snprintf(wbuf, sizeof wbuf, "%d°", static_cast<int>(s.weather_temp));
    } else {
        std::snprintf(wbuf, sizeof wbuf, "--°");
    }
    label(ui, glass::Rect{c_wx.x + 56, c_wx.y, 76, c_wx.h}, wbuf, font::Size::Body,
          s.weather_valid ? kSky : kTextMuted, font::HAlign::Center);
    if (s.weather_warn_level > 0) {
        const render::Color wdot = (s.weather_warn_level >= 2) ? kDanger : kWarm;
        ui.cv.fill_circle(c_wx.x + c_wx.w - 14, c_wx.y + 12, 6, wdot);
    }

    // Bottom notification pill if unread messages > 0
    if (s.msg_unread > 0) {
        const glass::Rect np{168, 368, 130, 34};
        tonal_card(ui, np, 17, kGoodContainer);
        draw_icon(ui, np.x + 24, np.y + 17, 15, IconId::Messages, kGood);
        char nb[24];
        std::snprintf(nb, sizeof nb, "%u", static_cast<unsigned>(s.msg_unread));
        const std::string_view args[1] = {nb};
        char txt[32];
        const auto fr = i18n::format(txt, sizeof txt, ui.t(i18n::Key::MsgUnread), args, 1);
        label(ui, glass::Rect{np.x + 36, np.y, np.w - 44, np.h}, fr.text, font::Size::Caption,
              kGood, font::HAlign::Center);
    }
}

namespace {
constexpr glass::Rect kCoverIcon{153, 118, 160, 160};
}  // namespace

glass::Rect app_cover_icon_rect() { return kCoverIcon; }

const char* app_image_name(ScreenId id) {
    for (int i = 0; i < kHomeAppCount; ++i) {
        if (kHomeApps[i].screen == id) return kHomeApps[i].image;
    }
    return "";
}

void draw_app_cover(const Ui& ui, ScreenId id) {
    const Snapshot& s = ui.st;
    const render::Color accent = app_accent(id);

    // Expressive Material 3 circular badge (always crisp, zero ugly white/checker JPG bg!)
    const int cx = kCoverIcon.x + kCoverIcon.w / 2;
    const int cy = kCoverIcon.y + kCoverIcon.h / 2;
    ui.cv.fill_circle(cx, cy, 80, render::mix(kCard, accent, 52));
    ui.cv.stroke_circle(cx, cy, 84, 2, render::alpha(accent, 75));

    for (int i = 0; i < kHomeAppCount; ++i) {
        if (kHomeApps[i].screen != id) continue;
        if (id == ScreenId::Weather && s.weather_valid) {
            draw_weather_icon(ui, cx, cy, 78, s.weather_code);
        } else {
            draw_icon(ui, cx, cy, 68, kHomeApps[i].icon, accent);
        }
        break;
    }

    // Live unread dot on Messages cover
    if (id == ScreenId::Messages && s.msg_unread > 0) {
        ui.cv.fill_circle(cx + 56, cy - 52, 16, kGood);
        char nb[8];
        std::snprintf(nb, sizeof nb, "%u", static_cast<unsigned>(s.msg_unread));
        label(ui, glass::Rect{cx + 40, cy - 68, 32, 32}, nb, font::Size::Caption, kOnGood,
              font::HAlign::Center);
    }

    label(ui, glass::Rect{68, 294, 330, 38}, ui.t(app_name_key(id)), font::Size::Title,
          kTextPrimary, font::HAlign::Center);

    // Dynamic contextual pill below title
    char badge_txt[48] = {};
    if (id == ScreenId::Weather) {
        if (s.weather_valid) {
            const std::string_view cond = s.weather_cond[0] ? std::string_view(s.weather_cond)
                                                            : weather_cond_key(ui, s.weather_code);
            std::snprintf(badge_txt, sizeof badge_txt, "%d°  %.*s",
                          static_cast<int>(s.weather_temp), static_cast<int>(cond.size()),
                          cond.data());
        } else {
            std::snprintf(badge_txt, sizeof badge_txt, "%s", ui.t(i18n::Key::WeatherPairHint).data());
        }
    } else if (id == ScreenId::Messages) {
        if (s.msg_unread > 0) {
            char nb[8];
            std::snprintf(nb, sizeof nb, "%u", static_cast<unsigned>(s.msg_unread));
            const std::string_view args[1] = {nb};
            i18n::format(badge_txt, sizeof badge_txt, ui.t(i18n::Key::MsgUnread), args, 1);
        } else {
            std::snprintf(badge_txt, sizeof badge_txt, "%s", ui.t(i18n::Key::TapIconToOpen).data());
        }
    } else if (id == ScreenId::Settings) {
        std::snprintf(badge_txt, sizeof badge_txt, "%s",
                      ui.t(s.phone_paired ? i18n::Key::PairPaired : i18n::Key::AppPair).data());
    } else if (id == ScreenId::Clock) {
        fmt_hhmm(badge_txt, sizeof badge_txt, s.hour, s.minute);
    } else {
        std::snprintf(badge_txt, sizeof badge_txt, "%s", ui.t(i18n::Key::TapIconToOpen).data());
    }

    const glass::Rect bp{128, 342, 210, 34};
    tonal_card(ui, bp, 17, kCard);
    label(ui, bp, badge_txt, font::Size::Caption, accent, font::HAlign::Center);
}

// ============================================================ Procedural photo

void draw_photo(render::Canvas& cv, const glass::Rect& r, int radius, std::uint8_t seed) {
    struct Palette {
        render::Color sky_top, sky_bottom, hill, sun;
    };
    static const Palette palettes[6] = {
        {rgba(255, 176, 120), rgba(120, 90, 170), rgba(46, 34, 62), rgba(255, 236, 190)},
        {rgba(120, 200, 255), rgba(30, 70, 130), rgba(20, 40, 60), rgba(255, 255, 240)},
        {rgba(255, 140, 180), rgba(90, 40, 110), rgba(40, 20, 50), rgba(255, 220, 230)},
        {rgba(150, 240, 200), rgba(20, 90, 90), rgba(12, 44, 44), rgba(240, 255, 240)},
        {rgba(255, 210, 130), rgba(150, 90, 40), rgba(50, 32, 16), rgba(255, 245, 210)},
        {rgba(160, 170, 255), rgba(40, 40, 90), rgba(20, 20, 40), rgba(235, 235, 255)},
    };
    const Palette& p = palettes[seed % 6];
    for (int dy = 0; dy < r.h; ++dy) {
        const int inset = round_rect_inset_at(radius, r.h, dy);
        const std::uint8_t t = static_cast<std::uint8_t>(dy * 255 / std::max(1, r.h - 1));
        const glass::Rect row{r.x + inset, r.y + dy, r.w - inset * 2, 1};
        if (row.w <= 0) continue;
        cv.fill_rect(row, render::mix(p.sky_top, p.sky_bottom, t));
    }
    const int sun_r = std::max(6, r.w / 9);
    const int sun_x = r.x + r.w * 2 / 3;
    const int sun_y = r.y + r.h / 4;
    cv.fill_circle(sun_x, sun_y, sun_r, p.sun);
    struct Band {
        float from;
        render::Color color;
        std::uint8_t base_alpha;
    };
    const Band bands[2] = {{0.62f, p.hill, 140}, {0.82f, p.hill, 200}};
    for (const Band& band : bands) {
        const int start = static_cast<int>(static_cast<float>(r.h) * band.from);
        for (int dy = start; dy < r.h; ++dy) {
            const int inset = round_rect_inset_at(radius, r.h, dy);
            const int span_w = r.w - inset * 2;
            if (span_w <= 0) continue;
            cv.fill_rect(glass::Rect{r.x + inset, r.y + dy, span_w, 1},
                         alpha(band.color, band.base_alpha));
        }
    }
}

// ============================================================ Dispatch

int max_scroll_for_screen(ScreenId id, const Snapshot& st) {
    if (id == ScreenId::Settings) return kSettingsCount - kSettingsVisible;
    if (id == ScreenId::Messages && st.msg_open_index < 0 && st.msg_count > 3) {
        return static_cast<int>(st.msg_count) - 3;
    }
    if (id == ScreenId::Music && st.music_library_open && st.phone_track_count > 4) {
        return static_cast<int>(st.phone_track_count) - 4;
    }
    return 0;
}

void draw_stopwatch_page(const Ui& ui) { draw_stopwatch_page_impl(ui); }

void draw_screen(ScreenId id, const Ui& ui) {
    switch (id) {
        case ScreenId::Home:      draw_home(ui, 0); break;
        case ScreenId::Launcher:  draw_launcher(ui); break;
        case ScreenId::Weather:   draw_weather(ui); break;
        case ScreenId::Messages:  draw_messages(ui); break;
        case ScreenId::Clock:     draw_clock(ui); break;
        case ScreenId::Timer:     ::m5sw::ui::draw_stopwatch_page(ui); break;
        case ScreenId::Wifi:      draw_wifi(ui); break;
        case ScreenId::Bluetooth: draw_bluetooth(ui); break;
        case ScreenId::Gallery:   draw_gallery(ui); break;
        case ScreenId::Music:     draw_music(ui); break;
        case ScreenId::Browser:   draw_browser(ui); break;
        case ScreenId::Settings:  draw_settings(ui); break;
        case ScreenId::Pairing:   draw_pairing(ui); break;
        case ScreenId::Count:     break;
    }
}

Action screen_tap(ScreenId id, int x, int y, const Snapshot& s) {
    Action a;
    switch (id) {
        case ScreenId::Home: {
            if (hit(glass::Rect{240, 298, 148, 52}, x, y)) {
                a.act = Act::OpenApp;
                a.index = static_cast<std::int16_t>(ScreenId::Weather);
            } else if (hit(glass::Rect{78, 298, 148, 52}, x, y)) {
                a.act = Act::OpenApp;
                a.index = static_cast<std::int16_t>(ScreenId::Clock);
            } else if (s.msg_unread > 0 && hit(glass::Rect{168, 368, 130, 34}, x, y)) {
                a.act = Act::OpenApp;
                a.index = static_cast<std::int16_t>(ScreenId::Messages);
            }
            break;
        }
        case ScreenId::Launcher: {
            bool hit_tile = false;
            for (int i = 0; i < kAppCount; ++i) {
                if (hit(app_tile(i), x, y)) {
                    a.act = Act::OpenApp;
                    a.index = static_cast<std::int16_t>(kApps[i].screen);
                    hit_tile = true;
                    break;
                }
            }
            if (!hit_tile) a.act = Act::Home;
            break;
        }
        case ScreenId::Weather: {
            if (!s.weather_valid) {
                if (hit(glass::Rect{143, 326, 180, 48}, x, y)) {
                    a.act = Act::OpenPairing;
                }
            } else if (hit(glass::Rect{163, 358, 140, 56}, x, y)) {
                a.act = Act::WeatherRefresh;
            }
            break;
        }
        case ScreenId::Messages: {
            if (s.msg_open_index >= 0 && s.msg_open_index < s.msg_count) {
                const i18n::Key qk[4] = {i18n::Key::MsgQuickOk, i18n::Key::MsgQuickGotIt,
                                         i18n::Key::MsgQuickLater, i18n::Key::MsgQuickBusy};
                for (int i = 0; i < 4; ++i) {
                    if (hit(msg_quick_btn(i), x, y)) {
                        a.act = Act::MsgReply;
                        a.index = static_cast<std::int16_t>(s.msg_open_index);
                        const std::string_view txt = i18n::tr(s.lang, qk[i]);
                        const std::size_t n = std::min(txt.size(), sizeof(a.text) - 1);
                        std::memcpy(a.text, txt.data(), n);
                        a.text[n] = '\0';
                        return a;
                    }
                }
                if (hit(glass::Rect{108, 366, 114, 42}, x, y)) {
                    a.act = Act::MsgClose;
                } else if (hit(glass::Rect{236, 366, 122, 42}, x, y)) {
                    a.act = Act::MsgCompose;
                    a.index = static_cast<std::int16_t>(s.msg_open_index);
                }
                break;
            }
            if (s.msg_count == 0) {
                if (hit(glass::Rect{143, 326, 180, 48}, x, y)) {
                    if (s.phone_paired) {
                        a.act = Act::MsgCompose;
                        a.index = -1;
                    } else {
                        a.act = Act::OpenPairing;
                    }
                }
                break;
            }
            if (hit(glass::Rect{158, 362, 150, 44}, x, y)) {
                a.act = Act::MsgCompose;
                a.index = -1;
                break;
            }
            const int max_off = std::max(0, static_cast<int>(s.msg_count) - 3);
            const int off = std::max(0, std::min(max_off, static_cast<int>(s.scroll)));
            const int shown = std::min(3, static_cast<int>(s.msg_count) - off);
            for (int i = 0; i < shown; ++i) {
                if (hit(msg_row(i), x, y)) {
                    a.act = Act::MsgOpen;
                    a.index = static_cast<std::int16_t>(off + i);
                    break;
                }
            }
            break;
        }
        case ScreenId::Clock:
            break;
        case ScreenId::Timer: {
            if (hit(glass::Rect{82, 316, 90, 48}, x, y)) a.act = Act::StopwatchReset;
            else if (hit(glass::Rect{184, 308, 98, 62}, x, y)) a.act = Act::StopwatchToggle;
            else if (hit(glass::Rect{294, 316, 90, 48}, x, y)) a.act = Act::StopwatchLap;
            break;
        }
        case ScreenId::Wifi: {
            if (hit(glass::Rect{158, 364, 150, 42}, x, y)) {
                a.act = Act::WifiScan;
            } else {
                for (int i = 0; i < std::min<int>(s.ap_count, 4); ++i) {
                    if (hit(ap_row(i), x, y)) {
                        a.act = (s.aps[i].secure && !s.aps[i].saved) ? Act::WifiPassword
                                                                    : Act::WifiConnect;
                        a.index = static_cast<std::int16_t>(i);
                        break;
                    }
                }
            }
            break;
        }
        case ScreenId::Bluetooth: {
            const glass::Rect sw = bt_toggle_card();
            if (hit(sw, x, y)) {
                a.act = Act::BtToggle;
            } else if (hit(bt_scan_button(), x, y)) {
                a.act = Act::BtScan;
            } else {
                for (int i = 0; i < std::min<int>(s.bt_count, 3); ++i) {
                    if (hit(bt_row(i), x, y)) {
                        a.act = Act::BtPair;
                        a.index = static_cast<std::int16_t>(i);
                        break;
                    }
                }
            }
            break;
        }
        case ScreenId::Gallery: {
            const bool use_phone =
                s.gallery_phone_mode || (s.photo_count == 0 && s.phone_photo_count > 0);
            if (use_phone) {
                if (s.phone_photo_count == 0) {
                    if (hit(glass::Rect{158, 344, 150, 44}, x, y)) a.act = Act::GalleryToggleSource;
                } else if (hit(glass::Rect{112, 360, 118, 44}, x, y)) {
                    a.act = Act::GallerySavePhoto;
                } else if (hit(glass::Rect{238, 360, 118, 44}, x, y)) {
                    a.act = Act::GalleryToggleSource;
                }
                break;
            }
            if (s.photo_count == 0) {
                if ((s.phone_paired || s.phone_photo_count > 0) &&
                    hit(glass::Rect{143, 336, 180, 44}, x, y)) {
                    a.act = Act::GalleryToggleSource;
                }
                break;
            }
            if ((s.phone_paired || s.phone_photo_count > 0) &&
                hit(glass::Rect{133, 358, 200, 46}, x, y)) {
                a.act = Act::GalleryToggleSource;
            } else if (s.photo_fullscreen) {
                a.act = Act::PhotoClose;
            }
            break;
        }
        case ScreenId::Music: {
            if (s.music_library_open) {
                if (hit(glass::Rect{112, 362, 114, 42}, x, y)) {
                    a.act = Act::MusicCloseLibrary;
                    break;
                }
                if (hit(glass::Rect{236, 362, 120, 42}, x, y)) {
                    a.act = Act::MusicToggleOutput;
                    break;
                }
                const int max_off = std::max(0, static_cast<int>(s.phone_track_count) - 4);
                const int off = std::max(0, std::min(max_off, static_cast<int>(s.scroll)));
                const int shown = std::min(4, static_cast<int>(s.phone_track_count) - off);
                for (int vi = 0; vi < shown; ++vi) {
                    if (hit(music_track_row(vi), x, y)) {
                        a.act = Act::MusicPlayTrack;
                        a.index = static_cast<std::int16_t>(off + vi);
                        break;
                    }
                }
                break;
            }
            if (hit(music_controls(0), x, y)) a.act = Act::MusicPrev;
            else if (hit(music_controls(1), x, y)) a.act = Act::MusicToggle;
            else if (hit(music_controls(2), x, y)) a.act = Act::MusicNext;
            else if (hit(glass::Rect{112, 384, 114, 38}, x, y)) a.act = Act::MusicOpenLibrary;
            else if (hit(glass::Rect{240, 384, 114, 38}, x, y)) a.act = Act::MusicToggleOutput;
            break;
        }
        case ScreenId::Browser: {
            if (hit(glass::Rect{118, 362, 108, 44}, x, y)) a.act = Act::BrowserReload;
            else if (hit(glass::Rect{240, 362, 108, 44}, x, y)) a.act = Act::BrowserHome;
            else if (hit(glass::Rect{68, 108, 330, 42}, x, y)) a.act = Act::BrowserSubmit;
            break;
        }
        case ScreenId::Settings: {
            const int max_off = kSettingsCount - kSettingsVisible;
            const int off = std::max(0, std::min(max_off, static_cast<int>(s.scroll)));
            for (int vi = 0; vi < kSettingsVisible; ++vi) {
                const glass::Rect r = settings_vis_row(vi);
                if (!hit(r, x, y)) continue;
                const int idx = off + vi;
                if (idx == 0) {
                    a.act = Act::OpenPairing;
                } else if (idx == 1) {
                    a.act = Act::OpenApp;
                    a.index = static_cast<std::int16_t>(ScreenId::Wifi);
                } else if (idx == 2) {
                    a.act = Act::OpenApp;
                    a.index = static_cast<std::int16_t>(ScreenId::Bluetooth);
                } else if (idx == 3) {
                    a.act = Act::SetLanguage;
                    a.index = static_cast<std::int16_t>(i18n::next(s.lang));
                } else if (idx == 4) {
                    const glass::Rect tr = settings_slider_track(r);
                    const float t = static_cast<float>(x - tr.x) / static_cast<float>(tr.w);
                    a.act = Act::SetBrightness;
                    a.value = std::min(1.0f, std::max(0.1f, t));
                } else if (idx == 5) {
                    const glass::Rect tr = settings_slider_track(r);
                    const float t = static_cast<float>(x - tr.x) / static_cast<float>(tr.w);
                    a.act = Act::SetVolume;
                    a.value = std::min(1.0f, std::max(0.0f, t));
                } else if (idx == 6) {
                    a.act = Act::FindPhone;
                } else if (idx == 7) {
                    a.act = Act::ResetDefaults;
                }
                break;
            }
            break;
        }
        case ScreenId::Pairing: {
            if (!s.wifi_connected) {
                if (hit(glass::Rect{138, 320, 190, 48}, x, y)) {
                    a.act = Act::OpenApp;
                    a.index = static_cast<std::int16_t>(ScreenId::Wifi);
                }
            } else if (s.phone_paired && s.scroll == 0) {
                if (hit(glass::Rect{82, 266, 144, 48}, x, y)) a.act = Act::FindPhone;
                else if (hit(glass::Rect{240, 266, 144, 48}, x, y)) a.act = Act::PairRefresh;
                else if (hit(glass::Rect{148, 336, 170, 44}, x, y)) a.act = Act::PairUnpair;
            } else {
                if (hit(glass::Rect{104, 348, 128, 42}, x, y)) a.act = Act::PairRefresh;
                else if (hit(glass::Rect{242, 348, 120, 42}, x, y)) a.act = Act::Back;
            }
            break;
        }
        case ScreenId::Count:
            break;
    }
    return a;
}

Action screen_drag(ScreenId id, int x, int y, const Snapshot& s) {
    Action a;
    if (id != ScreenId::Settings) return a;
    const int max_off = kSettingsCount - kSettingsVisible;
    const int off = std::max(0, std::min(max_off, static_cast<int>(s.scroll)));
    for (int vi = 0; vi < kSettingsVisible; ++vi) {
        const int idx = off + vi;
        if (idx != 4 && idx != 5) continue;
        const glass::Rect row = settings_vis_row(vi);
        if (y < row.y - 10 || y > row.y + row.h + 10) continue;
        const glass::Rect tr = settings_slider_track(row);
        const float t = static_cast<float>(x - tr.x) / static_cast<float>(tr.w);
        a.act = (idx == 4) ? Act::SetBrightness : Act::SetVolume;
        a.value = std::min(1.0f, std::max(idx == 4 ? 0.1f : 0.0f, t));
        return a;
    }
    return a;
}

}  // namespace m5sw::ui
