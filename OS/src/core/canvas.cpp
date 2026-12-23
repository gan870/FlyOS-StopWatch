#include "core/canvas.hpp"

namespace m5sw::render {

Color mix(Color a, Color b, std::uint8_t t) noexcept {
    auto lerp = [t](std::uint8_t x, std::uint8_t y) {
        return static_cast<std::uint8_t>((static_cast<int>(x) * (255 - t) + static_cast<int>(y) * t +
                                          127) /
                                         255);
    };
    return Color{lerp(a.a, b.a), lerp(a.r, b.r), lerp(a.g, b.g), lerp(a.b, b.b)};
}

}  // namespace m5sw::render
