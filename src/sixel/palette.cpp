#include "sixel/palette.hpp"

#include <cmath>
#include <sstream>
#include <algorithm>
#include <vector>
#include <array>

namespace sixelcinema::sixel {

// =========================================================================
// Oklab Perceptual Color Space (Björn Ottosson, 2020)
// Provides state-of-the-art perceptual uniform color matching.
// =========================================================================
struct OklabColor {
    float L{0.0f};
    float a{0.0f};
    float b{0.0f};
};

static inline float srgbToLinear(uint8_t c) {
    float v = c / 255.0f;
    return (v <= 0.04045f) ? (v / 12.92f) : std::pow((v + 0.055f) / 1.055f, 2.4f);
}

static inline OklabColor rgbToOklab(uint8_t r, uint8_t g, uint8_t b) {
    float lr = srgbToLinear(r);
    float lg = srgbToLinear(g);
    float lb = srgbToLinear(b);

    float l = 0.4122214708f * lr + 0.5363325363f * lg + 0.0514459929f * lb;
    float m = 0.2119034982f * lr + 0.6806995451f * lg + 0.1073969566f * lb;
    float s = 0.0883024619f * lr + 0.2817188376f * lg + 0.6299787005f * lb;

    float l_ = std::cbrt(l);
    float m_ = std::cbrt(m);
    float s_ = std::cbrt(s);

    return {
        0.2104542553f * l_ + 0.7936177850f * m_ - 0.0040720468f * s_,
        1.9779984951f * l_ - 2.4285922050f * m_ + 0.4505937099f * s_,
        0.0259040371f * l_ + 0.7827717662f * m_ - 0.8086757660f * s_
    };
}

static inline float oklabDistanceSq(const OklabColor& c1, const OklabColor& c2) {
    float dL = c1.L - c2.L;
    float da = c1.a - c2.a;
    float db = c1.b - c2.b;
    // Human perception is ~2x more sensitive to luminance variations than chroma
    return (dL * dL * 2.2f) + (da * da) + (db * db);
}

Palette::Palette() {
    initializeXterm256();
    buildLookupTable();
    generateSixelHeader();
}

void Palette::initializeXterm256() {
    // 1. 16 System ANSI Colors (Chafa & XTerm reference)
    const RGBColor ansi_16[kAnsiColors] = {
        {0, 0, 0},       // 0: Black
        {128, 0, 0},     // 1: Dark Red
        {0, 112, 0},     // 2: Dark Green
        {112, 112, 0},   // 3: Dark Yellow
        {0, 0, 112},     // 4: Dark Blue
        {112, 0, 112},   // 5: Dark Magenta
        {0, 112, 112},   // 6: Dark Cyan
        {192, 192, 192}, // 7: Light Gray
        {64, 64, 64},    // 8: Dark Gray
        {255, 0, 0},     // 9: Bright Red
        {0, 255, 0},     // 10: Bright Green
        {255, 255, 0},   // 11: Bright Yellow
        {0, 0, 255},     // 12: Bright Blue
        {255, 0, 255},   // 13: Bright Magenta
        {0, 255, 255},   // 14: Bright Cyan
        {255, 255, 255}  // 15: Bright White
    };
    for (uint32_t i = 0; i < kAnsiColors; ++i) {
        m_colors[i] = ansi_16[i];
    }

    // 2. 216 Color Cube (6x6x6) with standard levels: 0, 95, 135, 175, 215, 255
    const uint8_t cube_levels[6] = {0, 95, 135, 175, 215, 255};
    uint32_t idx = 16;
    for (uint32_t r = 0; r < 6; ++r) {
        for (uint32_t g = 0; g < 6; ++g) {
            for (uint32_t b = 0; b < 6; ++b) {
                m_colors[idx++] = {cube_levels[r], cube_levels[g], cube_levels[b]};
            }
        }
    }

    // 3. 24 Grayscale Levels: 8, 18, 28, ..., 238
    for (uint32_t i = 0; i < kGrayscaleColors; ++i) {
        uint8_t val = static_cast<uint8_t>(8 + 10 * i);
        m_colors[idx++] = {val, val, val};
    }
}

struct CellOklabTable {
    OklabColor cells[32][32][32];
    CellOklabTable() {
        for (uint32_t r5 = 0; r5 < 32; ++r5) {
            uint8_t r = static_cast<uint8_t>((r5 << 3) | 4);
            for (uint32_t g5 = 0; g5 < 32; ++g5) {
                uint8_t g = static_cast<uint8_t>((g5 << 3) | 4);
                for (uint32_t b5 = 0; b5 < 32; ++b5) {
                    uint8_t b = static_cast<uint8_t>((b5 << 3) | 4);
                    cells[r5][g5][b5] = rgbToOklab(r, g, b);
                }
            }
        }
    }
};

static const CellOklabTable s_cell_oklab;

void Palette::buildLookupTable() {
    // Precompute Oklab coordinates for all 256 palette colors
    OklabColor pal_oklab[kNumColors];
    for (uint32_t i = 0; i < kNumColors; ++i) {
        pal_oklab[i] = rgbToOklab(m_colors[i].r, m_colors[i].g, m_colors[i].b);
    }

    // Populate 32KB 3D LUT (32x32x32 cells covering 5-bit RGB space)
    for (uint32_t r5 = 0; r5 < 32; ++r5) {
        for (uint32_t g5 = 0; g5 < 32; ++g5) {
            for (uint32_t b5 = 0; b5 < 32; ++b5) {
                const auto& cell_col = s_cell_oklab.cells[r5][g5][b5];
                float best_dist = 1e9f;
                uint8_t best_idx = 0;

                for (uint32_t i = 0; i < kNumColors; ++i) {
                    float dist = oklabDistanceSq(cell_col, pal_oklab[i]);
                    if (dist < best_dist) {
                        best_dist = dist;
                        best_idx = static_cast<uint8_t>(i);
                    }
                }
                m_lut[r5][g5][b5] = best_idx;
            }
        }
    }

    // Exact color mapping: ensure palette colors map exactly to their register
    for (uint32_t i = 0; i < kNumColors; ++i) {
        m_lut[m_colors[i].r >> 3][m_colors[i].g >> 3][m_colors[i].b >> 3] = static_cast<uint8_t>(i);
    }
}

void Palette::generateSixelHeader() {
    std::string header;
    header.reserve(kNumColors * 24 + 16);

    for (uint32_t i = 0; i < kNumColors; ++i) {
        // Sixel RGB components range from 0 to 100 percent
        uint32_t r_pct = (static_cast<uint32_t>(m_colors[i].r) * 100 + 127) / 255;
        uint32_t g_pct = (static_cast<uint32_t>(m_colors[i].g) * 100 + 127) / 255;
        uint32_t b_pct = (static_cast<uint32_t>(m_colors[i].b) * 100 + 127) / 255;

        header += "#" + std::to_string(i) + ";2;" +
                  std::to_string(r_pct) + ";" +
                  std::to_string(g_pct) + ";" +
                  std::to_string(b_pct);
    }

    // Always reset active color register to 0 (Pure Black)
    header += "#0";
    m_sixel_header = std::move(header);
}

void Palette::resetToXterm256() {
    initializeXterm256();
    buildLookupTable();
    generateSixelHeader();
}

// =========================================================================
// Variance-Weighted Box Splitting (Chafa / Wu Reference)
// Produces exact, true-to-life colors without banding or color distortion.
// =========================================================================
struct ColorBox {
    uint32_t start_idx{0};
    uint32_t end_idx{0};
    uint8_t r_min{255}, r_max{0};
    uint8_t g_min{255}, g_max{0};
    uint8_t b_min{255}, b_max{0};
    uint64_t score{0}; // Population variance weight

