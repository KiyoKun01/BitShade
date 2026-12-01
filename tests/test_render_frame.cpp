#include "sixel/palette.hpp"
#include "sixel/sixel_encoder.hpp"
#include "media/ffmpeg_pipe_decoder.hpp"
#include <iostream>
#include <fstream>

using namespace sixelcinema;

int main(int argc, char* argv[]) {
    std::string input = (argc > 1) ? argv[1] : "ss.png";
    std::cout << "[+] Loading image/frame: " << input << "\n";

    media::FFmpegPipeDecoder decoder;
    if (!decoder.open(input, 1280, 720, true)) {
        std::cerr << "[!] Failed to open: " << decoder.getLastError() << "\n";
        return 1;
    }

    media::VideoFrame frame;
    if (!decoder.readFrame(frame)) {
        std::cerr << "[!] Failed to read frame\n";
        return 1;
    }

    uint32_t w = decoder.getScaledWidth();
    uint32_t h = decoder.getScaledHeight();
    std::cout << "[+] Frame decoded: " << w << "x" << h << "\n";

    // 0. Exact Colors + Zero Noise (Adaptive Palette + DitherMode::None)
    {
        sixel::Palette pal;
        pal.buildAdaptivePalette(frame.rgb_data.data(), w, h);
        sixel::SixelEncoder enc(pal);
        std::string out;
        enc.encodeRGB(frame.rgb_data.data(), w, h, out, true, false, false, sixel::DitherMode::None);

        std::ofstream f("test_exact_nonoise.sixel", std::ios::binary);
        f.write(out.data(), out.size());
        std::cout << "[+] Wrote test_exact_nonoise.sixel (" << out.size() << " bytes) [ZERO NOISE, EXACT COLORS]\n";
    }

    // 1. Blue Noise + Oklab XTerm256
    {
        sixel::Palette pal;
        sixel::SixelEncoder enc(pal);
        std::string out;
        enc.encodeRGB(frame.rgb_data.data(), w, h, out, true, false, false, sixel::DitherMode::BlueNoise);

        std::ofstream f("test_bluenoise.sixel", std::ios::binary);
        f.write(out.data(), out.size());
        std::cout << "[+] Wrote test_bluenoise.sixel (" << out.size() << " bytes)\n";
    }

    // 2. Blue Noise + Adaptive Palette (Median Cut)
    {
        sixel::Palette pal;
        pal.buildAdaptivePalette(frame.rgb_data.data(), w, h);
        sixel::SixelEncoder enc(pal);
        std::string out;
        enc.encodeRGB(frame.rgb_data.data(), w, h, out, true, false, false, sixel::DitherMode::BlueNoise);

        std::ofstream f("test_adaptive_bluenoise.sixel", std::ios::binary);
        f.write(out.data(), out.size());
        std::cout << "[+] Wrote test_adaptive_bluenoise.sixel (" << out.size() << " bytes)\n";
    }

    // 3. Classic Bayer 8x8
    {
        sixel::Palette pal;
        sixel::SixelEncoder enc(pal);
        std::string out;
        enc.encodeRGB(frame.rgb_data.data(), w, h, out, true, false, false, sixel::DitherMode::Bayer);

        std::ofstream f("test_bayer.sixel", std::ios::binary);
        f.write(out.data(), out.size());
        std::cout << "[+] Wrote test_bayer.sixel (" << out.size() << " bytes)\n";
    }

    // 4. 24-bit TrueColor Sliced Sixel (Zero Noise, Per-Strip Optimal 24-bit Palettes)
    {
        sixel::Palette pal;
        sixel::SixelEncoder enc(pal);
        std::string out;
        enc.encodeRGB24Sixel(frame.rgb_data.data(), w, h, out, true, sixel::DitherMode::None);

        std::ofstream f("test_24bit_sixel.sixel", std::ios::binary);
        f.write(out.data(), out.size());
        std::cout << "[+] Wrote test_24bit_sixel.sixel (" << out.size() << " bytes) [24-BIT SLICED SIXEL, ZERO NOISE]\n";
    }

    decoder.close();
    std::cout << "[+] Done!\n";
    return 0;
}
