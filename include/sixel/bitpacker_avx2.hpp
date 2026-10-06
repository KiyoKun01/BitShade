#pragma once

#include <cstdint>

namespace sixelcinema::sixel {

class BitpackerAVX2 {
public:
    /**
     * @brief Pack 6 rows of indexed pixels for target color C into Sixel ASCII characters using AVX2.
     * @param rows Pointers to the 6 rows of 8-bit indexed pixels.
     * @param target_color Palette index C to extract.
     * @param width Width in columns.
     * @param out_chars Output buffer for Sixel ASCII characters (size >= width).
     * @return Index of the last non-zero (non-'?') character + 1, or 0 if no pixels matched.
     */
    static uint32_t packBandColor(
        const uint8_t* const rows[6],
        uint8_t target_color,
        uint32_t width,
        char* out_chars
    );
};

} // namespace sixelcinema::sixel