    void update(const std::vector<RGBColor>& data) {
        r_min = g_min = b_min = 255;
        r_max = g_max = b_max = 0;
        for (uint32_t i = start_idx; i < end_idx; ++i) {
            const auto& c = data[i];
            if (c.r < r_min) r_min = c.r;
            if (c.r > r_max) r_max = c.r;
            if (c.g < g_min) g_min = c.g;
            if (c.g > g_max) g_max = c.g;
            if (c.b < b_min) b_min = c.b;
            if (c.b > b_max) b_max = c.b;
        }
        uint32_t count = end_idx - start_idx;
        uint32_t dr = r_max - r_min;
        uint32_t dg = g_max - g_min;
        uint32_t db = b_max - b_min;
        score = static_cast<uint64_t>(count) * (dr * dr + dg * dg + db * db);
    }
};

bool Palette::buildAdaptivePalette(const uint8_t* rgb_data, uint32_t width, uint32_t height) {
    if (!rgb_data || width == 0 || height == 0) return false;

    // 1. Subsample up to 32,768 pixels evenly across the frame
    constexpr uint32_t kMaxSamples = 32768;
    uint32_t total_pixels = width * height;
    uint32_t step = std::max(1u, total_pixels / kMaxSamples);

    std::vector<RGBColor> samples;
    samples.reserve(kMaxSamples + 64);

    uint64_t sum_sq_r = 0, sum_sq_g = 0, sum_sq_b = 0;
    uint64_t sum_r = 0, sum_g = 0, sum_b = 0;

    for (uint32_t i = 0; i < total_pixels; i += step) {
        uint8_t r = rgb_data[i * 3 + 0];
        uint8_t g = rgb_data[i * 3 + 1];
        uint8_t b = rgb_data[i * 3 + 2];
        samples.push_back({r, g, b});

        sum_r += r; sum_g += g; sum_b += b;
        sum_sq_r += static_cast<uint64_t>(r) * r;
        sum_sq_g += static_cast<uint64_t>(g) * g;
        sum_sq_b += static_cast<uint64_t>(b) * b;
    }

    if (samples.empty()) return false;

    // Check color entropy: skip pure black or single-color flat fade-in frames
    size_t n = samples.size();
    double mean_r = static_cast<double>(sum_r) / n;
    double mean_g = static_cast<double>(sum_g) / n;
    double mean_b = static_cast<double>(sum_b) / n;
    double var_r = (static_cast<double>(sum_sq_r) / n) - (mean_r * mean_r);
    double var_g = (static_cast<double>(sum_sq_g) / n) - (mean_g * mean_g);
    double var_b = (static_cast<double>(sum_sq_b) / n) - (mean_b * mean_b);
    if ((var_r + var_g + var_b) < 15.0) {
        return false; // Insufficient entropy (blank/black frame)
    }

    std::vector<ColorBox> boxes;
    boxes.reserve(kNumColors);

    ColorBox root_box{0, static_cast<uint32_t>(samples.size())};
    root_box.update(samples);
    boxes.push_back(root_box);

    // Iteratively split the box with highest variance score
    while (boxes.size() < (kNumColors - 1)) {
        auto best_it = std::max_element(boxes.begin(), boxes.end(), [](const ColorBox& a, const ColorBox& b) {
            return a.score < b.score;
        });

        if (best_it->end_idx - best_it->start_idx <= 1 || best_it->score == 0) {
            break; // Can no longer split
        }

        ColorBox to_split = *best_it;
        boxes.erase(best_it);

        uint32_t dr = to_split.r_max - to_split.r_min;
        uint32_t dg = to_split.g_max - to_split.g_min;
        uint32_t db = to_split.b_max - to_split.b_min;

        uint32_t mid = to_split.start_idx + (to_split.end_idx - to_split.start_idx) / 2;

        // Partition along the axis with the largest variance spread
        if (dr >= dg && dr >= db) {
            uint8_t split_val = static_cast<uint8_t>((to_split.r_min + to_split.r_max) / 2);
            auto it = std::partition(samples.begin() + to_split.start_idx, samples.begin() + to_split.end_idx,
                [split_val](const RGBColor& c) { return c.r <= split_val; });
            uint32_t p = static_cast<uint32_t>(it - samples.begin());
            if (p > to_split.start_idx && p < to_split.end_idx) {
                mid = p;
            } else {
                std::sort(samples.begin() + to_split.start_idx, samples.begin() + to_split.end_idx,
                    [](const RGBColor& a, const RGBColor& b) { return a.r < b.r; });
            }
        } else if (dg >= dr && dg >= db) {
            uint8_t split_val = static_cast<uint8_t>((to_split.g_min + to_split.g_max) / 2);
            auto it = std::partition(samples.begin() + to_split.start_idx, samples.begin() + to_split.end_idx,
                [split_val](const RGBColor& c) { return c.g <= split_val; });
            uint32_t p = static_cast<uint32_t>(it - samples.begin());
            if (p > to_split.start_idx && p < to_split.end_idx) {
                mid = p;
            } else {
                std::sort(samples.begin() + to_split.start_idx, samples.begin() + to_split.end_idx,
                    [](const RGBColor& a, const RGBColor& b) { return a.g < b.g; });
            }
        } else {
            uint8_t split_val = static_cast<uint8_t>((to_split.b_min + to_split.b_max) / 2);
            auto it = std::partition(samples.begin() + to_split.start_idx, samples.begin() + to_split.end_idx,
                [split_val](const RGBColor& c) { return c.b <= split_val; });
            uint32_t p = static_cast<uint32_t>(it - samples.begin());
            if (p > to_split.start_idx && p < to_split.end_idx) {
                mid = p;
            } else {
                std::sort(samples.begin() + to_split.start_idx, samples.begin() + to_split.end_idx,
                    [](const RGBColor& a, const RGBColor& b) { return a.b < b.b; });
            }
        }

        ColorBox b1{to_split.start_idx, mid};
        ColorBox b2{mid, to_split.end_idx};
        b1.update(samples);
        b2.update(samples);
        boxes.push_back(b1);
        boxes.push_back(b2);
    }

    // Always preserve Color 0 as Pure Black {0, 0, 0}
    m_colors[0] = {0, 0, 0};

    // Populate palette colors with the centroid of each box
    uint32_t color_idx = 1;
    for (const auto& box : boxes) {
        if (color_idx >= kNumColors) break;
        uint64_t sum_r_box = 0, sum_g_box = 0, sum_b_box = 0;
        uint32_t count = box.end_idx - box.start_idx;
        if (count == 0) continue;

        for (uint32_t i = box.start_idx; i < box.end_idx; ++i) {
            sum_r_box += samples[i].r;
            sum_g_box += samples[i].g;
            sum_b_box += samples[i].b;
        }
        m_colors[color_idx++] = {
            static_cast<uint8_t>(sum_r_box / count),
            static_cast<uint8_t>(sum_g_box / count),
            static_cast<uint8_t>(sum_b_box / count)
        };
    }

    // Fill any remainder
    while (color_idx < kNumColors) {
        uint8_t v = static_cast<uint8_t>((color_idx * 255) / kNumColors);
        m_colors[color_idx++] = {v, v, v};
    }

    // Rebuild 3D LUT and Sixel header with the new adaptive palette
    buildLookupTable();
    generateSixelHeader();
    return true;
}

} // namespace sixelcinema::sixel
