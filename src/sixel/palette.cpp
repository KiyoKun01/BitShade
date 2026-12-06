#include "sixel/palette.hpp"
#include "sixel/bayer_dither.hpp"
#include "sixel/blue_noise.hpp"

#include <cmath>
#include <cstring>
#include <sstream>
#include <algorithm>
#include <vector>
#include <array>
#include <immintrin.h>

namespace bitshade::sixel {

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
    // Balanced perceptual metric: preserves rich chromatic fidelity (greens, cyans, skin tones)
    return (dL * dL) + ((da * da) + (db * db)) * 1.8f;
}

Palette::Palette() {
    initializeXterm256();
    buildLookupTable();
    generateSixelHeader();
}

void Palette::initializeXterm256() {
    m_has_color = true;
    m_max_val = 255;
    m_max_chroma = 255;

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

}

static inline char* fast_utoa_pal(uint32_t val, char* buf) noexcept {
    if (val < 10) {
        *buf++ = static_cast<char>('0' + val);
    } else if (val < 100) {
        *buf++ = static_cast<char>('0' + (val / 10));
        *buf++ = static_cast<char>('0' + (val % 10));
    } else {
        *buf++ = static_cast<char>('0' + (val / 100));
        *buf++ = static_cast<char>('0' + ((val / 10) % 10));
        *buf++ = static_cast<char>('0' + (val % 10));
    }
    return buf;
}

void Palette::appendSixelHeader(const RGBColor* colors, uint32_t count, std::string& out) {
    char buf[32];
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t r_pct = (static_cast<uint32_t>(colors[i].r) * 100 + 127) / 255;
        uint32_t g_pct = (static_cast<uint32_t>(colors[i].g) * 100 + 127) / 255;
        uint32_t b_pct = (static_cast<uint32_t>(colors[i].b) * 100 + 127) / 255;

        char* p = buf;
        *p++ = '#';
        p = fast_utoa_pal(i, p);
        *p++ = ';';
        *p++ = '2';
        *p++ = ';';
        p = fast_utoa_pal(r_pct, p);
        *p++ = ';';
        p = fast_utoa_pal(g_pct, p);
        *p++ = ';';
        p = fast_utoa_pal(b_pct, p);
        out.append(buf, static_cast<size_t>(p - buf));
    }
    out.append("#0");
}

void Palette::generateSixelHeader() {
    std::string header;
    header.reserve(kNumColors * 18 + 16);
    appendSixelHeader(m_colors, kNumColors, header);
    m_sixel_header = std::move(header);
}

void Palette::resetToXterm256() {
    initializeXterm256();
    buildLookupTable();
    generateSixelHeader();
}

// =========================================================================
// Maximum Coverage Color Quantization
// Extracts all active color regions (including foliage, greens, and accents)
// and partitions RGB color space by 3D bounding box volume.
// =========================================================================
struct UniqueColor {
    uint8_t r{0};
    uint8_t g{0};
    uint8_t b{0};
    uint32_t count{0};
};

struct ColorBox {
    uint32_t start_idx{0};
    uint32_t end_idx{0};
    uint8_t r_min{255}, r_max{0};
    uint8_t g_min{255}, g_max{0};
    uint8_t b_min{255}, b_max{0};
    uint64_t total_count{0};
    uint32_t max_range{0};
    uint64_t priority{0};

    void update(const std::vector<UniqueColor>& data) {
        r_min = g_min = b_min = 255;
        r_max = g_max = b_max = 0;
        total_count = 0;
        for (uint32_t i = start_idx; i < end_idx; ++i) {
            const auto& c = data[i];
            if (c.r < r_min) r_min = c.r;
            if (c.r > r_max) r_max = c.r;
            if (c.g < g_min) g_min = c.g;
            if (c.g > g_max) g_max = c.g;
            if (c.b < b_min) b_min = c.b;
            if (c.b > b_max) b_max = c.b;
            total_count += c.count;
        }
        uint32_t dr = (r_max >= r_min) ? (r_max - r_min) : 0;
        uint32_t dg = (g_max >= g_min) ? (g_max - g_min) : 0;
        uint32_t db = (b_max >= b_min) ? (b_max - b_min) : 0;
        max_range = std::max({dr, dg, db});
        priority = static_cast<uint64_t>(max_range) * total_count;
    }
};

