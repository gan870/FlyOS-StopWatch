// make_glyphs.cpp - 从 i18n 表生成 4bpp 字形图集（Windows / GDI）
//
// 用法: make_glyphs.exe <i18n.hpp> <glyphs.hpp>
//
// 为什么用 GetGlyphOutline 而不是画到位图上再切：
//   GGO_GRAY8_BITMAP 直接给出 0..64 的灰度覆盖度与 GLYPHMETRICS（黑框原点、步进），
//   抗锯齿是字体引擎自己做的，比我们自己采样一遍准且快。
//
// 注意：改这个文件请用编辑器直接写 UTF-8，不要用 PowerShell 的 Get-Content/Set-Content
// 来回倒（PS 5.1 会按 ANSI 读，中文注释会变乱码、还会吃掉换行）。
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <set>
#include <string>
#include <vector>

namespace {

struct SizeSpec {
    int em;
    const char* name;
};

// 与 src/core/font.hpp 的 Size 枚举一一对应。
constexpr SizeSpec kSizes[] = {
    {13, "Caption"},
    {18, "Body"},
    {26, "Title"},
    {104, "Hero"},   // 主界面只有一个时间：尽量大、尽量粗
};

// Hero 只用来显示时间/秒表，只抓数字与几个符号，
// 不然 84px 的中文每个都要 4KB，白占几百 KB。
const wchar_t* kHeroChars = L"0123456789:.,+-%/ m";

struct OutGlyph {
    std::uint32_t cp;
    std::uint32_t offset;
    int w, h;
    int bearing_x;
    int y_from_top;
    int advance;
};

std::string read_file(const char* path) {
    FILE* f = std::fopen(path, "rb");
    if (!f) {
        std::printf("ERROR: cannot open %s\n", path);
        std::exit(2);
    }
    std::string s;
    char buf[65536];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) s.append(buf, n);
    std::fclose(f);
    return s;
}

// 从 X-Macro 行里抽出三语字符串里的所有字符。只认 `X(Name, "...", "...", "...")` 的形状。
void collect_from_i18n(const std::string& src, std::set<std::uint32_t>& cps) {
    size_t pos = 0;
    int rows = 0;
    while ((pos = src.find("\n    X(", pos)) != std::string::npos) {
        const size_t line_end = src.find('\n', pos + 1);
        if (line_end == std::string::npos) break;
        std::string line = src.substr(pos, line_end - pos);
        pos = line_end;

        size_t i = 0;
        while ((i = line.find('"', i)) != std::string::npos) {
            const size_t j = line.find('"', i + 1);
            if (j == std::string::npos) break;
            std::string lit = line.substr(i + 1, j - i - 1);
            i = j + 1;
            // 反向解码 UTF-8
            for (size_t k = 0; k < lit.size();) {
                const auto c = static_cast<unsigned char>(lit[k]);
                std::uint32_t cp = 0;
                size_t len = 1;
                if (c < 0x80) {
                    cp = c;
                } else if ((c & 0xE0) == 0xC0) {
                    cp = c & 0x1Fu;
                    len = 2;
                } else if ((c & 0xF0) == 0xE0) {
                    cp = c & 0x0Fu;
                    len = 3;
                } else if ((c & 0xF8) == 0xF0) {
                    cp = c & 0x07u;
                    len = 4;
                } else {
                    ++k;
                    continue;
                }
                if (k + len > lit.size()) break;
                for (size_t b = 1; b < len; ++b) {
                    cp = (cp << 6) | (static_cast<unsigned char>(lit[k + b]) & 0x3Fu);
                }
                k += len;
                cps.insert(cp);
            }
        }
        ++rows;
    }
    std::printf("i18n rows parsed: %d, unique codepoints: %zu\n", rows, cps.size());
}

