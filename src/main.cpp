#include "terminal/terminal_scope.hpp"
#include "terminal/terminal_info.hpp"
#include "sixel/palette.hpp"
#include "sixel/sixel_encoder.hpp"
#include "media/ffmpeg_pipe_decoder.hpp"
#include "audio/audio_engine.hpp"
#include "ui/osd_renderer.hpp"

#include <iostream>
#include <chrono>
#include <thread>
#include <atomic>
#include <iomanip>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

#ifdef _WIN32
#include <conio.h>
#include <windows.h>
#else
#include <sys/select.h>
#include <unistd.h>
#endif

using namespace tav;

static std::atomic<bool> g_running{true};

static bool checkKeyPress(char& out_char) {
#ifdef _WIN32
    if (_kbhit()) {
        int ch = _getch();
        if (ch == 0 || ch == 224) {
            int ext = _getch();
            if (ext == 75) out_char = 'h'; // Left arrow
            else if (ext == 77) out_char = 'l'; // Right arrow
            else if (ext == 72) out_char = 'k'; // Up arrow
            else if (ext == 80) out_char = 'j'; // Down arrow
            return true;
        }
        out_char = static_cast<char>(ch);
        return true;
    }
    return false;
#else
    struct timeval tv{0, 0};
    fd_set fds;
    FD_ZERO(&fds);
    FD_SET(STDIN_FILENO, &fds);
    if (select(STDIN_FILENO + 1, &fds, nullptr, nullptr, &tv) > 0) {
        char ch = 0;
        if (read(STDIN_FILENO, &ch, 1) > 0) {
            out_char = ch;
            return true;
        }
    }
    return false;
#endif
}

