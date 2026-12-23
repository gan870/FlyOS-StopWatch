// widgets.hpp - Google Material 3 / Wear OS 5 widgets & crisp vector icons
#pragma once

#include <cstdint>
#include <string_view>

#include "core/canvas.hpp"
#include "core/font.hpp"
#include "ui/state.hpp"
#include "ui/theme.hpp"

namespace m5sw::ui {

struct Ui {
    render::Canvas& cv;
    const render::Backdrop& bg;
    const Snapshot& st;

    i18n::Lang lang() const { return st.lang; }
    std::string_view t(i18n::Key k) const { return i18n::tr(st.lang, k); }
};

enum class IconId : std::uint8_t {
    Clock,
    Timer,
    Wifi,
    Bluetooth,
    Gallery,
    Music,
    Browser,
    Settings,
    Weather,
    Messages,
    QrCode,
    Phone,
    Send,
    Bell,
    Refresh,
    Back,
    Chevron,
    Battery,
    Play,
    Pause,
    Next,
    Prev,
    Check,
    Sun,
    Plus,
    Lock,
    Dot,
    Trash,
    Unlink,
};

// Material 3 tonal surface card (clean flat fill, optional subtle tint).
void glass_panel(const Ui& ui, const glass::Rect& r, int radius,
                 render::Color tint = theme::kGlassTint);
void glass_shadow(const Ui& ui, const glass::Rect& r, int radius);

// Filled tonal card with solid color.
void tonal_card(const Ui& ui, const glass::Rect& r, int radius, render::Color fill);
void accent_panel(const Ui& ui, const glass::Rect& r, int radius, render::Color accent);

// Crisp Material Symbols style vector icons.
void draw_icon(const Ui& ui, int cx, int cy, int size, IconId id, render::Color col);
void draw_icon_tile(const Ui& ui, const glass::Rect& r, IconId id, render::Color accent);

// Rich vector weather condition icon (0=sun, 1=partly, 2=cloud, 3=rain, 4=storm, 5=snow, 6=fog, 7=night)
void draw_weather_icon(const Ui& ui, int cx, int cy, int size, std::uint8_t code);

void draw_battery(const Ui& ui, int x, int y, int h, std::uint8_t pct, bool charging);
void draw_signal_bars(const Ui& ui, int x, int y, int h, std::int16_t rssi);

void status_pill(const Ui& ui, const glass::Rect& r);

// Centered Material 3 header with optional tinted icon/subtitle (no floating < arrow).
void page_header(const Ui& ui, const glass::Rect& back_rect, i18n::Key title,
                 std::string_view subtitle, render::Color accent = theme::kTextPrimary);

// Material 3 Expressive switch (pill track + prominent circular thumb with inner dot).
void toggle_switch(const Ui& ui, const glass::Rect& r, bool on,
                   render::Color on_color = theme::kAccent);

// Material 3 rounded pill slider.
void slider_bar(const Ui& ui, const glass::Rect& r, float t, render::Color accent);

// Thick rounded progress ring (for watch face battery / stopwatch).
void progress_ring(const Ui& ui, int cx, int cy, int radius, int thickness, float t,
                   render::Color accent);

// Subtle Wear OS curved scrollbar along the right arc of the round screen.
void scroll_indicator(const Ui& ui, float offset_frac, float visible_frac);

// Crisp white rounded card holding a real integer-scaled QR code matrix.
// Returns false if encoding failed.
bool draw_qr_card(const Ui& ui, int cx, int cy, int max_card_size, const char* payload);

void draw_wallpaper(render::Canvas& cv, std::uint8_t index);

int round_rect_inset_at(int radius, int rect_height, int dy);
void mask_round(render::Canvas& cv, render::Color outside);

}  // namespace m5sw::ui
