#pragma once

#include "sixel/palette.hpp"
#include "sixel/bayer_dither.hpp"
#include <cstdint>
#include <string>
#include <vector>

namespace bitshade::sixel {

class SixelEncoder {
public:
    explicit SixelEncoder(const Palette& palette);

    /**
     * @brief Encode an 8-bit indexed image into a Sixel escape sequence.
     * @param indexed_data 8-bit palette indices (width * height bytes).
     * @param width Width of image in pixels.
     * @param height Height of image in pixels.
     * @param output Destination string buffer (reused).
     * @param emit_palette Whether to include palette definition header.
     * @param use_synchronized_update Whether to wrap in DEC 2026 (\033[?2026h ... \033[?2026l).
     * @param use_delta Whether to skip 6px bands matching the previous indexed frame.
     */
    void encodeIndexed(
        const uint8_t* indexed_data,
        uint32_t width,
        uint32_t height,
        std::string& output,
        bool emit_palette = true,
        bool use_synchronized_update = true,
        bool use_delta = false
    );

    /**
     * @brief Dither an RGB24 frame using the active 8-bit palette and encode to Sixel.
     */
    void encodeRGB(
        const uint8_t* rgb_data,
        uint32_t width,
        uint32_t height,
        std::string& output,
        bool emit_palette = true,
        bool use_synchronized_update = true,
        bool use_delta = false,
        DitherMode dither_mode = DitherMode::BlueNoise
    );

    /**
     * @brief Encode an RGB24 frame into Sliced Multi-Palette Sixel (independent <=256-color
     *        palette per cell-aligned strip derived from RGB24 within Sixel's 0-100% RGB range).
     * @param use_strip_cache Skip re-quantizing and re-transmitting horizontal strips whose RGB
     *        bytes are identical to the previous encoded frame.
     */
    void encodeRGB24Sixel(
        const uint8_t* rgb_data,
        uint32_t width,
        uint32_t height,
        std::string& output,
        bool use_synchronized_update = true,
        DitherMode dither_mode = DitherMode::None,
        uint32_t cell_height = 20,
        bool use_strip_cache = false
    );

    /**
     * @brief Reset temporal inter-frame caches (e.g. after seek, resize, or palette change).
     */
    void resetDelta() noexcept {
        m_has_prev_frame = false;
        m_has_prev_rgb = false;
    }

private:
    const Palette& m_palette;
    std::vector<uint8_t> m_indexed_scratch;
    std::vector<char> m_band_chars_scratch;
    Palette::QuantizeScratch m_quant_scratch;
    std::vector<uint8_t> m_dummy_row_scratch;

    // Inter-frame indexed band cache
    bool m_has_prev_frame{false};
    std::vector<uint8_t> m_prev_indexed;

    // Inter-frame RGB strip cache for sliced multi-palette encoding
    bool m_has_prev_rgb{false};
    uint32_t m_prev_rgb_w{0};
    uint32_t m_prev_rgb_h{0};
    uint32_t m_prev_cell_height{0};
    DitherMode m_prev_dither{DitherMode::None};
    std::vector<uint8_t> m_prev_rgb;

    void appendRLE(const char* chars, uint32_t length, std::string& out);
    void appendBandData(
        const uint8_t* indexed_data,
        uint32_t width,
        uint32_t height,
        uint32_t max_colors,
        std::string& output,
        bool delta_active
    );
};

} // namespace bitshade::sixel