int main(int argc, char* argv[]) {
    if (argc >= 2 && (std::string(argv[1]) == "--version" || std::string(argv[1]) == "-v")) {
#ifndef TAV_VERSION
#define TAV_VERSION "2.0.0"
#endif
        std::cout << "TAV " << TAV_VERSION << " (Terminal Audio Video)\n";
        return 0;
    }

    if (argc < 2 || std::string(argv[1]) == "--help" || std::string(argv[1]) == "-h") {
        std::cout << "=========================================================\n";
        std::cout << " TAV - Terminal Audio Video Player\n";
        std::cout << "=========================================================\n";
        std::cout << "Usage: tav <video_file_or_url> [max_width] [max_height] [--no-letterbox] [--dither <none|blue_noise|bayer>] [--palette <24bit|adaptive8|xterm256>]\n";
        std::cout << "       tav --version | --help\n\n";
        std::cout << "Controls (MPV Keybindings):\n";
        std::cout << "  [q / ESC]       Quit\n";
        std::cout << "  [Space / p]     Pause / Resume\n";
        std::cout << "  [Left / h]      Seek -5 seconds\n";
        std::cout << "  [Right / l]     Seek +5 seconds\n";
        std::cout << "  [Down / j]      Seek -60 seconds\n";
        std::cout << "  [Up / k]        Seek +60 seconds\n";
        std::cout << "  [9 / 0]         Volume Down / Up (-5% / +5%)\n";
        std::cout << "  [m]             Toggle Mute\n";
        std::cout << "  [o]             Toggle On-Screen Display (OSD)\n";
        std::cout << "  [d]             Cycle Dither Mode (None / Blue Noise / Bayer)\n";
        std::cout << "  [a]             Switch to 24-bit TrueColor Sixel\n";
        std::cout << "  [r]             Reset Palette to 8-bit XTerm-256 (Oklab)\n";
        return 0;
    }

    std::string video_path = argv[1];
    bool letterbox = true;
    sixel::DitherMode dither_mode = sixel::DitherMode::None;      // Default to ZERO NOISE (clean, sharp, like actual player)
    bool use_truecolor_sixel = true;                             // Default to 24-bit Sliced Sixel output
    bool use_adaptive_palette = true;

    auto dims = terminal::TerminalInfo::getDimensions();
    uint32_t max_width = dims.pixel_width;
    uint32_t max_height = dims.pixel_height;
    int pos_dim_idx = 0;

    for (int i = 2; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--no-letterbox") {
            letterbox = false;
        } else if (arg == "--fixed-palette" || arg == "--palette=xterm256") {
            use_truecolor_sixel = false;
            use_adaptive_palette = false;
        } else if (arg == "--palette" && i + 1 < argc) {
            std::string p = argv[++i];
            if (p == "xterm256" || p == "fixed") {
                use_truecolor_sixel = false;
                use_adaptive_palette = false;
            } else if (p == "8bit" || p == "adaptive8" || p == "adaptive") {
                use_truecolor_sixel = false;
                use_adaptive_palette = true;
            } else {
                use_truecolor_sixel = true;
                use_adaptive_palette = true;
            }
        } else if (arg == "--dither" && i + 1 < argc) {
            std::string d = argv[++i];
            if (d == "blue_noise" || d == "bluenoise" || d == "chafa") dither_mode = sixel::DitherMode::BlueNoise;
            else if (d == "bayer") dither_mode = sixel::DitherMode::Bayer;
            else dither_mode = sixel::DitherMode::None;
        } else if (!arg.empty() && arg[0] != '-') {
            int val = std::atoi(arg.c_str());
            if (val > 0) {
                if (pos_dim_idx == 0) max_width = static_cast<uint32_t>(val);
                else if (pos_dim_idx == 1) max_height = static_cast<uint32_t>(val);
                pos_dim_idx++;
            }
        }
    }

    max_width = (max_width == 0) ? 1280u : std::min(max_width, 3840u);
    max_height = (max_height == 0) ? 720u : std::min(max_height, 2160u);

    // Reserve dedicated strip below video for the control bar
    constexpr uint32_t kBarHeight = ui::OsdRenderer::kBarHeight;
    uint32_t max_video_height = (max_height > kBarHeight + 60) ? (max_height - kBarHeight) : max_height;

    // 1. Initialize decoder and probe metadata before modifying terminal state
    media::FFmpegPipeDecoder decoder;
    if (!decoder.open(video_path, max_width, max_video_height, letterbox)) {
        std::cerr << "\n[!] Error opening media: " << video_path << "\n";
        std::cerr << "    Reason: " << decoder.getLastError() << "\n\n";
        std::cerr << "Tip: Ensure FFmpeg is accessible. TAV automatically searches:\n";
        std::cerr << "  - Scoop: %USERPROFILE%\\scoop\\apps\\ffmpeg\\current\\bin\\ffmpeg.exe\n";
        std::cerr << "  - System PATH or FFMPEG_PATH environment variable\n";
        return 1;
    }

    const auto& meta = decoder.getMetadata();
    uint32_t render_width = decoder.getScaledWidth();
    uint32_t video_height = decoder.getScaledHeight();
    uint32_t render_height = video_height + kBarHeight;

    // 2. Initialize Audio Engine & Hardware Soundcard Output
    audio::AudioEngine audio_engine;
    bool has_audio = audio_engine.open(video_path, 0.0);

    // 3. Initialize RAII Terminal Scope
    terminal::TerminalScope::setInterruptCallback([]() {
        g_running = false;
    });
    terminal::TerminalScope term_scope;

    sixel::Palette palette;
    sixel::SixelEncoder encoder(palette);

    media::VideoFrame frame;
    std::string sixel_buffer;
    bool is_first_frame = true;
    bool palette_adapted = false;
    uint32_t frames_since_palette_update = 0;
    float last_palette_mean_r = 0.0f;
    float last_palette_mean_g = 0.0f;
    float last_palette_mean_b = 0.0f;
    bool is_paused = false;
    double current_position = 0.0;

    double target_fps = (meta.fps > 0.0) ? meta.fps : 30.0;
    auto frame_interval = std::chrono::microseconds(static_cast<int64_t>(1000000.0 / target_fps));

    // OSD State
    ui::OsdState osd_state;
    osd_state.visible = true;
    osd_state.duration_seconds = meta.duration_seconds;

