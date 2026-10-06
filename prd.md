# Product Requirements Document (PRD)
## Project Codename: SixelCinema (Terminal MPV)
### High-Performance Hardware-Accelerated Terminal Video Player

---

## 1. Executive Summary & Vision

### 1.1 Vision
**SixelCinema** is a terminal-native, high-performance video player inspired by `mpv`, engineered specifically to achieve smooth **30 FPS and 60 FPS video playback at High Definition (720p / 1080p)** directly inside terminal emulators supporting the DEC Sixel graphics protocol.

Standard video players either launch external graphical windows (X11, Wayland, DirectX, Cocoa) or fall back to low-fidelity ASCII/ANSI block characters (`caca`, `mpv --vo=caca`). Existing Sixel players (`mpv --vo=sixel`, `timg`) suffer from severe bottlenecks:
- Heavy per-frame dynamic palette calculation
- Unvectorized software conversion
- Inefficient single-threaded escape-sequence I/O
- High CPU overhead and lack of temporal inter-frame delta compression
- Screen tearing and terminal parser stalls exceeding PTY bandwidth limits

**SixelCinema** bridges this gap using modern C++20, hardware-accelerated video decoding (FFmpeg with VA-API / NVDEC / D3D11VA), an AVX2/NEON SIMD-vectorized Bayer-ordered dither and Sixel bit-packing pipeline, delta-band temporal compression, synchronized terminal frame updates (`DEC 2026`), and a sub-millisecond audio-mastered clock.

---

## 2. Target Users & Core Use Cases

| Target User | Use Case | Value Proposition |
| :--- | :--- | :--- |
| **Remote DevOps & Sysadmins** | Inspect video assets, CCTV feeds, or rendered clips over SSH directly in the terminal without X11 forwarding or VNC. | Zero graphical window dependency; works over high-speed SSH or local terminal sessions. |
| **Minimalist & TUI Enthusiasts** | Watch movies, YouTube streams, and local media inside tiled window managers (i3, bspwm, sway, tmux) seamlessly. | Retains pure terminal workflow, window management, and keyboard-centric ergonomics. |
| **Low-Resource & Embedded Devs** | Lightweight video display on embedded Linux kiosks, headless servers, serial consoles, or lightweight SBCs. | Ultra-low memory footprint (<100MB), minimal runtime dependencies, hardware decoding offload. |

---

## 3. Key Performance Targets (KPIs)

| Metric | Target (Standard HD 720p) | Target (Full HD 1080p) | Minimum Acceptable |
| :--- | :--- | :--- | :--- |
| **Frame Rate** | Sustained 60 FPS (16.6ms/frame) | Sustained 30-60 FPS | 30 FPS stable |
| **A/V Sync Drift** | < 15 ms deviation from audio PTS | < 15 ms deviation | < 30 ms |
| **Encoding Latency** | < 4.0 ms per 720p frame (SIMD) | < 8.0 ms per 1080p frame | < 12.0 ms |
| **PTY Throughput** | 15 MB/s - 35 MB/s (with Bayer + RLE + Delta) | 30 MB/s - 65 MB/s | < 75 MB/s |
| **Memory Footprint** | < 80 MB resident RAM | < 150 MB resident RAM | < 250 MB |
| **CPU Utilization** | < 15% on modern 6-core (HW decode) | < 25% on modern 6-core | < 50% |

---

## 4. Functional Requirements

### 4.1 Media Demuxing & Decoding
- **FR-01**: Support all major video containers: `.mp4`, `.mkv`, `.webm`, `.avi`, `.mov`, `.flv`, `.ts`.
- **FR-02**: Support standard video codecs: H.264 (AVC), H.265 (HEVC), VP9, AV1 via FFmpeg `libavcodec`.
- **FR-03**: Auto-detect and utilize GPU hardware acceleration:
  - Linux: VA-API (`vaapi`), NVDEC (`cuda`), VDPAU
  - Windows: D3D11VA, DXVA2, NVDEC
  - macOS: VideoToolbox
- **FR-04**: Automatic fallback to multi-threaded CPU software decoding (`avcodec` worker threads).
- **FR-05**: Support network streams: HTTP/HTTPS, RTSP, HLS streams (URL playback like `mpv`).

