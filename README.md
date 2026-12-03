<p align="center">
  <a href="https://github.com/KiyoKun01/BitShade/releases/tag/v2.1.0"><img src="https://img.shields.io/badge/version-2.1.0-446d92?style=flat-square" alt="Version 2.1.0" /></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-GPL--3.0-24496b?style=flat-square" alt="License: GPL-3.0" /></a>
  <img src="https://img.shields.io/badge/C%2B%2B-20-446d92?style=flat-square&logo=cplusplus&logoColor=white" alt="C++20" />
  <img src="https://img.shields.io/badge/platform-Windows%20%7C%20Linux-24496b?style=flat-square" alt="Platform: Windows | Linux" />
  <br/>
  <img src="https://img.shields.io/badge/Sixel-24--bit%20AVX2-446d92?style=flat-square" alt="24-bit Sliced Sixel AVX2" />
  <a href="CONTRIBUTING.md"><img src="https://img.shields.io/badge/PRs-welcome-24496b?style=flat-square" alt="PRs Welcome" /></a>
  <a href="SECURITY.md"><img src="https://img.shields.io/badge/security-policy-446d92?style=flat-square" alt="Security Policy" /></a>
</p>

<p align="center">
  <img src="assets/bitshade-wordmark.svg" alt="BITSHADE — Terminal Video Player" width="320" />
</p>

<p align="center">
  <strong>TERMINAL VIDEO PLAYER</strong> — <em>Every frame. Every shade. In your terminal.</em><br/>
  High-performance C++20 terminal audio/video player with <strong>24-bit Sliced Sixel</strong> output, FFmpeg decoding, <code>miniaudio</code> sync, and AVX2 SIMD acceleration.
</p>

<p align="center">
  <a href="#demo">Demo</a> ·
  <a href="#installation">Installation</a> ·
  <a href="#usage">Usage</a> ·
  <a href="#keyboard-controls">Controls</a> ·
  <a href="#building-from-source">Building</a> ·
  <a href="#testing--diagnostics">Testing</a> ·
  <a href="#contributing">Contributing</a> ·
  <a href="#security">Security</a>
</p>

<p align="center">
  <img src="assets/bitshade-banner.png" alt="BITSHADE Terminal Video Player Showcase" />
</p>

---

## Demo

https://github.com/user-attachments/assets/635fa648-9879-49ef-b82d-9536403eec79

---

## Features

- **24-Bit Sliced Sixel Output (Default)**
  - Partitions each frame into cell-aligned **60px horizontal strips** (3 terminal rows = 10 Sixel bands), assigning an independent adaptive palette (up to 256 colors per strip, thousands of colors per frame) matched directly in 24-bit RGB space via **AVX2 Redmean perceptual distance**.
  - Eliminates color banding and dither grain in HD video while preserving razor-sharp edges and readable subtitles.
- **Legacy 8-Bit Modes & Optional Dithering**
  - Supports single-palette 8-bit adaptive quantization (Oklab 3D LUT) and fixed XTerm-256 mode.
  - Defaults to **Zero Noise** (`DitherMode::None`), with runtime toggling for **Subtle Blue Noise** (Christoph Peters 64×64×3 RGB) and **Bayer 8×8** ordered dithering.
- **Hardware-Accelerated Media Pipeline**
  - Uses `ffmpeg` (`-hwaccel auto`) and `ffprobe` pipes to decode local files or network streams (`http://`, `https://`, `rtsp://`).
  - Automatic aspect-ratio scaling and optional letterboxing.
- **Audio-Master Clock Synchronization**
  - Plays PCM audio (`s16le`, stereo, 48 kHz) via embedded [`miniaudio.h`](include/audio/miniaudio.h) with a lock-free ring buffer and audio-clock-driven frame pacing / frame dropping.
- **Synchronized Terminal Rendering & OSD**
  - Wraps frames in DEC Synchronized Update (`\033[?2026h ... \033[?2026l`) for tear-free playback.
  - Dedicated RGB24 On-Screen Display dock below the video and RAII alternate-screen / raw-input cleanup.
