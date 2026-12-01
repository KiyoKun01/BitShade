#include "sixel/palette.hpp"
#include "sixel/bayer_dither.hpp"
#include "sixel/bitpacker_avx2.hpp"
#include "sixel/bitpacker_scalar.hpp"
#include "sixel/sixel_encoder.hpp"

#include <iostream>
#include <vector>
#include <chrono>
#include <numeric>
#include <cmath>
#include <iomanip>

using namespace sixelcinema::sixel;

// Generate synthetic smooth gradients and shapes (mimicking real video content)
std::vector<uint8_t> generateTestFrame(uint32_t width, uint32_t height, uint32_t frame_num) {
    std::vector<uint8_t> rgb(width * height * 3);
    for (uint32_t y = 0; y < height; ++y) {
        for (uint32_t x = 0; x < width; ++x) {
            size_t idx = (y * width + x) * 3;
            double fx = static_cast<double>(x) / width;
            double fy = static_cast<double>(y) / height;
            double t = frame_num * 0.05;

            uint8_t r = static_cast<uint8_t>(128.0 + 127.0 * std::sin(fx * 3.1415 + t));
            uint8_t g = static_cast<uint8_t>(128.0 + 127.0 * std::cos(fy * 3.1415 + t));
            uint8_t b = static_cast<uint8_t>(128.0 + 127.0 * std::sin((fx + fy) * 3.1415 + t));

            rgb[idx + 0] = r;
            rgb[idx + 1] = g;
            rgb[idx + 2] = b;
        }
    }
    return rgb;
}

int main() {
    std::cout << "=========================================================\n";
    std::cout << "   SixelCinema: Core SIMD & Sixel Performance Benchmark   \n";
    std::cout << "=========================================================\n\n";

    // 1. Palette & LUT Generation
    auto t0 = std::chrono::high_resolution_clock::now();
    Palette palette;
    auto t1 = std::chrono::high_resolution_clock::now();
    double pal_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
    std::cout << "[+] Palette & 32KB 3D LUT generated in: " << pal_ms << " ms\n\n";

    // Resolutions to benchmark: 720p (1280x720) and 1080p (1920x1080)
    struct Resolution {
        const char* name;
        uint32_t w;
        uint32_t h;
        uint32_t iterations;
    } resolutions[] = {
        {"HD 720p", 1280, 720, 30},
        {"Full HD 1080p", 1920, 1080, 20}
    };

    SixelEncoder encoder(palette);

    for (const auto& res : resolutions) {
        std::cout << "---------------------------------------------------------\n";
        std::cout << " Testing Resolution: " << res.name << " (" << res.w << "x" << res.h << ")\n";
        std::cout << "---------------------------------------------------------\n";

        auto frame = generateTestFrame(res.w, res.h, 0);
        std::vector<uint8_t> indexed(res.w * res.h);

        // Benchmark Blue Noise (Chafa reference) Dithering
        std::vector<double> bn_times;
        for (uint32_t i = 0; i < res.iterations; ++i) {
            auto start = std::chrono::high_resolution_clock::now();
            BayerDither::ditherAndIndex(frame.data(), indexed.data(), res.w, res.h, palette, DitherMode::BlueNoise);
            auto finish = std::chrono::high_resolution_clock::now();
            bn_times.push_back(std::chrono::duration<double, std::milli>(finish - start).count());
        }
        double avg_bn = std::accumulate(bn_times.begin(), bn_times.end(), 0.0) / bn_times.size();
        std::cout << "  [1a] Chafa 64x64x3 Blue Noise Dither: " << std::fixed << std::setprecision(2)
                  << avg_bn << " ms\n";

        // Benchmark Bayer Dithering
        std::vector<double> bayer_times;
        for (uint32_t i = 0; i < res.iterations; ++i) {
            auto start = std::chrono::high_resolution_clock::now();
            BayerDither::ditherAndIndex(frame.data(), indexed.data(), res.w, res.h, palette, DitherMode::Bayer);
            auto finish = std::chrono::high_resolution_clock::now();
            bayer_times.push_back(std::chrono::duration<double, std::milli>(finish - start).count());
        }
        double avg_bayer = std::accumulate(bayer_times.begin(), bayer_times.end(), 0.0) / bayer_times.size();
        std::cout << "  [1b] Classic Bayer 8x8 Dither:        " << avg_bayer << " ms\n";

        double avg_dither = avg_bn;

        // Benchmark Sixel Encoding
        std::string sixel_out;
        std::vector<double> encode_times;
        size_t total_payload_bytes = 0;

        for (uint32_t i = 0; i < res.iterations; ++i) {
            auto start = std::chrono::high_resolution_clock::now();
            encoder.encodeIndexed(indexed.data(), res.w, res.h, sixel_out, (i == 0), true);
            auto finish = std::chrono::high_resolution_clock::now();
            encode_times.push_back(std::chrono::duration<double, std::milli>(finish - start).count());
            total_payload_bytes += sixel_out.size();
        }
        double avg_encode = std::accumulate(encode_times.begin(), encode_times.end(), 0.0) / encode_times.size();
        double avg_payload_kb = (total_payload_bytes / res.iterations) / 1024.0;
        double total_frame_ms = avg_dither + avg_encode;
        double theoretical_fps = 1000.0 / total_frame_ms;
        double data_rate_60fps = (avg_payload_kb * 60.0) / 1024.0; // MB/s at 60fps

        std::cout << "  [2] Sixel RLE & Bitplane Packing:   " << avg_encode << " ms\n";
        std::cout << "  -------------------------------------------------------\n";
        std::cout << "  [Total Pipeline Time per Frame]:     " << total_frame_ms << " ms\n";
        std::cout << "  [Theoretical Maximum Frame Rate]:    " << theoretical_fps << " FPS\n";
        std::cout << "  [Average Sixel Payload Size]:        " << avg_payload_kb << " KB / frame\n";
        std::cout << "  [Required PTY Bandwidth at 60 FPS]:  " << data_rate_60fps << " MB/s\n";

        // Benchmark 24-bit TrueColor Sliced Sixel (Zero Noise)
        std::vector<double> tc_times;
        size_t tc_bytes = 0;
        for (uint32_t i = 0; i < res.iterations; ++i) {
            auto start = std::chrono::high_resolution_clock::now();
            encoder.encodeRGB24Sixel(frame.data(), res.w, res.h, sixel_out, true, DitherMode::None);
            auto finish = std::chrono::high_resolution_clock::now();
            tc_times.push_back(std::chrono::duration<double, std::milli>(finish - start).count());
            tc_bytes += sixel_out.size();
        }
        double avg_tc = std::accumulate(tc_times.begin(), tc_times.end(), 0.0) / tc_times.size();
        double avg_tc_kb = (tc_bytes / res.iterations) / 1024.0;
        std::cout << "  [3] 24-bit Sliced Sixel (Zero Noise): " << avg_tc << " ms ("
                  << (1000.0 / avg_tc) << " FPS, " << avg_tc_kb << " KB/frame)\n\n";
    }

    std::cout << "=========================================================\n";
    std::cout << "               Benchmark Complete!                      \n";
    std::cout << "=========================================================\n";
    return 0;
}
