<p align="center">
  <a href="https://github.com/KiyoKun01/BitShade/releases/tag/v2.1.1"><img src="https://img.shields.io/badge/version-2.1.1-446d92?style=flat-square" alt="Version 2.1.1" /></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-GPL--3.0-24496b?style=flat-square" alt="License: GPL-3.0" /></a>
  <img src="https://img.shields.io/badge/C%2B%2B-20-446d92?style=flat-square&logo=cplusplus&logoColor=white" alt="C++20" />
  <img src="https://img.shields.io/badge/platform-Windows%20%7C%20Linux-24496b?style=flat-square" alt="Platform: Windows | Linux" />
  <br/>
  <img src="https://img.shields.io/badge/Sixel-Sliced%20AVX2-446d92?style=flat-square" alt="Sliced Multi-Palette Sixel AVX2" />
  <a href="CONTRIBUTING.md"><img src="https://img.shields.io/badge/PRs-welcome-24496b?style=flat-square" alt="PRs Welcome" /></a>
  <a href="SECURITY.md"><img src="https://img.shields.io/badge/security-policy-446d92?style=flat-square" alt="Security Policy" /></a>
</p>

<p align="center">
  <img src="assets/bitshade-wordmark.svg" alt="BITSHADE — Terminal Video Player" width="320" />
</p>

<p align="center">
  <strong>TERMINAL VIDEO PLAYER</strong> — <em>Every frame. Every shade. In your terminal.</em><br/>
  High-performance C++20 terminal audio/video player with <strong>Sliced Multi-Palette Sixel</strong> output, FFmpeg decoding, <code>miniaudio</code> sync, and AVX2 SIMD acceleration.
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

- **Sliced Multi-Palette Sixel Output (Default)**
  - Partitions each frame into cell-aligned horizontal strips (e.g., **60px** for `20px` cells) and derives an independent `<= 256`-color palette per strip from RGB24 input via median-cut + **AVX2 Redmean perceptual distance**, pruning unused palette registers and skipping unchanged strips between frames (`--no-strip-cache` to disable).
  - *Protocol note:* DEC Sixel `#i;2;r;g;b` registers represent `0–100%` integer RGB (`~1.03M` theoretical colors, up to `256` colors per horizontal strip), not true 24-bit `16.7M` color. Enables `\033[?1070h` private color registers cleanly across `xterm` and DEC-compliant terminals.
- **Single-Palette 8-Bit Modes & Optional Dithering**
  - Supports single-palette 8-bit adaptive quantization (Oklab 3D LUT) and fixed XTerm-256 mode.
  - Defaults to **Zero Noise** (`DitherMode::None`), with runtime toggling for **Subtle Blue Noise** (Christoph Peters 64×64×3 RGB) and **Bayer 8×8** ordered dithering.
- **Hardware-Accelerated Media Pipeline**
  - Uses `ffmpeg` (`-hwaccel auto`) and `ffprobe` pipes to decode local files or network streams (`http://`, `https://`, `rtsp://`).
  - Automatic aspect-ratio scaling and optional letterboxing.
- **Audio-Master Clock Synchronization**
  - Plays PCM audio (`s16le`, stereo, 48 kHz) via embedded [`miniaudio.h`](include/audio/miniaudio.h) with a lock-free ring buffer and audio-clock-driven frame pacing / frame dropping (`> 45 ms` behind audio clock).
- **Synchronized Terminal Rendering & Reliable Output**
  - Wraps frames in DEC Synchronized Update (`\033[?2026h ... \033[?2026l`) and writes complete frame buffers through full-loop I/O (`WriteFile` / `write` with `EINTR`/`EAGAIN` retry) so partial PTY writes never truncate DCS/sync markers.
  - Dedicated RGB On-Screen Display dock below the video, RAII alternate-screen / raw-input cleanup, and private Sixel color registers (`?1070h` / `?8452h`).
  - Uses Sixel rather than Kitty-only graphics for out-of-the-box compatibility with **Windows Terminal (v1.22+)** alongside Foot, WezTerm, Mintty, and XTerm (note that high-FPS full-frame Sixel entails substantial PTY bandwidth compared to Kitty SHM).
