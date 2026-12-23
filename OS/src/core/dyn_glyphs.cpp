#include "core/dyn_glyphs.hpp"

#include <cstring>

#if defined(ESP32) || defined(ARDUINO_ARCH_ESP32)
#include <esp_heap_caps.h>
#define M5SW_DYN_ALLOC(sz) heap_caps_malloc((sz), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)
#define M5SW_DYN_FREE(p) heap_caps_free(p)
#else
#include <cstdlib>
#define M5SW_DYN_ALLOC(sz) std::malloc(sz)
#define M5SW_DYN_FREE(p) std::free(p)
#endif

namespace m5sw::font {
namespace {

constexpr std::size_t kMaxSlots = 224;
constexpr std::size_t kMaxMissing = 48;

struct Slot {
    bool used = false;
    std::uint8_t size_idx = 0;
    std::uint32_t cp = 0;
    std::uint32_t stamp = 0;
    Glyph meta{};
    std::uint8_t* bitmap = nullptr;
    std::size_t cap = 0;
};

struct MissingEntry {
    std::uint8_t size_idx = 0;
    std::uint32_t cp = 0;
};

Slot g_slots[kMaxSlots];
std::uint32_t g_stamp = 1;
std::uint32_t g_version = 1;
MissingEntry g_missing[kMaxMissing];
std::size_t g_missing_count = 0;

void remove_missing(std::uint8_t size_idx, std::uint32_t cp) noexcept {
    for (std::size_t i = 0; i < g_missing_count; ++i) {
        if (g_missing[i].size_idx == size_idx && g_missing[i].cp == cp) {
            g_missing[i] = g_missing[g_missing_count - 1];
            --g_missing_count;
            return;
        }
    }
}

}  // namespace

bool dyn_lookup(std::uint8_t size_idx, std::uint32_t cp, DynGlyphRef& out) noexcept {
    if (size_idx >= 4) return false;
    for (auto& s : g_slots) {
        if (s.used && s.size_idx == size_idx && s.cp == cp) {
            s.stamp = ++g_stamp;
            out.meta = s.meta;
            out.bitmap = s.bitmap;
            return true;
        }
    }
    return false;
}

bool dyn_put(std::uint8_t size_idx, std::uint32_t cp, std::uint8_t w, std::uint8_t h,
             std::int8_t bearing_x, std::int8_t y_from_top, std::uint8_t advance,
             const std::uint8_t* bitmap_4bpp, std::size_t byte_len) noexcept {
    if (size_idx >= 4 || byte_len > 2048) return false;
    const std::size_t expect = (static_cast<std::size_t>(w) * static_cast<std::size_t>(h) + 1u) / 2u;
    if (w > 0 && h > 0 && (bitmap_4bpp == nullptr || byte_len < expect)) return false;

    // Reuse existing slot if present, else free slot, else LRU victim.
    Slot* target = nullptr;
    for (auto& s : g_slots) {
        if (s.used && s.size_idx == size_idx && s.cp == cp) {
            target = &s;
            break;
        }
    }
    if (target == nullptr) {
        for (auto& s : g_slots) {
            if (!s.used) {
                target = &s;
                break;
            }
        }
    }
    if (target == nullptr) {
        target = &g_slots[0];
        for (auto& s : g_slots) {
            if (s.stamp < target->stamp) target = &s;
        }
    }

    if (expect > 0) {
        if (target->bitmap == nullptr || target->cap < expect) {
            auto* mem = static_cast<std::uint8_t*>(M5SW_DYN_ALLOC(expect));
            if (mem == nullptr) return false;
            if (target->bitmap != nullptr) M5SW_DYN_FREE(target->bitmap);
            target->bitmap = mem;
            target->cap = expect;
        }
        std::memcpy(target->bitmap, bitmap_4bpp, expect);
    }

    target->used = true;
    target->size_idx = size_idx;
    target->cp = cp;
    target->stamp = ++g_stamp;
    target->meta = Glyph{cp, 0u, w, h, bearing_x, y_from_top, advance};

    remove_missing(size_idx, cp);
    ++g_version;
    return true;
}

void dyn_record_missing(std::uint8_t size_idx, std::uint32_t cp) noexcept {
    if (size_idx >= 3 || cp < 0x80 || cp == 0xFFFD || cp == 0xFE0F || cp == 0x200D) return;
    if (g_missing_count >= kMaxMissing) return;
    for (std::size_t i = 0; i < g_missing_count; ++i) {
        if (g_missing[i].size_idx == size_idx && g_missing[i].cp == cp) return;
    }
    g_missing[g_missing_count++] = MissingEntry{size_idx, cp};
}

std::size_t dyn_get_missing(std::uint8_t* out_sizes, std::uint32_t* out_cps,
                            std::size_t max_items) noexcept {
    const std::size_t n = g_missing_count < max_items ? g_missing_count : max_items;
    for (std::size_t i = 0; i < n; ++i) {
        out_sizes[i] = g_missing[i].size_idx;
        out_cps[i] = g_missing[i].cp;
    }
    return n;
}

void dyn_clear_missing() noexcept { g_missing_count = 0; }

std::uint32_t dyn_version() noexcept { return g_version; }

void dyn_reset() noexcept {
    for (auto& s : g_slots) {
        if (s.bitmap != nullptr) M5SW_DYN_FREE(s.bitmap);
        s = Slot{};
    }
    g_missing_count = 0;
    ++g_version;
}

}  // namespace m5sw::font
