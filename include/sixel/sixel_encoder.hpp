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
     * @param output Destination string buffer (pre-allocated).
     * @param emit_palette Whether to include palette definition header (usually true on first frame).
     * @param use_synchronized_update Whether to wrap in DEC 2026 (\033[?2026h ... \033[?2026l).
     * @param use_delta Whether to apply temporal delta-band skipping (Delta Sixel).
     */
    void encodeIndexed(
        const uint8_t* indexed_data,
        uint32_t width,
        uint32_t height,
        std::string& output,
        bool emit_palette = true,
        bool use_synchronized_update = true,
        bool use_delta = true
    );

    /**
     * @brief Convenience function to dither RGB24 frame and encode directly to Sixel.
     */
    void encodeRGB(
        const uint8_t* rgb_data,
        uint32_t width,
        uint32_t height,
        std::string& output,
        bool emit_palette = true,
        bool use_synchronized_update = true,
        bool use_delta = true,
        DitherMode dither_mode = DitherMode::BlueNoise
    );

    /**
     * @brief Encode RGB24 frame into 24-bit Sliced Sixel (independent <=256-color palette per 60px strip),
     *        preserving full HD pixel resolution and >45-50 dB TrueColor fidelity with zero dither noise.
     */
    void encodeRGB24Sixel(
        const uint8_t* rgb_data,
        uint32_t width,
        uint32_t height,
        std::string& output,
        bool use_synchronized_update = true,
        DitherMode dither_mode = DitherMode::None,
        uint32_t cell_height = 20
    );

    /**
     * @brief Reset temporal inter-frame reference (e.g. after seek or scene change).
     */
    void resetDelta() noexcept { m_has_prev_frame = false; }

private:
    const Palette& m_palette;
    std::vector<uint8_t> m_indexed_scratch;
    std::vector<char> m_band_chars_scratch;
    Palette::QuantizeScratch m_quant_scratch;
    std::vector<uint8_t> m_dummy_row_scratch;

    // Delta-band temporal cache
    bool m_has_prev_frame{false};
    std::vector<uint8_t> m_prev_indexed;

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
