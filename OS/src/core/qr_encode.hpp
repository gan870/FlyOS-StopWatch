// qr_encode.hpp - Lightweight dependency-free ISO/IEC 18004 QR Code encoder (Versions 1..6, EC-M)
#pragma once

#include <cstddef>
#include <cstdint>

namespace m5sw::qr {

// Max matrix dimension for Version 6: 4 * 6 + 17 = 41.
inline constexpr int kMaxSize = 41;

struct Code {
    int version = 0;
    int size = 0;                               // modules per side (21..41)
    std::uint8_t modules[kMaxSize * kMaxSize];  // 1 = dark, 0 = light

    bool at(int x, int y) const noexcept {
        if (x < 0 || y < 0 || x >= size || y >= size) return false;
        return modules[y * size + x] != 0;
    }
};

// Encode UTF-8/ASCII bytes into a Byte-mode QR code (EC Level M).
// Supports payloads up to 106 bytes (Version 6-M).
bool encode(const char* text, Code& out) noexcept;

}  // namespace m5sw::qr
