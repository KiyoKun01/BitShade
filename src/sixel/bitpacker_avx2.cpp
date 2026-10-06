#include "sixel/bitpacker_avx2.hpp"

#include <immintrin.h>

namespace sixelcinema::sixel {

uint32_t BitpackerAVX2::packBandColor(
    const uint8_t* const rows[6],
    uint8_t target_color,
    uint32_t width,
    char* out_chars
) {
    const __m256i v_target = _mm256_set1_epi8(static_cast<char>(target_color));
    const __m256i v_bit0 = _mm256_set1_epi8(1 << 0);
    const __m256i v_bit1 = _mm256_set1_epi8(1 << 1);
    const __m256i v_bit2 = _mm256_set1_epi8(1 << 2);
    const __m256i v_bit3 = _mm256_set1_epi8(1 << 3);
    const __m256i v_bit4 = _mm256_set1_epi8(1 << 4);
    const __m256i v_bit5 = _mm256_set1_epi8(1 << 5);
    const __m256i v_ascii_offset = _mm256_set1_epi8(63); // Sixel base '?'

    uint32_t x = 0;
    int32_t last_active_col = -1;

    for (; x + 32 <= width; x += 32) {
        __m256i r0 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(rows[0] + x));
        __m256i r1 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(rows[1] + x));
        __m256i r2 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(rows[2] + x));
        __m256i r3 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(rows[3] + x));
        __m256i r4 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(rows[4] + x));
        __m256i r5 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(rows[5] + x));

        __m256i m0 = _mm256_and_si256(_mm256_cmpeq_epi8(r0, v_target), v_bit0);
        __m256i m1 = _mm256_and_si256(_mm256_cmpeq_epi8(r1, v_target), v_bit1);
        __m256i m2 = _mm256_and_si256(_mm256_cmpeq_epi8(r2, v_target), v_bit2);
        __m256i m3 = _mm256_and_si256(_mm256_cmpeq_epi8(r3, v_target), v_bit3);
        __m256i m4 = _mm256_and_si256(_mm256_cmpeq_epi8(r4, v_target), v_bit4);
        __m256i m5 = _mm256_and_si256(_mm256_cmpeq_epi8(r5, v_target), v_bit5);

        __m256i bits = _mm256_or_si256(
            _mm256_or_si256(m0, m1),
            _mm256_or_si256(
                _mm256_or_si256(m2, m3),
                _mm256_or_si256(m4, m5)
            )
        );

        // Fast check if any bit is non-zero in this 32-column slice
        if (!_mm256_testz_si256(bits, bits)) {
            // Found non-zero bits: track last active position
            alignas(32) uint8_t temp[32];
            _mm256_store_si256(reinterpret_cast<__m256i*>(temp), bits);
            for (int32_t i = 31; i >= 0; --i) {
                if (temp[i] != 0) {
                    last_active_col = static_cast<int32_t>(x + i);
                    break;
                }
            }
        }

        __m256i chars = _mm256_add_epi8(bits, v_ascii_offset);
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(out_chars + x), chars);
    }

    // Scalar cleanup for remaining columns (<32)
    for (; x < width; ++x) {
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
