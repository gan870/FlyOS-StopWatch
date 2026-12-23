#include "core/i18n.hpp"

namespace m5sw::i18n {
namespace {

constexpr bool starts_with_icase(std::string_view s, std::string_view prefix) noexcept {
    if (s.size() < prefix.size()) return false;
    for (std::size_t i = 0; i < prefix.size(); ++i) {
        char a = s[i];
        char b = prefix[i];
        if (a >= 'A' && a <= 'Z') a = static_cast<char>(a - 'A' + 'a');
        if (b >= 'A' && b <= 'Z') b = static_cast<char>(b - 'A' + 'a');
        if (a != b) return false;
    }
    return true;
}

bool contains_icase(std::string_view s, std::string_view needle) noexcept {
    for (std::size_t i = 0; i + needle.size() <= s.size(); ++i) {
        if (starts_with_icase(s.substr(i), needle)) return true;
    }
    return false;
}

}  // namespace

const char* tag(Lang lang) noexcept {
    switch (lang) {
        case Lang::ZhHant:
            return "zh-Hant";
        case Lang::En:
            return "en";
        case Lang::ZhHans:
            break;
    }
    return "zh-Hans";
}

bool parse_tag(std::string_view in, Lang& out) noexcept {
    if (in.empty()) return false;
    // 繁体优先判定，避免 zh-TW 被 "zh" 前缀吞掉。
    if (starts_with_icase(in, "zh")) {
        if (contains_icase(in, "hant") || contains_icase(in, "-tw") || contains_icase(in, "-hk") ||
            contains_icase(in, "-mo")) {
            out = Lang::ZhHant;
            return true;
        }
        out = Lang::ZhHans;
        return true;
    }
    if (starts_with_icase(in, "en")) {
        out = Lang::En;
        return true;
    }
    return false;
}

Lang next(Lang lang) noexcept {
    const auto n = (static_cast<std::uint8_t>(lang) + 1u) % static_cast<std::uint8_t>(kLangCount);
    return static_cast<Lang>(n);
}

FormatResult format(char* out, std::size_t cap, std::string_view tmpl, const std::string_view* args,
                    std::size_t argc) noexcept {
    std::size_t n = 0;
    bool truncated = false;

    auto put = [&](char c) {
        if (n + 1 < cap) {
            out[n++] = c;
        } else {
            truncated = true;
        }
    };
    auto put_sv = [&](std::string_view s) {
        for (const char c : s) put(c);
    };

    for (std::size_t i = 0; i < tmpl.size(); ++i) {
        const char c = tmpl[i];
        if (c != '{') {
            put(c);
            continue;
        }
        std::size_t j = i + 1;
        std::size_t index = 0;
        bool has_digits = false;
        while (j < tmpl.size() && tmpl[j] >= '0' && tmpl[j] <= '9') {
            index = index * 10 + static_cast<std::size_t>(tmpl[j] - '0');
            has_digits = true;
            ++j;
        }
        // 只有 "{数字}" 且参数存在才替换；否则原样输出，不吞用户文本。
        if (has_digits && j < tmpl.size() && tmpl[j] == '}' && index < argc) {
            put_sv(args[index]);
            i = j;
        } else {
            put(c);
        }
    }

    if (cap > 0) out[n < cap ? n : cap - 1] = '\0';
    return {std::string_view(out != nullptr ? out : "", cap > 0 ? n : 0), truncated};
}

}  // namespace m5sw::i18n
