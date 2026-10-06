#include "sixel/palette.hpp"
#include "sixel/sixel_encoder.hpp"
#include "media/ffmpeg_pipe_decoder.hpp"
#include "ui/osd_renderer.hpp"
#include <iostream>
#include <fstream>

using namespace sixelcinema;

int main() {
    std::string video_path = "C:\\Users\\Acer\\Downloads\\123.mp4";
    std::cout << "[+] Opening video: " << video_path << "\n";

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
    bool palette_dirty = false;

    // Simulate main.cpp loop for 50 frames (2 seconds at 25 fps)
    for (int frame_idx = 0; frame_idx < 55; ++frame_idx) {
        if (!decoder.readFrame(frame)) {
            std::cout << "EOF at frame " << frame_idx << "\n";
            break;
        }

        if (use_adaptive_palette && (is_first_frame || !palette_dirty)) {
            static bool s_palette_adapted = false;
            if (!s_palette_adapted) {
                if (palette.buildAdaptivePalette(frame.rgb_data.data(), render_width, render_height)) {
                    palette_dirty = true;
                    s_palette_adapted = true;
                    encoder.resetDelta();
                }
            }
        }

        encoder.encodeRGB(
            frame.rgb_data.data(),
            render_width,
            render_height,
            sixel_buffer,
            is_first_frame || palette_dirty || (frame_idx == 50),
            true,
            !palette_dirty && (frame_idx != 50),
            dither_mode
        );
        is_first_frame = false;
        palette_dirty = false;

        if (frame_idx == 50) {
            std::ofstream f("frame_at_2sec.sixel", std::ios::binary);
            f.write(sixel_buffer.data(), sixel_buffer.size());
            std::cout << "[+] Saved frame_at_2sec.sixel at frame 50 (pts_ms=" << frame.pts_ms << ")\n";
        }
    }

    decoder.close();
    std::cout << "[+] Done!\n";
    return 0;
}
