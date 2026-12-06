#include "sixel/palette.hpp"
#include "sixel/bayer_dither.hpp"
#include "sixel/sixel_encoder.hpp"

#include <chrono>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <numeric>
#include <vector>

using namespace bitshade::sixel;

static std::vector<uint8_t> generateTestFrame(uint32_t width, uint32_t height, uint32_t frame_idx) {
    std::vector<uint8_t> rgb(static_cast<size_t>(width) * height * 3);
    for (uint32_t y = 0; y < height; ++y) {
        for (uint32_t x = 0; x < width; ++x) {
            size_t idx = (static_cast<size_t>(y) * width + x) * 3;
            rgb[idx + 0] = static_cast<uint8_t>((x * 255 / width + frame_idx * 17) & 0xFF);
            rgb[idx + 1] = static_cast<uint8_t>((y * 255 / height + frame_idx * 11) & 0xFF);
            rgb[idx + 2] = static_cast<uint8_t>(((x + y) * 128 / (width + height) + frame_idx * 23) & 0xFF);
        }
    }
    return rgb;
}

int main() {
    std::cout << "=========================================================\n";
    std::cout << "   BITSHADE: CPU Sixel Encoder Benchmark                 \n";
    std::cout << "=========================================================\n";
    std::cout << "[*] Note: Measures CPU encoding to an in-memory buffer only.\n";
    std::cout << "[*] PTY/ConPTY pipe throughput and terminal decode/render are excluded.\n\n";

    auto t0 = std::chrono::high_resolution_clock::now();
    Palette palette;
    auto t1 = std::chrono::high_resolution_clock::now();
    double pal_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
    std::cout << "[+] Fixed Palette & 32KB 3D LUT built in: " << pal_ms << " ms\n\n";

    struct Resolution {
        const char* name;
        uint32_t w;
        uint32_t h;
        uint32_t iterations;
    } resolutions[] = {
        {"HD 720p", 1280, 720, 20},
        {"Full HD 1080p", 1920, 1080, 15}
    };

    SixelEncoder encoder(palette);

    for (const auto& res : resolutions) {
        std::cout << "---------------------------------------------------------\n";
        std::cout << " Testing Resolution: " << res.name << " (" << res.w << "x" << res.h << ", "
                  << res.iterations << " distinct frames)\n";
        std::cout << "---------------------------------------------------------\n";

        std::vector<std::vector<uint8_t>> frames;
        frames.reserve(res.iterations);
        for (uint32_t i = 0; i < res.iterations; ++i) {
            frames.push_back(generateTestFrame(res.w, res.h, i));
        }

        std::vector<std::vector<uint8_t>> indexed_frames(
            res.iterations, std::vector<uint8_t>(static_cast<size_t>(res.w) * res.h)
        );

        std::vector<double> bn_times;
        for (uint32_t i = 0; i < res.iterations; ++i) {
            auto start = std::chrono::high_resolution_clock::now();
            BayerDither::ditherAndIndex(
                frames[i].data(), indexed_frames[i].data(), res.w, res.h, palette, DitherMode::BlueNoise
            );
            auto finish = std::chrono::high_resolution_clock::now();
            bn_times.push_back(std::chrono::duration<double, std::milli>(finish - start).count());
        }
        double avg_bn = std::accumulate(bn_times.begin(), bn_times.end(), 0.0) / bn_times.size();
        std::cout << std::fixed << std::setprecision(2);
        std::cout << "  [1a] Blue Noise Dither (8-bit LUT):       " << avg_bn << " ms\n";

        std::vector<double> bayer_times;
        for (uint32_t i = 0; i < res.iterations; ++i) {
            auto start = std::chrono::high_resolution_clock::now();
            BayerDither::ditherAndIndex(
                frames[i].data(), indexed_frames[i].data(), res.w, res.h, palette, DitherMode::Bayer
            );
            auto finish = std::chrono::high_resolution_clock::now();
            bayer_times.push_back(std::chrono::duration<double, std::milli>(finish - start).count());
        }
        double avg_bayer = std::accumulate(bayer_times.begin(), bayer_times.end(), 0.0) / bayer_times.size();
        std::cout << "  [1b] Bayer 8x8 Dither (8-bit LUT):        " << avg_bayer << " ms\n";

        std::string sixel_out;

        // 2. Single-Palette Indexed Sixel (Full Frame, no delta skipping)
        std::vector<double> idx_encode_times;
        size_t idx_payload_bytes = 0;
        for (uint32_t i = 0; i < res.iterations; ++i) {
            auto start = std::chrono::high_resolution_clock::now();
            encoder.encodeIndexed(indexed_frames[i].data(), res.w, res.h, sixel_out, true, true, false);
            auto finish = std::chrono::high_resolution_clock::now();
            idx_encode_times.push_back(std::chrono::duration<double, std::milli>(finish - start).count());
            idx_payload_bytes += sixel_out.size();
        }
        double avg_idx_enc = std::accumulate(idx_encode_times.begin(), idx_encode_times.end(), 0.0) / idx_encode_times.size();
        double avg_idx_total = avg_bn + avg_idx_enc;
        double avg_idx_kb = (idx_payload_bytes / static_cast<double>(res.iterations)) / 1024.0;
        std::cout << "  [2]  8-bit Indexed (Full Frame, no delta):" << "\n"
                  << "       Encode: " << avg_idx_enc << " ms | Total CPU: " << avg_idx_total
                  << " ms (" << (1000.0 / avg_idx_total) << " CPU FPS)\n"
                  << "       Payload: " << avg_idx_kb << " KB/frame ("
                  << (avg_idx_kb * 30.0 / 1024.0) << " MB/s @ 30fps, "
                  << (avg_idx_kb * 60.0 / 1024.0) << " MB/s @ 60fps)\n";

        // 3a. Sliced Multi-Palette Sixel (Full Frame, strip cache OFF)
        encoder.resetDelta();
        std::vector<double> sliced_times;
        size_t sliced_bytes = 0;
        for (uint32_t i = 0; i < res.iterations; ++i) {
            auto start = std::chrono::high_resolution_clock::now();
            encoder.encodeRGB24Sixel(frames[i].data(), res.w, res.h, sixel_out, true, DitherMode::None, 20, false);
            auto finish = std::chrono::high_resolution_clock::now();
            sliced_times.push_back(std::chrono::duration<double, std::milli>(finish - start).count());
            sliced_bytes += sixel_out.size();
        }
        double avg_sliced = std::accumulate(sliced_times.begin(), sliced_times.end(), 0.0) / sliced_times.size();
        double avg_sliced_kb = (sliced_bytes / static_cast<double>(res.iterations)) / 1024.0;
        std::cout << "  [3a] Sliced Multi-Palette (Full Frame, no cache):" << "\n"
                  << "       Total CPU: " << avg_sliced << " ms (" << (1000.0 / avg_sliced) << " CPU FPS)\n"
                  << "       Payload: " << avg_sliced_kb << " KB/frame ("
                  << (avg_sliced_kb * 30.0 / 1024.0) << " MB/s @ 30fps, "
                  << (avg_sliced_kb * 60.0 / 1024.0) << " MB/s @ 60fps)\n";

        // 3b. Sliced Multi-Palette with 50% top-half static scene reuse (strip cache ON)
        encoder.resetDelta();
        std::vector<uint8_t> base_frame = generateTestFrame(res.w, res.h, 100);
        encoder.encodeRGB24Sixel(base_frame.data(), res.w, res.h, sixel_out, true, DitherMode::None, 20, true);
        std::vector<double> half_cache_times;
        size_t half_cache_bytes = 0;
        const size_t top_half_bytes = (static_cast<size_t>(res.w) * (res.h / 2)) * 3;
        for (uint32_t i = 0; i < res.iterations; ++i) {
            std::vector<uint8_t> hybrid = frames[i];
            std::memcpy(hybrid.data(), base_frame.data(), top_half_bytes);
            auto start = std::chrono::high_resolution_clock::now();
            encoder.encodeRGB24Sixel(hybrid.data(), res.w, res.h, sixel_out, true, DitherMode::None, 20, true);
            auto finish = std::chrono::high_resolution_clock::now();
            half_cache_times.push_back(std::chrono::duration<double, std::milli>(finish - start).count());
            half_cache_bytes += sixel_out.size();
        }
        double avg_half_ms = std::accumulate(half_cache_times.begin(), half_cache_times.end(), 0.0) / half_cache_times.size();
        double avg_half_kb = (half_cache_bytes / static_cast<double>(res.iterations)) / 1024.0;
        std::cout << "  [3b] Sliced Multi-Palette (50% Static Strip Cache):" << "\n"
                  << "       Total CPU: " << avg_half_ms << " ms | Payload: " << avg_half_kb << " KB/frame ("
                  << (avg_half_kb * 30.0 / 1024.0) << " MB/s @ 30fps)\n\n";
    }

    std::cout << "=========================================================\n";
    std::cout << "               Benchmark Complete!                      \n";
    std::cout << "=========================================================\n";
    return 0;
}