Palette::FrameColorMetrics Palette::analyzeFrame(const uint8_t* rgb_data, uint32_t width, uint32_t height) noexcept {
    FrameColorMetrics metrics;
    if (!rgb_data || width == 0 || height == 0) return metrics;

    uint32_t stride_x = (width > 64) ? 16 : 1;
    uint32_t stride_y = (height > 64) ? 16 : 1;

    uint8_t min_r = 255, max_r = 0;
    uint8_t min_g = 255, max_g = 0;
    uint8_t min_b = 255, max_b = 0;
    uint64_t sum_r = 0, sum_g = 0, sum_b = 0;
    uint32_t sample_count = 0;
    uint32_t color_pixel_count = 0;

    for (uint32_t y = 0; y < height; y += stride_y) {
        const uint8_t* row = rgb_data + (y * width * 3);
        for (uint32_t x = 0; x < width; x += stride_x) {
            uint8_t r = row[x * 3 + 0];
            uint8_t g = row[x * 3 + 1];
            uint8_t b = row[x * 3 + 2];

            if (r < min_r) min_r = r;
            if (r > max_r) max_r = r;
            if (g < min_g) min_g = g;
            if (g > max_g) max_g = g;
            if (b < min_b) min_b = b;
            if (b > max_b) max_b = b;

            sum_r += r; sum_g += g; sum_b += b;
            sample_count++;

            uint8_t c_max = (r > g) ? ((r > b) ? r : b) : ((g > b) ? g : b);
            uint8_t c_min = (r < g) ? ((r < b) ? r : b) : ((g < b) ? g : b);
            uint8_t chroma = c_max - c_min;
            if (c_max > metrics.max_val) metrics.max_val = c_max;
            if (chroma > metrics.max_chroma) metrics.max_chroma = chroma;
            if (chroma >= 30) {
                color_pixel_count++;
            }
        }
    }

    if (sample_count > 0) {
        metrics.mean_r = static_cast<float>(sum_r) / sample_count;
        metrics.mean_g = static_cast<float>(sum_g) / sample_count;
        metrics.mean_b = static_cast<float>(sum_b) / sample_count;
        uint32_t range_r = max_r - min_r;
        uint32_t range_g = max_g - min_g;
        uint32_t range_b = max_b - min_b;
        uint32_t max_range = std::max({range_r, range_g, range_b});
        metrics.valid_range = (max_range >= 35);
        metrics.has_color = (color_pixel_count >= 8);
    }
    return metrics;
}
static uint32_t runMedianCut(std::vector<UniqueColor>& colors, RGBColor* out_palette, uint32_t max_boxes) {
    out_palette[0] = {0, 0, 0};
    if (colors.empty()) return 1;

    uint32_t target_boxes = std::min(max_boxes, static_cast<uint32_t>(colors.size()));
    if (colors.size() <= max_boxes) {
        uint32_t idx = 1;
        for (const auto& c : colors) {
            out_palette[idx++] = {c.r, c.g, c.b};
        }
        return idx;
    }

    std::vector<ColorBox> boxes;
    boxes.reserve(target_boxes);

    ColorBox root_box{0, static_cast<uint32_t>(colors.size())};
    root_box.update(colors);
    boxes.push_back(root_box);

    while (boxes.size() < target_boxes) {
        auto best_it = std::max_element(boxes.begin(), boxes.end(), [](const ColorBox& a, const ColorBox& b) {
            return a.priority < b.priority;
        });

        if (best_it->end_idx - best_it->start_idx <= 1 || best_it->max_range == 0) {
            break;
        }

        ColorBox to_split = *best_it;
        boxes.erase(best_it);

        uint32_t dr = to_split.r_max - to_split.r_min;
        uint32_t dg = to_split.g_max - to_split.g_min;
        uint32_t db = to_split.b_max - to_split.b_min;

        uint32_t mid = to_split.start_idx + (to_split.end_idx - to_split.start_idx) / 2;
        auto mid_it = colors.begin() + mid;

        // Partition along longest axis; prioritize Green axis first for human visual fidelity
        if (dg >= dr && dg >= db) {
            std::nth_element(colors.begin() + to_split.start_idx, mid_it, colors.begin() + to_split.end_idx,
                [](const UniqueColor& a, const UniqueColor& b) { return a.g < b.g; });
        } else if (dr >= dg && dr >= db) {
            std::nth_element(colors.begin() + to_split.start_idx, mid_it, colors.begin() + to_split.end_idx,
                [](const UniqueColor& a, const UniqueColor& b) { return a.r < b.r; });
        } else {
            std::nth_element(colors.begin() + to_split.start_idx, mid_it, colors.begin() + to_split.end_idx,
                [](const UniqueColor& a, const UniqueColor& b) { return a.b < b.b; });
        }

        ColorBox b1{to_split.start_idx, mid};
        ColorBox b2{mid, to_split.end_idx};
        b1.update(colors);
        b2.update(colors);
        boxes.push_back(b1);
        boxes.push_back(b2);
    }

    uint32_t color_idx = 1;
    for (const auto& box : boxes) {
        if (color_idx > max_boxes) break;
        uint64_t box_r = 0, box_g = 0, box_b = 0, sum_w = 0;
        for (uint32_t i = box.start_idx; i < box.end_idx; ++i) {
            const auto& c = colors[i];
            box_r += static_cast<uint64_t>(c.r) * c.count;
            box_g += static_cast<uint64_t>(c.g) * c.count;
            box_b += static_cast<uint64_t>(c.b) * c.count;
            sum_w += c.count;
        }
        if (sum_w > 0) {
            out_palette[color_idx++] = {
                static_cast<uint8_t>((box_r + sum_w / 2) / sum_w),
                static_cast<uint8_t>((box_g + sum_w / 2) / sum_w),
                static_cast<uint8_t>((box_b + sum_w / 2) / sum_w)
            };
        }
    }

    return color_idx;
}

