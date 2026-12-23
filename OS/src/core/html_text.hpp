// html_text.hpp - 极简 HTML 取文（浏览器应用的正文抽取）
//
// 手表的"浏览器"不可能做排版引擎：这里把 HTML 压成若干行文本，
// UI 只负责把行画出来。逻辑纯函数、无依赖，所以能在 PC 上单元测试。
#pragma once

#include <cstddef>
#include <cstdint>

namespace m5sw::html {

inline constexpr int kLineLen = 52;

struct Result {
    int lines = 0;
    bool truncated = false;  // 超出 max_lines
};

// 去掉标签与脚本，合并空白，按行折行写入 lines[0..max_lines)。
Result extract(const char* html, std::size_t len, char (*lines)[kLineLen], int max_lines);

// 取 <title>，没有则返回 false。
bool extract_title(const char* html, std::size_t len, char* out, std::size_t cap);

// 只留 host 部分（去掉 http:// 和路径），用于地址栏显示。
std::size_t host_of(const char* url, std::size_t len, char* out, std::size_t cap);

}  // namespace m5sw::html
