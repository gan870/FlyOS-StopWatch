#include "core/html_text.hpp"

#include <cstring>

namespace m5sw::html {
namespace {

bool starts_with_icase(const char* s, const char* prefix) {
    while (*prefix) {
        char a = *s++;
        char b = *prefix++;
        if (a >= 'A' && a <= 'Z') a = static_cast<char>(a - 'A' + 'a');
        if (b >= 'A' && b <= 'Z') b = static_cast<char>(b - 'A' + 'a');
        if (a != b) return false;
    }
    return true;
}

// 在当前位置匹配 "<tag" （大小写不敏感，允许空白）。
bool match_tag(const char* s, const char* tag, std::size_t* consumed) {
    if (*s != '<') return false;
    const char* p = s + 1;
    if (*p == '/') ++p;  // 结束标签 </tag
    while (*p == ' ') ++p;
    if (!starts_with_icase(p, tag)) return false;
    std::size_t n = static_cast<std::size_t>(p - s) + std::strlen(tag);
    // 下一个字符必须是标签分隔符，避免 <p> 命中 <pre>
    const char c = s[n];
    if (c != '>' && c != ' ' && c != '/' && c != '\t' && c != '\n' && c != '\r') return false;
    *consumed = n;
    return true;
}

// 找到整段（例如 <script>...</script>）的结束位置：返回结束标签之后的下标。
std::size_t skip_block(const char* s, std::size_t len, std::size_t from, const char* tag) {
    for (std::size_t i = from; i < len; ++i) {
        if (s[i] != '<') continue;
        std::size_t used = 0;
        if (s[i + 1] != '/') continue;
        if (match_tag(s + i, tag, &used)) {
            std::size_t j = i + used;
            while (j < len && s[j] != '>') ++j;
            return j < len ? j + 1 : len;
        }
    }
    return len;
}

bool is_break_tag(const char* s, std::size_t* consumed) {
    static const char* kBreaks[] = {"br", "p", "div", "h1", "h2", "h3", "h4", "h5", "h6",
                                    "li", "tr", "section", "article", "header", "footer"};
    for (const char* tag : kBreaks) {
        if (match_tag(s, tag, consumed)) return true;
    }
    return false;
}

// 实体解码：&amp; 之类，也处理 &#39; 和 &#x27;
char decode_entity(const char* s, std::size_t* consumed) {
    if (s[0] != '&') return 0;
    if (starts_with_icase(s, "&amp;")) {
        *consumed = 5;
        return '&';
    }
    if (starts_with_icase(s, "&lt;")) {
        *consumed = 4;
        return '<';
    }
    if (starts_with_icase(s, "&gt;")) {
        *consumed = 4;
        return '>';
    }
    if (starts_with_icase(s, "&quot;")) {
        *consumed = 6;
        return '"';
    }
    if (starts_with_icase(s, "&apos;")) {
        *consumed = 6;
        return '\'';
    }
    if (starts_with_icase(s, "&nbsp;")) {
        *consumed = 6;
        return ' ';
    }
    if (s[1] == '#') {
        std::size_t i = 2;
        int base = 10;
        if (s[i] == 'x' || s[i] == 'X') {
            base = 16;
            ++i;
        }
        unsigned value = 0;
        bool digits = false;
        while (s[i] != ';' && s[i] != '\0' && i < 10) {
            const char c = s[i];
            int d = -1;
            if (c >= '0' && c <= '9') d = c - '0';
            else if (base == 16 && c >= 'a' && c <= 'f') d = c - 'a' + 10;
            else if (base == 16 && c >= 'A' && c <= 'F') d = c - 'A' + 10;
            if (d < 0) break;
            value = value * static_cast<unsigned>(base) + static_cast<unsigned>(d);
            digits = true;
            ++i;
        }
        if (digits && s[i] == ';' && value > 0 && value < 0x80) {
            *consumed = i + 1;
            return static_cast<char>(value);
        }
    }
    return 0;
}

class LineWriter {
public:
    LineWriter(char (*lines)[kLineLen], int max_lines) : lines_(lines), max_(max_lines) {}