static inline uint8_t nearestPaletteRedmeanAVX2(
    uint8_t r, uint8_t g, uint8_t b,
    const uint8_t pal_r[256], const uint8_t pal_g[256], const uint8_t pal_b[256],
    uint32_t pal_count
) noexcept {
    const __m256i vr = _mm256_set1_epi32(r);
    const __m256i vg = _mm256_set1_epi32(g);
    const __m256i vb = _mm256_set1_epi32(b);
    const __m256i v512 = _mm256_set1_epi32(512);
    const __m256i v767 = _mm256_set1_epi32(767);
    const __m256i v1024 = _mm256_set1_epi32(1024);

    __m256i v_best_dist = _mm256_set1_epi32(0x7FFFFFFF);
    __m256i v_best_idx = _mm256_setzero_si256();
    __m256i v_cur_idx = _mm256_setr_epi32(0, 1, 2, 3, 4, 5, 6, 7);
    const __m256i v_step = _mm256_set1_epi32(8);

    uint32_t i = 0;
    for (; i + 8 <= pal_count; i += 8) {
        __m256i pr = _mm256_cvtepu8_epi32(_mm_loadl_epi64(reinterpret_cast<const __m128i*>(pal_r + i)));
        __m256i pg = _mm256_cvtepu8_epi32(_mm_loadl_epi64(reinterpret_cast<const __m128i*>(pal_g + i)));
        __m256i pb = _mm256_cvtepu8_epi32(_mm_loadl_epi64(reinterpret_cast<const __m128i*>(pal_b + i)));

        __m256i dr = _mm256_sub_epi32(vr, pr);
        __m256i dg = _mm256_sub_epi32(vg, pg);
        __m256i db = _mm256_sub_epi32(vb, pb);

        __m256i rmean = _mm256_srli_epi32(_mm256_add_epi32(vr, pr), 1);
        __m256i wr = _mm256_add_epi32(v512, rmean);
        __m256i wb = _mm256_sub_epi32(v767, rmean);

        __m256i dr2 = _mm256_mullo_epi32(dr, dr);
        __m256i dg2 = _mm256_mullo_epi32(dg, dg);
        __m256i db2 = _mm256_mullo_epi32(db, db);

        __m256i dist = _mm256_add_epi32(
            _mm256_mullo_epi32(wr, dr2),
            _mm256_add_epi32(_mm256_mullo_epi32(v1024, dg2), _mm256_mullo_epi32(wb, db2))
        );

        __m256i lt = _mm256_cmpgt_epi32(v_best_dist, dist);
        v_best_dist = _mm256_blendv_epi8(v_best_dist, dist, lt);
        v_best_idx = _mm256_blendv_epi8(v_best_idx, v_cur_idx, lt);
        v_cur_idx = _mm256_add_epi32(v_cur_idx, v_step);
    }

    alignas(32) int32_t lane_dist[8];
    alignas(32) int32_t lane_idx[8];
    _mm256_store_si256(reinterpret_cast<__m256i*>(lane_dist), v_best_dist);
    _mm256_store_si256(reinterpret_cast<__m256i*>(lane_idx), v_best_idx);

    int32_t best_dist = lane_dist[0];
    uint32_t best_idx = static_cast<uint32_t>(lane_idx[0]);
    for (int k = 1; k < 8; ++k) {
        if (lane_dist[k] < best_dist) {
            best_dist = lane_dist[k];
            best_idx = static_cast<uint32_t>(lane_idx[k]);
        }
    }

    for (; i < pal_count; ++i) {
        int32_t dr = static_cast<int32_t>(r) - pal_r[i];
        int32_t dg = static_cast<int32_t>(g) - pal_g[i];
        int32_t db = static_cast<int32_t>(b) - pal_b[i];
        int32_t rmean = (static_cast<int32_t>(r) + pal_r[i]) >> 1;
        int32_t dist = (512 + rmean) * dr * dr + 1024 * dg * dg + (767 - rmean) * db * db;
        if (dist < best_dist) {
            best_dist = dist;
            best_idx = i;
        }
    }
    return static_cast<uint8_t>(best_idx);
}

