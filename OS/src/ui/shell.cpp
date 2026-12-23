#include "ui/shell.hpp"

#include <algorithm>
#include <cstdio>

#include "core/font.hpp"
#include "core/glass.hpp"
#include "ui/screens.hpp"
#include "ui/theme.hpp"

namespace m5sw::ui {
namespace {

constexpr int kScreen = glass::kScreenSize;
glass::Rect cc_row(int i) { return glass::Rect{68, 96 + i * 58, 330, 50}; }

}  // namespace

void Shell::scroll_vertical(int delta_rows, const Snapshot& st) {
    if (kb_open_ || !in_app_) return;
    view_buf_ = st;
    view_buf_.msg_open_index = static_cast<std::int8_t>(msg_open_index_);
    view_buf_.music_library_open = music_library_open_;
    const int max_s = max_scroll_for_screen(current_, view_buf_);
    if (max_s <= 0) return;
    scroll_ = std::max(0, std::min(max_s, scroll_ + delta_rows));
}

void Shell::swipe(int dir) {
    if (kb_open_) return;
    if (in_app_) {
        if (current_ == ScreenId::Gallery) {
            host_.perform(Action{dir > 0 ? Act::PhotoNext : Act::PhotoPrev, -1, 0.0f});
        }
        return;
    }
    const int n = ring_count();
    page_ = ((page_ + (dir > 0 ? 1 : -1)) % n + n) % n;
    current_ = ring_page(page_);
    in_app_ = false;
    depth_ = 0;
    scroll_ = 0;
}

void Shell::draw_toast(const Ui& ui) {
    if (!ui.st.toast_active) return;
    const glass::Rect r{78, 28, 310, 56};
    tonal_card(ui, r, 28, theme::kCardHigh);
    ui.cv.stroke_round_rect(r, 28, 2, theme::kGood);
    ui.cv.fill_circle(r.x + 28, r.y + 28, 16, theme::kGoodContainer);
    draw_icon(ui, r.x + 28, r.y + 28, 16, IconId::Messages, theme::kGood);
    char t1[32], t2[48];
    font::fit_text(t1, sizeof t1, ui.st.toast_title, font::Size::Caption, r.w - 64);
    font::fit_text(t2, sizeof t2, ui.st.toast_body, font::Size::Caption, r.w - 64);
    font::draw_text_in(ui.cv, glass::Rect{r.x + 52, r.y + 6, r.w - 66, 22}, t1,
                       font::Size::Caption, theme::kGood, font::HAlign::Left,
                       font::VAlign::Middle);
    font::draw_text_in(ui.cv, glass::Rect{r.x + 52, r.y + 28, r.w - 66, 22}, t2,
                       font::Size::Caption, theme::kTextPrimary, font::HAlign::Left,
                       font::VAlign::Middle);
}

void Shell::draw(render::Canvas& cv, const render::Backdrop& bg, const Snapshot& st) {
    if (!kb_open_ || kb_full_) {
        draw_wallpaper(cv, st.wallpaper);
    }
    // Inject shell-owned view state into member buffer (zero large stack copies!).
    view_buf_ = st;
    if (current_ == ScreenId::Pairing && pair_force_qr_) {
        view_buf_.scroll = 1;
    } else {
        view_buf_.scroll = static_cast<std::int16_t>(scroll_);
    }
    view_buf_.msg_open_index = static_cast<std::int8_t>(msg_open_index_);
    view_buf_.music_library_open = music_library_open_;

    const Ui ui{cv, bg, view_buf_};
    if (kb_open_) {
        if (kb_full_) {
            draw_keyboard(cv, bg, view_buf_);
            kb_full_ = false;
        } else {
            draw_keyboard_delta(cv, bg, view_buf_, kb_prev_flash_);
        }
    } else if (pull_open_) {
        draw_control_center(cv, bg, view_buf_);
    } else if (in_app_) {
        draw_screen(current_, ui);
    } else if (page_ == 0) {
        draw_home(ui, page_);
    } else {
        draw_app_cover(ui, ring_page(page_));
    }

    if (!kb_open_ && view_buf_.toast_active) {
        draw_toast(ui);
    }
    mask_round(cv, render::rgba(0, 0, 0));
}

// ---------------------------------------------------------------- Material 3 Keyboard

namespace {

constexpr int kKeyW = 40;
constexpr int kKeyH = 38;
constexpr int kKeyGap = 4;
constexpr int kCols = 10;
constexpr int kRowCols[5] = {10, 10, 9, 9, 6};

glass::Rect key_rect(int row, int col, int span = 1) {
    const int cols = kRowCols[row];
    const int total = cols * (kKeyW + kKeyGap) - kKeyGap;
    const int x0 = (glass::kScreenSize - total) / 2;
    const int y = 202 + row * (kKeyH + kKeyGap);
    return glass::Rect{x0 + col * (kKeyW + kKeyGap), y,
                       span * (kKeyW + kKeyGap) - kKeyGap, kKeyH};
}

char key_char(int row, int col, bool shift, bool sym) {
    static const char* kDigits = "1234567890";
    static const char* kQwerty = "qwertyuiop";
    static const char* kAsdf   = "asdfghjkl";
    static const char* kZxcv   = "zxcvbnm";
    static const char* kSym1   = "!@#$%&*()-";
    static const char* kSym2   = "._:/?+=;'";
    static const char* kSym3   = ",\"<>[]{";

    char c = 0;
    if (sym) {
        if (row == 0) c = kDigits[col];
        else if (row == 1) c = kSym1[col];
        else if (row == 2 && col < 9) c = kSym2[col];
        else if (row == 3 && col >= 1 && col <= 7) c = kSym3[col - 1];
        return c;
    }
    if (row == 0) c = kDigits[col];
    else if (row == 1) c = kQwerty[col];
    else if (row == 2 && col < 9) c = kAsdf[col];
    else if (row == 3 && col >= 1 && col <= 7) c = kZxcv[col - 1];
    if (c >= 'a' && c <= 'z' && shift) c = static_cast<char>(c - 'a' + 'A');
    return c;
}

// -1 Shift/Sym  -2 Backspace  -3 Space  -4 OK  -5 Sym toggle
int key_special(int row, int col) {
    if (row == 3 && col == 0) return -1;
    if (row == 3 && col == 8) return -2;
    if (row == 4 && col == 0) return -5;  // Sym
    if (row == 4 && col == 1) return -3;  // Space (span 3)
    if (row == 4 && col == 4) return -4;  // OK (span 2)
    return 0;
}

int key_span(int special) {
    if (special == -3) return 3;
    if (special == -4) return 2;
    return 1;
}

}  // namespace

void Shell::paint_key(render::Canvas& cv, const render::Backdrop& bg, const Snapshot& st, int row,
                      int col) {
    const Ui ui{cv, bg, st};
    const int sp = key_special(row, col);
    if (row == 4 && (col == 2 || col == 3 || col == 5)) return;
    const char ch = key_char(row, col, kb_shift_, kb_sym_);
    if (sp == 0 && ch == 0) return;

    const int span = key_span(sp);
    const glass::Rect r = key_rect(row, col, span);
    const bool flashing = (kb_flash_ == row * kCols + col);

    render::Color fill = theme::kCard;
    render::Color fg = theme::kTextPrimary;
    if (flashing) {
        fill = theme::kAccent;
        fg = theme::kOnAccent;
    } else if (sp == -4) {
        fill = theme::kAccent;
        fg = theme::kOnAccent;
    } else if ((sp == -1 && kb_shift_) || (sp == -5 && kb_sym_)) {
        fill = theme::kAccentContainer;
        fg = theme::kAccent;
    } else if (sp != 0) {
        fill = theme::kCardHigh;
    } else if (ch >= '0' && ch <= '9') {
        fg = theme::kAccent;
    }

    tonal_card(ui, r, 12, fill);

    if (sp == -3) {
        font::draw_text_in(cv, r, "space", font::Size::Caption, theme::kTextSecondary,
                           font::HAlign::Center, font::VAlign::Middle);
    } else if (sp == -5) {
        font::draw_text_in(cv, r, kb_sym_ ? "abc" : "#+=", font::Size::Caption, fg,
                           font::HAlign::Center, font::VAlign::Middle);
    } else if (sp != 0) {
        const char* lbl = sp == -1 ? "Aa" : (sp == -2 ? "<" : "OK");
        font::draw_text_in(cv, r, lbl, font::Size::Caption, fg,
                           font::HAlign::Center, font::VAlign::Middle);
    } else {
        const char txt[2] = {ch, 0};
        font::draw_text_in(cv, r, txt, font::Size::Body, fg,
                           font::HAlign::Center, font::VAlign::Middle);
    }
}

void Shell::paint_field(render::Canvas& cv, const render::Backdrop& bg, const Snapshot& st) {
    const Ui ui{cv, bg, st};
    const glass::Rect field{54, 134, glass::kScreenSize - 108, 54};
    tonal_card(ui, field, 27, theme::kCard);
    cv.stroke_round_rect(field, 27, 2, theme::kAccent);
    const int tw = font::text_width(kb_text_, font::Size::Body);
    font::draw_text_in(cv, glass::Rect{field.x + 18, field.y, field.w - 36, field.h}, kb_text_,
                       font::Size::Body, theme::kTextPrimary, font::HAlign::Left,
                       font::VAlign::Middle);
    int cx = field.x + 18 + tw + 2;
    if (cx > field.x + field.w - 20) cx = field.x + field.w - 20;
    cv.fill_round_rect(glass::Rect{cx, field.y + 15, 3, 24}, 1, theme::kAccent);
}

void Shell::draw_keyboard(render::Canvas& cv, const render::Backdrop& bg, const Snapshot& st) {
    const Ui ui{cv, bg, st};
    const char* title = kb_target_ == kTextTargetBrowserUrl ? "URL"
                        : (kb_target_ == kTextTargetMessage ? ui.t(i18n::Key::MsgReply).data()
                                                            : ui.t(i18n::Key::NetPassword).data());
    font::draw_text_in(cv, glass::Rect{80, 92, 306, 30}, title, font::Size::Caption,
                       theme::kAccent, font::HAlign::Center, font::VAlign::Middle);
    paint_field(cv, bg, st);
    for (int row = 0; row < 5; ++row) {
        for (int col = 0; col < kRowCols[row]; ++col) paint_key(cv, bg, st, row, col);
    }
}

void Shell::draw_keyboard_delta(render::Canvas& cv, const render::Backdrop& bg,
                                const Snapshot& st, int prev_flash) {
    paint_field(cv, bg, st);
    if (prev_flash >= 0) paint_key(cv, bg, st, prev_flash / kCols, prev_flash % kCols);
    if (kb_flash_ >= 0) paint_key(cv, bg, st, kb_flash_ / kCols, kb_flash_ % kCols);
}

void Shell::keyboard_confirm() {
    if (!kb_open_) return;
    Action a;
    a.act = Act::SetText;
    a.index = static_cast<std::int16_t>(kb_target_);
    if (kb_target_ == kTextTargetMessage) {
        a.act = Act::MsgReply;
        a.index = static_cast<std::int16_t>(msg_reply_target_);
    }
    std::size_t i = 0;
    for (; i + 1 < sizeof a.text && kb_text_[i] != '\0'; ++i) a.text[i] = kb_text_[i];
    a.text[i] = '\0';
    kb_open_ = false;
    host_.perform(a);
}

bool Shell::keyboard_tap(int x, int y) {
    if (!kb_open_) return false;
    for (int row = 0; row < 5; ++row) {
        for (int col = 0; col < kRowCols[row]; ++col) {
            if (row == 4 && (col == 2 || col == 3 || col == 5)) continue;
            const int sp = key_special(row, col);
            const char ch = key_char(row, col, kb_shift_, kb_sym_);
            if (sp == 0 && ch == 0) continue;
            const int span = key_span(sp);
            if (!glass::contains(key_rect(row, col, span), x, y)) continue;
            kb_prev_flash_ = kb_flash_;
            kb_flash_ = row * kCols + col;

            if (sp == -1) {
                kb_shift_ = !kb_shift_;
                kb_full_ = true;
            } else if (sp == -5) {
                kb_sym_ = !kb_sym_;
                kb_full_ = true;
            } else if (sp == -2) {
                if (kb_len_ > 0) kb_text_[--kb_len_] = '\0';
            } else if (sp == -3) {
                if (kb_len_ + 1 < sizeof kb_text_) {
                    kb_text_[kb_len_++] = ' ';
                    kb_text_[kb_len_] = '\0';
                }
            } else if (sp == -4) {
                keyboard_confirm();
            } else if (kb_len_ + 1 < sizeof kb_text_) {
                kb_text_[kb_len_++] = ch;
                kb_text_[kb_len_] = '\0';
            }
            return true;
        }
    }
    return true;
}

// ---------------------------------------------------------------- Control Center

void Shell::draw_control_center(render::Canvas& cv, const render::Backdrop& bg,
                                const Snapshot& st) {
    const Ui ui{cv, bg, st};
    font::draw_text_in(cv, glass::Rect{0, 34, kScreen, 34}, ui.t(i18n::Key::CtrlCenter),
                       font::Size::Title, theme::kTextPrimary, font::HAlign::Center,
                       font::VAlign::Middle);
    char net[64];
    if (st.wifi_connected) std::snprintf(net, sizeof net, "%s  %s", st.wifi_ssid, st.wifi_ip);
    else std::snprintf(net, sizeof net, "%s", ui.t(i18n::Key::StatusWifiOff).data());
    font::draw_text_in(cv, glass::Rect{0, 68, kScreen, 22}, net, font::Size::Caption,
                       theme::kTextSecondary, font::HAlign::Center, font::VAlign::Middle);

    {
        const glass::Rect r = cc_row(0);
        tonal_card(ui, r, r.h / 2, st.wifi_on ? theme::kAccentContainer : theme::kCard);
        draw_icon(ui, r.x + 28, r.y + r.h / 2, 20, IconId::Wifi,
                  st.wifi_on ? theme::kAccent : theme::kTextMuted);
        font::draw_text_in(cv, glass::Rect{r.x + 56, r.y, 170, r.h}, ui.t(i18n::Key::AppWifi),
                           font::Size::Body, theme::kTextPrimary, font::HAlign::Left,
                           font::VAlign::Middle);
        toggle_switch(ui, glass::Rect{r.x + r.w - 70, r.y + 9, 54, 32}, st.wifi_on);
    }
    {
        const glass::Rect r = cc_row(1);
        tonal_card(ui, r, r.h / 2, st.bt_on ? render::mix(theme::kCard, theme::kTeal, 45) : theme::kCard);
        draw_icon(ui, r.x + 28, r.y + r.h / 2, 20, IconId::Bluetooth,
                  st.bt_on ? theme::kTeal : theme::kTextMuted);
        font::draw_text_in(cv, glass::Rect{r.x + 56, r.y, 170, r.h},
                           ui.t(i18n::Key::AppBluetooth), font::Size::Body, theme::kTextPrimary,
                           font::HAlign::Left, font::VAlign::Middle);
        toggle_switch(ui, glass::Rect{r.x + r.w - 70, r.y + 9, 54, 32}, st.bt_on, theme::kTeal);
    }
    {
        const glass::Rect r = cc_row(2);
        tonal_card(ui, r, r.h / 2, theme::kCard);
        draw_icon(ui, r.x + 28, r.y + r.h / 2, 18, IconId::Settings, theme::kAccent);
        font::draw_text_in(cv, glass::Rect{r.x + 56, r.y, 140, r.h},
                           ui.t(i18n::Key::SettingsLanguage), font::Size::Body, theme::kTextPrimary,
                           font::HAlign::Left, font::VAlign::Middle);
        i18n::Key lk = i18n::Key::LangZhHans;
        if (st.lang == i18n::Lang::ZhHant) lk = i18n::Key::LangZhHant;
        else if (st.lang == i18n::Lang::En) lk = i18n::Key::LangEn;
        font::draw_text_in(cv, glass::Rect{r.x + r.w - 150, r.y, 130, r.h}, ui.t(lk),
                           font::Size::Caption, theme::kAccent, font::HAlign::Right,
                           font::VAlign::Middle);
    }
    {
        const glass::Rect r = cc_row(3);
        tonal_card(ui, r, r.h / 2, theme::kCard);
        draw_icon(ui, r.x + 28, r.y + r.h / 2, 18, IconId::Sun, theme::kWarm);
        font::draw_text_in(cv, glass::Rect{r.x + 56, r.y, 82, r.h},
                           ui.t(i18n::Key::SettingsBrightness), font::Size::Caption,
                           theme::kTextPrimary, font::HAlign::Left, font::VAlign::Middle);
        slider_bar(ui, glass::Rect{r.x + 144, r.y + r.h / 2 - 4, 162, 8},
                   static_cast<float>(st.brightness) / 100.0f, theme::kWarm);
    }
    {
        const glass::Rect r = cc_row(4);
        tonal_card(ui, r, r.h / 2, theme::kAccentContainer);
        font::draw_text_in(cv, r, ui.t(i18n::Key::CtrlSyncTime), font::Size::Body,
                           theme::kAccent, font::HAlign::Center, font::VAlign::Middle);
    }
    font::draw_text_in(cv, glass::Rect{0, 396, kScreen, 22}, ui.t(i18n::Key::CtrlPullHint),
                       font::Size::Caption, theme::kTextMuted, font::HAlign::Center,
                       font::VAlign::Middle);
}

bool Shell::control_center_tap(int x, int y, const Snapshot& st) {
    if (!pull_open_) return false;
    auto hit = [x, y](const glass::Rect& r) { return glass::contains(r, x, y); };
    if (hit(cc_row(0))) { host_.perform(Action{Act::WifiToggle, -1, 0.0f}); return true; }
    if (hit(cc_row(1))) { host_.perform(Action{Act::BtToggle, -1, 0.0f}); return true; }
    if (hit(cc_row(2))) {
        host_.perform(Action{Act::SetLanguage, static_cast<std::int16_t>(i18n::next(st.lang)), 0.0f});
        return true;
    }
    if (hit(cc_row(3))) {
        const glass::Rect r = cc_row(3);
        const bool plus = x > r.x + r.w / 2;
        float v = static_cast<float>(st.brightness) / 100.0f + (plus ? 0.1f : -0.1f);
        v = std::max(0.1f, std::min(1.0f, v));
        host_.perform(Action{Act::SetBrightness, -1, v});
        return true;
    }
    if (hit(cc_row(4))) { host_.perform(Action{Act::SyncTime, -1, 0.0f}); return true; }
    pull_open_ = false;
    return true;
}

void Shell::tap(int x, int y, const Snapshot& st) {
    if (kb_open_) {
        keyboard_tap(x, y);
        return;
    }
    if (control_center_tap(x, y, st)) return;
    if (!in_app_ && page_ != 0 && glass::contains(app_cover_icon_rect(), x, y)) {
        current_ = ring_page(page_);
        in_app_ = true;
        depth_ = 0;
        scroll_ = 0;
        msg_open_index_ = -1;
        return;
    }
    if (!in_app_ && page_ != 0) return;

    view_buf_ = st;
    view_buf_.scroll = (current_ == ScreenId::Pairing && pair_force_qr_)
                           ? static_cast<std::int16_t>(1)
                           : static_cast<std::int16_t>(scroll_);
    view_buf_.msg_open_index = static_cast<std::int8_t>(msg_open_index_);
    view_buf_.music_library_open = music_library_open_;
    const Action a = screen_tap(current_, x, y, view_buf_);
    if (a.act == Act::BrowserSubmit) {
        open_keyboard(kTextTargetBrowserUrl, st.url);
        return;
    }
    apply(a);
}

void Shell::drag(int x, int y, const Snapshot& st) {
    view_buf_ = st;
    view_buf_.scroll = static_cast<std::int16_t>(scroll_);
    apply(screen_drag(current_, x, y, view_buf_));
}

void Shell::apply(const Action& a) {
    switch (a.act) {
        case Act::None:
            return;
        case Act::OpenApp:
            if (a.index > 0 && a.index < static_cast<std::int16_t>(ScreenId::Count)) {
                push(static_cast<ScreenId>(a.index));
                in_app_ = true;
                msg_open_index_ = -1;
                pair_force_qr_ = false;
            }
            return;
        case Act::OpenPairing:
            push(ScreenId::Pairing);
            in_app_ = true;
            pair_force_qr_ = false;
            host_.perform(a);
            return;
        case Act::PairRefresh:
            pair_force_qr_ = true;
            host_.perform(a);
            return;
        case Act::PairUnpair:
            pair_force_qr_ = false;
            host_.perform(a);
            return;
        case Act::OpenLauncher:
            push(ScreenId::Launcher);
            return;
        case Act::WifiPassword:
            host_.perform(a);
            open_keyboard(kTextTargetWifiPassword, "");
            return;
        case Act::MsgOpen:
            msg_open_index_ = a.index;
            host_.perform(a);  // marks message read
            return;
        case Act::MsgClose:
            msg_open_index_ = -1;
            return;
        case Act::MsgCompose:
            msg_reply_target_ = a.index;
            open_keyboard(kTextTargetMessage, "");
            return;
        case Act::MusicOpenLibrary:
            music_library_open_ = true;
            scroll_ = 0;
            return;
        case Act::MusicCloseLibrary:
            music_library_open_ = false;
            scroll_ = 0;
            return;
        case Act::MusicPlayTrack:
            music_library_open_ = false;
            scroll_ = 0;
            host_.perform(a);
            return;
        case Act::Home:
            depth_ = 0;
            page_ = 0;
            in_app_ = false;
            current_ = ScreenId::Home;
            scroll_ = 0;
            msg_open_index_ = -1;
            music_library_open_ = false;
            pair_force_qr_ = false;
            return;
        case Act::Back:
            back_to_cover();
            return;
        default:
            host_.perform(a);
            return;
    }
}

}  // namespace m5sw::ui
