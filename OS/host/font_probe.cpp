// font_probe.cpp - 字形图集验收：把三语在各字号下真渲出来，人眼检查。
#include <cstdio>
#include <string>

#include "canvas_rgba.hpp"
#include "core/font.hpp"

int main(int argc, char** argv) {
    const std::string out = argc > 1 ? argv[1] : "font_probe.bmp";
    m5sw::host::RgbaCanvas c(520, 620);
    c.clear(m5sw::render::rgba(16, 18, 24));

    const m5sw::render::Color white = m5sw::render::rgba(255, 255, 255);
    const m5sw::render::Color dim = m5sw::render::rgba(160, 170, 190);
    int y = 12;

    const char* lines1[] = {"简体 时钟 无线网络 蓝牙 图库 音乐 浏览器 设置 秒表",
                            "繁體 時鐘 無線網路 藍牙 圖庫 音樂 瀏覽器 設定 碼錶",
                            "EN Clock Wi-Fi Bluetooth Gallery Music Browser Settings"};
    for (const char* s : lines1) {
        m5sw::font::draw_text(c, 14, y, s, m5sw::font::Size::Title, white);
        y += m5sw::font::line_height(m5sw::font::Size::Title) + 6;
    }

    std::printf("title width zh-Hans line1 = %d\n",
                m5sw::font::text_width(lines1[0], m5sw::font::Size::Title));

    y += 6;
    for (const char* s : lines1) {
        m5sw::font::draw_text(c, 14, y, s, m5sw::font::Size::Body, white);
        y += m5sw::font::line_height(m5sw::font::Size::Body) + 4;
    }
    y += 6;
    const char* caps[] = {"Caption 12px: 电量 87% 已连接 11 月 21 日 周五", "第 3 / 12 张 · 正在播放 晴天"};
    for (const char* s : caps) {
        m5sw::font::draw_text(c, 14, y, s, m5sw::font::Size::Caption, dim);
        y += m5sw::font::line_height(m5sw::font::Size::Caption) + 4;
    }

    y += 10;
    m5sw::font::draw_text(c, 14, y, "21:47", m5sw::font::Size::Hero, white);
    m5sw::font::draw_text(c, 14 + 250, y + 30, "88%", m5sw::font::Size::Body, white);

    // 截断测试
    char buf[128];
    const int w = m5sw::font::fit_text(buf, sizeof buf,
                                       "M5Stack-StopWatch-非常非常长的网络名称",
                                       m5sw::font::Size::Body, 150);
    m5sw::font::draw_text(c, 14, y + 130, buf, m5sw::font::Size::Body, dim);
    std::printf("fit_text -> \"%s\" (w=%d)\n", buf, w);

    if (!c.save_bmp(out)) {
        std::printf("ERROR: cannot write %s\n", out.c_str());
        return 1;
    }
    std::printf("wrote %s\n", out.c_str());
    return 0;
}