#ifdef _WIN32
    HANDLE h_stdout = GetStdHandle(STD_OUTPUT_HANDLE);
#endif

    while (g_running) {
        // Handle keyboard input
        char key = 0;

        while (checkKeyPress(key)) {

            if (key == 'q' || key == 27) { // q or ESC
                g_running = false;
                break;
            } else if (key == ' ' || key == 'p') { // Space / p: Pause
                is_paused = !is_paused;
                audio_engine.setPaused(is_paused);
                osd_state.paused = is_paused;
            } else if (key == 'h') { // Seek -5s
                current_position = std::max(0.0, current_position - 5.0);
                decoder.seek(current_position);
                audio_engine.seek(current_position);
                palette_adapted = false;
                frames_since_palette_update = 0;
                encoder.resetDelta();
            } else if (key == 'l') { // Seek +5s
                current_position += 5.0;
                decoder.seek(current_position);
                audio_engine.seek(current_position);
                palette_adapted = false;
                frames_since_palette_update = 0;
                encoder.resetDelta();
            } else if (key == 'j') { // Seek -60s
                current_position = std::max(0.0, current_position - 60.0);
                decoder.seek(current_position);
                audio_engine.seek(current_position);
                palette_adapted = false;
                frames_since_palette_update = 0;
                encoder.resetDelta();
            } else if (key == 'k') { // Seek +60s
                current_position += 60.0;
                decoder.seek(current_position);
                audio_engine.seek(current_position);
                palette_adapted = false;
                frames_since_palette_update = 0;
                encoder.resetDelta();
            } else if (key == '9') { // Volume down
                audio_engine.setVolume(audio_engine.getVolume() - 0.05f);
            } else if (key == '0') { // Volume up
                audio_engine.setVolume(audio_engine.getVolume() + 0.05f);
            } else if (key == 'm') { // Mute
                audio_engine.toggleMute();
            } else if (key == 'o') { // Toggle OSD
                osd_state.visible = !osd_state.visible;
            } else if (key == 'd') { // Cycle dither mode
                if (dither_mode == sixel::DitherMode::None) {
                    dither_mode = sixel::DitherMode::BlueNoise;
                    osd_state.custom_message = "Dither: Subtle Blue Noise";
                } else if (dither_mode == sixel::DitherMode::BlueNoise) {
                    dither_mode = sixel::DitherMode::Bayer;
                    osd_state.custom_message = "Dither: Bayer 8x8";
                } else {
                    dither_mode = sixel::DitherMode::None;
                    osd_state.custom_message = "Dither: None (Zero Noise, Actual Player)";
                }
                encoder.resetDelta();
            } else if (key == 'a') { // 24-bit TrueColor Sixel
                use_truecolor_sixel = true;
                use_adaptive_palette = true;
                encoder.resetDelta();
                osd_state.custom_message = "Color: 24-bit TrueColor Sixel";
            } else if (key == 'r') { // Reset palette to 8-bit XTerm-256
                use_truecolor_sixel = false;
                use_adaptive_palette = false;
                palette.resetToXterm256();
                palette_adapted = false;
                frames_since_palette_update = 0;
                encoder.resetDelta();
                osd_state.custom_message = "Palette: 8-bit XTerm-256 (Oklab)";
            }
        }

        if (!g_running) break;

        if (is_paused) {
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
            continue;
        }

        auto start_render_time = std::chrono::high_resolution_clock::now();

        if (!decoder.readFrame(frame)) {
            // EOF reached
            break;
        }

        // Analyze adaptive palette using only video pixels (not the bottom control bar)
        if (!use_truecolor_sixel && use_adaptive_palette) {
            auto metrics = sixel::Palette::analyzeFrame(frame.rgb_data.data(), render_width, video_height);

            bool should_adapt = false;
            if (metrics.valid_range) {
                if (!palette_adapted) {
                    // Initial adaptation on first illuminated frame
                    should_adapt = true;
                } else if (!palette.hasColor() && metrics.has_color) {
                    // Monochrome to color transition (e.g. B&W intro -> full color scene)
                    should_adapt = true;
                } else if (frames_since_palette_update >= 15 && metrics.max_val >= palette.getMaxVal() + 40) {
                    // Dynamic range expansion (e.g. fade-in completing to full brightness)
                    should_adapt = true;
                } else if (frames_since_palette_update >= 15 && metrics.max_chroma >= palette.getMaxChroma() + 40) {
                    // Color saturation expansion (e.g. colorful elements emerging)
                    should_adapt = true;
                } else if (frames_since_palette_update >= 30) {
                    // Scene cut detection: significant mean RGB shift
                    float diff = std::abs(metrics.mean_r - last_palette_mean_r) +
                                 std::abs(metrics.mean_g - last_palette_mean_g) +
                                 std::abs(metrics.mean_b - last_palette_mean_b);
                    if (diff > 45.0f) {
                        should_adapt = true;
                    } else if (frames_since_palette_update >= 180 && diff > 20.0f) {
                        // Gradual lighting/color shift over time
                        should_adapt = true;
                    }
                }
            }

            if (should_adapt) {
                if (palette.buildAdaptivePalette(frame.rgb_data.data(), render_width, video_height)) {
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

        // Master Clock Synchronization
        double video_pts = static_cast<double>(frame.pts_ms) / 1000.0;
        current_position = video_pts;

        if (has_audio) {
            double audio_clock = audio_engine.getMasterClock();
            double time_diff = video_pts - audio_clock;

            // Frame drop policy: if video is lagging behind audio by > 45ms, drop Sixel render
            if (time_diff < -0.045) {
                continue; // Skip encoding to catch up to audio master
            }

            // Precision wait if video is early
            if (time_diff > 0.005) {
                int64_t wait_us = static_cast<int64_t>(time_diff * 1000000.0);
                std::this_thread::sleep_for(std::chrono::microseconds(wait_us));
            }
        }

        // Update OSD properties and draw control bar in dedicated area below video
        osd_state.current_seconds = current_position;
        osd_state.volume = audio_engine.getVolume();
        osd_state.muted = audio_engine.isMuted();

        const size_t video_bytes = static_cast<size_t>(render_width) * video_height * 3;
        const size_t total_bytes = static_cast<size_t>(render_width) * render_height * 3;
        if (frame.rgb_data.size() < total_bytes) {
            frame.rgb_data.resize(total_bytes);
        }
        std::memset(frame.rgb_data.data() + video_bytes, 0, total_bytes - video_bytes);

        if (osd_state.visible) {
            ui::OsdRenderer::render(frame.rgb_data.data(), render_width, render_height, osd_state);
        }

        // Encode frame to 24-bit Sliced Sixel (or legacy 8-bit indexed Sixel)
        if (use_truecolor_sixel) {
            encoder.encodeRGB24Sixel(
                frame.rgb_data.data(),
                render_width,
                render_height,
                sixel_buffer,
                true, // Synchronized update (\033[?2026h)
                dither_mode,
                dims.cell_height
            );
        } else {
            encoder.encodeRGB(
                frame.rgb_data.data(),
                render_width,
                render_height,
                sixel_buffer,
                true, // Always emit palette header so terminal color registers never revert
                true, // Synchronized update (\033[?2026h)
                false, // Send complete frames for flawless, rock-solid display
                dither_mode
            );
        }
        is_first_frame = false;

        // Atomic write to terminal output
#ifdef _WIN32
        DWORD bytes_written = 0;
        WriteFile(
            h_stdout,
            sixel_buffer.data(),
            static_cast<DWORD>(sixel_buffer.size()),
            &bytes_written,
            nullptr
        );
#else
        (void)write(STDOUT_FILENO, sixel_buffer.data(), sixel_buffer.size());
#endif

        // Fallback timer if audio track is absent
        if (!has_audio) {
            auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(
                std::chrono::high_resolution_clock::now() - start_render_time
            );
            if (elapsed < frame_interval) {
                std::this_thread::sleep_for(frame_interval - elapsed);
            }
        }
    }

    audio_engine.close();
    decoder.close();
    term_scope.restore();
    return 0;
}