### 4.2 Sixel Rendering & Graphics Engine
- **FR-06**: Query terminal pixel resolution via `ioctl(TIOCGWINSZ)` and ANSI escape sequences (`CSI 14t` / `CSI 16t`).
- **FR-07**: Scale video to fit or fill terminal window maintaining aspect ratio (letterboxing / pillarboxing).
- **FR-08**: Multi-threaded Sixel encoder with configurable color palettes:
  - 16-color ultra-fast low-bandwidth mode
  - 64-color balanced mode
  - 216-color uniform RGB cube + 24 grayscale mode
  - Temporal cluster adaptive palette mode
- **FR-09**: Bayer ordered dithering (2x2, 4x4, 8x8 matrices) tuned to maximize Run-Length Encoding (RLE) efficiency.
- **FR-10**: Temporal delta-band encoding (dirty region updates): only transmit sixel bands that changed beyond a perceptual threshold.
- **FR-11**: Flicker-free rendering using DEC Mode 2026 Synchronized Terminal Updates (`\033[?2026h` / `\033[?2026l`).

### 4.3 Audio Playback & A/V Synchronization
- **FR-12**: High-fidelity audio playback via lightweight cross-platform backend (`miniaudio` / WASAPI / ALSA / PulseAudio).
- **FR-13**: Audio clock master mode: video frame scheduler synchronizes strictly to the audio hardware Presentation Time Stamp (PTS).
- **FR-14**: Frame drop & frame repeat policy: drop Sixel encoding and terminal write if video lags behind audio clock by >2 frame intervals (>33ms at 60fps).
- **FR-15**: Smooth volume attenuation, mute toggle, and audio resampling (44.1kHz / 48kHz stereo output).

### 4.4 User Controls & TUI Ergonomics (MPV Keybindings)
- **FR-16**: Playback control keybindings:
  - `Space` / `p`: Toggle Pause / Play
  - `Left` / `Right`: Seek backward / forward 5 seconds
  - `Down` / `Up`: Seek backward / forward 60 seconds
  - `[` / `]`: Decrease / increase playback speed by 10%
  - `Backspace`: Reset playback speed to 1.0x
  - `9` / `0`: Volume down / volume up (by 2%)
  - `m`: Toggle mute
  - `q` / `ESC`: Quit immediately, safely restoring terminal state
  - `o`: Toggle On-Screen Display (OSD) overlay
  - `.` / `,`: Step forward / backward by single frame (when paused)
- **FR-17**: On-Screen Display (OSD): Render non-intrusive progress bar, current timecode, duration, volume, and playback speed.

---

## 5. Non-Functional Requirements

### 5.1 Reliability & Terminal Safety
- **NFR-01**: **Terminal Restoration Guarantee**: Under all termination events (normal exit, `q`, `SIGINT` / Ctrl+C, `SIGTERM`, unhandled exceptions), the terminal must be restored cleanly:
  - Exit alternate screen buffer (`\033[?1049l`)
  - Show cursor (`\033[?25h`)
  - Restore canonical terminal input mode (echo and line buffering re-enabled)
- **NFR-02**: **No Escape Leakage**: Raw escape sequences must never leak into the standard shell upon exit.

### 5.2 Performance & Bandwidth
- **NFR-03**: Zero allocations in the hot rendering loop. All video frame buffers, Sixel string builders, and I/O write chunks must be pre-allocated.
- **NFR-04**: Sixel output write operations must be dispatched in multi-kilobyte or megabyte consolidated chunks using buffered writes rather than multiple small `printf` or `write` calls.

### 5.3 Portability & Platform Support
- **NFR-05**: Native support for Linux, macOS, and Windows 10/11 (via Windows Terminal, Mintty, or ConPTY with Sixel support).
- **NFR-06**: Verified compatibility with major Sixel terminal emulators:
  - Foot (Wayland)
  - WezTerm (Cross-platform)
  - Mintty (Windows / Git Bash)
  - Ghostty (macOS / Linux)
  - mlterm (X11 / Wayland)
  - Windows Terminal (Preview builds with Sixel)

---

## 6. Out of Scope (Version 1.0)
- Complex GUI menus, settings dialogs, or mouse-driven configuration screens.
- Video transcoding or recording to disk.
- Optical disc (DVD / Blu-ray) navigation menus.
- Complex ASS subtitle vector rendering (simple text subtitles will be supported in v1.1).

---

## 7. Success Criteria & Deliverables
1. Working C++20 binary capable of playing 720p 60fps and 1080p 30-60fps test videos smoothly without terminal freeze or audio desync.
2. Verified benchmark showing < 5ms Sixel encoding time per 720p frame using SIMD.
3. Clean architecture documentation, build system (CMake), and test suite.
