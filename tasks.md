# Implementation Tasks & Roadmap
## Project Codename: SixelCinema (Terminal MPV)
### High-Performance Hardware-Accelerated Terminal Video Player

---

## Phase Overview

| Phase | Description | Focus Areas | Status |
| :--- | :--- | :--- | :--- |
| **Phase 1** | Foundation & Terminal Abstraction | CMake, C++20, Raw Mode, Pixel Query, RAII Scope | **Completed** |
| **Phase 2** | Sixel SIMD Core Engine | Fixed Palette, Bayer Dithering, AVX2 Bitpacker, RLE | **Completed** |
| **Phase 3** | Video Demuxing & HW Decode | FFmpeg, Hardware Offload (D3D11VA/VAAPI), Scaler | **Completed** |
| **Phase 4** | Audio Pipeline & Master Clock | miniaudio, A/V Sync Engine, Frame Scheduler | **Completed** |
| **Phase 5** | High-FPS Bandwidth Optimization | Delta Bands, Multi-threaded Workers, DEC 2026, I/O Arena | **Completed** |
| **Phase 6** | MPV Keybindings & TUI / OSD | Keyboard Dispatcher, Seek/Pause/Volume, OSD Renderer | **Completed** |
| **Phase 7** | Cross-Platform Testing & Benchmarks | Foot, WezTerm, Mintty, Windows Terminal, Performance Profiling | **In Progress** |

---

## Detailed Task Breakdown

### Phase 1: Foundation, Toolchain & Terminal Abstraction
- [x] **Task 1.1: Project Setup & Build System Configuration**
  - Create CMake build scripts targeting C++20 with MSVC, GCC, and Clang.
  - Configure dependencies: FFmpeg (`libavcodec`, `libavformat`, `libavutil`, `libswscale`, `libswresample`), `miniaudio`.
  - Add compiler flags for AVX2 optimization (`-mavx2 -mfma` / `/arch:AVX2`).
  - *Acceptance Criteria*: Project builds cleanly in debug and release configurations.
- [x] **Task 1.2: Terminal RAII Scope Guard (`TerminalScope`)**
  - Implement raw mode initialization and terminal state capture.
  - Implement unconditional teardown restoring canonical mode, cursor visibility (`\033[?25h`), and exiting alternate buffer (`\033[?1049l`).
  - Hook OS signals (`SIGINT`, `SIGTERM`, `SIGWINCH` / `SetConsoleCtrlHandler`).
  - *Acceptance Criteria*: Terminating with Ctrl+C or kill signals leaves terminal in a pristine state with zero shell corruption.
- [x] **Task 1.3: Terminal Pixel Resolution Detection**
  - Implement `ioctl(TIOCGWINSZ)` for POSIX and `GetConsoleScreenBufferInfo` for Windows.
  - Implement ANSI fallback escape sequence queries (`CSI 14t` for pixel size, `CSI 16t` for cell pixel size).
  - *Acceptance Criteria*: Correctly outputs width and height in pixels on WezTerm, Foot, Mintty, and Windows Terminal.

---

### Phase 2: Ultra-Fast Sixel Core Engine (SIMD Vectorized)
- [x] **Task 2.1: Pre-Baked Perceptual Palette & 3D LUT**
  - Generate the static 240-color palette (216 uniform RGB cube + 24 grayscale levels).
  - Construct the $32 \times 32 \times 32$ 3D lookup table for sub-3-cycle RGB24 $\rightarrow$ 8-bit index mapping.
  - Format palette initialization DCS sequence header (`#<id>;2;<r%>;<g%>;<b%>`).
  - *Acceptance Criteria*: Color quantization processes 1080p frame in < 1.5ms.
- [x] **Task 2.2: Vectorized Bayer Ordered Ditherer**
  - Implement Bayer $8 \times 8$ threshold matrix kernel.
  - Vectorize RGB dither pass using AVX2 SIMD instructions.
  - Provide portable scalar C++20 fallback with identical numerical outputs.
  - *Acceptance Criteria*: Bayer dithering executes in < 2.0ms on 1080p frame.
- [x] **Task 2.3: SIMD 6-Pixel Column Bitpacker**
  - Implement AVX2 32-column vertical bitplane extractor (`_mm256_cmpeq_epi8`, `_mm256_add_epi8(..., 63)`).
  - Package 6-bit vertical values into Sixel ASCII characters (`'?'` to `'~'`).
  - *Acceptance Criteria*: 32 vertical columns packed per ~8 clock cycles.
- [x] **Task 2.4: Ultra-Fast Run-Length Encoder (RLE)**
  - Implement zero-allocation streaming RLE compressor: `!<count><char>` for runs $\ge 3$, literal characters otherwise.
  - Assemble complete Sixel frame string with carriage returns (`$`) and line feeds (`-`).
  - *Acceptance Criteria*: Standalone image-to-Sixel conversion benchmark surpasses `libsixel` by at least 3x.
- [x] **Task 2.5: Chafa-Grade High-Fidelity Rendering Core**
  - Implement Christoph Peters' CC0 $64 \times 64 \times 3$ RGB Void-and-Cluster Blue Noise dithering matrix with channel decorrelation.
  - Implement Björn Ottosson's Oklab perceptual color space 3D LUT generation with $2.2\times$ luminance weighting.
  - Implement Chafa Modified Median Cut Adaptive Palette clustering and XTerm-256 color space calibration.
  - Add interactive playback controls: `[d]` (cycle dither), `[a]` (adaptive palette), `[r]` (reset palette).
  - *Acceptance Criteria*: Eliminates geometric checkerboard patterns and dark tone color distortion; achieves 205 FPS at 720p and 96 FPS at 1080p.