bool Palette::buildAdaptivePalette(const uint8_t* rgb_data, uint32_t width, uint32_t height) {
    if (!rgb_data || width == 0 || height == 0) return false;

    // 1. Fine-grained 8-bit Color Sampling
    // Sample a uniform grid across the frame (~10,000 - 15,000 pixels)
    uint32_t stride_x = std::max(1u, width / 128);
    uint32_t stride_y = std::max(1u, height / 96);

    uint64_t sum_sq_r = 0, sum_sq_g = 0, sum_sq_b = 0;
    uint64_t sum_r = 0, sum_g = 0, sum_b = 0;
    uint8_t min_r = 255, max_r = 0;
    uint8_t min_g = 255, max_g = 0;
    uint8_t min_b = 255, max_b = 0;
    uint32_t sampled_count = 0;

    // Flat open-addressing hash table for true 24-bit RGB colors
    constexpr uint32_t kTableSize = 65536;
    constexpr uint32_t kTableMask = kTableSize - 1;
    struct HashSlot {
        uint32_t key{0xFFFFFFFF}; // 0x00RRGGBB, 0xFFFFFFFF = empty
        uint32_t count{0};
    };
    std::vector<HashSlot> hash_table(kTableSize);

    for (uint32_t y = 0; y < height; y += stride_y) {
        const uint8_t* row = rgb_data + (y * width * 3);
        for (uint32_t x = 0; x < width; x += stride_x) {
            uint8_t r = row[x * 3 + 0];
            uint8_t g = row[x * 3 + 1];
            uint8_t b = row[x * 3 + 2];

            if (r < min_r) min_r = r;
            if (r > max_r) max_r = r;
            if (g < min_g) min_g = g;
            if (g > max_g) max_g = g;
            if (b < min_b) min_b = b;
            if (b > max_b) max_b = b;

            sum_r += r; sum_g += g; sum_b += b;
            sum_sq_r += static_cast<uint64_t>(r) * r;
            sum_sq_g += static_cast<uint64_t>(g) * g;
            sum_sq_b += static_cast<uint64_t>(b) * b;
            sampled_count++;

            uint32_t key = (static_cast<uint32_t>(r) << 16) | (static_cast<uint32_t>(g) << 8) | b;
            uint32_t slot = ((key * 2654435761u) ^ (key >> 11)) & kTableMask;
            while (hash_table[slot].key != 0xFFFFFFFF && hash_table[slot].key != key) {
                slot = (slot + 1) & kTableMask;
            }
            if (hash_table[slot].key == 0xFFFFFFFF) {
                hash_table[slot].key = key;
                hash_table[slot].count = 1;
            } else {
                hash_table[slot].count++;
            }
        }
    }

    if (sampled_count == 0) return false;

    // Dynamic range & entropy sanity check: skip flat/blank or pure-black frames
    uint32_t max_range = std::max({static_cast<uint32_t>(max_r - min_r),
                                   static_cast<uint32_t>(max_g - min_g),
                                   static_cast<uint32_t>(max_b - min_b)});
    if (max_range < 20) {
        return false;
    }

    double mean_r = static_cast<double>(sum_r) / sampled_count;
    double mean_g = static_cast<double>(sum_g) / sampled_count;
    double mean_b = static_cast<double>(sum_b) / sampled_count;
    double var_r = (static_cast<double>(sum_sq_r) / sampled_count) - (mean_r * mean_r);
    double var_g = (static_cast<double>(sum_sq_g) / sampled_count) - (mean_g * mean_g);
    double var_b = (static_cast<double>(sum_sq_b) / sampled_count) - (mean_b * mean_b);
    if ((var_r + var_g + var_b) < 15.0) {
        return false;
    }

    // 2. Extract active unique 8-bit colors
    std::vector<UniqueColor> colors;
    colors.reserve(sampled_count);

    for (uint32_t slot = 0; slot < kTableSize; ++slot) {
        if (hash_table[slot].key != 0xFFFFFFFF) {
            uint8_t r = static_cast<uint8_t>((hash_table[slot].key >> 16) & 0xFF);
            uint8_t g = static_cast<uint8_t>((hash_table[slot].key >> 8) & 0xFF);
            uint8_t b = static_cast<uint8_t>(hash_table[slot].key & 0xFF);

            // Reserve register 0 for pure black {0, 0, 0}
            if (r == 0 && g == 0 && b == 0) continue;

            colors.push_back({r, g, b, hash_table[slot].count});
        }
    }

    if (colors.empty()) return false;

    // 3. Maximum Coverage Box Splitting (Full 8-bit precision)
    uint32_t color_idx = runMedianCut(colors, m_colors, kNumColors - 1);

    // Fill any remainder if target_boxes < 255
    while (color_idx < kNumColors) {
        uint8_t v = static_cast<uint8_t>((color_idx * 255) / kNumColors);
        m_colors[color_idx++] = {v, v, v};
    }

    // Rebuild 3D LUT and Sixel header with the new adaptive palette
    buildLookupTable();
    generateSixelHeader();

    // Determine if the newly constructed palette contains actual chromatic colors
    uint32_t max_chroma = 0;
    uint32_t max_val = 0;
    uint32_t sum_chroma = 0;
    for (uint32_t i = 1; i < kNumColors; ++i) {
        uint8_t r = m_colors[i].r;
        uint8_t g = m_colors[i].g;
        uint8_t b = m_colors[i].b;
        uint8_t c_max = std::max({r, g, b});
        uint8_t c_min = std::min({r, g, b});
        uint32_t chroma = c_max - c_min;
        if (chroma > max_chroma) max_chroma = chroma;
        if (c_max > max_val) max_val = c_max;
        sum_chroma += chroma;
    }
    double mean_chroma = static_cast<double>(sum_chroma) / (kNumColors - 1);
    m_has_color = (max_chroma >= 30) || (mean_chroma >= 8.0);
    m_max_val = static_cast<uint8_t>(max_val);
    m_max_chroma = static_cast<uint8_t>(max_chroma);

    return true;
}

