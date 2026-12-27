#pragma once

#include <array>
#include <cstdint>

namespace aum {

// ARGB pixels for the small status icon, independent of themes and file paths.
inline constexpr int iconSize = 32;
inline constexpr auto iconPixels = [] {
    std::array<std::uint32_t, std::size_t{iconSize} * iconSize> pixels{};
    for (int y = 1; y < 31; ++y) {
        for (int x = 1; x < 31; ++x) {
            const int dx = x < 8 ? 8 - x : (x > 23 ? x - 23 : 0);
            const int dy = y < 8 ? 8 - y : (y > 23 ? y - 23 : 0);
            if (dx * dx + dy * dy > 49) {
                continue;
            }
            const bool bar = y < 25 && ((x >= 6 && x <= 10 && y >= 17) ||
                                       (x >= 14 && x <= 18 && y >= 7) ||
                                       (x >= 22 && x <= 26 && y >= 12));
            pixels[y * iconSize + x] = bar ? 0xffffffffu : 0xff096cb5u;
        }
    }
    return pixels;
}();

} // namespace aum