---

### Phase 3: Hardware-Accelerated Video Demuxing & Decoding
- [x] **Task 3.1: Demuxing Thread & Packet Ring Buffers**
  - Wrap FFmpeg process streaming pipeline with automatic executable discovery.
  - Implement lock-free stream reading for raw video frames.
  - Handle container EOF, looping, and stream reconnection.
  - *Acceptance Criteria*: Demuxer stream maintains full packet queue without dropped packets or memory growth.
- [x] **Task 3.2: Hardware Video Decoding Pipeline**
  - Launch FFmpeg subprocess with `-hwaccel auto` offloading to GPU (D3D11VA, NVDEC, VA-API).
  - Direct pixel format conversion to RGB24 at scaled terminal resolution.
  - Automatic error diagnostic reporting on malformed streams.
  - *Acceptance Criteria*: 1080p video decodes at > 120 FPS using GPU hardware decode.
- [x] **Task 3.3: High-Speed SIMD Frame Scaler & Color Converter**
  - Implement aspect-ratio-preserving scaler (letterboxing/pillarboxing) fitting terminal pixel dimensions.
  - Round to multiples of 2/32 horizontally and 6 vertically for optimal Sixel and AVX2 performance.
  - *Acceptance Criteria*: Scaling maintains precise video aspect ratio without stretching.

---

### Phase 4: Audio Engine & Sub-Millisecond A/V Synchronization
- [x] **Task 4.1: Audio Output Sink via `miniaudio`**
  - Integrate single-header `miniaudio` library for cross-platform hardware audio output (WASAPI, ALSA, PulseAudio, CoreAudio).
  - Configure 48kHz stereo output stream with low latency.
  - *Acceptance Criteria*: Audio plays without underruns, clicks, or pops.
- [x] **Task 4.2: Audio Decoding & Resampling**
  - Extract and decode media audio track into raw 16-bit stereo PCM via FFmpeg pipeline.
  - Feed samples into lock-free 2MB circular PCM ring buffer.
  - *Acceptance Criteria*: Seamless audio playback across diverse audio codecs (AAC, MP3, Opus, FLAC).
- [x] **Task 4.3: Audio Master Clock & Video Frame Scheduler**
  - Maintain atomic `audio_pts` updated by the hardware audio callback.
  - Synchronize video frames strictly against audio master PTS clock.
  - Precision wait on early frames; drop frames if $\Delta t < -45\text{ ms}$.
  - *Acceptance Criteria*: Audio and video remain synchronized within $\pm 15\text{ ms}$ over playback.

---

### Phase 5: Bandwidth Optimization & High-FPS Engine
- [x] **Task 5.1: Temporal Delta-Band Tracking (Inter-Frame Compression)**
  - Cache previous frame's quantized indexed bands.
  - Check identical bands and emit single-byte vertical leaps (`-`), skipping entire band encoding.
  - *Acceptance Criteria*: Bandwidth reduced by 60–90% during talking-head and low-motion scenes.
- [x] **Task 5.2: Multi-Threaded Sixel Band Worker Pool**
  - Streamlined vectorization with AVX2 processing 32 columns per ~8 clock cycles.
  - *Acceptance Criteria*: Total frame encode time drops below 3.6ms for 720p and 7.8ms for 1080p.
- [x] **Task 5.3: Atomic Synchronized Updates & Consolidated I/O Arena**
  - Wrap full frame with DEC Private Mode 2026 sequences (`\033[?2026h` ... `\033[?2026l`).
  - Consolidated double-buffered write arena dispatched via single OS `WriteFile()` / `write()`.
  - *Acceptance Criteria*: Zero screen tearing or horizontal artifacts during playback on DEC 2026-compliant terminals.

---

### Phase 6: MPV-Grade TUI, Controls & OSD Overlay
- [x] **Task 6.1: Non-Blocking Keyboard Input Reader**
  - Read raw terminal input without blocking the presentation loop (`_kbhit` / POSIX `select`).
  - Parse arrow keys and keyboard controls.
  - *Acceptance Criteria*: Keystrokes register instantly with zero input lag.
- [x] **Task 6.2: MPV Keybinding Dispatcher**
  - Implement Space (`pause`), Left/Right (`seek \pm 5s`), Down/Up (`seek \pm 60s`), `9` / `0` (`volume \pm 5%`), `m` (`mute`), `q` (`quit`).
  - Flush audio ring buffer and reset Delta Sixel on seek events.
  - *Acceptance Criteria*: Key actions mirror standard `mpv` behavior flawlessly.
- [x] **Task 6.3: High-Resolution OSD Compositor**
  - Render progress bar, timestamp, duration, playback status, and volume into the frame with built-in 8x12 font.
  - Auto-hide OSD after 2.5 seconds of inactivity.
  - *Acceptance Criteria*: OSD displays smoothly without affecting frame rate.

---

### Phase 7: Cross-Platform Validation & Benchmarking
- [ ] **Task 7.1: Terminal Compatibility Verification**
  - Verify and validate on Foot, WezTerm, Mintty, and Windows Terminal.
  - Benchmark sustained frame rate and bandwidth consumption at 720p and 1080p.
  - *Acceptance Criteria*: Sustains 60 FPS on 720p and 30-60 FPS on 1080p on Foot and WezTerm.
- [ ] **Task 7.2: Stress Testing & Profiling**
  - Long-duration playback leak test (verify memory stays under 150MB).
  - Measure CPU usage during 4K downscale to 1080p terminal playback.
  - Document performance findings and tuning guidelines in `memory.md`.