- **Backend JSON IPC Control**
  - Expose `--input-ipc-server` over Windows Named Pipes or Linux UNIX domain sockets for remote control, `get_property` / `set_property`, `observe_property` events, and custom frontends.

---

## Installation

> **Runtime requirement**: `ffmpeg` (and `ffprobe`) must be installed on `PATH` (or set via `FFMPEG_PATH` / `FFPROBE_PATH`).

### `pip` (Windows / Linux)

Install directly from GitHub or a downloaded `.whl` from [Releases](https://github.com/KiyoKun01/BitShade/releases):

```bash
# Install directly from source (requires CMake >= 3.20 + C++20 compiler)
pip install git+https://github.com/KiyoKun01/BitShade.git

# Or install a prebuilt wheel from GitHub Releases (no compiler required)
pip install bitshade-2.1.0-py3-none-win_amd64.whl       # Windows x64
pip install bitshade-2.1.0-py3-none-linux_x86_64.whl    # Linux x86_64
```

### `apt` (Debian / Ubuntu)

Download the `.deb` package from [Releases](https://github.com/KiyoKun01/BitShade/releases) (or build it via `./packaging/build-deb.sh`):

```bash
sudo apt install ./bitshade_2.1.0_amd64.deb
```

### `pacman` (Arch Linux)

Install a release package with `pacman -U` or build from [`packaging/arch/PKGBUILD`](packaging/arch/PKGBUILD):

```bash
# Install prebuilt package from GitHub Releases
sudo pacman -U bitshade-2.1.0-1-x86_64.pkg.tar.zst

# Or build & install from PKGBUILD
cd packaging/arch && makepkg -si
```

---

## Building from Source

### Requirements

- **C++20 compiler** with **AVX2** support (MSVC 2022+, GCC 10+, or Clang)
- **CMake 3.20+** (and Ninja or your preferred generator)
- **FFmpeg & FFprobe** installed and reachable via:
  - `FFMPEG_PATH` / `FFPROBE_PATH` environment variables, or
  - System `PATH`, or
  - On Windows: Scoop (`%USERPROFILE%\scoop\apps\ffmpeg\current\bin\`), Chocolatey, or `C:\ffmpeg\bin\`
- **Sixel-capable terminal emulator** (e.g., Windows Terminal 1.22+, Foot, WezTerm, Mintty, iTerm2, XTerm)

### Windows (MSVC + Ninja)

From an **x64 Native Tools Command Prompt for VS 2022** (or after running `vcvars64.bat`):

```powershell
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
ninja -C build
```

### Linux

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
sudo cmake --install build
```

Build outputs in `build/`:
- `bitshade` (`bitshade.exe` on Windows) — main terminal video player
- `benchmark_sixel` — SIMD & Sixel pipeline benchmark
- `test_render_frame` — single-frame / synthetic Sixel render test
- `test_play_sequence` — multi-frame sequence test

---

## Usage

```bash
bitshade <video_file_or_url> [max_width] [max_height] [--no-letterbox] [--dither <none|blue_noise|bayer>] [--palette <24bit|adaptive8|xterm256>] [--input-ipc-server <path>]
```

### CLI Options

| Flag | Description |
| :--- | :--- |
| `[max_width] [max_height]` | Optional maximum render resolution (defaults to detected terminal pixel size, up to `3840x2160`) |
| `--no-letterbox` | Disable black letterbox/pillarbox padding |
| `--dither <mode>` | `none` (default, zero noise), `blue_noise`, or `bayer` |
| `--palette <mode>` | `24bit` (default, 24-bit Sliced Sixel), `adaptive8` (single-frame Oklab palette), or `xterm256` (fixed XTerm-256) |
| `--input-ipc-server <path>` | Enable JSON IPC server (`\\.\pipe\bitshade` on Windows, `/tmp/bitshade.sock` on Linux) |
| `-v` / `--version` | Print `BITSHADE` version and exit |
| `-h` / `--help` | Print usage and keyboard controls |

### Backend JSON IPC

Start BitShade with an IPC endpoint:

```bash
# Linux
bitshade video.mp4 --input-ipc-server=/tmp/bitshade.sock

# Windows
bitshade video.mp4 --input-ipc-server=\\.\pipe\bitshade
```

Send newline-delimited JSON commands (or plain text like `cycle pause`):

```json
{"command": ["get_property", "time-pos"], "request_id": 1}
{"command": ["set_property", "volume", 80], "request_id": 2}
{"command": ["seek", 10, "relative"]}
{"command": ["cycle", "pause"]}
{"command": ["observe_property", 1, "pause"]}
{"command": ["quit"]}
```

Supported commands: `quit`, `stop`, `cycle`, `get_property`, `set_property`, `add`, `seek`, `observe_property`, `unobserve_property`, `show_text`, `get_version`, `client_name`.
Supported properties: `pause`, `mute`, `volume`, `time-pos`, `playback-time`, `duration`, `percent-pos`, `eof-reached`, `path`, `filename`, `media-title`, `width`, `height`, `osd-width`, `osd-height`, `fps`, `estimated-vf-fps`, `osd`, `dither`, `palette`, `audio`.
Emitted events: `file-loaded`, `seek`, `pause`, `unpause`, `end-file`, `property-change`.

### Keyboard Controls

| Key | Action |
| :--- | :--- |
| `q` / `ESC` | Quit |
| `Space` / `p` | Pause / Resume |
| `Left` / `h` | Seek `-5s` |
| `Right` / `l` | Seek `+5s` |
| `Down` / `j` | Seek `-60s` |
| `Up` / `k` | Seek `+60s` |
| `9` / `0` | Volume `-5%` / `+5%` |
| `m` | Toggle Mute |
| `o` | Toggle OSD |
| `d` | Cycle Dither (`None` → `Subtle Blue Noise` → `Bayer 8x8`) |
| `a` | Switch to 24-bit TrueColor Sixel |
| `r` | Reset to 8-bit XTerm-256 (Oklab) |

---

## Testing & Diagnostics

Run the built-in test and benchmark binaries after building:

```bash
./build/benchmark_sixel
./build/test_render_frame
./build/test_play_sequence
./build/test_ipc
```

To decode a generated `.sixel` file back into a PNG for inspection (requires Python `numpy` and `Pillow`):

```bash
python tests/decode_sixel.py test_24bit_sixel.sixel preview.png
```

---

## Project Structure

```text
├── CMakeLists.txt
├── CONTRIBUTING.md
├── SECURITY.md
├── LICENSE
├── pyproject.toml / setup.py
├── assets/               # Monochrome vector logo, wordmark SVGs/PNGs & showcase banner
├── packaging/
│   ├── build-deb.sh
│   ├── debian/           # Debian/Ubuntu apt metadata (control, rules, changelog)
│   └── arch/             # Arch Linux PKGBUILD + .SRCINFO
├── bitshade/             # Python pip CLI wrapper package
├── include/
│   ├── audio/            # AudioEngine + miniaudio.h
│   ├── ipc/              # Cross-platform IpcServer (Named Pipe / AF_UNIX JSON IPC)
│   ├── media/            # FFmpegPipeDecoder + VideoFrame
│   ├── sixel/            # Palette, SixelEncoder, BayerDither, BlueNoise, AVX2/Scalar bitpackers
│   ├── terminal/         # TerminalInfo + RAII TerminalScope
│   └── ui/               # OsdRenderer
├── src/                  # C++20 implementations + main.cpp
└── tests/                # benchmark_sixel, test_render_frame, test_play_sequence, test_ipc, decode_sixel.py
```

## Contributing

Contributions, bug reports, and pull requests are welcome. See [CONTRIBUTING.md](CONTRIBUTING.md) for build setup, test commands, and coding guidelines.

## Security

Please report security vulnerabilities privately rather than opening a public issue. See [SECURITY.md](SECURITY.md) for reporting instructions and security notes.

## License

Licensed under the [GNU GPLv3](LICENSE).
