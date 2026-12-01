#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace sixelcinema::sixel {

enum class DitherMode {
    BlueNoise,   // Christoph Peters 64x64x3 RGB Void-and-Cluster (Chafa default, filmic & smooth)
    Bayer,       // 8x8 Ordered Bayer matrix
    None         // Direct nearest-neighbor quantization (Zero Noise, actual-player mode)
};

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
     * @brief Color and luminance metrics extracted from a fast subsampled frame pass.
     */
    struct FrameColorMetrics {
        bool has_color{false};
        bool valid_range{false};
        uint8_t max_val{0};
        uint8_t max_chroma{0};
        float mean_r{0.0f};
        float mean_g{0.0f};
        float mean_b{0.0f};
    };

    /**
     * @brief Performs ultra-fast (sub-microsecond) subsampled frame analysis for dynamic palette adaptation.
     */
    static FrameColorMetrics analyzeFrame(const uint8_t* rgb_data, uint32_t width, uint32_t height) noexcept;

    /**
     * @brief Whether the current active palette contains chromatic colors (true) or is monochrome/grayscale (false).
     */
    [[nodiscard]] inline bool hasColor() const noexcept {
        return m_has_color;
    }

    /**
     * @brief Maximum RGB channel brightness in the current active palette.
     */
    [[nodiscard]] inline uint8_t getMaxVal() const noexcept {
        return m_max_val;
    }

    /**
     * @brief Maximum chroma (saturation) in the current active palette.
     */
    [[nodiscard]] inline uint8_t getMaxChroma() const noexcept {
        return m_max_chroma;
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

    /**
     * @brief Reusable scratch buffers for zero-allocation 24-bit per-strip quantization.
     */
    struct QuantizeScratch {
        std::vector<uint64_t> hash_table;
        std::vector<uint64_t> cache;
        std::vector<uint64_t> work_colors; // packed RGB + count
        std::vector<uint32_t> work_slots;
    };

    /**
     * @brief Quantize a horizontal RGB24 strip into an optimal <=256-color 24-bit palette
     *        and map all pixels directly in 24-bit RGB space (no 5-bit LUT loss).
     * @return Number of active palette colors populated in out_palette [1..256].
     */
    static uint32_t quantizeStrip24Bit(
        const uint8_t* rgb_strip,
        uint32_t width,
        uint32_t strip_height,
        RGBColor out_palette[kNumColors],
        uint8_t* indexed_out,
        QuantizeScratch& scratch,
        DitherMode dither_mode = DitherMode::None,
        int32_t spread = 0,
        uint32_t y_offset = 0
    );

    /**
     * @brief Append Sixel palette register definitions (#id;2;r%;g%;b%) to output buffer.
     */
    static void appendSixelHeader(const RGBColor* colors, uint32_t count, std::string& out);

private:
    RGBColor m_colors[kNumColors];
    uint8_t m_lut[32][32][32]; // 32KB 3D lookup table
    std::string m_sixel_header;
    bool m_has_color{true};
    uint8_t m_max_val{255};
    uint8_t m_max_chroma{255};

    void initializeXterm256();
    void buildLookupTable();
    void generateSixelHeader();
};

} // namespace sixelcinema::sixel
