#include "terminal/terminal_scope.hpp"
#include "terminal/terminal_info.hpp"
#include "terminal/io_utils.hpp"
#include "sixel/palette.hpp"
#include "sixel/sixel_encoder.hpp"
#include "media/ffmpeg_pipe_decoder.hpp"
#include "audio/audio_engine.hpp"
#include "ui/osd_renderer.hpp"
#include "ipc/ipc_server.hpp"

#include <iostream>
#include <chrono>
#include <thread>
#include <atomic>
#include <iomanip>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#ifdef _WIN32
#include <conio.h>
#include <windows.h>
#else
#include <sys/select.h>
#include <unistd.h>
#endif

using namespace bitshade;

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
            else return false;
            return true;
        }
        if (ch == 27) {
            // Disambiguate standalone ESC from VT escape/arrow sequences under ConPTY
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
            if (_kbhit()) {
                std::string seq(1, '\033');
                while (_kbhit() && seq.size() < 16) {
                    char next_ch = static_cast<char>(_getch());
                    seq.push_back(next_ch);
                    if (seq.size() >= 3 && (seq[1] == '[' || seq[1] == 'O') &&
                        next_ch >= 0x40 && next_ch <= 0x7E) {
                        break;
                    }
                }
                char mapped = terminal::mapAnsiEscapeSequence(seq);
                if (mapped != 0) {
                    out_char = mapped;
                    return true;
                }
                return false;
            }
        }
        out_char = static_cast<char>(ch);
        return true;
    }
    return false;
#else
    auto readByteWithTimeout = [](char& byte_out, int timeout_ms) -> bool {
        struct timeval tv{0, timeout_ms * 1000};
        fd_set fds;
        FD_ZERO(&fds);
        FD_SET(STDIN_FILENO, &fds);
        if (select(STDIN_FILENO + 1, &fds, nullptr, nullptr, &tv) > 0) {
            return read(STDIN_FILENO, &byte_out, 1) > 0;
        }
        return false;
    };

    char ch = 0;
    if (!readByteWithTimeout(ch, 0)) {
        return false;
    }

    if (ch == '\033') {
        std::string seq(1, '\033');
        char next_ch = 0;
        if (readByteWithTimeout(next_ch, 10)) {
            seq.push_back(next_ch);
            if (next_ch == '[' || next_ch == 'O') {
                while (seq.size() < 16 && readByteWithTimeout(next_ch, 5)) {
                    seq.push_back(next_ch);
                    if (next_ch >= 0x40 && next_ch <= 0x7E) {
                        break;
                    }
                }
            }
        }
        char mapped = terminal::mapAnsiEscapeSequence(seq);
        if (mapped != 0) {
            out_char = mapped;
            return true;
        }
        return false;
    }

    out_char = ch;
    return true;
#endif
}

struct ObservedProperty {
    uint64_t client_id{0};
    int64_t id{0};
    std::string name;
    std::string last_json;
};

static std::string ditherToString(sixel::DitherMode mode) {
    switch (mode) {
        case sixel::DitherMode::BlueNoise: return "blue_noise";
        case sixel::DitherMode::Bayer:     return "bayer";
        case sixel::DitherMode::None:      return "none";
    }
    return "none";
}

static bool parseBoolValue(const ipc::IpcValue& v, bool& out) {
    if (v.type == ipc::IpcValue::Type::Bool) {
        out = v.bool_val;
        return true;
    }
    if (v.type == ipc::IpcValue::Type::Number) {
        out = (v.num_val != 0.0);
        return true;
    }
    if (v.type == ipc::IpcValue::Type::String) {
        if (v.str_val == "yes" || v.str_val == "true" || v.str_val == "1") {
            out = true;
            return true;
        }
        if (v.str_val == "no" || v.str_val == "false" || v.str_val == "0") {
            out = false;
            return true;
        }
    }
    return false;
}

