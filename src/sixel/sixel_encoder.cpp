#include "sixel/sixel_encoder.hpp"
#include "sixel/bayer_dither.hpp"
#include "sixel/bitpacker_avx2.hpp"

#include <cstring>
#include <algorithm>

namespace sixelcinema::sixel {

static inline char* fast_utoa(uint32_t val, char* buf) {
    if (val < 10) {
        *buf++ = static_cast<char>('0' + val);
    } else if (val < 100) {
        *buf++ = static_cast<char>('0' + (val / 10));
        *buf++ = static_cast<char>('0' + (val % 10));
    } else if (val < 1000) {
        *buf++ = static_cast<char>('0' + (val / 100));
        *buf++ = static_cast<char>('0' + ((val / 10) % 10));
        *buf++ = static_cast<char>('0' + (val % 10));
    } else {
        *buf++ = static_cast<char>('0' + (val / 1000));
        *buf++ = static_cast<char>('0' + ((val / 100) % 10));
        *buf++ = static_cast<char>('0' + ((val / 10) % 10));
        *buf++ = static_cast<char>('0' + (val % 10));
    }
    return buf;
}

SixelEncoder::SixelEncoder(const Palette& palette)
    : m_palette(palette) {}

void SixelEncoder::appendRLE(const char* chars, uint32_t length, std::string& out) {
    if (length == 0) return;

    char num_buf[16];
    uint32_t i = 0;

    while (i < length) {
        char c = chars[i];
        uint32_t run = 1;
        while (i + run < length && chars[i + run] == c) {
            ++run;
        }

        if (run >= 3) {
            out.push_back('!');
            char* end = fast_utoa(run, num_buf);
            out.append(num_buf, static_cast<size_t>(end - num_buf));
            out.push_back(c);
        } else if (run == 2) {
            out.push_back(c);
            out.push_back(c);
        } else {
            out.push_back(c);
        }

        i += run;
    }
}

void SixelEncoder::encodeIndexed(
    const uint8_t* indexed_data,
    uint32_t width,
    uint32_t height,
    std::string& output,
    bool emit_palette,
    bool use_synchronized_update,
    bool use_delta
) {
    if (m_band_chars_scratch.size() < width) {
        m_band_chars_scratch.resize(width + 64);
    }

    output.clear();
    if (output.capacity() < 512 * 1024) {
        output.reserve(1024 * 1024);
    }

    if (use_synchronized_update) {
        output.append("\033[?2026h\033[H");
    }

    // P2=1 specifies transparent background (do not flood canvas with default color)
    output.append("\033P0;1;8q");

    // Emit explicit raster attributes: "pan;pad;ph;pv
    // This tells terminal emulators (Windows Terminal, mintty, Foot, etc.) the exact image dimensions
    output.append("\"1;1;");
    char dim_buf[16];
    char* end_w = fast_utoa(width, dim_buf);
    output.append(dim_buf, static_cast<size_t>(end_w - dim_buf));
    output.push_back(';');
    char* end_h = fast_utoa(height, dim_buf);
    output.append(dim_buf, static_cast<size_t>(end_h - dim_buf));

    if (emit_palette) {
        output.append(m_palette.getSixelPaletteHeader());
    } else {
        output.append("#0");
    }

    const uint32_t num_bands = (height + 5) / 6;
    std::vector<uint8_t> dummy_row(width, 0);
    char color_id_buf[16];

    size_t total_pixels = static_cast<size_t>(width) * height;
    bool delta_active = use_delta && m_has_prev_frame && (m_prev_indexed.size() == total_pixels);

    for (uint32_t b = 0; b < num_bands; ++b) {
        const uint8_t* rows[6];
        uint32_t active_rows = 0;
        for (uint32_t k = 0; k < 6; ++k) {
            uint32_t y = b * 6 + k;
            if (y < height) {
                rows[k] = indexed_data + (y * width);
                active_rows++;
            } else {
                rows[k] = dummy_row.data();
            }
        }

        // Delta check: if all rows in this band match previous frame, skip entire band!
        if (delta_active) {
            bool band_identical = true;
            for (uint32_t k = 0; k < active_rows; ++k) {
                uint32_t y = b * 6 + k;
                if (std::memcmp(rows[k], m_prev_indexed.data() + (y * width), width) != 0) {
                    band_identical = false;
                    break;
                }
            }
            if (band_identical) {
                // Leap down 6 vertical pixels instantaneously
                output.push_back('-');
                continue;
            }
        }

        // Identify active colors in this 6-row band
        bool color_present[Palette::kNumColors] = {false};
        for (uint32_t k = 0; k < active_rows; ++k) {
            const uint8_t* r = rows[k];
            for (uint32_t x = 0; x < width; ++x) {
                color_present[r[x]] = true;
            }
        }

        bool band_has_content = false;
        for (uint32_t c = 0; c < Palette::kNumColors; ++c) {
            if (!color_present[c]) continue;

            uint32_t active_len = BitpackerAVX2::packBandColor(
                rows,
                static_cast<uint8_t>(c),
                width,
                m_band_chars_scratch.data()
            );

            if (active_len > 0) {
                output.push_back('#');
                char* end = fast_utoa(c, color_id_buf);
                output.append(color_id_buf, static_cast<size_t>(end - color_id_buf));

                appendRLE(m_band_chars_scratch.data(), active_len, output);
                output.push_back('$');
                band_has_content = true;
            }
        }

        if (band_has_content && output.back() == '$') {
            output.back() = '-'; // Replace last carriage return with line feed
        } else {
            output.push_back('-');
        }
    }

    output.append("\033\\");

    if (use_synchronized_update) {
        output.append("\033[?2026l");
    }

    // Update temporal cache
    if (use_delta) {
        if (m_prev_indexed.size() != total_pixels) {
            m_prev_indexed.resize(total_pixels);
        }
        std::memcpy(m_prev_indexed.data(), indexed_data, total_pixels);
        m_has_prev_frame = true;
    }
}

void SixelEncoder::encodeRGB(
    const uint8_t* rgb_data,
    uint32_t width,
    uint32_t height,
    std::string& output,
    bool emit_palette,
    bool use_synchronized_update,
    bool use_delta,
    DitherMode dither_mode
) {
    size_t indexed_size = static_cast<size_t>(width) * height;
    if (m_indexed_scratch.size() < indexed_size) {
        m_indexed_scratch.resize(indexed_size);
    }

    BayerDither::ditherAndIndex(
        rgb_data,
        m_indexed_scratch.data(),
        width,
        height,
        m_palette,
        dither_mode
    );

    encodeIndexed(
        m_indexed_scratch.data(),
        width,
        height,
        output,
        emit_palette,
        use_synchronized_update,
        use_delta
    );
}

} // namespace sixelcinema::sixel