- **Backend JSON IPC Control**
  - Expose `--input-ipc-server` over Windows Named Pipes or Linux UNIX domain sockets for remote control, `get_property` / `set_property`, `observe_property` events, and custom frontends.

---

## Installation

All automated installers check for `ffmpeg` / `ffprobe` and install missing dependencies automatically so fresh systems work out of the box.

### One-Shot Install (Fresh System, Auto-Installs Dependencies)

**Windows (PowerShell `irm`):**

```powershell
irm https://raw.githubusercontent.com/KiyoKun01/BitShade/main/install.ps1 | iex
```

Automatically installs `ffmpeg` and `ffprobe` if missing (`winget` → `scoop` → `choco` → direct static `gyan.dev` zip fallback), downloads the static-CRT `bitshade.exe` release binary, and adds it to your User `PATH`.

**Linux (`curl | bash`):**

```bash
curl -fsSL https://raw.githubusercontent.com/KiyoKun01/BitShade/main/install.sh | bash
```

Automatically installs missing system dependencies (`ffmpeg`, `ffprobe`, `curl`, `tar`) via `apt`, `pacman`, `dnf`, `zypper`, or `apk`, and installs the native `.deb`, `.pkg.tar.zst`, or binary release.

### Scoop (Windows)

Automatically pulls `ffmpeg` as a Scoop dependency via [`bucket/bitshade.json`](bucket/bitshade.json):

```powershell
# Add BitShade bucket and install
scoop bucket add bitshade https://github.com/KiyoKun01/BitShade
scoop install bitshade

# Or one-command direct manifest install
scoop install https://raw.githubusercontent.com/KiyoKun01/BitShade/main/bucket/bitshade.json
```

### WinGet (Windows)

Portable manifest at [`packaging/winget/KiyoKun01.BitShade/`](packaging/winget/KiyoKun01.BitShade) declares `Gyan.FFmpeg` so WinGet installs FFmpeg alongside BitShade:

```powershell
# Install directly from the repository manifest (requires local manifest setting enabled once)
winget settings --enable LocalManifestFiles
winget install --manifest packaging\winget\KiyoKun01.BitShade
```

### `pip` (Windows / Linux)

