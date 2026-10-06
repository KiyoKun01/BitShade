#pragma once

#include "sixel/palette.hpp"
#include <cstdint>

namespace sixelcinema::sixel {

enum class DitherMode {
    BlueNoise,   // Christoph Peters 64x64x3 RGB Void-and-Cluster (Chafa default, filmic & smooth)
    Bayer,       // 8x8 Ordered Bayer matrix
    None         // Direct nearest-neighbor quantization
};

class BayerDither {
public:
    static constexpr uint32_t kBayerSize = 8;
    static constexpr uint32_t kBlueNoiseDim = 64;

    /**
     * @brief Dither an RGB24 image and map it to an 8-bit indexed buffer.
     * @param rgb_data Pointer to contiguous RGB24 input pixels (3 bytes per pixel).
     * @param indexed_out Pointer to output buffer for 8-bit palette indices (1 byte per pixel).
     * @param width Width of image in pixels.
     * @param height Height of image in pixels.
     * @param palette Reference to the master Palette with 3D LUT.
     * @param mode Dithering mode (default: None for crisp, zero-noise exact colors).
     * @param spread Dither intensity spread.
     */
    static void ditherAndIndex(
        const uint8_t* rgb_data,
        uint8_t* indexed_out,
        uint32_t width,
        uint32_t height,
        const Palette& palette,
        DitherMode mode = DitherMode::None,
        int32_t spread = 0
    );

    /**
     * @brief Get the standard 8x8 Bayer threshold matrix.
     */
    static const int8_t* getBayerMatrix8x8();
};

} // namespace sixelcinema::sixel