    void put(char c) {
        if (c == '\n' || c == '\r' || c == '\t') c = ' ';
        if (c == ' ' && (len_ == 0 || cur_[len_ - 1] == ' ')) return;  // 合并空白
        if (len_ >= kLineLen - 1) {
            flush();
            if (done_) return;
        }
        cur_[len_++] = c;
    }

    void newline() {
        if (len_ > 0) flush();
    }

    void finish() {
        if (len_ > 0) flush();
    }

    int count() const { return count_; }
    bool truncated() const { return done_ && count_ >= max_; }

private:
    void flush() {
        if (count_ >= max_) {
            done_ = true;
            len_ = 0;
            return;
        }
        // 去掉行尾空格
        while (len_ > 0 && cur_[len_ - 1] == ' ') --len_;
        if (len_ == 0) return;
        std::memcpy(lines_[count_], cur_, len_);
        lines_[count_][len_] = '\0';
        ++count_;
        len_ = 0;
        if (count_ >= max_) done_ = true;
    }

    char (*lines_)[kLineLen];
    int max_;
    char cur_[kLineLen] = {0};
    int len_ = 0;
    int count_ = 0;
    bool done_ = false;
};

}  // namespace

Result extract(const char* html, std::size_t len, char (*lines)[kLineLen], int max_lines) {
    Result r;
    if (html == nullptr || lines == nullptr || max_lines <= 0) return r;

    LineWriter w(lines, max_lines);
    std::size_t i = 0;
    while (i < len && !w.truncated()) {
        if (html[i] == '<') {
            std::size_t used = 0;
            // 跳过大块脚本/样式
            if (match_tag(html + i, "script", &used)) {
                std::size_t j = i + used;
                while (j < len && html[j] != '>') ++j;
                i = skip_block(html, len, j + 1, "script");
                continue;
            }
            if (match_tag(html + i, "style", &used)) {
                std::size_t j = i + used;
                while (j < len && html[j] != '>') ++j;
                i = skip_block(html, len, j + 1, "style");
                continue;
            }
            // <title> 是元数据，正文里不该出现（另有 extract_title 单独取）
            if (match_tag(html + i, "title", &used)) {
                std::size_t j = i + used;
                while (j < len && html[j] != '>') ++j;
                i = skip_block(html, len, j + 1, "title");
                continue;
            }
            if (is_break_tag(html + i, &used)) {
                w.newline();
            }
            // 跳过整个标签
            while (i < len && html[i] != '>') ++i;
            ++i;
            continue;
        }
        if (html[i] == '&') {
            std::size_t used = 0;
            const char c = decode_entity(html + i, &used);
            if (used > 0) {
                w.put(c);
                i += used;
                continue;
            }
        }
        w.put(html[i]);
        ++i;
    }
    w.finish();
    r.lines = w.count();
    r.truncated = w.truncated();
    return r;
}

bool extract_title(const char* html, std::size_t len, char* out, std::size_t cap) {
    if (html == nullptr || out == nullptr || cap == 0) return false;
    for (std::size_t i = 0; i + 6 < len; ++i) {
        std::size_t used = 0;
        if (!match_tag(html + i, "title", &used)) continue;
        std::size_t j = i + used;
        while (j < len && html[j] != '>') ++j;
        ++j;
        std::size_t n = 0;
        while (j < len && n + 1 < cap) {
            if (html[j] == '<') break;
            char c = html[j];
            if (c == '\n' || c == '\r' || c == '\t') c = ' ';
            out[n++] = c;
            ++j;
        }
        while (n > 0 && out[n - 1] == ' ') --n;
        out[n] = '\0';
        return n > 0;
    }
    return false;
}

std::size_t host_of(const char* url, std::size_t len, char* out, std::size_t cap) {
    if (url == nullptr || out == nullptr || cap == 0) return 0;
    std::size_t i = 0;
    // 跳过 scheme
    for (std::size_t k = 0; k + 3 < len; ++k) {
        if (url[k] == ':' && url[k + 1] == '/' && url[k + 2] == '/') {
            i = k + 3;
            break;
        }
    }
    std::size_t n = 0;
    while (i < len && url[i] != '/' && n + 1 < cap) out[n++] = url[i++];
    out[n] = '\0';
    return n;
}

}  // namespace m5sw::html
