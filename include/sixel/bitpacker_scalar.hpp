#pragma once

#include <cstdint>

namespace sixelcinema::sixel {

class BitpackerScalar {
public:
    /**
     * @brief Portable scalar implementation of 6-row Sixel bitplane packing.
     */
    static uint32_t packBandColor(
        const uint8_t* const rows[6],
        uint8_t target_color,
        uint32_t width,
        char* out_chars
    );
};

} // namespace sixelcinema::sixel