int main(int argc, char* argv[]) {
    if (argc >= 2 && (std::string(argv[1]) == "--version" || std::string(argv[1]) == "-v")) {
#ifndef BITSHADE_VERSION
#define BITSHADE_VERSION "2.1.2"
#endif
        std::cout << "BITSHADE " << BITSHADE_VERSION << " - Terminal Video Player\n";
        std::cout << "Every frame. Every shade. In your terminal.\n";
        return 0;
    }

    if (argc < 2 || std::string(argv[1]) == "--help" || std::string(argv[1]) == "-h") {
        std::cout << "=========================================================\n";
        std::cout << " BITSHADE - Terminal Video Player\n";
        std::cout << " Every frame. Every shade. In your terminal.\n";
        std::cout << "=========================================================\n";
        std::cout << "Usage: bitshade <video_file_or_url> [max_width] [max_height] [--no-letterbox] [--dither <none|blue_noise|bayer>] [--palette <sliced|adaptive8|xterm256>] [--no-strip-cache] [--stats] [--input-ipc-server <path>]\n";
        std::cout << "       bitshade --version | --help\n\n";
        std::cout << "Controls:\n";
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
        std::cout << "  [a]             Switch to Sliced Multi-Palette Sixel\n";
        std::cout << "  [r]             Reset Palette to 8-bit XTerm-256 (Oklab)\n";
        return 0;
    }

    std::string video_path;
    std::string ipc_server_path;
    bool letterbox = true;
    bool use_strip_cache = true;
    bool print_stats = false;
    sixel::DitherMode dither_mode = sixel::DitherMode::None;      // Default to zero dither noise
    bool use_sliced_sixel = true;                                // Default to Sliced Multi-Palette Sixel
    bool use_adaptive_palette = true;

    auto dims = terminal::TerminalInfo::getDimensions();
    uint32_t max_width = dims.pixel_width;
    uint32_t max_height = dims.pixel_height;
    int pos_dim_idx = 0;

    auto applyPaletteArg = [&](const std::string& p) {
        if (p == "xterm256" || p == "fixed") {
            use_sliced_sixel = false;
            use_adaptive_palette = false;
        } else if (p == "8bit" || p == "adaptive8" || p == "adaptive") {
            use_sliced_sixel = false;
            use_adaptive_palette = true;
        } else {
            use_sliced_sixel = true;
            use_adaptive_palette = true;
        }
    };
    auto applyDitherArg = [&](const std::string& d) {
        if (d == "blue_noise" || d == "bluenoise" || d == "chafa") dither_mode = sixel::DitherMode::BlueNoise;
        else if (d == "bayer") dither_mode = sixel::DitherMode::Bayer;
        else dither_mode = sixel::DitherMode::None;
    };

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--no-letterbox") {
            letterbox = false;
        } else if (arg == "--no-strip-cache") {
            use_strip_cache = false;
        } else if (arg == "--stats") {
            print_stats = true;
        } else if (arg == "--fixed-palette") {
            applyPaletteArg("xterm256");
        } else if (arg == "--palette" && i + 1 < argc) {
            applyPaletteArg(argv[++i]);
        } else if (arg.rfind("--palette=", 0) == 0) {
            applyPaletteArg(arg.substr(10));
        } else if (arg == "--dither" && i + 1 < argc) {
            applyDitherArg(argv[++i]);
        } else if (arg.rfind("--dither=", 0) == 0) {
            applyDitherArg(arg.substr(9));
        } else if (arg == "--input-ipc-server" && i + 1 < argc) {
            ipc_server_path = argv[++i];
        } else if (arg.rfind("--input-ipc-server=", 0) == 0) {
            ipc_server_path = arg.substr(19);
        } else if (!arg.empty() && arg[0] != '-') {
            if (video_path.empty()) {
                video_path = arg;
            } else {
                int val = std::atoi(arg.c_str());
                if (val > 0) {
                    if (pos_dim_idx == 0) max_width = static_cast<uint32_t>(val);
                    else if (pos_dim_idx == 1) max_height = static_cast<uint32_t>(val);
                    pos_dim_idx++;
                }
            }
        }
    }

    if (video_path.empty()) {
        std::cerr << "[!] Missing media file or URL.\n";
        return 1;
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
        std::cerr << "Tip: Ensure FFmpeg is accessible. BitShade automatically searches:\n";
        std::cerr << "  - Scoop: %USERPROFILE%\\scoop\\apps\\ffmpeg\\current\\bin\\ffmpeg.exe\n";
        std::cerr << "  - System PATH or FFMPEG_PATH environment variable\n";
        return 1;
    }

    // 2. Start optional JSON IPC backend before switching to alt-screen
    ipc::IpcServer ipc_server;
    if (!ipc_server_path.empty()) {
        if (!ipc_server.start(ipc_server_path)) {
            std::cerr << "\n[!] Failed to start IPC server at '" << ipc_server_path
                      << "': " << ipc_server.getLastError() << "\n";
            decoder.close();
            return 1;
        }
    }

    const auto& meta = decoder.getMetadata();
    uint32_t render_width = decoder.getScaledWidth();
    uint32_t video_height = decoder.getScaledHeight();
    uint32_t render_height = video_height + kBarHeight;

    // 3. Initialize Audio Engine & Hardware Soundcard Output
    audio::AudioEngine audio_engine;
    bool has_audio = audio_engine.open(video_path, 0.0);

    // 4. Initialize RAII Terminal Scope
    terminal::TerminalScope::setInterruptCallback([]() {
        g_running = false;
    });
    terminal::TerminalScope term_scope;

    sixel::Palette palette;
    sixel::SixelEncoder encoder(palette);

    media::VideoFrame frame;
    std::vector<uint8_t> cached_video_frame;
    bool has_cached_frame = false;
    bool need_paused_redraw = false;
    bool seek_while_paused = false;

    std::string sixel_buffer;
    bool palette_adapted = false;
    uint32_t frames_since_palette_update = 0;
    float last_palette_mean_r = 0.0f;
    float last_palette_mean_g = 0.0f;
    float last_palette_mean_b = 0.0f;
    bool is_paused = false;
    bool quit_requested = false;
    double current_position = 0.0;

    uint64_t displayed_frames = 0;
    uint64_t dropped_frames = 0;
    double actual_fps = 0.0;
    uint64_t fps_window_frames = 0;
    auto fps_window_start = std::chrono::steady_clock::now();

    double target_fps = (meta.fps > 0.0) ? meta.fps : 30.0;
    auto frame_interval = std::chrono::microseconds(static_cast<int64_t>(1000000.0 / target_fps));

    // OSD State
    ui::OsdState osd_state;
    osd_state.visible = true;
    osd_state.duration_seconds = meta.duration_seconds;

    std::vector<ObservedProperty> observed_props;

    auto performSeek = [&](double target_sec) {
        double clamped = std::max(0.0, target_sec);
        if (meta.duration_seconds > 0.0) {
            clamped = std::min(clamped, meta.duration_seconds);
        }
        current_position = clamped;
        decoder.seek(current_position);
        audio_engine.seek(current_position);
        palette_adapted = false;
        frames_since_palette_update = 0;
        encoder.resetDelta();
        if (is_paused) {
            seek_while_paused = true;
            need_paused_redraw = true;
        }
        ipc_server.broadcastEvent("seek");
    };

    auto setPausedState = [&](bool paused) {
        if (is_paused != paused) {
            is_paused = paused;
            audio_engine.setPaused(is_paused);
            osd_state.paused = is_paused;
            need_paused_redraw = true;
            ipc_server.broadcastEvent(is_paused ? "pause" : "unpause");
        }
    };

    auto getProperty = [&](const std::string& prop, ipc::IpcValue& out) -> bool {
        if (prop == "pause") {
            out = ipc::IpcValue::makeBool(is_paused);
        } else if (prop == "mute") {
            out = ipc::IpcValue::makeBool(audio_engine.isMuted());
        } else if (prop == "volume") {
            out = ipc::IpcValue::makeNumber(std::round(audio_engine.getVolume() * 1000.0) / 10.0);
        } else if (prop == "time-pos" || prop == "playback-time") {
            out = ipc::IpcValue::makeNumber(current_position);
        } else if (prop == "duration") {
            out = ipc::IpcValue::makeNumber(meta.duration_seconds);
        } else if (prop == "percent-pos") {
            double pct = (meta.duration_seconds > 0.0) ? (current_position / meta.duration_seconds) * 100.0 : 0.0;
            out = ipc::IpcValue::makeNumber(std::clamp(pct, 0.0, 100.0));
        } else if (prop == "eof-reached") {
            out = ipc::IpcValue::makeBool(!g_running && !quit_requested);
        } else if (prop == "path") {
            out = ipc::IpcValue::makeString(video_path);
        } else if (prop == "filename" || prop == "media-title") {
            out = ipc::IpcValue::makeString(std::filesystem::path(video_path).filename().string());
        } else if (prop == "width") {
            out = ipc::IpcValue::makeNumber(render_width);
        } else if (prop == "height") {
            out = ipc::IpcValue::makeNumber(video_height);
        } else if (prop == "osd-width") {
            out = ipc::IpcValue::makeNumber(render_width);
        } else if (prop == "osd-height") {
            out = ipc::IpcValue::makeNumber(render_height);
        } else if (prop == "fps" || prop == "estimated-vf-fps") {
            out = ipc::IpcValue::makeNumber(target_fps);
        } else if (prop == "displayed-fps" || prop == "actual-fps") {
            out = ipc::IpcValue::makeNumber(std::round(actual_fps * 100.0) / 100.0);
        } else if (prop == "drop-frame-count") {
            out = ipc::IpcValue::makeNumber(static_cast<double>(dropped_frames));
        } else if (prop == "osd") {
            out = ipc::IpcValue::makeBool(osd_state.visible);
        } else if (prop == "dither") {
            out = ipc::IpcValue::makeString(ditherToString(dither_mode));
        } else if (prop == "palette") {
            out = ipc::IpcValue::makeString(use_sliced_sixel ? "sliced" : (use_adaptive_palette ? "adaptive8" : "xterm256"));
        } else if (prop == "audio" || prop == "has-audio") {
            out = ipc::IpcValue::makeBool(has_audio);
        } else {
            return false;
        }
        return true;
    };

    auto setProperty = [&](const std::string& prop, const ipc::IpcValue& val) -> std::string {
        if (prop == "pause") {
            bool b = false;
            if (!parseBoolValue(val, b)) return "invalid parameter";
            setPausedState(b);
            return "success";
        }
        if (prop == "mute") {
            bool b = false;
            if (!parseBoolValue(val, b)) return "invalid parameter";
            if (audio_engine.isMuted() != b) audio_engine.toggleMute();
            need_paused_redraw = true;
            return "success";
        }
        if (prop == "volume") {
            if (val.type != ipc::IpcValue::Type::Number) return "invalid parameter";
            audio_engine.setVolume(static_cast<float>(val.num_val / 100.0));
            need_paused_redraw = true;
            return "success";
        }
        if (prop == "time-pos" || prop == "playback-time") {
            if (val.type != ipc::IpcValue::Type::Number) return "invalid parameter";
            performSeek(val.num_val);
            return "success";
        }
        if (prop == "percent-pos") {
            if (val.type != ipc::IpcValue::Type::Number) return "invalid parameter";
            if (meta.duration_seconds > 0.0) {
                performSeek((std::clamp(val.num_val, 0.0, 100.0) / 100.0) * meta.duration_seconds);
            }
            return "success";
        }
        if (prop == "osd") {
            bool b = false;
            if (!parseBoolValue(val, b)) return "invalid parameter";
            osd_state.visible = b;
            need_paused_redraw = true;
            return "success";
        }
        if (prop == "dither") {
            if (val.type != ipc::IpcValue::Type::String) return "invalid parameter";
            if (val.str_val == "blue_noise" || val.str_val == "bluenoise") dither_mode = sixel::DitherMode::BlueNoise;
            else if (val.str_val == "bayer") dither_mode = sixel::DitherMode::Bayer;
            else if (val.str_val == "none") dither_mode = sixel::DitherMode::None;
            else return "invalid parameter";
            encoder.resetDelta();
            need_paused_redraw = true;
            return "success";
        }
        if (prop == "palette") {
            if (val.type != ipc::IpcValue::Type::String) return "invalid parameter";
            if (val.str_val == "sliced" || val.str_val == "24bit") {
                use_sliced_sixel = true;
                use_adaptive_palette = true;
            } else if (val.str_val == "adaptive8" || val.str_val == "8bit") {
                use_sliced_sixel = false;
                use_adaptive_palette = true;
                palette_adapted = false;
                frames_since_palette_update = 0;
            } else if (val.str_val == "xterm256" || val.str_val == "fixed") {
                use_sliced_sixel = false;
                use_adaptive_palette = false;
                palette.resetToXterm256();
                palette_adapted = false;
            } else {
                return "invalid parameter";
            }
            encoder.resetDelta();
            need_paused_redraw = true;
            return "success";
        }
        return "property not found";
    };

    auto notifyObserved = [&]() {
        for (auto& obs : observed_props) {
            ipc::IpcValue val;
            if (!getProperty(obs.name, val)) continue;
            // Quantize time-pos / percent-pos slightly for diff comparison so observers aren't flooded every ms
            std::string json_val;
            if (obs.name == "time-pos" || obs.name == "playback-time") {
                ipc::IpcValue q = ipc::IpcValue::makeNumber(std::round(val.num_val * 10.0) / 10.0);
                json_val = q.toJson();
            } else if (obs.name == "percent-pos") {
                ipc::IpcValue q = ipc::IpcValue::makeNumber(std::round(val.num_val * 10.0) / 10.0);
                json_val = q.toJson();
            } else {
                json_val = val.toJson();
            }
            if (json_val != obs.last_json) {
                obs.last_json = json_val;
                std::string ev = "{\"event\":\"property-change\",\"id\":" + std::to_string(obs.id) +
                                 ",\"name\":" + ipc::IpcServer::jsonEscapeString(obs.name) +
                                 ",\"data\":" + val.toJson() + "}";
                ipc_server.sendRawToClient(obs.client_id, ev);
            }
        }
    };

    auto processIpcCommands = [&]() {
        if (!ipc_server.isRunning()) return;
        for (const auto& req : ipc_server.pollCommands()) {
            const auto& cmd = req.command;
            if (cmd == "quit" || cmd == "stop") {
                quit_requested = true;
                g_running = false;
                ipc_server.sendResponse(req.client_id, req.request_id_json, "success");
            } else if (cmd == "get_version") {
                ipc::IpcValue v = ipc::IpcValue::makeString(std::string("bitshade ") + BITSHADE_VERSION);
                ipc_server.sendResponse(req.client_id, req.request_id_json, "success", &v);
            } else if (cmd == "client_name") {
                ipc::IpcValue v = ipc::IpcValue::makeString("ipc-client");
                ipc_server.sendResponse(req.client_id, req.request_id_json, "success", &v);
            } else if (cmd == "get_property") {
                if (req.args.empty() || req.args[0].type != ipc::IpcValue::Type::String) {
                    ipc_server.sendResponse(req.client_id, req.request_id_json, "invalid parameter");
                } else {
                    ipc::IpcValue val;
                    if (getProperty(req.args[0].str_val, val)) {
                        ipc_server.sendResponse(req.client_id, req.request_id_json, "success", &val);
                    } else {
                        ipc_server.sendResponse(req.client_id, req.request_id_json, "property not found");
                    }
                }
            } else if (cmd == "set_property") {
                if (req.args.size() < 2 || req.args[0].type != ipc::IpcValue::Type::String) {
                    ipc_server.sendResponse(req.client_id, req.request_id_json, "invalid parameter");
                } else {
                    std::string err = setProperty(req.args[0].str_val, req.args[1]);
                    ipc_server.sendResponse(req.client_id, req.request_id_json, err);
                }
            } else if (cmd == "cycle") {
                if (req.args.empty() || req.args[0].type != ipc::IpcValue::Type::String) {
                    ipc_server.sendResponse(req.client_id, req.request_id_json, "invalid parameter");
                } else {
                    const std::string& p = req.args[0].str_val;
                    if (p == "pause") {
                        setPausedState(!is_paused);
                        ipc_server.sendResponse(req.client_id, req.request_id_json, "success");
                    } else if (p == "mute") {
                        audio_engine.toggleMute();
                        need_paused_redraw = true;
                        ipc_server.sendResponse(req.client_id, req.request_id_json, "success");
                    } else if (p == "osd") {
                        osd_state.visible = !osd_state.visible;
                        need_paused_redraw = true;
                        ipc_server.sendResponse(req.client_id, req.request_id_json, "success");
                    } else {
                        ipc_server.sendResponse(req.client_id, req.request_id_json, "property not found");
                    }
                }
            } else if (cmd == "add") {
                if (req.args.size() < 2 || req.args[0].type != ipc::IpcValue::Type::String ||
                    req.args[1].type != ipc::IpcValue::Type::Number) {
                    ipc_server.sendResponse(req.client_id, req.request_id_json, "invalid parameter");
                } else {
                    const std::string& p = req.args[0].str_val;
                    double delta = req.args[1].num_val;
                    if (p == "volume") {
                        audio_engine.setVolume(audio_engine.getVolume() + static_cast<float>(delta / 100.0));
                        need_paused_redraw = true;
                        ipc_server.sendResponse(req.client_id, req.request_id_json, "success");
                    } else if (p == "time-pos" || p == "playback-time") {
                        performSeek(current_position + delta);
                        ipc_server.sendResponse(req.client_id, req.request_id_json, "success");
                    } else if (p == "percent-pos" && meta.duration_seconds > 0.0) {
                        performSeek(current_position + (delta / 100.0) * meta.duration_seconds);
                        ipc_server.sendResponse(req.client_id, req.request_id_json, "success");
                    } else {
                        ipc_server.sendResponse(req.client_id, req.request_id_json, "property not found");
                    }
                }
            } else if (cmd == "seek") {
                if (req.args.empty() || req.args[0].type != ipc::IpcValue::Type::Number) {
                    ipc_server.sendResponse(req.client_id, req.request_id_json, "invalid parameter");
                } else {
                    double amount = req.args[0].num_val;
                    std::string mode = (req.args.size() >= 2 && req.args[1].type == ipc::IpcValue::Type::String)
                                           ? req.args[1].str_val
                                           : "relative";
                    if (mode.rfind("absolute-percent", 0) == 0 && meta.duration_seconds > 0.0) {
                        performSeek((std::clamp(amount, 0.0, 100.0) / 100.0) * meta.duration_seconds);
                    } else if (mode.rfind("relative-percent", 0) == 0 && meta.duration_seconds > 0.0) {
                        performSeek(current_position + (amount / 100.0) * meta.duration_seconds);
                    } else if (mode.rfind("absolute", 0) == 0) {
                        performSeek(amount);
                    } else {
                        performSeek(current_position + amount);
                    }
                    ipc_server.sendResponse(req.client_id, req.request_id_json, "success");
                }
            } else if (cmd == "observe_property") {
                if (req.args.size() < 2 || req.args[0].type != ipc::IpcValue::Type::Number ||
                    req.args[1].type != ipc::IpcValue::Type::String) {
                    ipc_server.sendResponse(req.client_id, req.request_id_json, "invalid parameter");
                } else {
                    int64_t obs_id = static_cast<int64_t>(req.args[0].num_val);
                    const std::string& pname = req.args[1].str_val;
                    ipc::IpcValue cur;
                    bool exists = getProperty(pname, cur);
                    std::string initial_json = exists ? cur.toJson() : "null";
                    observed_props.push_back({req.client_id, obs_id, pname, initial_json});
                    ipc_server.sendResponse(req.client_id, req.request_id_json, "success");
                    std::string ev = "{\"event\":\"property-change\",\"id\":" + std::to_string(obs_id) +
                                     ",\"name\":" + ipc::IpcServer::jsonEscapeString(pname) +
                                     ",\"data\":" + initial_json + "}";
                    ipc_server.sendRawToClient(req.client_id, ev);
                }
            } else if (cmd == "unobserve_property") {
                if (req.args.empty() || req.args[0].type != ipc::IpcValue::Type::Number) {
                    ipc_server.sendResponse(req.client_id, req.request_id_json, "invalid parameter");
                } else {
                    int64_t obs_id = static_cast<int64_t>(req.args[0].num_val);
                    observed_props.erase(
                        std::remove_if(observed_props.begin(), observed_props.end(), [&](const ObservedProperty& o) {
                            return o.client_id == req.client_id && o.id == obs_id;
                        }),
                        observed_props.end()
                    );
                    ipc_server.sendResponse(req.client_id, req.request_id_json, "success");
                }
            } else if (cmd == "show_text") {
                if (!req.args.empty() && req.args[0].type == ipc::IpcValue::Type::String) {
                    osd_state.custom_message = req.args[0].str_val;
                    need_paused_redraw = true;
                }
                ipc_server.sendResponse(req.client_id, req.request_id_json, "success");
            } else {
                ipc_server.sendResponse(req.client_id, req.request_id_json, "unknown command");
            }
        }
    };

    ipc_server.broadcastEvent("file-loaded");

    while (g_running) {
        // Handle keyboard input
        char key = 0;

        while (checkKeyPress(key)) {
            if (key == 'q' || key == 27) { // q or ESC
                quit_requested = true;
                g_running = false;
                break;
            } else if (key == ' ' || key == 'p') { // Space / p: Pause
                setPausedState(!is_paused);
            } else if (key == 'h') { // Seek -5s
                performSeek(current_position - 5.0);
            } else if (key == 'l') { // Seek +5s
                performSeek(current_position + 5.0);
            } else if (key == 'j') { // Seek -60s
                performSeek(current_position - 60.0);
            } else if (key == 'k') { // Seek +60s
                performSeek(current_position + 60.0);
            } else if (key == '9') { // Volume down
                audio_engine.setVolume(audio_engine.getVolume() - 0.05f);
                need_paused_redraw = true;
            } else if (key == '0') { // Volume up
                audio_engine.setVolume(audio_engine.getVolume() + 0.05f);
                need_paused_redraw = true;
            } else if (key == 'm') { // Mute
                audio_engine.toggleMute();
                need_paused_redraw = true;
            } else if (key == 'o') { // Toggle OSD
                osd_state.visible = !osd_state.visible;
                need_paused_redraw = true;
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
                need_paused_redraw = true;
            } else if (key == 'a') { // Sliced Multi-Palette Sixel
                use_sliced_sixel = true;
                use_adaptive_palette = true;
                encoder.resetDelta();
                osd_state.custom_message = "Palette: Sliced Multi-Palette Sixel";
                need_paused_redraw = true;
            } else if (key == 'r') { // Reset palette to 8-bit XTerm-256
                use_sliced_sixel = false;
                use_adaptive_palette = false;
                palette.resetToXterm256();
                palette_adapted = false;
                frames_since_palette_update = 0;
                encoder.resetDelta();
                osd_state.custom_message = "Palette: 8-bit XTerm-256 (Oklab)";
                need_paused_redraw = true;
            }
        }

        // Handle backend IPC requests
        processIpcCommands();
        notifyObserved();

        if (!g_running) break;

        if (is_paused && !need_paused_redraw) {
            std::this_thread::sleep_for(std::chrono::milliseconds(15));
            continue;
        }

        auto start_render_time = std::chrono::high_resolution_clock::now();
        const size_t video_bytes = static_cast<size_t>(render_width) * video_height * 3;
        const size_t total_bytes = static_cast<size_t>(render_width) * render_height * 3;

        bool decoded_new_frame = false;
        if (!is_paused || seek_while_paused || !has_cached_frame) {
            if (!decoder.readFrame(frame)) {
                break; // EOF reached
            }
            if (frame.rgb_data.size() >= video_bytes) {
                cached_video_frame.assign(frame.rgb_data.data(), frame.rgb_data.data() + video_bytes);
                has_cached_frame = true;
            }
            decoded_new_frame = true;
            seek_while_paused = false;
        } else {
            if (frame.rgb_data.size() < total_bytes) {
                frame.rgb_data.resize(total_bytes);
            }
            std::memcpy(frame.rgb_data.data(), cached_video_frame.data(), video_bytes);
        }
        need_paused_redraw = false;

        if (!use_sliced_sixel && use_adaptive_palette) {
            auto metrics = sixel::Palette::analyzeFrame(frame.rgb_data.data(), render_width, video_height);

            bool should_adapt = false;
            if (metrics.valid_range) {
                if (!palette_adapted) {
                    should_adapt = true;
                } else if (!palette.hasColor() && metrics.has_color) {
                    should_adapt = true;
                } else if (frames_since_palette_update >= 15 && metrics.max_val >= palette.getMaxVal() + 40) {
                    should_adapt = true;
                } else if (frames_since_palette_update >= 15 && metrics.max_chroma >= palette.getMaxChroma() + 40) {
                    should_adapt = true;
                } else if (frames_since_palette_update >= 30) {
                    float diff = std::abs(metrics.mean_r - last_palette_mean_r) +
                                 std::abs(metrics.mean_g - last_palette_mean_g) +
                                 std::abs(metrics.mean_b - last_palette_mean_b);
                    if (diff > 45.0f) {
                        should_adapt = true;
                    } else if (frames_since_palette_update >= 180 && diff > 20.0f) {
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

        // Master Clock Synchronization (active playback only)
        if (!is_paused && decoded_new_frame) {
            double video_pts = static_cast<double>(frame.pts_ms) / 1000.0;
            current_position = video_pts;

            if (has_audio) {
                double audio_clock = audio_engine.getMasterClock();
                double time_diff = video_pts - audio_clock;

                if (time_diff < -0.045) {
                    dropped_frames++;
                    continue;
                }
                if (time_diff > 0.005) {
                    int64_t wait_us = static_cast<int64_t>(time_diff * 1000000.0);
                    std::this_thread::sleep_for(std::chrono::microseconds(wait_us));
                }
            }
        }

        // Update OSD properties and draw control bar in dedicated area below video
        osd_state.current_seconds = current_position;
        osd_state.volume = audio_engine.getVolume();
        osd_state.muted = audio_engine.isMuted();
        osd_state.paused = is_paused;

        if (frame.rgb_data.size() < total_bytes) {
            frame.rgb_data.resize(total_bytes);
        }
        std::memset(frame.rgb_data.data() + video_bytes, 0, total_bytes - video_bytes);

        if (osd_state.visible) {
            ui::OsdRenderer::render(frame.rgb_data.data(), render_width, render_height, osd_state);
        }

        // Encode frame to Sliced Multi-Palette Sixel (or legacy 8-bit indexed Sixel)
        if (use_sliced_sixel) {
            encoder.encodeRGB24Sixel(
                frame.rgb_data.data(),
                render_width,
                render_height,
                sixel_buffer,
                true,
                dither_mode,
                dims.cell_height,
                use_strip_cache
            );
        } else {
            encoder.encodeRGB(
                frame.rgb_data.data(),
                render_width,
                render_height,
                sixel_buffer,
                true,
                true,
                false,
                dither_mode
            );
        }

        // Write full frame buffer to terminal output cleanly (handles short writes / EINTR)
        if (!sixel_buffer.empty()) {
            if (!terminal::writeStdoutAll(sixel_buffer.data(), sixel_buffer.size(), &g_running)) {
                g_running = false;
                break;
            }
        }

        displayed_frames++;
        fps_window_frames++;
        {
            auto now = std::chrono::steady_clock::now();
            double window_sec = std::chrono::duration<double>(now - fps_window_start).count();
            if (window_sec >= 0.5) {
                actual_fps = static_cast<double>(fps_window_frames) / window_sec;
                fps_window_frames = 0;
                fps_window_start = now;
            }
        }

        // Fallback timer if audio track is absent
        if (!is_paused && !has_audio) {
            auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(
                std::chrono::high_resolution_clock::now() - start_render_time
            );
            if (elapsed < frame_interval) {
                std::this_thread::sleep_for(frame_interval - elapsed);
            }
        }
    }

    ipc_server.broadcastEvent("end-file", quit_requested ? "\"reason\":\"quit\"" : "\"reason\":\"eof\"");
    if (ipc_server.isRunning()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(15));
    }
    ipc_server.stop();

    audio_engine.close();
    decoder.close();
    term_scope.restore();

    if (print_stats) {
        std::cout << "[*] Stats: displayed=" << displayed_frames
                  << " frames, dropped=" << dropped_frames
                  << ", last_fps=" << std::fixed << std::setprecision(2) << actual_fps << "\n";
    }
    return 0;
}
