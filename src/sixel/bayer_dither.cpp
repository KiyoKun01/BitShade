#include "sixel/bayer_dither.hpp"
#include "sixel/blue_noise.hpp"

#include <algorithm>

namespace sixelcinema::sixel {

static const uint8_t kBayer8x8[8][8] = {
    {  0, 32,  8, 40,  2, 34, 10, 42 },
    { 48, 16, 56, 24, 50, 18, 58, 26 },
    { 12, 44,  4, 36, 14, 46,  6, 38 },
    { 60, 28, 52, 20, 62, 30, 54, 22 },
    {  3, 35, 11, 43,  1, 33,  9, 41 },
    { 51, 19, 59, 27, 49, 17, 57, 25 },
    { 15, 47,  7, 39, 13, 45,  5, 37 },
    { 63, 31, 55, 23, 61, 29, 53, 21 }
};

void BayerDither::ditherAndIndex(
    const uint8_t* rgb_data,
    uint8_t* indexed_out,
    uint32_t width,
    uint32_t height,
    const Palette& palette,
    DitherMode mode,
    int32_t spread
) {
    if (spread <= 0) {
        spread = (mode == DitherMode::BlueNoise) ? 6 : 8;
    }

    if (mode == DitherMode::BlueNoise) {
        // High-Quality Blue Noise Dithering (Chafa reference: Christoph Peters 64x64x3 RGB)
        for (uint32_t y = 0; y < height; ++y) {
            uint32_t y_wrap = (y & 63) * 64;
            const uint8_t* noise_r_row = kBlueNoiseRGB + y_wrap;
            const uint8_t* noise_g_row = kBlueNoiseRGB + 4096 + y_wrap;
            const uint8_t* noise_b_row = kBlueNoiseRGB + 8192 + y_wrap;

            const uint8_t* in_row = rgb_data + (y * width * 3);
            uint8_t* out_row = indexed_out + (y * width);

            for (uint32_t x = 0; x < width; ++x) {
                uint32_t x_wrap = (x & 63);

                int32_t nr = static_cast<int32_t>(noise_r_row[x_wrap]) - 128;
                int32_t ng = static_cast<int32_t>(noise_g_row[x_wrap]) - 128;
                int32_t nb = static_cast<int32_t>(noise_b_row[x_wrap]) - 128;

                int32_t r = static_cast<int32_t>(in_row[x * 3 + 0]) + (nr * spread) / 128;
                int32_t g = static_cast<int32_t>(in_row[x * 3 + 1]) + (ng * spread) / 128;
                int32_t b = static_cast<int32_t>(in_row[x * 3 + 2]) + (nb * spread) / 128;

                uint8_t r_clamped = static_cast<uint8_t>(std::clamp(r, 0, 255));
                uint8_t g_clamped = static_cast<uint8_t>(std::clamp(g, 0, 255));
                uint8_t b_clamped = static_cast<uint8_t>(std::clamp(b, 0, 255));

                out_row[x] = palette.quantize(r_clamped, g_clamped, b_clamped);
            }
        }
    } else if (mode == DitherMode::Bayer) {
        // Classic 8x8 Ordered Bayer Matrix
        for (uint32_t y = 0; y < height; ++y) {
            const uint8_t* bayer_row = kBayer8x8[y & 7];
            const uint8_t* in_row = rgb_data + (y * width * 3);
            uint8_t* out_row = indexed_out + (y * width);

            for (uint32_t x = 0; x < width; ++x) {
                int32_t bayer_val = bayer_row[x & 7];
                int32_t offset = ((bayer_val - 32) * spread) / 32;

                int32_t r = static_cast<int32_t>(in_row[x * 3 + 0]) + offset;
                int32_t g = static_cast<int32_t>(in_row[x * 3 + 1]) + offset;
                int32_t b = static_cast<int32_t>(in_row[x * 3 + 2]) + offset;

                uint8_t r_clamped = static_cast<uint8_t>(std::clamp(r, 0, 255));
                uint8_t g_clamped = static_cast<uint8_t>(std::clamp(g, 0, 255));
                uint8_t b_clamped = static_cast<uint8_t>(std::clamp(b, 0, 255));

                out_row[x] = palette.quantize(r_clamped, g_clamped, b_clamped);
            }
        }
    } else {
        // Direct nearest-neighbor quantization (no dither)
        for (uint32_t y = 0; y < height; ++y) {
            const uint8_t* in_row = rgb_data + (y * width * 3);
            uint8_t* out_row = indexed_out + (y * width);

            for (uint32_t x = 0; x < width; ++x) {
                out_row[x] = palette.quantize(in_row[x * 3 + 0], in_row[x * 3 + 1], in_row[x * 3 + 2]);
            }
        }
    }
}

const int8_t* BayerDither::getBayerMatrix8x8() {
    return reinterpret_cast<const int8_t*>(kBayer8x8);
}

} // namespace sixelcinema::sixel
