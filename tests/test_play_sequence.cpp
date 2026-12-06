#include "sixel/palette.hpp"
#include "sixel/sixel_encoder.hpp"
#include "media/ffmpeg_pipe_decoder.hpp"

#include <cmath>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

using namespace bitshade;

static int runSyntheticSequenceTest() {
    constexpr uint32_t kWidth = 640;
    constexpr uint32_t kHeight = 360;
    constexpr int kFrames = 5;

    sixel::Palette palette;
    sixel::SixelEncoder encoder(palette);
    std::vector<uint8_t> rgb(static_cast<size_t>(kWidth) * kHeight * 3);
    std::string sixel_buffer;

    for (int f = 0; f < kFrames; ++f) {
        for (uint32_t y = 0; y < kHeight; ++y) {
            for (uint32_t x = 0; x < kWidth; ++x) {
                size_t idx = (static_cast<size_t>(y) * kWidth + x) * 3;
                rgb[idx + 0] = static_cast<uint8_t>((x * 255) / kWidth);
                rgb[idx + 1] = static_cast<uint8_t>((y * 255) / kHeight);
                rgb[idx + 2] = static_cast<uint8_t>((f * 50 + (x + y) / 4) & 0xFF);
            }
        }

        encoder.encodeRGB24Sixel(rgb.data(), kWidth, kHeight, sixel_buffer, true, sixel::DitherMode::None, 20, false);
        if (sixel_buffer.empty() || sixel_buffer.find("\033[?2026h") == std::string::npos ||
            sixel_buffer.find("\033[?2026l") == std::string::npos) {
            std::cerr << "[!] Synthetic frame " << f << " produced invalid Sixel payload\n";
            return 1;
        }
    }

    std::cout << "[+] Synthetic Sliced Multi-Palette Sixel sequence passed (" << kFrames
              << " frames, last payload " << sixel_buffer.size() << " bytes)\n";
    return 0;
}

int main(int argc, char* argv[]) {
    if (argc < 2) {
        std::cout << "Usage: test_play_sequence <video_file> [max_frames]\n";
        std::cout << "[*] No video path supplied; running built-in synthetic sliced sequence test.\n";
        return runSyntheticSequenceTest();
    }

    std::string video_path = argv[1];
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
    media::VideoFrame frame;
    std::string sixel_buffer;

    int decoded_frames = 0;
    for (int frame_idx = 0; frame_idx < max_frames; ++frame_idx) {
        if (!decoder.readFrame(frame)) {
            std::cout << "[*] EOF at frame " << frame_idx << "\n";
            break;
        }

        encoder.encodeRGB24Sixel(
            frame.rgb_data.data(),
            render_width,
            render_height,
            sixel_buffer,
            true,
            sixel::DitherMode::None
        );
        decoded_frames++;
    }

    decoder.close();
    std::cout << "[+] Encoded " << decoded_frames << " frames cleanly in Sliced Multi-Palette Sixel.\n";
    return (decoded_frames > 0) ? 0 : 1;
}
