# System Architecture Document
## Project Codename: SixelCinema (Terminal MPV)
### High-Performance Hardware-Accelerated Terminal Video Player

---

## 1. High-Level Architecture Overview

SixelCinema is structured as a decoupled, multi-threaded pipeline using lock-free message passing and zero-allocation frame cycling. Below is the system flow diagram:

```mermaid
flowchart TD
    subgraph Ingestion ["1. Media Ingestion & Demuxing"]
        File["Media File / Stream URL"] --> Demuxer["Demuxer (FFmpeg libavformat)"]
        Demuxer -->|Video Packets| VPacketQueue["Lock-Free Video Packet Queue"]
        Demuxer -->|Audio Packets| APacketQueue["Lock-Free Audio Packet Queue"]
    end

    subgraph AudioPipeline ["2. Audio Pipeline & Master Clock"]
        APacketQueue --> AudioDecoder["Audio Decoder (libavcodec)"]
        AudioDecoder --> Resampler["Audio Resampler (libswresample)"]
        Resampler --> AudioRing["Audio Sample Ring Buffer"]
        AudioRing --> AudioSink["Audio Output Device (miniaudio)"]
        AudioSink -->|Hardware Playback Cursor| ClockMaster["Clock Master (Audio PTS)"]
    end

    subgraph VideoPipeline ["3. Video Decoding & Post-Processing"]
        VPacketQueue --> VideoDecoder["Hardware Video Decoder (VA-API / NVDEC / D3D11VA)"]
        VideoDecoder --> FrameScaler["SIMD Color Space & Scaler (YUV420p -> RGB24)"]
        FrameScaler --> Scheduler["Frame Scheduler & PTS Comparator"]
        ClockMaster -.->|Reference PTS| Scheduler
    end

    subgraph SixelEngine ["4. Ultra-Fast Sixel Encoding Engine"]
        Scheduler -->|Ready Frame| DiffEngine["Temporal Delta & Dirty Band Detector"]
        DiffEngine --> WorkerPool["Thread Pool (Parallel Sixel Band Encoders)"]
        subgraph Workers ["Parallel Band Workers (SIMD AVX2/NEON)"]
            WorkerPool --> Band1["Band 0..31: Bayer Dither + Sixel RLE"]
            WorkerPool --> Band2["Band 32..63: Bayer Dither + Sixel RLE"]
            WorkerPool --> Band3["Band 64..95: Bayer Dither + Sixel RLE"]
            WorkerPool --> Band4["Band 96..127+: Bayer Dither + Sixel RLE"]
        end
        Band1 --> Assembler["Sixel Frame Stream Assembler"]
        Band2 --> Assembler
        Band3 --> Assembler
        Band4 --> Assembler
    end

    subgraph Presentation ["5. Presentation & Terminal I/O"]
        Assembler --> OSD["OSD & Text Subtitle Compositor"]
        OSD --> SyncWrapper["Synchronized Update Wrapper (DEC Mode 2026)"]
        SyncWrapper --> TerminalWriter["Consolidated Buffered Terminal Writer"]
        TerminalWriter --> PTY["Terminal Emulator PTY / ConPTY"]
    end

    subgraph ControlLoop ["6. TUI Event Loop & Input"]
        Keyboard["Terminal Stdin (Raw Mode)"] --> InputReader["Asynchronous Input Reader"]
        InputReader --> CommandDispatcher["MPV Key Command Dispatcher"]
        CommandDispatcher -.->|Seek / Pause / Volume| Demuxer
        CommandDispatcher -.->|Volume / Mute| AudioSink
        CommandDispatcher -.->|Toggle OSD| OSD
    end
```

---

## 2. Component Deconstruction

