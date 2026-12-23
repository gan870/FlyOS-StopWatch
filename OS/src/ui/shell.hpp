// shell.hpp - Screen navigation + vertical scrolling + Material 3 keyboard + toast overlay
#pragma once

#include "core/canvas.hpp"
#include "ui/screens.hpp"
#include "ui/state.hpp"
#include "ui/widgets.hpp"

namespace m5sw::ui {

class Shell {
public:
    explicit Shell(Host& host) : host_(host) {}

    void show(ScreenId id) {
        current_ = id;
        depth_ = 0;
        kb_open_ = false;
        in_app_ = (id != ScreenId::Home);
        page_ = ring_index(id);
        scroll_ = 0;
        msg_open_index_ = -1;
        pair_force_qr_ = false;
    }
    ScreenId current() const { return current_; }

    bool pull_open() const { return pull_open_; }
    void set_pull(bool open) {
        pull_open_ = open;
        if (open) kb_open_ = false;
    }

    bool kb_open() const { return kb_open_; }
    void keyboard_confirm();
    void keyboard_backspace() {
        if (kb_len_ > 0) kb_text_[--kb_len_] = '\0';
    }

    bool showing_cover() const { return !in_app_ && !pull_open_ && !kb_open_ && page_ != 0; }
    bool in_app() const { return in_app_; }
    void back_to_cover() {
        if (depth_ > 0) {
            current_ = stack_[--depth_];
            scroll_ = 0;
            pair_force_qr_ = false;
            return;
        }
        if (current_ == ScreenId::Messages && msg_open_index_ >= 0) {
            msg_open_index_ = -1;
            return;
        }
        in_app_ = false;
        scroll_ = 0;
        pair_force_qr_ = false;
    }

    void open_keyboard(int target, const char* initial) {
        kb_target_ = target;
        kb_open_ = true;
        pull_open_ = false;
        kb_sym_ = false;
        std::size_t i = 0;
        for (; initial != nullptr && initial[i] != '\0' && i + 1 < sizeof kb_text_; ++i) {
            kb_text_[i] = initial[i];
        }
        kb_len_ = i;
        kb_text_[i] = 0;
        kb_full_ = true;
        kb_prev_flash_ = -1;
    }

    void scroll_vertical(int delta_rows, const Snapshot& st);
    int scroll_offset() const { return scroll_; }
    int msg_open_index() const { return msg_open_index_; }
    bool music_library_open() const { return music_library_open_; }
    bool pair_force_qr() const { return pair_force_qr_; }
    void set_pair_force_qr(bool v) { pair_force_qr_ = v; }

    void draw(render::Canvas& cv, const render::Backdrop& bg, const Snapshot& st);
    void tap(int x, int y, const Snapshot& st);
    void drag(int x, int y, const Snapshot& st);
    void swipe(int dir);

private:
    void apply(const Action& a);
    void push(ScreenId id) {
        if (depth_ < kStackDepth) stack_[depth_++] = current_;
        current_ = id;
        scroll_ = 0;
    }
    void draw_control_center(render::Canvas& cv, const render::Backdrop& bg, const Snapshot& st);
    bool control_center_tap(int x, int y, const Snapshot& st);
    void draw_keyboard(render::Canvas& cv, const render::Backdrop& bg, const Snapshot& st);
    void draw_keyboard_delta(render::Canvas& cv, const render::Backdrop& bg, const Snapshot& st,
                             int prev_flash);
    void paint_key(render::Canvas& cv, const render::Backdrop& bg, const Snapshot& st, int row,
                   int col);
    void paint_field(render::Canvas& cv, const render::Backdrop& bg, const Snapshot& st);
    bool keyboard_tap(int x, int y);
    void draw_toast(const Ui& ui);

    static constexpr int kStackDepth = 8;
    Host& host_;
    Snapshot view_buf_{};  // Kept off stack (ESP32 loopTask stack is small)
    ScreenId current_ = ScreenId::Home;
    ScreenId stack_[kStackDepth] = {};
    int depth_ = 0;
    bool pull_open_ = false;
    int page_ = 0;
    bool in_app_ = false;
    int scroll_ = 0;
    int msg_open_index_ = -1;
    int msg_reply_target_ = -1;
    bool music_library_open_ = false;
    bool pair_force_qr_ = false;

    bool kb_open_ = false;
    int kb_target_ = 0;
    bool kb_shift_ = false;
    bool kb_sym_ = false;
    char kb_text_[64] = {};
    std::size_t kb_len_ = 0;
    bool kb_full_ = true;
    int kb_flash_ = -1;
    int kb_prev_flash_ = -1;
};

}  // namespace m5sw::ui
