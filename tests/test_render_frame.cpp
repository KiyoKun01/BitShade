#include "sixel/palette.hpp"
#include "sixel/sixel_encoder.hpp"
#include "media/ffmpeg_pipe_decoder.hpp"
#include "ui/osd_renderer.hpp"

#include <cstddef>
#include <cstring>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

using namespace bitshade;

static int runSyntheticFrameTest() {
    constexpr uint32_t w = 640;
    constexpr uint32_t video_h = 360;
    constexpr uint32_t h = video_h + ui::OsdRenderer::kBarHeight;
    std::vector<uint8_t> rgb(static_cast<size_t>(w) * h * 3, 0);
    for (uint32_t y = 0; y < video_h; ++y) {
        for (uint32_t x = 0; x < w; ++x) {
            size_t idx = (static_cast<size_t>(y) * w + x) * 3;
            rgb[idx + 0] = static_cast<uint8_t>((x * 255) / w);
            rgb[idx + 1] = static_cast<uint8_t>((y * 255) / video_h);
            rgb[idx + 2] = static_cast<uint8_t>(((x + y) * 127) / (w + video_h));
        }
    }

    const size_t video_bytes = static_cast<size_t>(w) * video_h * 3;
    std::vector<uint8_t> expected_video(rgb.begin(), rgb.begin() + static_cast<ptrdiff_t>(video_bytes));

    ui::OsdState osd;
    osd.visible = true;
    osd.current_seconds = 120.0;
    osd.duration_seconds = 142.0;
    ui::OsdRenderer::render(rgb.data(), w, h, osd);

    if (std::memcmp(rgb.data(), expected_video.data(), video_bytes) != 0) {
        std::cerr << "[!] OSD bar modified video region above kBarHeight\n";
        return 1;
    }

    sixel::Palette pal;
    sixel::SixelEncoder enc(pal);
    std::string out;
    enc.encodeRGB24Sixel(rgb.data(), w, h, out, true, sixel::DitherMode::None, 20, false);
    if (out.empty() || out.find("\033[?2026h") == std::string::npos ||
        out.find("\033[?2026l") == std::string::npos ||
        out.find("\033\\") == std::string::npos) {
        std::cerr << "[!] Synthetic sliced Sixel frame render produced invalid output\n";
        return 1;
    }

    std::cout << "[+] Synthetic Sliced Multi-Palette Sixel frame test passed (" << out.size() << " bytes)\n";
    return 0;
}

int main(int argc, char* argv[]) {
    if (argc < 2) {
        std::cout << "Usage: test_render_frame <image_or_video_file>\n";
        std::cout << "[*] No input supplied; running built-in synthetic frame test.\n";
        return runSyntheticFrameTest();
    }

    std::string input = argv[1];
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

    sixel::Palette pal;
    sixel::SixelEncoder enc(pal);
    std::string out;
    enc.encodeRGB24Sixel(frame.rgb_data.data(), w, h, out, true, sixel::DitherMode::None);

    std::ofstream f("test_sliced_sixel.sixel", std::ios::binary);
    f.write(out.data(), out.size());
    std::cout << "[+] Wrote test_sliced_sixel.sixel (" << out.size() << " bytes)\n";

    decoder.close();
    return 0;
}