### 2.1 Media Demuxing & Decoding Subsystem
- **[`Demuxer`](file:///s:/Testing%20Projects/terminal%20player/architecture.md#demuxer)**: Wraps FFmpeg's `avformat_open_input` and `av_read_frame`. Runs on a dedicated demuxing thread. Maintains packet queues to keep downstream decoders saturated (preventing underruns during disk spikes or network jitter).
- **[`VideoDecoder`](file:///s:/Testing%20Projects/terminal%20player/architecture.md#videodecoder)**:
  - Initializes GPU hardware contexts via `av_hwdevice_ctx_create` targeting `AV_HWDEVICE_TYPE_VAAPI`, `AV_HWDEVICE_TYPE_CUDA`, `AV_HWDEVICE_TYPE_D3D11VA`, or `AV_HWDEVICE_TYPE_VIDEOTOOLBOX`.
  - Downloads GPU surfaces to system memory using `av_hwframe_transfer_data`, or feeds hardware textures directly into custom GPU compute shaders if a hybrid render bridge is used.
  - Automatically falls back to multi-threaded CPU software decoding (`threads = auto`) if hardware decoding is unavailable or encounters a bitstream error.
- **[`FrameScaler`](file:///s:/Testing%20Projects/terminal%20player/architecture.md#framescaler)**:
  - Resizes the decoded video frame to match the terminal pixel dimensions (or fit aspect ratio).
  - Employs SIMD-optimized bilinear / nearest-neighbor scaling and fast YUV420p to RGB24 color matrix conversion.

### 2.2 Audio Pipeline & Synchronization Engine
- **Master Clock Paradigm**: In video playback, human ears detect audio stutter and jitter within milliseconds, whereas the human eye tolerates slight video frame jitter or dropped frames. Therefore, **Audio is the Master Clock**:
  - The audio device callback (managed via `miniaudio`) consumes PCM samples continuously and updates an atomic variable `audio_current_pts` indicating the exact playback timestamp.
  - The **`FrameScheduler`** evaluates the incoming video frame's PTS ($PTS_{video}$) against the master audio clock ($PTS_{audio}$):
    $$\Delta t = PTS_{video} - PTS_{audio}$$
    - If $\Delta t > +16\text{ ms}$: The video is early. Sleep / wait using high-resolution timers (`std::this_thread::sleep_for` / OS timer queues) until display time.
    - If $|\Delta t| \le 16\text{ ms}$: Frame is on time. Submit to the Sixel encoder immediately.
    - If $\Delta t < -33\text{ ms}$: The video is lagging behind audio (due to terminal backpressure or complex scene encoding). **Drop the frame** immediately before Sixel encoding to catch up to the audio master.

### 2.3 Ultra-Fast Sixel Encoding Engine

Sixel divides an image into horizontal **bands**, each consisting of **6 vertical pixels**. A 720p image has $720 / 6 = 120$ bands; a 1080p image has $1080 / 6 = 180$ bands.

```
Band 0:  Row 0..5   (Width: 1280 or 1920 pixels) -> 6-bit vertical column slices
Band 1:  Row 6..11  (Width: 1280 or 1920 pixels) -> 6-bit vertical column slices
...
Band N:  Row (N*6)..(N*6+5)
```

#### Core Sixel Transformation Pipeline:
1. **Palette Quantization & Spatial Mapping**:
   - Rather than calculating an adaptive 256-color palette via slow k-means or median-cut every single frame (which takes 20-50ms alone), SixelCinema uses a **pre-computed perceptual color palette** (e.g. 6x6x6 color cube = 216 colors + 24 greyscale levels) or a temporally-smoothed palette updated only on scene changes.
   - Pixels are mapped to 8-bit palette indices via pre-baked 3D lookup tables (`LUT[32][32][32]` or SIMD color distance approximation).
2. **Bayer Ordered Dithering**:
   - Error-diffusion dithering (Floyd-Steinberg) introduces stochastic high-frequency noise that shatters Run-Length Encoding (RLE) chains.
   - SixelCinema uses **Bayer 4x4 or 8x8 ordered dithering**. Because Bayer patterns repeat deterministically, adjacent pixels produce identical color indices, resulting in 5x-10x longer RLE runs and dramatically smaller escape sequence payloads.
3. **SIMD 6-Pixel Vertical Bit-Packing**:
   - In each 6-pixel column, for each active color $C$ in the band, bit $k \in [0..5]$ is set to 1 if pixel $k == C$.
   - The resulting 6-bit integer $v \in [0..63]$ is converted to an ASCII character by adding 63 (`'?'`):
     $$\text{Char} = 63 + \sum_{k=0}^5 (Pixel_k == C) \cdot 2^k$$
   - This bitplane extraction is vectorized using AVX2 (`_mm256_cmpeq_epi8`, `_mm256_movemask_epi8`).
4. **Fast RLE Compression**:
   - Sequences of repeating characters are compressed using Sixel RLE syntax: `!<count><char>`.
   - Runs under 3 characters are emitted literally; runs of 3 or more use RLE syntax, cutting payload size in half for typical scenes.
5. **Temporal Delta Band Tracking (Inter-frame Compression)**:
   - For every 6-pixel band, SixelCinema computes a 64-bit perceptual hash / MSE difference from the previous frame.
   - If a band's content has not changed beyond a noise threshold, **the band is skipped entirely**, and cursor positioning commands or vertical leaps are used instead of re-transmitting unchanged pixels. In static or low-motion scenes, this reduces PTY bandwidth by 70-90%!

---

## 3. Terminal Presentation & I/O Subsystem

### 3.1 Eliminating Screen Tearing: DEC Mode 2026
Standard Sixel rendering suffers from horrific horizontal tearing and flickering because the terminal emulator displays partial sixel bands as they arrive over the PTY stream.

SixelCinema encloses every rendered frame inside **DEC Private Mode 2026 (Synchronized Terminal Updates)**:
```
\033[?2026h      <-- Begin Synchronized Update (Terminal buffers drawing)
\033[H           <-- Cursor to Top-Left (Row 1, Col 1)
\033Pq           <-- DCS Sixel Header
... [Palette definitions]
... [Band data: characters, $, -]
\033\           <-- Sixel String Terminator (ST)
... [Optional ANSI OSD text / status line]
\033[?2026l      <-- End Synchronized Update (Terminal flushes frame atomically)
```
Modern terminal emulators (Foot, WezTerm, Ghostty, Windows Terminal, Mintty) buffer the entire block in memory and render it to the GPU framebuffer in a single atomic VSync swap, eliminating all flicker and partial frame tearing.

### 3.2 High-Throughput I/O Architecture
- Standard `printf` or single-character `putchar` calls incur catastrophic kernel transition overhead over PTYs.
- SixelCinema uses a **Double-Buffered Pre-allocated I/O Arena** (each buffer 2 MB - 4 MB).
- The Sixel stream assembler writes directly into the arena memory buffer. Once the frame is assembled, the entire multi-megabyte block is dispatched to the operating system in a single blocking or asynchronous write:
  - Linux / macOS: `write(STDOUT_FILENO, buffer, size)` or `writev()`
  - Windows: `WriteFile(hConsoleOutput, buffer, size, &bytesWritten, NULL)`

---

## 4. Concurrency & Threading Model

```mermaid
sequenceDiagram
    autonumber
    participant Demux as Demuxer Thread
    participant VDec as Video Decoder
    participant Pool as Sixel Worker Pool
    participant Pres as Presentation / I/O Thread
    participant Audio as Audio Callback (miniaudio)

    Audio->>Audio: Hardware requests PCM samples
    Audio->>Audio: Advance Master Clock PTS
    Demux->>VDec: Push Video Packet (Lock-free SPSC)
    VDec->>VDec: Hardware Decode & SIMD Color Scale
    VDec->>Pres: Enqueue RGB Frame with PTS
    Pres->>Pres: Check PTS against Master Clock
    alt Frame is Early
        Pres->>Pres: Precision Sleep until PTS
    else Frame is Late (>33ms)
        Pres->>Pres: Drop Frame (Skip Sixel encode)
    end
    Pres->>Pool: Dispatch N Bands to Worker Pool
    Pool->>Pool: Parallel Bayer Dither + RLE Packing
    Pool->>Pres: Return Encoded Band Slices
    Pres->>Pres: Wrap with DEC 2026 & OSD
    Pres->>Pres: Single Consolidated WriteFile / write() to PTY
```

### Thread Summary Table:
| Thread Name | Priority | Core Responsibilities |
| :--- | :--- | :--- |
| **Main / TUI Thread** | Normal | Initializes terminal raw mode, handles signals, queries window size, processes keyboard input. |
| **Demuxer Thread** | Normal | Demuxes file container, fills audio/video lock-free queues, handles seek commands. |
| **Video Decoder Thread** | Above Normal | HW surface transfer, format conversion (YUV -> RGB), scaling. |
| **Sixel Worker Pool (4-8 threads)** | Above Normal | Vectorized Bayer dithering, Sixel character emission, RLE compression across bands. |
| **Presentation / I/O Thread** | Realtime/High | Frame scheduling vs. audio PTS, DEC 2026 wrapping, multi-megabyte PTY chunk writes. |
| **Audio Callback Thread** | Highest (Audio RT) | Resampling, mixing, hardware PCM feeding, clock master PTS publication. |

---

## 5. Memory Management & Zero-Allocation Invariants

To guarantee 60 FPS without stutter, garbage collection or dynamic memory allocation (`malloc`, `new`) is strictly prohibited in the frame rendering loop.

1. **Packet & Frame Arenas**:
   - `AVPacket` and `AVFrame` pools are pre-allocated at startup (`N=16` slots).
   - Once a frame is processed, it is returned to the free pool without memory deallocation.
2. **Intermediate RGB Frame Ring**:
   - Triple-buffered RGB24 frame memory aligned to 64-byte boundaries (for AVX2 256-bit memory operations).
3. **Sixel Output String Arenas**:
   - Band worker threads write into pre-allocated contiguous memory chunks (`64 KB` per band).
   - Frame assembler consolidates pointers into a unified 4MB transmission buffer.