uint32_t Palette::quantizeStrip24Bit(
    const uint8_t* rgb_strip,
    uint32_t width,
    uint32_t strip_height,
    RGBColor out_palette[kNumColors],
    uint8_t* indexed_out,
    QuantizeScratch& scratch,
    DitherMode dither_mode,
    int32_t spread,
    uint32_t y_offset
) {
    if (!rgb_strip || !indexed_out || width == 0 || strip_height == 0) {
        out_palette[0] = {0, 0, 0};
        return 1;
    }

    constexpr uint32_t kHashSize = 8192;
    constexpr uint32_t kHashMask = kHashSize - 1;
    constexpr uint32_t kCacheSize = 65536;
    constexpr uint32_t kCacheMask = kCacheSize - 1;
    constexpr uint64_t kEmpty = 0xFFFFFFFFFFFFFFFFULL;

    if (scratch.hash_table.size() != kHashSize) {
        scratch.hash_table.resize(kHashSize);
    }
    std::fill(scratch.hash_table.begin(), scratch.hash_table.end(), kEmpty);

    // 1. Sample true 24-bit colors from the strip (~1,920 max samples)
    uint32_t stride_x = std::max(1u, width / 128u);
    uint32_t stride_y = std::max(1u, strip_height / 15u);
    uint32_t unique_sampled = 0;

    for (uint32_t y = 0; y < strip_height; y += stride_y) {
        const uint8_t* row = rgb_strip + (static_cast<size_t>(y) * width * 3);
        for (uint32_t x = 0; x < width; x += stride_x) {
            uint32_t r = row[x * 3 + 0];
            uint32_t g = row[x * 3 + 1];
            uint32_t b = row[x * 3 + 2];
            uint32_t key = (r << 16) | (g << 8) | b;
            if (key == 0) continue; // Register 0 is reserved for pure black

            uint32_t slot = ((key * 2654435761u) ^ (key >> 11)) & kHashMask;
            while (scratch.hash_table[slot] != kEmpty &&
                   static_cast<uint32_t>(scratch.hash_table[slot] >> 32) != key) {
                slot = (slot + 1) & kHashMask;
            }
            if (scratch.hash_table[slot] == kEmpty) {
                if (unique_sampled < 4096) {
                    scratch.hash_table[slot] = (static_cast<uint64_t>(key) << 32) | 1ULL;
                    unique_sampled++;
                }
            } else {
                scratch.hash_table[slot]++;
            }
        }
    }

    if (unique_sampled == 0) {
        out_palette[0] = {0, 0, 0};
        if (dither_mode == DitherMode::None) {
            std::memset(indexed_out, 0, static_cast<size_t>(width) * strip_height);
            return 1;
        }
    }

    std::vector<UniqueColor> colors;
    colors.reserve(unique_sampled);
    for (uint32_t slot = 0; slot < kHashSize; ++slot) {
        uint64_t entry = scratch.hash_table[slot];
        if (entry != kEmpty) {
            uint32_t key = static_cast<uint32_t>(entry >> 32);
            uint32_t cnt = static_cast<uint32_t>(entry & 0xFFFFFFFFU);
            colors.push_back({
                static_cast<uint8_t>((key >> 16) & 0xFF),
                static_cast<uint8_t>((key >> 8) & 0xFF),
                static_cast<uint8_t>(key & 0xFF),
                cnt
            });
        }
    }

    // 2. Build optimal <= 256-color 24-bit palette for this strip
    uint32_t num_colors = runMedianCut(colors, out_palette, kNumColors - 1);

    // 3. Populate SoA palette vectors for AVX2 24-bit matching
    alignas(32) uint8_t pal_r[256] = {};
    alignas(32) uint8_t pal_g[256] = {};
    alignas(32) uint8_t pal_b[256] = {};
    for (uint32_t i = 0; i < num_colors; ++i) {
        pal_r[i] = out_palette[i].r;
        pal_g[i] = out_palette[i].g;
        pal_b[i] = out_palette[i].b;
    }

    if (scratch.cache.size() != kCacheSize) {
        scratch.cache.resize(kCacheSize);
    }
    std::fill(scratch.cache.begin(), scratch.cache.end(), kEmpty);

    // Pre-seed cache with exact palette colors
    for (uint32_t i = 0; i < num_colors; ++i) {
        uint32_t key = (static_cast<uint32_t>(pal_r[i]) << 16) |
                       (static_cast<uint32_t>(pal_g[i]) << 8) | pal_b[i];
        uint32_t slot = ((key * 2654435761u) ^ (key >> 12)) & kCacheMask;
        scratch.cache[slot] = (static_cast<uint64_t>(key) << 8) | i;
    }

    auto lookup_24bit = [&](uint8_t r, uint8_t g, uint8_t b) noexcept -> uint8_t {
        uint32_t key = (static_cast<uint32_t>(r) << 16) | (static_cast<uint32_t>(g) << 8) | b;
        if (key == 0) return 0;
        uint32_t slot = ((key * 2654435761u) ^ (key >> 12)) & kCacheMask;
        uint64_t cached = scratch.cache[slot];
        if ((cached >> 8) == key) {
            return static_cast<uint8_t>(cached & 0xFF);
        }
        uint8_t idx = nearestPaletteRedmeanAVX2(r, g, b, pal_r, pal_g, pal_b, num_colors);
        scratch.cache[slot] = (static_cast<uint64_t>(key) << 8) | idx;
        return idx;
    };

    if (spread <= 0) {
        spread = (dither_mode == DitherMode::BlueNoise) ? 6 : 8;
    }

    if (dither_mode == DitherMode::BlueNoise) {
        for (uint32_t y = 0; y < strip_height; ++y) {
            uint32_t y_wrap = ((y_offset + y) & 63) * 64;
            const uint8_t* noise_r = kBlueNoiseRGB + y_wrap;
            const uint8_t* noise_g = kBlueNoiseRGB + 4096 + y_wrap;
            const uint8_t* noise_b = kBlueNoiseRGB + 8192 + y_wrap;
            const uint8_t* in_row = rgb_strip + (static_cast<size_t>(y) * width * 3);
            uint8_t* out_row = indexed_out + (static_cast<size_t>(y) * width);

            for (uint32_t x = 0; x < width; ++x) {
                uint32_t x_wrap = x & 63;
                int32_t nr = static_cast<int32_t>(noise_r[x_wrap]) - 128;
                int32_t ng = static_cast<int32_t>(noise_g[x_wrap]) - 128;
                int32_t nb = static_cast<int32_t>(noise_b[x_wrap]) - 128;

                int32_t r = std::clamp(static_cast<int32_t>(in_row[x * 3 + 0]) + (nr * spread) / 128, 0, 255);
                int32_t g = std::clamp(static_cast<int32_t>(in_row[x * 3 + 1]) + (ng * spread) / 128, 0, 255);
                int32_t b = std::clamp(static_cast<int32_t>(in_row[x * 3 + 2]) + (nb * spread) / 128, 0, 255);
                out_row[x] = lookup_24bit(static_cast<uint8_t>(r), static_cast<uint8_t>(g), static_cast<uint8_t>(b));
            }
        }
    } else if (dither_mode == DitherMode::Bayer) {
        const uint8_t* bayer = reinterpret_cast<const uint8_t*>(BayerDither::getBayerMatrix8x8());
        for (uint32_t y = 0; y < strip_height; ++y) {
            const uint8_t* bayer_row = bayer + ((y_offset + y) & 7) * 8;
            const uint8_t* in_row = rgb_strip + (static_cast<size_t>(y) * width * 3);
            uint8_t* out_row = indexed_out + (static_cast<size_t>(y) * width);

            for (uint32_t x = 0; x < width; ++x) {
                int32_t offset = ((static_cast<int32_t>(bayer_row[x & 7]) - 32) * spread) / 32;
                int32_t r = std::clamp(static_cast<int32_t>(in_row[x * 3 + 0]) + offset, 0, 255);
                int32_t g = std::clamp(static_cast<int32_t>(in_row[x * 3 + 1]) + offset, 0, 255);
                int32_t b = std::clamp(static_cast<int32_t>(in_row[x * 3 + 2]) + offset, 0, 255);
                out_row[x] = lookup_24bit(static_cast<uint8_t>(r), static_cast<uint8_t>(g), static_cast<uint8_t>(b));
            }
        }
    } else {
        // Direct RGB24 nearest-color quantization (Zero Noise)
        const size_t total = static_cast<size_t>(width) * strip_height;
        for (size_t i = 0; i < total; ++i) {
            indexed_out[i] = lookup_24bit(rgb_strip[i * 3 + 0], rgb_strip[i * 3 + 1], rgb_strip[i * 3 + 2]);
        }
    }

    // Prune unused registers so strips do not emit unnecessary #i;2;r;g;b palette definitions
    const size_t total_pixels = static_cast<size_t>(width) * strip_height;
    bool used[kNumColors] = {false};
    used[0] = true; // Keep register 0 reserved for black/transparent background
    for (size_t i = 0; i < total_pixels; ++i) {
        used[indexed_out[i]] = true;
    }

    uint8_t remap[kNumColors] = {0};
    uint32_t compacted = 1;
    for (uint32_t c = 1; c < num_colors; ++c) {
        if (used[c]) {
            remap[c] = static_cast<uint8_t>(compacted);
            if (compacted != c) {
                out_palette[compacted] = out_palette[c];
            }
            compacted++;
        }
    }
    if (compacted < num_colors) {
        for (size_t i = 0; i < total_pixels; ++i) {
            indexed_out[i] = remap[indexed_out[i]];
        }
        num_colors = compacted;
    }

    return num_colors;
}

} // namespace bitshade::sixel