std::uint8_t quantize_nibble(unsigned coverage64) {
    unsigned v = (coverage64 * 15u + 32u) / 64u;
    if (v > 15u) v = 15u;
    return static_cast<std::uint8_t>(v);
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::printf("usage: make_glyphs <i18n.hpp> <out.hpp>\n");
        return 2;
    }

    std::set<std::uint32_t> cps;
    collect_from_i18n(read_file(argv[1]), cps);
    for (std::uint32_t c = 0x20; c <= 0x7E; ++c) cps.insert(c);  // 拉丁可打印

    // Google Pixel 观感：正文必须覆盖中文，只能用 CJK 字族；Hero 只有数字和冒号，
    // 优先 Roboto / Google Sans（没装就退到 Segoe UI）。
    // 末尾的 nullptr 是数组终止标记，循环靠它停 —— 别删。
    const wchar_t* families_normal[] = {L"Microsoft YaHei UI", L"Microsoft YaHei",
                                        L"Microsoft JhengHei", L"DengXian", L"SimSun", nullptr};
    const wchar_t* families_bold[] = {L"Roboto Medium", L"Google Sans Medium", L"Roboto",
                                      L"Product Sans", L"Segoe UI Semibold", L"Segoe UI",
                                      L"Microsoft YaHei", nullptr};
    const wchar_t* chosen = L"(none)";

    HDC screen = GetDC(nullptr);
    HDC dc = CreateCompatibleDC(screen);
    SetGraphicsMode(dc, GM_ADVANCED);

    struct SizeData {
        std::vector<std::uint8_t> blob;
        std::vector<OutGlyph> glyphs;
        int ascent = 0;
        int line_height = 0;
    };
    SizeData out[4];

    for (int si = 0; si < 4; ++si) {
        HFONT font = nullptr;
        // Hero(si==3) 用粗体，其余用细体
        const bool want_bold = (si == 3);
        for (int fi = 0;; ++fi) {
            const wchar_t* fam = want_bold ? families_bold[fi] : families_normal[fi];
            if (fam == nullptr) break;
            HFONT f = CreateFontW(-kSizes[si].em, 0, 0, 0, want_bold ? FW_SEMIBOLD : FW_NORMAL, 0, 0, 0,
                                  DEFAULT_CHARSET,
                                  OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
                                  DEFAULT_PITCH | FF_DONTCARE, fam);
            HGDIOBJ old = SelectObject(dc, f);
            TEXTMETRICW tm{};
            GetTextMetricsW(dc, &tm);
            // 关键：CreateFontW 对不存在的字体会静默替换成默认字体（通常是衬线体），
            // 必须用 GetTextFaceW 核对真实字族名，对不上就继续试下一个。
            wchar_t face[LF_FACESIZE] = {0};
            GetTextFaceW(dc, LF_FACESIZE, face);
            const bool matched = (_wcsnicmp(face, fam, wcslen(fam)) == 0);
            if (matched && tm.tmAscent > 0 && tm.tmHeight > 0) {
                font = f;
                chosen = fam;
                out[si].ascent = tm.tmAscent;
                out[si].line_height = tm.tmAscent + tm.tmDescent;
                (void)old;
                break;
            }
            SelectObject(dc, old);
            DeleteObject(f);
        }
        if (!font) {
            std::printf("ERROR: no usable font family\n");
            return 3;
        }

        MAT2 mat{};
        mat.eM11.value = 1;
        mat.eM22.value = 1;

        std::vector<std::uint32_t> list;
        if (si == 3) {
            for (const wchar_t* p = kHeroChars; *p; ++p) list.push_back(static_cast<std::uint32_t>(*p));
        } else {
            list.assign(cps.begin(), cps.end());
        }
        std::sort(list.begin(), list.end());
        list.erase(std::unique(list.begin(), list.end()), list.end());

        int missing = 0;
        for (const std::uint32_t cp : list) {
            if (cp > 0xFFFF) continue;
            GLYPHMETRICS gm{};
            const DWORD sz = GetGlyphOutlineW(dc, static_cast<UINT>(cp), GGO_GRAY8_BITMAP, &gm, 0,
                                              nullptr, &mat);
            if (sz == GDI_ERROR) {
                ++missing;
                continue;
            }
            OutGlyph g{};
            g.cp = cp;
            g.w = static_cast<int>(gm.gmBlackBoxX);
            g.h = static_cast<int>(gm.gmBlackBoxY);
            g.bearing_x = static_cast<int>(gm.gmptGlyphOrigin.x);
            g.y_from_top = out[si].ascent - static_cast<int>(gm.gmptGlyphOrigin.y);
            g.advance = gm.gmCellIncX;

            if (g.w > 0 && g.h > 0 && sz > 0) {
                std::vector<std::uint8_t> buf(sz);
                if (GetGlyphOutlineW(dc, static_cast<UINT>(cp), GGO_GRAY8_BITMAP, &gm, sz,
                                     buf.data(), &mat) == GDI_ERROR) {
                    ++missing;
                    continue;
                }
                const int stride = (g.w + 3) & ~3;
                g.offset = static_cast<std::uint32_t>(out[si].blob.size());
                const std::size_t bytes =
                    static_cast<std::size_t>(g.w) * static_cast<std::size_t>(g.h);
                const std::size_t start = out[si].blob.size();
                out[si].blob.resize(start + (bytes + 1) / 2, 0u);
                for (int y = 0; y < g.h; ++y) {
                    for (int x = 0; x < g.w; ++x) {
                        const std::uint8_t cov = buf[static_cast<std::size_t>(y) * stride + x];
                        const std::size_t pixel = static_cast<std::size_t>(y) * g.w + x;
                        const std::size_t idx = start + pixel / 2;
                        if (pixel % 2 == 0) {
                            out[si].blob[idx] |= static_cast<std::uint8_t>(quantize_nibble(cov) << 4);
                        } else {
                            out[si].blob[idx] |= quantize_nibble(cov);
                        }
                    }
                }
            }
            out[si].glyphs.push_back(g);
        }
        std::printf("size %-8s em=%2d ascent=%2d line=%2d glyphs=%3zu bytes=%zu missing=%d\n",
                    kSizes[si].name, kSizes[si].em, out[si].ascent, out[si].line_height,
                    out[si].glyphs.size(), out[si].blob.size(), missing);
        SelectObject(dc, GetStockObject(SYSTEM_FONT));
        DeleteObject(font);
    }

    FILE* f = std::fopen(argv[2], "wb");
    if (!f) {
        std::printf("ERROR: cannot write %s\n", argv[2]);
        return 4;
    }
    std::fprintf(f,
                 "// 由 tools/make_glyphs.cpp 生成，请勿手改。\n"
                 "// 字形来源：系统字体 \"%ls\"（个人项目自用；对外分发请改用 OFL 字体重新生成）。\n"
                 "#pragma once\n\n#include <cstddef>\n#include <cstdint>\n\n"
                 "#include \"core/font_glyph.hpp\"\n\n"
                 "namespace m5sw::font::data {\n\n",
                 chosen);
    std::fprintf(f, "inline constexpr int kPixelSize[4] = {%d, %d, %d, %d};\n", kSizes[0].em,
                 kSizes[1].em, kSizes[2].em, kSizes[3].em);
    std::fprintf(f, "inline constexpr int kAscent[4]  = {%d, %d, %d, %d};\n", out[0].ascent,
                 out[1].ascent, out[2].ascent, out[3].ascent);
    std::fprintf(f, "inline constexpr int kLineHeight[4] = {%d, %d, %d, %d};\n", out[0].line_height,
                 out[1].line_height, out[2].line_height, out[3].line_height);

    for (int si = 0; si < 4; ++si) {
        const char* n = kSizes[si].name;
        // 用转义字面量而不是 0xNN 数组：4 字符/字节 vs 6，源文件小三分之一，
        // 而且直接落在 .rodata，不需要启动时解码、不占 RAM。
        std::fprintf(f, "\ninline constexpr char kBitmap%s[] =\n", n);
        const std::vector<std::uint8_t>& blob = out[si].blob;
        for (size_t i = 0; i < blob.size(); i += 32) {
            std::fprintf(f, "    \"");
            for (size_t k = i; k < i + 32 && k < blob.size(); ++k) {
                std::fprintf(f, "\\x%02x", blob[k]);
            }
            std::fprintf(f, "\"\n");
        }
        std::fprintf(f, "    ;\n\ninline constexpr Glyph kGlyphs%s[] = {\n", n);
        for (const OutGlyph& g : out[si].glyphs) {
            std::fprintf(f, "    {0x%04X, %uu, %u, %u, %d, %d, %u},\n", g.cp, g.offset, g.w, g.h,
                         g.bearing_x, g.y_from_top, g.advance);
        }
        std::fprintf(f, "};\n");
    }

    std::fprintf(f,
                 "\nstruct Table { const Glyph* glyphs; int count; const char* bitmap; "
                 "std::size_t bitmap_size; };\n\n"
                 "inline constexpr Table kTables[4] = {\n"
                 "    {kGlyphsCaption, %zu, kBitmapCaption, sizeof(kBitmapCaption) - 1},\n"
                 "    {kGlyphsBody, %zu, kBitmapBody, sizeof(kBitmapBody) - 1},\n"
                 "    {kGlyphsTitle, %zu, kBitmapTitle, sizeof(kBitmapTitle) - 1},\n"
                 "    {kGlyphsHero, %zu, kBitmapHero, sizeof(kBitmapHero) - 1},\n};\n\n"
                 "}  // namespace m5sw::font::data\n",
                 out[0].glyphs.size(), out[1].glyphs.size(), out[2].glyphs.size(),
                 out[3].glyphs.size());
    std::fclose(f);

    ReleaseDC(nullptr, screen);
    DeleteDC(dc);
    std::printf("wrote %s\n", argv[2]);
    return 0;
}
