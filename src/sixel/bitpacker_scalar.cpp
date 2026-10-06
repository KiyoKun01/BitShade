#include "sixel/bitpacker_scalar.hpp"

namespace sixelcinema::sixel {

uint32_t BitpackerScalar::packBandColor(
    const uint8_t* const rows[6],
    uint8_t target_color,
    uint32_t width,
    char* out_chars
) {
    int32_t last_active_col = -1;

    for (uint32_t x = 0; x < width; ++x) {
        uint8_t bits = 0;
        if (rows[0][x] == target_color) bits |= (1 << 0);
        if (rows[1][x] == target_color) bits |= (1 << 1);
        if (rows[2][x] == target_color) bits |= (1 << 2);
        if (rows[3][x] == target_color) bits |= (1 << 3);
        if (rows[4][x] == target_color) bits |= (1 << 4);
        if (rows[5][x] == target_color) bits |= (1 << 5);

        if (bits != 0) {
            last_active_col = static_cast<int32_t>(x);
        }
        out_chars[x] = static_cast<char>(63 + bits);
    }

    return last_active_col >= 0 ? static_cast<uint32_t>(last_active_col + 1) : 0;
}

} // namespace sixelcinema::sixel
