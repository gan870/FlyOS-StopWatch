// tests.cpp - Host unit tests (i18n, geometry, blur, HTML, QR code, navigation)
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string_view>
#include <vector>

#include "core/glass.hpp"
#include "core/html_text.hpp"
#include "core/i18n.hpp"
#include "core/qr_encode.hpp"
#include "ui/screens.hpp"
#include "ui/shell.hpp"

namespace {

int g_pass = 0;
int g_fail = 0;

#define CHECK(expr)                                                              \
    do {                                                                         \
        if (expr) {                                                              \
            ++g_pass;                                                            \
        } else {                                                                 \
            ++g_fail;                                                            \
            std::printf("FAIL %d: %s\n", __LINE__, #expr);                       \
        }                                                                        \
    } while (0)

#define CHECK_INT(a, b)                                                          \
    do {                                                                         \
        const long long va = static_cast<long long>(a);                          \
        const long long vb = static_cast<long long>(b);                          \
        if (va != vb) {                                                          \
            ++g_fail;                                                            \
            std::printf("FAIL %d: got %lld want %lld\n", __LINE__, va, vb);      \
        } else {                                                                 \
            ++g_pass;                                                            \
        }                                                                        \
    } while (0)

#define CHECK_SV(a, b)                                                           \
    do {                                                                         \
        const std::string_view va = (a);                                         \
        const std::string_view vb = (b);                                         \
        if (va != vb) {                                                          \
            ++g_fail;                                                            \
            std::printf("FAIL %d: got \"%.*s\" want \"%.*s\"\n", __LINE__,       \
                        static_cast<int>(va.size()), va.data(),                  \
                        static_cast<int>(vb.size()), vb.data());                 \
        } else {                                                                 \
            ++g_pass;                                                            \
        }                                                                        \
    } while (0)

struct MockHost final : m5sw::ui::Host {
    int count = 0;
    m5sw::ui::Action last;
    void perform(const m5sw::ui::Action& a) override {
        ++count;
        last = a;
    }
};

void test_i18n() {
    using namespace m5sw::i18n;
    for (std::size_t k = 0; k < kKeyCount; ++k) {
        const auto key = static_cast<Key>(k);
        CHECK(!tr(Lang::ZhHans, key).empty() && !tr(Lang::ZhHant, key).empty() &&
              !tr(Lang::En, key).empty());
    }
    CHECK_SV(tr(Lang::ZhHans, Key::AppPair), "手机配对");
    CHECK_SV(tr(Lang::En, Key::AppWeather), "Weather");
    CHECK_SV(tr(Lang::ZhHant, Key::AppMessages), "訊息");

    Lang out = Lang::En;
    CHECK(parse_tag("zh-TW", out) && out == Lang::ZhHant);
    CHECK(parse_tag("zh-CN", out) && out == Lang::ZhHans);
    CHECK(parse_tag("en-US", out) && out == Lang::En);
}

void test_qr() {
    m5sw::qr::Code code;
    CHECK(m5sw::qr::encode("m5sw://p?ip=192.168.1.100&t=00000000", code));
    CHECK(code.size >= 29 && code.size <= 41);
    // Finder top-left corner must be dark, inner separator light, center dark
    CHECK(code.at(0, 0));
    CHECK(code.at(6, 0));
    CHECK(!code.at(1, 1));
    CHECK(code.at(3, 3));
    CHECK(!code.at(7, 7));
    CHECK(code.at(8, code.size - 8));  // always-dark module
}

void test_html() {
    using namespace m5sw::html;
    static char lines[8][kLineLen];
    const char* page =
        "<html><head><title>M5</title><script>var x=1;</script></head>"
        "<body><h1>StopWatch</h1><p>AMOLED &amp; PSRAM</p></body></html>";
    const Result r = extract(page, std::strlen(page), lines, 8);
    CHECK_INT(r.lines, 2);
    CHECK_SV(lines[0], "StopWatch");
    CHECK_SV(lines[1], "AMOLED & PSRAM");
}

void test_navigation() {
    using namespace m5sw::ui;
    MockHost host;
    Shell shell(host);
    Snapshot st;
    st.wifi_connected = true;
    st.phone_paired = false;

    shell.show(ScreenId::Home);
    CHECK_INT(ring_count(), 9);
    shell.swipe(1);
    CHECK(shell.current() == ScreenId::Weather);
    shell.swipe(1);
    CHECK(shell.current() == ScreenId::Messages);
    shell.swipe(1);
    CHECK(shell.current() == ScreenId::Clock);
    shell.swipe(-1);
    CHECK(shell.current() == ScreenId::Messages);
    shell.show(ScreenId::Home);
    shell.swipe(-1);
    CHECK(shell.current() == ScreenId::Settings);

    // Settings row 0 opens Pairing QR screen
    shell.show(ScreenId::Settings);
    host.count = 0;
    shell.tap(233, 136, st);
    CHECK(shell.current() == ScreenId::Pairing);
    CHECK(host.last.act == Act::OpenPairing);

    // Back returns to Settings
    shell.back_to_cover();
    CHECK(shell.current() == ScreenId::Settings);

    // Settings scroll exposes Brightness / Volume / FindPhone / Reset
    shell.scroll_vertical(4, st);
    CHECK_INT(shell.scroll_offset(), 4);
    host.count = 0;
    shell.tap(233, 108 + 2 * 66 + 28, st);  // visible row 2 = idx 6 = FindPhone
    CHECK(host.last.act == Act::FindPhone);

    // Launcher tiles fit in circle
    for (int i = 0; i < app_count(); ++i) {
        CHECK(m5sw::glass::fits_in_circle(app_tile_rect(i), 22));
    }

    // Music play/pause button
    shell.show(ScreenId::Music);
    host.count = 0;
    shell.tap(233, 382, st);
    CHECK(host.last.act == Act::MusicToggle);
}

}  // namespace

int main() {
    std::printf("M5Stack StopWatch OS v2 - host unit tests\n");
    test_i18n();
    test_qr();
    test_html();
    test_navigation();
    std::printf("PASS %d, FAIL %d\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
