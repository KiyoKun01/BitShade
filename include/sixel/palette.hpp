#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace sixelcinema::sixel {

struct RGBColor {
    uint8_t r{0};
    uint8_t g{0};
    uint8_t b{0};
};

class Palette {
public:
    static constexpr uint32_t kNumColors = 256;
    static constexpr uint32_t kAnsiColors = 16;       // 16 ANSI system colors (Chafa reference)
    static constexpr uint32_t kCubeColors = 216;      // 6x6x6 RGB cube
    static constexpr uint32_t kGrayscaleColors = 24;  // Grayscale ramp

    Palette();

    /**
     * @brief Fast quantization of RGB pixel into 8-bit palette index via 3D LUT.
     */
    [[nodiscard]] inline uint8_t quantize(uint8_t r, uint8_t g, uint8_t b) const noexcept {
        return m_lut[r >> 3][g >> 3][b >> 3];
    }

    /**
     * @brief Access the color definition for a given palette index.
     */
    [[nodiscard]] const RGBColor& getColor(uint8_t index) const noexcept {
        return m_colors[index];
    }

    /**
     * @brief Returns the pre-formatted Sixel escape sequence for palette definition.
     */
    [[nodiscard]] const std::string& getSixelPaletteHeader() const noexcept {
        return m_sixel_header;
    }

    /**
     * @brief Build an adaptive palette from an RGB24 frame using Variance-Weighted Box Splitting.
     * @return true if frame had sufficient color entropy and palette was built; false if frame was dark/flat.
     */
    bool buildAdaptivePalette(const uint8_t* rgb_data, uint32_t width, uint32_t height);

    /**
     * @brief Reset palette to standard Chafa XTerm-256 color table.
     */
    void resetToXterm256();

private:
    RGBColor m_colors[kNumColors];
    uint8_t m_lut[32][32][32]; // 32KB 3D lookup table
    std::string m_sixel_header;

    void initializeXterm256();
    void buildLookupTable();
    void generateSixelHeader();
};

} // namespace sixelcinema::sixel
