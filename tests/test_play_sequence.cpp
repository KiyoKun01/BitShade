#include "sixel/palette.hpp"
#include "sixel/sixel_encoder.hpp"
#include "media/ffmpeg_pipe_decoder.hpp"
#include "ui/osd_renderer.hpp"
#include <iostream>
#include <fstream>

using namespace sixelcinema;

int main(int argc, char* argv[]) {
    std::string video_path = (argc > 1) ? argv[1] : "C:\\Users\\Acer\\Downloads\\Color banding test.mp4";
    int max_frames = (argc > 2) ? std::stoi(argv[2]) : 150;
    std::cout << "[+] Opening video: " << video_path << " (frames: " << max_frames << ")\n";

    media::FFmpegPipeDecoder decoder;
    if (!decoder.open(video_path, 1280, 720, true)) {
        std::cerr << "[!] Failed to open video: " << decoder.getLastError() << "\n";
        return 1;
    }

    uint32_t render_width = decoder.getScaledWidth();
    uint32_t render_height = decoder.getScaledHeight();

    sixel::Palette palette;
    sixel::SixelEncoder encoder(palette);
    sixel::DitherMode dither_mode = sixel::DitherMode::None;
    bool use_adaptive_palette = true;

    media::VideoFrame frame;
    std::string sixel_buffer;
    bool is_first_frame = true;
    bool palette_adapted = false;
    uint32_t frames_since_palette_update = 0;
    float last_palette_mean_r = 0.0f;
    float last_palette_mean_g = 0.0f;
    float last_palette_mean_b = 0.0f;

    for (int frame_idx = 0; frame_idx < max_frames; ++frame_idx) {
        if (!decoder.readFrame(frame)) {
            std::cout << "EOF at frame " << frame_idx << "\n";
            break;
        }

        if (use_adaptive_palette) {
            auto metrics = sixel::Palette::analyzeFrame(frame.rgb_data.data(), render_width, render_height);
            bool should_adapt = false;

            if (metrics.valid_range) {
                if (!palette_adapted) {
                    should_adapt = true;
                    std::cout << "[*] Frame " << frame_idx << ": Initial palette adaptation (has_color=" << metrics.has_color << ")\n";
                } else if (!palette.hasColor() && metrics.has_color) {
                    should_adapt = true;
                    std::cout << "[*] Frame " << frame_idx << ": Monochrome -> Color transition detected!\n";
                } else if (frames_since_palette_update >= 15 && metrics.max_val >= palette.getMaxVal() + 40) {
                    should_adapt = true;
                    std::cout << "[*] Frame " << frame_idx << ": Dynamic range expansion (" << static_cast<int>(palette.getMaxVal()) << " -> " << static_cast<int>(metrics.max_val) << ")\n";
                } else if (frames_since_palette_update >= 15 && metrics.max_chroma >= palette.getMaxChroma() + 40) {
                    should_adapt = true;
                    std::cout << "[*] Frame " << frame_idx << ": Color saturation expansion (" << static_cast<int>(palette.getMaxChroma()) << " -> " << static_cast<int>(metrics.max_chroma) << ")\n";
                } else if (frames_since_palette_update >= 30) {
                    float diff = std::abs(metrics.mean_r - last_palette_mean_r) +
                                 std::abs(metrics.mean_g - last_palette_mean_g) +
                                 std::abs(metrics.mean_b - last_palette_mean_b);
                    if (diff > 45.0f) {
                        should_adapt = true;
                        std::cout << "[*] Frame " << frame_idx << ": Scene cut detected (diff=" << diff << ")\n";
                    } else if (frames_since_palette_update >= 180 && diff > 20.0f) {
                        should_adapt = true;
                        std::cout << "[*] Frame " << frame_idx << ": Periodic palette shift (diff=" << diff << ")\n";
                    }
                }
            }

            if (should_adapt) {
                if (palette.buildAdaptivePalette(frame.rgb_data.data(), render_width, render_height)) {
                    palette_adapted = true;
                    frames_since_palette_update = 0;
                    last_palette_mean_r = metrics.mean_r;
                    last_palette_mean_g = metrics.mean_g;
                    last_palette_mean_b = metrics.mean_b;
                    encoder.resetDelta();
                } else {
                    frames_since_palette_update++;
                }
            } else {
                frames_since_palette_update++;
            }
        }

        encoder.encodeRGB(
            frame.rgb_data.data(),
            render_width,
            render_height,
            sixel_buffer,
            true, // Always emit palette header
            true,
            false,
            dither_mode
        );
        is_first_frame = false;

        if (frame_idx == 115) {
            std::ofstream f("Test/test_color_banding_f115.sixel", std::ios::binary);
            f.write(sixel_buffer.data(), sixel_buffer.size());
            std::cout << "[+] Saved Test/test_color_banding_f115.sixel at frame 115 (pts_ms=" << frame.pts_ms << ")\n";
        } else if (frame_idx == 840) {
            std::ofstream f("Test/test_color_banding_f840.sixel", std::ios::binary);
            f.write(sixel_buffer.data(), sixel_buffer.size());
            std::cout << "[+] Saved Test/test_color_banding_f840.sixel at frame 840 (pts_ms=" << frame.pts_ms << ")\n";
        }
    }

    decoder.close();
    std::cout << "[+] Done!\n";
    return 0;
}