Install from GitHub or a downloaded `.whl` from [Releases](https://github.com/KiyoKun01/BitShade/releases) (automatically checks and bootstraps missing `ffmpeg`/`ffprobe` on first playback or via `--install-deps`):

```bash
# Install directly from source (requires CMake >= 3.20 + C++20 compiler)
pip install git+https://github.com/KiyoKun01/BitShade.git

# Or install a prebuilt wheel from GitHub Releases (no compiler required)
pip install bitshade-2.1.1-py3-none-win_amd64.whl       # Windows x64
pip install bitshade-2.1.1-py3-none-linux_x86_64.whl    # Linux x86_64

# Optional: pre-install/verify runtime FFmpeg dependencies right away
bitshade --install-deps
```

### `apt` (Debian / Ubuntu)

Download the `.deb` package from [Releases](https://github.com/KiyoKun01/BitShade/releases) (automatically pulls `ffmpeg`, or build locally via `./packaging/build-deb.sh`):

```bash
sudo apt install ./bitshade_2.1.1_amd64.deb
```

### `pacman` (Arch Linux)

Install a release package with `pacman -U` (automatically pulls `ffmpeg`) or build from [`packaging/arch/PKGBUILD`](packaging/arch/PKGBUILD):

```bash
# Install prebuilt package from GitHub Releases
sudo pacman -U bitshade-2.1.1-1-x86_64.pkg.tar.zst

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
  - On Windows: `%LOCALAPPDATA%\BitShade\bin\`, WinGet Links (`%LOCALAPPDATA%\Microsoft\WinGet\Links\`), Scoop (`%USERPROFILE%\scoop\apps\ffmpeg\current\bin\`), Chocolatey, or `C:\ffmpeg\bin\`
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
- `test_ipc` — JSON IPC parser & socket/named-pipe round-trip test
- `test_protocol_invariants` — DCS/ST balance, 0–100% palette bounds, strip cache, pipe partial-write recovery, AVX2/scalar parity & escape key tests

---

## Usage

```bash
bitshade <video_file_or_url> [max_width] [max_height] [--no-letterbox] [--dither <none|blue_noise|bayer>] [--palette <sliced|adaptive8|xterm256>] [--no-strip-cache] [--stats] [--input-ipc-server <path>]
```

### CLI Options

| Flag | Description |
| :--- | :--- |
| `[max_width] [max_height]` | Optional maximum render resolution (defaults to detected terminal pixel size, up to `3840x2160`) |
| `--no-letterbox` | Disable black letterbox/pillarbox padding |
| `--dither <mode>` | `none` (default, zero noise), `blue_noise`, or `bayer` |
| `--palette <mode>` | `sliced` (default, Sliced Multi-Palette Sixel; alias `24bit`), `adaptive8` (single-frame Oklab palette), or `xterm256` (fixed XTerm-256) |
| `--no-strip-cache` | Re-encode and transmit every horizontal strip on every frame instead of skipping identical strips |
| `--stats` | Print displayed frame count, dropped frame count, and trailing displayed FPS on exit |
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
Supported properties: `pause`, `mute`, `volume`, `time-pos`, `playback-time`, `duration`, `percent-pos`, `eof-reached`, `path`, `filename`, `media-title`, `width`, `height`, `osd-width`, `osd-height`, `fps`, `estimated-vf-fps`, `displayed-fps`, `actual-fps`, `drop-frame-count`, `osd`, `dither`, `palette`, `audio`.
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
| `a` | Switch to Sliced Multi-Palette Sixel |
| `r` | Reset to 8-bit XTerm-256 (Oklab) |

---

## Testing & Diagnostics

Run the built-in tests and CPU encoder benchmark after building:

```bash
./build/test_render_frame
./build/test_play_sequence
./build/test_ipc
./build/test_protocol_invariants
./build/benchmark_sixel
```

> **Note:** `benchmark_sixel` measures CPU encoding throughput into memory only; actual displayed FPS depends on PTY/ConPTY pipe throughput and your terminal emulator's Sixel parser/renderer speed.

To decode a generated `.sixel` file back into a PNG for inspection (requires Python `numpy` and `Pillow`):

```bash
python tests/decode_sixel.py test_sliced_sixel.sixel preview.png
```

---

## Project Structure

```text
├── CMakeLists.txt
├── install.ps1           # Windows one-shot installer (irm | iex, auto-installs FFmpeg)
├── install.sh            # Linux one-shot installer (curl | bash, auto-installs FFmpeg)
├── CONTRIBUTING.md
├── SECURITY.md
├── LICENSE
├── pyproject.toml / setup.py
├── bucket/
│   └── bitshade.json     # Scoop package manifest
├── assets/               # Monochrome vector logo, wordmark SVGs/PNGs & showcase banner
├── packaging/
│   ├── build-deb.sh
│   ├── debian/           # Debian/Ubuntu apt metadata (control, rules, changelog)
│   ├── arch/             # Arch Linux PKGBUILD + .SRCINFO
│   └── winget/           # WinGet 1.6 portable manifests (declares Gyan.FFmpeg)
├── bitshade/             # Python pip CLI wrapper package
├── include/
│   ├── audio/            # AudioEngine + miniaudio.h
│   ├── ipc/              # Cross-platform IpcServer (Named Pipe / AF_UNIX JSON IPC)
│   ├── media/            # FFmpegPipeDecoder + VideoFrame
│   ├── sixel/            # Palette, SixelEncoder, BayerDither, BlueNoise, AVX2/Scalar bitpackers
│   ├── terminal/         # TerminalInfo, io_utils (full-loop PTY write), RAII TerminalScope
│   └── ui/               # OsdRenderer
├── src/                  # C++20 implementations + main.cpp
└── tests/                # benchmark_sixel, test_render_frame, test_play_sequence, test_ipc, test_protocol_invariants, decode_sixel.py
```

## Contributing

Contributions, bug reports, and pull requests are welcome. See [CONTRIBUTING.md](CONTRIBUTING.md) for build setup, test commands, and coding guidelines.

## Security

Please report security vulnerabilities privately rather than opening a public issue. See [SECURITY.md](SECURITY.md) for reporting instructions and security notes.

## License

Licensed under the [GNU GPLv3](LICENSE).
