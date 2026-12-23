#include "core/qr_encode.hpp"

#include <cstring>

namespace m5sw::qr {
namespace {

// ISO/IEC 18004 parameters for EC Level M, Versions 1..6 (all single-group except V3..V6).
struct VersionSpec {
    int version;
    int size;
    int total_data_cw;
    int ec_cw_per_block;
    int num_blocks_g1;
    int data_cw_g1;
    int num_blocks_g2;
    int data_cw_g2;
    int align_count;
    int align[2];
};

// Byte-mode max data bytes for EC-M:
// V1: 14, V2: 26, V3: 42, V4: 62, V5: 84, V6: 106
constexpr VersionSpec kSpecs[] = {
    {1, 21, 16, 10, 1, 16, 0, 0, 0, {0, 0}},
    {2, 25, 28, 16, 1, 28, 0, 0, 1, {18, 0}},
    {3, 29, 44, 26, 1, 44, 0, 0, 1, {22, 0}},
    {4, 33, 64, 18, 2, 32, 0, 0, 1, {26, 0}},
    {5, 37, 86, 24, 2, 43, 0, 0, 1, {30, 0}},
    {6, 41, 108, 16, 4, 27, 0, 0, 1, {34, 0}},
};

constexpr int kMaxCodewords = 172;  // V6 total codewords = 108 + 4*16 = 172
constexpr int kMaxEc = 26;

std::uint8_t gf_mul(std::uint8_t x, std::uint8_t y) noexcept {
    std::uint16_t z = 0;
    for (int i = 7; i >= 0; --i) {
        z = static_cast<std::uint16_t>((z << 1) ^ ((z >> 7) * 0x11Du));
        z ^= static_cast<std::uint16_t>(((y >> i) & 1u) * x);
    }
    return static_cast<std::uint8_t>(z);
}

void rs_divisor(int degree, std::uint8_t* out) noexcept {
    std::memset(out, 0, static_cast<std::size_t>(degree));
    out[degree - 1] = 1;
    std::uint8_t root = 1;
    for (int i = 0; i < degree; ++i) {
        for (int j = 0; j < degree; ++j) {
            out[j] = gf_mul(out[j], root);
            if (j + 1 < degree) out[j] ^= out[j + 1];
        }
        root = gf_mul(root, 0x02);
    }
}

void rs_remainder(const std::uint8_t* data, int data_len, const std::uint8_t* gen, int degree,
                  std::uint8_t* rem) noexcept {
    std::memset(rem, 0, static_cast<std::size_t>(degree));
    for (int i = 0; i < data_len; ++i) {
        const std::uint8_t factor = static_cast<std::uint8_t>(data[i] ^ rem[0]);
        std::memmove(rem, rem + 1, static_cast<std::size_t>(degree - 1));
        rem[degree - 1] = 0;
        for (int j = 0; j < degree; ++j) {
            rem[j] ^= gf_mul(gen[j], factor);
        }
    }
}

void append_bits(std::uint8_t* buf, int& bit_len, std::uint32_t val, int count) noexcept {
    for (int i = count - 1; i >= 0; --i) {
        if ((val >> i) & 1u) {
            buf[bit_len >> 3] |= static_cast<std::uint8_t>(1u << (7 - (bit_len & 7)));
        }
        ++bit_len;
    }
}

void set_func(std::uint8_t* mod, std::uint8_t* is_func, int size, int x, int y, bool dark) noexcept {
    if (x < 0 || y < 0 || x >= size || y >= size) return;
    mod[y * size + x] = dark ? 1 : 0;
    is_func[y * size + x] = 1;
}

void draw_finder(std::uint8_t* mod, std::uint8_t* is_func, int size, int ox, int oy) noexcept {
    for (int dy = -1; dy <= 7; ++dy) {
        for (int dx = -1; dx <= 7; ++dx) {
            const int x = ox + dx;
            const int y = oy + dy;
            if (x < 0 || y < 0 || x >= size || y >= size) continue;
            const bool inside = (dx >= 0 && dx <= 6 && dy >= 0 && dy <= 6);
            bool dark = false;
            if (inside) {
                const int maxd = dx > dy ? dx : dy;
                const int mind = dx < dy ? dx : dy;
                if (mind == 0 || maxd == 6 || (dx >= 2 && dx <= 4 && dy >= 2 && dy <= 4)) dark = true;
            }
            set_func(mod, is_func, size, x, y, dark);
        }
    }
}

void draw_alignment(std::uint8_t* mod, std::uint8_t* is_func, int size, int cx, int cy) noexcept {
    for (int dy = -2; dy <= 2; ++dy) {
        for (int dx = -2; dx <= 2; ++dx) {
            const int dist = (dx < 0 ? -dx : dx) > (dy < 0 ? -dy : dy) ? (dx < 0 ? -dx : dx)
                                                                       : (dy < 0 ? -dy : dy);
            set_func(mod, is_func, size, cx + dx, cy + dy, dist != 1);
        }
    }
}

void draw_format_bits(std::uint8_t* mod, std::uint8_t* is_func, int size, int mask) noexcept {
    // EC Level M format indicator = 00
    const int data = (0b00 << 3) | (mask & 7);
    int rem = data;
    for (int i = 0; i < 10; ++i) rem = (rem << 1) ^ ((rem >> 9) * 0x537);
    const int bits = ((data << 10) | rem) ^ 0x5412;

    for (int i = 0; i <= 5; ++i) set_func(mod, is_func, size, 8, i, ((bits >> i) & 1) != 0);
    set_func(mod, is_func, size, 8, 7, ((bits >> 6) & 1) != 0);
    set_func(mod, is_func, size, 8, 8, ((bits >> 7) & 1) != 0);
    set_func(mod, is_func, size, 7, 8, ((bits >> 8) & 1) != 0);
    for (int i = 9; i < 15; ++i) set_func(mod, is_func, size, 14 - i, 8, ((bits >> i) & 1) != 0);

    for (int i = 0; i < 8; ++i) set_func(mod, is_func, size, size - 1 - i, 8, ((bits >> i) & 1) != 0);
    for (int i = 8; i < 15; ++i) set_func(mod, is_func, size, 8, size - 15 + i, ((bits >> i) & 1) != 0);
    set_func(mod, is_func, size, 8, size - 8, true);  // always dark module
}

bool mask_bit(int mask, int x, int y) noexcept {
    switch (mask) {
        case 0: return ((x + y) % 2) == 0;
        case 1: return (y % 2) == 0;
        case 2: return (x % 3) == 0;
        case 3: return ((x + y) % 3) == 0;
        case 4: return (((x / 3) + (y / 2)) % 2) == 0;
        case 5: return ((x * y) % 2 + (x * y) % 3) == 0;
        case 6: return (((x * y) % 2 + (x * y) % 3) % 2) == 0;
        default: return (((x + y) % 2 + (x * y) % 3) % 2) == 0;
    }
}

int penalty_score(const std::uint8_t* mod, int size) noexcept {
    int score = 0;
    // Rule 1: runs in rows/cols
    for (int y = 0; y < size; ++y) {
        int run = 1;
        for (int x = 1; x < size; ++x) {
            if (mod[y * size + x] == mod[y * size + x - 1]) {
                ++run;
                if (run == 5) score += 3;
                else if (run > 5) score += 1;
            } else {
                run = 1;
            }
        }
    }
    for (int x = 0; x < size; ++x) {
        int run = 1;
        for (int y = 1; y < size; ++y) {
            if (mod[y * size + x] == mod[(y - 1) * size + x]) {
                ++run;
                if (run == 5) score += 3;
                else if (run > 5) score += 1;
            } else {
                run = 1;
            }
        }
    }
    // Rule 2: 2x2 blocks
    for (int y = 0; y + 1 < size; ++y) {
        for (int x = 0; x + 1 < size; ++x) {
            const std::uint8_t c = mod[y * size + x];
            if (c == mod[y * size + x + 1] && c == mod[(y + 1) * size + x] &&
                c == mod[(y + 1) * size + x + 1]) {
                score += 3;
            }
        }
    }
    // Rule 4: dark balance
    int dark = 0;
    const int total = size * size;
    for (int i = 0; i < total; ++i) dark += mod[i];
    const int k = (dark * 20 / total) - 10;
    score += (k < 0 ? -k : k) * 10;
    return score;
}

}  // namespace

bool encode(const char* text, Code& out) noexcept {
    out = Code{};
    if (text == nullptr) return false;
    const std::size_t len = std::strlen(text);

    // Choose smallest version whose Byte-mode EC-M capacity holds len.
    const VersionSpec* spec = nullptr;
    for (const auto& sp : kSpecs) {
        // 4-bit mode + 8-bit char count (V1..V9) + 8*len data <= total_data_cw * 8
        const int bits_needed = 4 + 8 + static_cast<int>(len) * 8;
        if (bits_needed <= sp.total_data_cw * 8) {
            spec = &sp;
            break;
        }
    }
    if (spec == nullptr) return false;

    std::uint8_t data_cw[kMaxCodewords] = {};
    int bit_len = 0;
    append_bits(data_cw, bit_len, 0b0100, 4);  // Byte mode
    append_bits(data_cw, bit_len, static_cast<std::uint32_t>(len), 8);
    for (std::size_t i = 0; i < len; ++i) {
        append_bits(data_cw, bit_len, static_cast<unsigned char>(text[i]), 8);
    }

    const int cap_bits = spec->total_data_cw * 8;
    const int term = (cap_bits - bit_len) < 4 ? (cap_bits - bit_len) : 4;
    append_bits(data_cw, bit_len, 0, term);
    while (bit_len % 8 != 0) append_bits(data_cw, bit_len, 0, 1);

    int pad_idx = 0;
    while (bit_len < cap_bits) {
        append_bits(data_cw, bit_len, (pad_idx++ & 1) ? 0x11 : 0xEC, 8);
    }

    // Build RS error correction blocks and interleave.
    const int nb = spec->num_blocks_g1;
    const int dpb = spec->data_cw_g1;
    const int epb = spec->ec_cw_per_block;

    std::uint8_t gen[kMaxEc] = {};
    rs_divisor(epb, gen);

    std::uint8_t ec_blocks[4][kMaxEc] = {};
    for (int b = 0; b < nb; ++b) {
        rs_remainder(data_cw + b * dpb, dpb, gen, epb, ec_blocks[b]);
    }

    std::uint8_t all_cw[kMaxCodewords] = {};
    int cw_pos = 0;
    for (int i = 0; i < dpb; ++i) {
        for (int b = 0; b < nb; ++b) all_cw[cw_pos++] = data_cw[b * dpb + i];
    }
    for (int i = 0; i < epb; ++i) {
        for (int b = 0; b < nb; ++b) all_cw[cw_pos++] = ec_blocks[b][i];
    }

    // Prepare function pattern mask on static scratch matrices (keeps ESP32 loopTask stack tiny!).
    const int size = spec->size;
    static std::uint8_t base_mod[kMaxSize * kMaxSize];
    static std::uint8_t is_func[kMaxSize * kMaxSize];
    static std::uint8_t cand[kMaxSize * kMaxSize];
    std::memset(base_mod, 0, sizeof base_mod);
    std::memset(is_func, 0, sizeof is_func);

    // Timing patterns
    for (int i = 0; i < size; ++i) {
        set_func(base_mod, is_func, size, 6, i, (i % 2) == 0);
        set_func(base_mod, is_func, size, i, 6, (i % 2) == 0);
    }
    // Finder patterns
    draw_finder(base_mod, is_func, size, 0, 0);
    draw_finder(base_mod, is_func, size, size - 7, 0);
    draw_finder(base_mod, is_func, size, 0, size - 7);
    // Alignment pattern (Versions 2..6 have single bottom-right alignment center).
    if (spec->align_count > 0) {
        draw_alignment(base_mod, is_func, size, spec->align[0], spec->align[0]);
    }
    // Reserve format areas.
    draw_format_bits(base_mod, is_func, size, 0);

    // Place data/EC bits in zigzag columns.
    const int total_bits = cw_pos * 8;
    int bi = 0;
    for (int right = size - 1; right >= 1; right -= 2) {
        if (right == 6) right = 5;
        for (int vert = 0; vert < size; ++vert) {
            for (int j = 0; j < 2; ++j) {
                const int x = right - j;
                const bool upward = (((right + 1) & 2) == 0);
                const int y = upward ? (size - 1 - vert) : vert;
                if (!is_func[y * size + x] && bi < total_bits) {
                    const bool dark = ((all_cw[bi >> 3] >> (7 - (bi & 7))) & 1u) != 0;
                    base_mod[y * size + x] = dark ? 1 : 0;
                    ++bi;
                }
            }
        }
    }

    // Try all 8 masks and pick the lowest penalty.
    int best_score = 1 << 30;
    for (int mask = 0; mask < 8; ++mask) {
        std::memcpy(cand, base_mod, static_cast<std::size_t>(size * size));
        for (int y = 0; y < size; ++y) {
            for (int x = 0; x < size; ++x) {
                if (!is_func[y * size + x] && mask_bit(mask, x, y)) {
                    cand[y * size + x] ^= 1u;
                }
            }
        }
        draw_format_bits(cand, is_func, size, mask);
        const int sc = penalty_score(cand, size);
        if (sc < best_score) {
            best_score = sc;
            std::memcpy(out.modules, cand, static_cast<std::size_t>(size * size));
        }
    }

    out.version = spec->version;
    out.size = size;
    return true;
}

}  // namespace m5sw::qr
