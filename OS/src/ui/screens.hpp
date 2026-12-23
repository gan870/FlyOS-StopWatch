// screens.hpp - Screen draw & hit-test entrypoints (Google Material 3 / Wear OS 5)
#pragma once

#include "core/canvas.hpp"
#include "ui/state.hpp"
#include "ui/widgets.hpp"

namespace m5sw::ui {

struct HomeApp {
    ScreenId screen;
    i18n::Key name;
    IconId icon;
    render::Color accent;
    const char* image;
};

inline constexpr HomeApp kHomeApps[] = {
    {ScreenId::Weather,  i18n::Key::AppWeather,     IconId::Weather,  render::rgba(127, 207, 255), "weather"},
    {ScreenId::Messages, i18n::Key::AppMessages,    IconId::Messages, render::rgba(125, 219, 152), "messages"},
    {ScreenId::Clock,    i18n::Key::AppClock,       IconId::Clock,    render::rgba(255, 182, 132), "clock"},
    {ScreenId::Timer,    i18n::Key::ClockModeTimer, IconId::Timer,    render::rgba(255, 182, 132), "timer"},
    {ScreenId::Music,    i18n::Key::AppMusic,       IconId::Music,    render::rgba(242, 184, 230), "music"},
    {ScreenId::Gallery,  i18n::Key::AppGallery,     IconId::Gallery,  render::rgba(255, 180, 171), "gallery"},
    {ScreenId::Browser,  i18n::Key::AppBrowser,     IconId::Browser,  render::rgba(123, 214, 238), "browser"},
    {ScreenId::Settings, i18n::Key::AppSettings,    IconId::Settings, render::rgba(168, 199, 250), "settings"},
    {ScreenId::Wifi,     i18n::Key::AppWifi,        IconId::Wifi,     render::rgba(138, 180, 248), "wifi"},
    {ScreenId::Bluetooth,i18n::Key::AppBluetooth,   IconId::Bluetooth,render::rgba(124, 222, 219), "bluetooth"},
    {ScreenId::Pairing,  i18n::Key::AppPair,        IconId::QrCode,   render::rgba(168, 199, 250), "pair"},
};
inline constexpr int kHomeAppCount = static_cast<int>(sizeof(kHomeApps) / sizeof(kHomeApps[0]));

void draw_home(const Ui& ui, int page);
void draw_app_cover(const Ui& ui, ScreenId id);
glass::Rect app_cover_icon_rect();
const char* app_image_name(ScreenId id);

render::Color app_accent(ScreenId id);
i18n::Key app_name_key(ScreenId id);

// Ring carousel: Home -> Weather -> Messages -> Clock -> Timer -> Music -> Gallery -> Browser -> Settings
ScreenId ring_page(int index);
int ring_count();
int ring_index(ScreenId id);

void draw_stopwatch_page(const Ui& ui);
void draw_screen(ScreenId id, const Ui& ui);
Action screen_tap(ScreenId id, int x, int y, const Snapshot& st);
Action screen_drag(ScreenId id, int x, int y, const Snapshot& st);
int max_scroll_for_screen(ScreenId id, const Snapshot& st);

void draw_photo(render::Canvas& cv, const glass::Rect& r, int radius, std::uint8_t seed);

glass::Rect app_tile_rect(int index);
int app_count();

}  // namespace m5sw::ui
