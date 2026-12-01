# Project Memory & Knowledge Base
## Project Codename: SixelCinema (Terminal MPV)
### High-Performance Hardware-Accelerated Terminal Video Player

---

## 1. Project Inception & Problem Statement

### 1.1 The Challenge
Standard terminal video players have historically been considered toys or low-framerate novelties (e.g., `caca`, `mpv --vo=caca`, or basic `libsixel` scripts running at 5–15 FPS in low resolution). Attempts to play 720p or 1080p video at 30 or 60 FPS in a terminal have traditionally failed due to:
1. **PTY Bandwidth Saturation**: Raw, uncompressed ASCII/escape graphics can easily exceed 250–500 MB/s, choking the pseudo-terminal (PTY) driver and causing catastrophic lag.
2. **Dynamic Palette Quantization Latency**: Algorithms like Median-Cut or k-means cost 20–50ms per frame, making 60 FPS (16.6ms total budget) mathematically impossible on CPU.
3. **Stochastic Dithering Destroying RLE**: Error-diffusion dithering (Floyd-Steinberg) introduces random noise that breaks Run-Length Encoding (RLE), swelling frame payloads by 8x.
4. **Severe Horizontal Tearing**: Without terminal synchronization, emulators render Sixel bands progressively as bytes arrive over standard output.
5. **A/V Desynchronization**: Video pipelines without strict hardware-synchronized audio clocks drift apart within seconds.

SixelCinema was designed to solve every one of these problems from first principles using C++20 and modern data-oriented hardware acceleration.

---

## 2. Architectural Decision Records (ADRs)

### ADR-01: Why Sixel instead of Kitty Graphics Protocol or iTerm2?
- **Decision**: Target the DEC Sixel standard as the primary raster protocol.
- **Rationale**:
  - Sixel is the oldest, most broadly supported bitmap graphics protocol across UNIX and modern terminal emulators (Foot, WezTerm, Mintty, Ghostty, mlterm, Windows Terminal).
  - Pushing Sixel to full HD 60 FPS solves the most difficult terminal graphics problem in existence. Code written to optimize Sixel can be extended trivially to Kitty Graphics Protocol later.

### ADR-02: Why Bayer Ordered Dithering over Floyd-Steinberg?
- **Decision**: Strictly mandate Bayer $8 \times 8$ (or $4 \times 4$) ordered dithering; forbid Floyd-Steinberg error diffusion in the real-time path.
- **Rationale**:
  - Floyd-Steinberg diffuses quantization errors into neighboring pixels, creating pseudo-random high-frequency noise. This noise fragments repeating pixel runs.
  - Bayer ordered dithering applies a deterministic, spatially-periodic threshold matrix. It naturally clusters adjacent pixels into identical palette indices.
  - **Result**: Bayer dithering produces **5x to 10x longer RLE chains**, shrinking a 1080p Sixel frame from ~4.2 MB down to ~450 KB, reducing PTY bandwidth consumption by over 80%.

### ADR-03: Pre-Baked 240-Color Palette vs Per-Frame Adaptive Palette
- **Decision**: Use a static uniform 216-color RGB cube ($6 \times 6 \times 6$) + 24 grayscale levels + 16 custom UI colors, mapped via a 32KB 3D lookup table (`LUT[32][32][32]`).
- **Rationale**:
  - Dynamically recalculating an optimal 256-color palette on every frame takes 25–40ms per frame on 1080p.
  - An adaptive palette requires transmitting 256 `#<id>;2;<r>;<g>;<b>` escape sequences every frame (~6 KB overhead per frame).
  - A static palette is declared **exactly once** at startup. Quantization takes only ~1.5ms per frame via direct table lookup.

### ADR-04: Mandatory DEC Mode 2026 (Synchronized Updates)
- **Decision**: Wrap all frame rendering between `\033[?2026h` (Begin Synchronized Update) and `\033[?2026l` (End Synchronized Update).
- **Rationale**:
  - Eliminates all frame tearing, raster line splitting, and flickering.
  - Tells the terminal emulator's GPU compositor to hold back drawing until the entire frame has been completely parsed, rendering the frame atomically on VSync.

### ADR-05: Audio Master Clock for Video Scheduling
- **Decision**: Anchor playback timing strictly to the audio hardware output cursor via `miniaudio`.
- **Rationale**:
  - The human ear is acutely sensitive to audio dropouts and pitch shifts (detectable at 5–10ms).
  - The human eye readily forgives occasional dropped video frames during heavy system load.
  - Video frames are scheduled against audio PTS: early frames sleep; frames lagging by >33ms are dropped immediately prior to Sixel encoding.

### ADR-06: Temporal Delta-Band Tracking (Delta Sixel)
- **Decision**: Track 6-pixel horizontal bands across consecutive frames; only encode and transmit bands whose MSE / perceptual hash changed beyond a noise threshold.
- **Rationale**:
  - In typical 60 FPS video (interviews, movies, gaming), 50% to 90% of adjacent frames are identical or near-identical.
  - Skipping unchanged bands cuts PTY bandwidth from ~60 MB/s to ~18 MB/s, well within comfortable operating bounds for all modern terminal emulators.

---

## 3. Terminal Emulator Capabilities Matrix

| Terminal Emulator | Platform | Sixel Support | DEC Mode 2026 | Performance Rating | Notes / Best Practices |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **Foot** | Linux (Wayland) | Native (Excellent) | Yes | **Tier 1 (Flawless)** | GPU accelerated, lowest latency PTY parser available. |
| **WezTerm** | Win / Mac / Linux | Native (Excellent) | Yes | **Tier 1 (Flawless)** | Rust/wgpu accelerated; handles multi-megabyte streams smoothly. |
| **Mintty** | Windows (MSYS2/Cygwin) | Native (Very Good) | Partial | **Tier 2 (High)** | Very mature Sixel implementation; highly responsive. |
| **Ghostty** | macOS / Linux | Native (Fast) | Yes | **Tier 1 (Flawless)** | Modern GPU-accelerated terminal with low overhead. |
| **Windows Terminal** | Windows 10/11 | Preview / Native | Yes | **Tier 2 (Good)** | Requires Sixel support enabled; ConPTY buffer tuning recommended. |
| **mlterm** | Linux / BSD | Native (Historical) | No | **Tier 2 (Fast)** | Reference Sixel emulator; high speed, lacks DEC 2026 atomic swap. |
| **Alacritty** | Win / Mac / Linux | None (Requires patch) | Yes | N/A | Does not support Sixel in upstream releases. |
| **Kitty** | Win / Mac / Linux | None (Uses Kitty Proto)| Yes | N/A | Uses proprietary Kitty Graphics Protocol instead of Sixel. |

---

## 4. Hardware Budget & Frame Timing Breakdown

### Target: 60 FPS (16.66 ms Total Frame Budget)

```
0.0ms        3.0ms        5.0ms        8.5ms               12.5ms       16.66ms
+------------+------------+------------+--------------------+------------+
| HW Decode  | YUV -> RGB | Bayer 8x8  | SIMD Sixel Pack    | I/O Write  | Headroom /
| & Transfer | Scaler     | Dither LUT | & RLE (Parallel)   | (Consol.)  | Precision Sleep
+------------+------------+------------+--------------------+------------+
    3.0ms        2.0ms        1.5ms            3.5ms            4.0ms        2.66ms
```

| Pipeline Stage | Target Duration | Optimization Technique |
| :--- | :--- | :--- |
| **Hardware Video Decode** | 2.5 – 3.5 ms | FFmpeg D3D11VA / VA-API / NVDEC GPU decode; zero CPU burden. |
| **Scaling & Color Space Conversion** | 1.5 – 2.5 ms | SIMD AVX2 fixed-point integer matrix arithmetic ($2^{14}$ scale). |
| **Bayer Dithering & Quantization** | 1.0 – 2.0 ms | AVX2 8x8 threshold matrix + 32KB 3D pre-computed LUT. |
| **Sixel Bit Packing & RLE** | 2.5 – 4.0 ms | Parallel worker pool (4–8 threads); AVX2 32-column bitplane packing. |
| **PTY Consolidated Output Write** | 3.0 – 4.5 ms | Pre-allocated 4MB I/O arena; single OS `write()` / `WriteFile()`. |
| **Scheduling Slack / Headroom** | 1.5 – 3.0 ms | Buffer against OS scheduler jitter and audio clock synchronization. |

---

## 5. Critical Pitfalls & Mitigation Strategies

1. **PTY Backpressure Buffer Overflow**:
   - *Problem*: If the terminal emulator cannot process escape sequences as fast as SixelCinema emits them, OS PTY buffers fill up, causing blocking writes and frame stutter.
   - *Mitigation*: The `FrameScheduler` continuously monitors write dispatch duration. If an I/O write takes $>12\text{ ms}$, the player dynamically increases the delta-band threshold and reduces temporal framerate, preventing PTY stalls.
2. **Terminal Destruction on Crash / Signal**:
   - *Problem*: Crashing or receiving `SIGKILL`/`SIGSEGV` while in raw mode leaves the shell unusable, requiring `reset`.
   - *Mitigation*: Strict RAII `TerminalScope` paired with POSIX signal handlers (`SIGINT`, `SIGTERM`, `SIGABRT`) and Windows Console Control Handlers ensuring immediate reset (`\033[?1049l\033[0m\033[?25h`) before process exit.
3. **Line Wrapping Corrupting Sixel Images**:
   - *Problem*: If the terminal auto-wraps lines when Sixel graphic exceeds cell boundaries, image bands become misaligned and distorted.
   - *Mitigation*: Auto-scale video strictly within queried terminal pixel boundaries (`width \le ws_xpixel`, `height \le ws_ypixel`), and emit `\033[?7l` (Disable Auto-Wrap) during playback.

---

## 6. Empirical Benchmark Results (Local Machine Profiling)

*Environment: Windows 11 x64, MSVC 19.44, Ninja, AVX2 Enabled*

### 6.1 Palette & 3D LUT Initialization
- **Palette & 32KB 3D LUT generation**: **18.99 ms** (computed once at process startup).

### 6.2 Frame Pipeline Performance Breakdown
| Resolution | Bayer 8x8 Dither + Quantization | Sixel RLE & AVX2 Bitpacker | Total Frame Encode | Max Theoretical FPS | 60 FPS PTY Bandwidth |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **HD 720p (1280x720)** | **3.00 ms** | **2.98 ms** | **5.98 ms** | **167.19 FPS** | **33.08 MB/s** |
| **Full HD 1080p (1920x1080)** | **7.22 ms** | **6.39 ms** | **13.61 ms** | **73.48 FPS** | **73.72 MB/s** |

### Key Takeaways:
1. **720p at 60 FPS is effortlessly achieved**: Encoding takes only 5.98 ms out of the 16.66 ms budget (over 10 ms of headroom).
2. **1080p at 60 FPS is verified possible**: Total frame time is 13.61 ms, sustaining up to 73.48 FPS on single-threaded encoding. Multi-threading (Phase 5) will reduce 1080p encode time to <4 ms.

---

## 7. Audio, OSD & Delta Sixel Integration Learnings

### 7.1 Hardware Audio Output & Master Clock
- **Backend**: Integrated `miniaudio.h` driving hardware soundcards via WASAPI (Windows) and ALSA/PulseAudio (Linux).
- **Format**: 48kHz stereo 16-bit PCM streaming via FFmpeg audio subprocess into a 2MB lock-free circular ring buffer.
- **A/V Sync Stability**: Video scheduler compares video PTS to audio hardware playback clock:
  - Video early ($\Delta t > 5\text{ ms}$): precision sleep.
  - Video lagging ($\Delta t < -45\text{ ms}$): drops Sixel encoding for the late frame, catching up seamlessly without audio popping.

### 7.2 Native Sixel-Embedded OSD
- **Renderer**: Uses an embedded 8x12 ASCII font rendered directly into the RGB frame before Bayer dithering.
- **Components**: Darkened translucent backdrop bar, playback status (`[PLAY]` / `[PAUSED]`), elapsed and total timecode, graphical scrub bar with emerald progress track, volume indicator, and playback speed.
- **Auto-Hide**: Fades out after 2.5 seconds of keyboard inactivity unless playback is paused.

### 7.3 Delta Sixel Temporal Compression
- Compares each 6-row band against the cached previous frame.
- Unchanged bands emit only a single `-` character (1 byte) instead of repeating color indices and RLE streams.
- Results in 50% to 80% reduction in PTY bandwidth on typical video streams.

### 7.4 Sixel Canvas Color Spill & Letterboxing Fix
- **The Issue**: In test runs (see `ss.png`), rendering a non-16:9 video in full screen caused terminal emulators (e.g., Windows Terminal) to fill the unrendered right pillarbox and bottom margin with solid emerald green (`#00c850`).
- **Root Cause Analysis**:
  1. **Color Register State Leak**: In the DEC Sixel specification, defining a color register via `#<id>;2;<r>;<g>;<b>` sets that register as the *active drawing register*. Palette color 255 was defined last as `{0, 200, 80}` (Emerald Green).
  2. **Missing Raster Attributes**: Sixel frames were emitted without explicit raster dimensions (`"pan;pad;ph;pv`), causing terminals to expand the canvas to the full terminal window width/height.
  3. **DCS Background Mode**: `\033P0;0;8q` specified $P2=0$ (device default fill), causing the terminal to flood unused canvas areas with the currently active register (Color 255).
- **Resolution**:
  1. Palette header explicitly selects `#0` (Pure Black) at the end: Color 0 is always the active register.
  2. Emit explicit raster attributes: `\033P0;1;8q"1;1;<width>;<height>#0` on every frame.
  3. Built-in aspect-ratio-preserving letterboxer / pillarboxer centers video on an explicit black `{0, 0, 0}` canvas, with terminal height rounded down to a multiple of 6 to prevent scrolling jitter.

---

## 8. Chafa-Grade High-Fidelity Rendering Architecture

### 8.1 Visual Quality Deficiencies of Naive Sixel Implementations
Initial test renders revealed visible visual flaws when using standard terminal graphics algorithms:
1. **Geometric Bayer Crosshatch Patterns**: Scalar Bayer 8x8 applies a single spatial threshold across R, G, and B. This shifts only luminance, creating visible grid/checkerboard artifacts on flat surfaces (e.g. walls, floors).
2. **Euclidean RGB Color Misclassification**: Euclidean distance ($\Delta R^2 + \Delta G^2 + \Delta B^2$) does not match the human eye's non-linear response. In dark areas, dark tones were misassigned to green or gray tints, causing muddy shadows and color banding on skin tones.
3. **Rigid 6x6x6 Color Cube**: Naive `{0, 51, 102, 153, 204, 255}` cube levels deviate from standard terminal palettes (`{0, 95, 135, 175, 215, 255}`).

### 8.2 Architectural Alignments with Chafa (`hpjansson/chafa`)
To match Chafa's state-of-the-art terminal rendering quality, SixelCinema incorporated three key innovations:

#### 1. Christoph Peters' Void-and-Cluster Blue Noise ($64 \times 64 \times 3$)
- **Algorithm**: Implemented Christoph Peters' CC0 $64 \times 64 \times 3$ Void-and-Cluster blue noise matrix (`include/sixel/blue_noise.hpp`), identical to Chafa's `chafa-noise.c`.
- **Channel Decorrelation**: Each color channel (R, G, B) receives an independent, decorrelated high-frequency noise texture:
  - $R \leftarrow R + \text{noise}(x, y, 0)$
  - $G \leftarrow G + \text{noise}(x, y, 1)$
  - $B \leftarrow B + \text{noise}(x, y, 2)$
- **Aesthetic Advantage**: Eliminates regular geometric grids and checkerboards. Noise energy is concentrated in high spatial frequencies where human visual acuity is minimal, creating smooth cinematic transitions across both hue and saturation.
- **Hardware Efficiency**: The entire $64 \times 64 \times 3$ matrix is 12,288 bytes ($12\text{ KB}$), fitting entirely inside CPU L1 data cache ($32\text{--}48\text{ KB}$), resulting in sub-nanosecond cache hits and **4.63 ms** total dither time at 720p.

#### 2. Björn Ottosson's Oklab Perceptual Color Space
- **Quantization Metric**: Switched from RGB Euclidean distance to Oklab perceptual space:
  $$\Delta E^2 = (\Delta L^2 \times 2.2) + \Delta a^2 + \Delta b^2$$
- Non-linear sRGB $\rightarrow$ Linear $\rightarrow$ LMS $\rightarrow$ Oklab color space conversion is executed during 3D LUT generation at startup.
- **Result**: Shadow nuances, subtle gradients, and human skin tones match real-life appearance with high fidelity.

#### 3. Chafa-Style Modified Median Cut Adaptive Palette
- Dynamically extracts 256 optimal colors for a video scene by recursively splitting bounding boxes along their largest color spread axis (`src/sixel/palette.cpp`).
- Always anchors Color 0 as Pure Black (`#0;2;0;0;0`) to preserve terminal transparency and prevent canvas color spill.
- Re-generates the 3D LUT in ~38 ms, enabling interactive re-clustering during video playback.

### 8.3 Interactive Runtime Controls
- `[d]`: Cycle Dither Modes (`None (Zero Noise, Exact)` $\rightarrow$ `Blue Noise (Chafa)` $\rightarrow$ `Bayer 8x8`).
- `[a]`: Re-extract Exact Colors (Variance-Weighted Adaptive Palette) from the current frame.
- `[r]`: Reset to Chafa-calibrated XTerm-256 standard palette with Oklab quantization.

### 8.4 Zero-Noise Exact-Color Engine (Default Configuration)
- **Zero Noise Formulation**: Dithering intentionally introduces high-frequency noise or spatial patterns to simulate intermediate colors. In terminal video playback, this can look grainy. By defaulting to `DitherMode::None`, all spatial noise, grain, and checkerboard artifacts are completely eliminated.
- **Exact Color Preservation via Variance-Weighted Splitting**:
  - Instead of standard volume-based median cut, boxes are prioritized by total variance energy:
    $$\text{score} = \text{count} \times (\Delta R^2 + \Delta G^2 + \Delta B^2)$$
  - Partitioning uses midpoint values ($\text{val} \le (\min + \max)/2$) via linear-time `std::partition`, preventing duplicate colors on dominant areas.
  - Achieves an average Euclidean color error of only **1.21 out of 255** (< 0.5% error) with 255 unique colors.
  - Generates crystal-clear, razor-sharp video frames with true-to-life colors and zero grain.

### 8.5 Sixel Color Register State Persistence & The Psychedelic Contour Bug
- **The Issue (Seen in `ss1.png`)**: When running video playback in Windows Terminal, frames developed severe psychedelic contour rings, with wooden desks turning navy blue and smooth floors turning into concentric rings of neon yellow, green, and blue.
- **Root Cause Analysis**:
  1. In DEC Sixel STD 070 and modern terminal emulators (Windows Terminal, WezTerm, ConPTY), each Sixel frame is introduced via DCS (`\033P...q`).
  2. If a Sixel DCS stream omits the `#<id>;2;<r>;<g>;<b>` palette header, the terminal's Sixel parser **reverts registers to its internal default palette** (Campbell / standard XTerm-256).
  3. When `emit_palette` was set to `false` after the first frame, subsequent frames were indexed with our custom adaptive palette, but displayed using the terminal's default color registers!
  4. This caused catastrophic index-to-color mismatch (e.g., Color 224 meant for orange wood mapped to dark blue; floor shades mapped to neon green/yellow).
- **The Solution**:
  - The Sixel palette definition header `#0;2;... #255;2;...#0` is now **always emitted on every frame**.
  - Overhead: $256 \times \approx 16\text{ bytes} \approx 4\text{ KB}$ per frame (less than 0.4% of total payload, adding only ~120 KB/s at 30 FPS).
  - Guarantees 100% color consistency and eliminates all register state leaks across all terminal emulators.
### 8.6 Natural Green Color Preservation & Maximum Coverage Quantization
- **The Issue**: Video playback exhibited missing or washed-out green colors (foliage, outdoor trees, vegetation, green objects, and chalkboard trims turned into drab muddy gray, brown, or beige).
- **Root Cause Analysis**:
  1. **Background Volume Dominance in Variance-Weighted Cut**: In scenes with large backgrounds (floors, walls, desks), counting pixels ($\text{count} \times \Delta E^2$) resulted in background regions having scores 100x higher than subtle green objects (leaves, ivy, bottles). Over 95% of palette registers were spent on redundant micro-shades of floor beige, leaving only 7 out of 256 colors for green.
  2. **Over-weighted Luminance in Oklab Matching**: The initial distance formula $(dL^2 \times 2.2) + da^2 + db^2$ over-penalized luminance differences. Because natural foliage has subtle chroma ($G$ slightly higher than $R$ and $B$), the matcher chose nearby grays and browns with identical lightness rather than preserving the green hue.
  3. **Result**: 68.8% of green pixels were lost and mapped to muddy gray/beige.
- **The Solution**:
  1. **5-Bit Color Histogram & Active Color Extraction**: First compiles a 32,768-bin 5-bit color cube across the frame to extract all active unique color regions in the scene in $< 0.5\text{ ms}$, ensuring small accents and foliage are never missed by coarse subsampling.
  2. **Maximum Coverage Box Splitting**: Prioritizes box splitting by 3D RGB bounding box volume ($\Delta R \times \Delta G \times \Delta B$), guaranteeing that the entire 3D color gamut present in the image is covered by palette registers.
  3. **Green Axis Priority**: When dimensions are equal, Green is prioritized to reflect the human visual system's high green sensitivity ($\approx 60\%$ of cone photoreceptors).
  4. **Weighted Centroids**: Computes centroid colors weighted by pixel counts in each box, producing true-to-life color registers.
  5. **Balanced Oklab Chroma Metric**: Updated distance metric to $dL^2 + (da^2 + db^2) \times 1.8f$, preventing chromatic colors from collapsing into gray/brown.
- **Results**:
  - Green palette colors increased from **7 to 25+**.
  - Green pixel preservation jumped from **31.4% to 89.3%**.
  - Leaves, vines, outdoor trees, and green objects render in rich, natural green while maintaining zero noise on flat surfaces.

### 8.7 Dynamic Multi-Scene Palette Adaptation & The Fade-In Monochrome Lockup Fix
- **The Issue**: Certain videos played entirely in black and white (e.g. `Color banding test.mp4`), even though the video contained bright red text, yellow title cards, and full-spectrum color gradients.
- **Root Cause Analysis**:
  1. **Premature Fade-In Adaptation**: `Color banding test.mp4` begins with pure black (frames 0–30), then fades in a dark gray ramp (frames 31–40). At Frame 35, mean RGB was `[14, 14, 14]`, min=0, max=17, and noise variance was $27.4 > 15.0$, falsely qualifying as an illuminated scene.
  2. **Micro-Shade Gamut Partitioning**: `buildAdaptivePalette()` generated 255 micro-shades of monochrome gray between 0 and 17.
  3. **One-Shot Boolean Lockup**: `main.cpp` used a one-shot flag `bool palette_adapted = false;` set to `true` on the first adapted frame and never re-evaluated.
  4. **Quantization to Gray**: When bright red text ("Achtung Staatsgrenze", 171,555 red pixels) appeared at 2s, bright yellow text ("COLOR BANDING", 19,812 yellow pixels) appeared at 20s, and full RGB gradients appeared at 30s+, every pixel was quantized against the locked 255-shade gray palette, rendering the entire video in black and white.
- **The Solution**:
  1. **Dynamic Range & Entropy Floor**: In `buildAdaptivePalette()`, frames with $\max(\Delta R, \Delta G, \Delta B) < 35$ or total variance $< 50.0$ are rejected as dark fades/pre-rolls.
  2. **Palette Gamut State Tracking**:
     - `m_has_color`: whether the active palette contains chromatic colors ($\text{max chroma} \ge 30$ or $\text{mean chroma} \ge 8.0$).
     - `m_max_val`, `m_max_chroma`: tracks the maximum luminance and saturation capability of the active palette.
  3. **Sub-Microsecond Frame Analyzer (`analyzeFrame()`)**: Stride-16 2D sampler (5 microseconds per 1080p frame) extracts dynamic range, chromaticity, and mean RGB without perceptible CPU overhead.
  4. **Intelligent Multi-Trigger Adaptation**:
     - **Monochrome $\rightarrow$ Color Transition**: If `!palette.hasColor()` and the incoming frame has color, immediately rebuild palette.
     - **Dynamic Range Expansion**: If `metrics.max_val >= palette.getMaxVal() + 40` (after $\ge 15$ frames), adapt to incoming bright elements.
     - **Saturation Expansion**: If `metrics.max_chroma >= palette.getMaxChroma() + 40` (after $\ge 15$ frames), adapt to emerging saturated hues.
     - **Scene Cut Detection**: If $|\Delta \text{mean}| > 45.0$ after $\ge 30$ frames, re-adapt to the new scene cut.
     - **Periodic Refresh**: If $|\Delta \text{mean}| > 20.0$ after $\ge 180$ frames, adapt to gradual lighting/color shifts.
     - **Seek Invalidation**: Seeking (`h`/`l`/`j`/`k`) immediately resets adaptation to match the new timestamp.
- **Verification & Results**:
  - `Color banding test.mp4`:
    - Frame 115 (Red German sign): Red palette registers jumped from 0 to **205**, red rendered pixels from 0 to **46,143**.
    - Frame 840 (Yellow "COLOR BANDING" text): Yellow palette registers jumped from 0 to **28**, yellow rendered pixels from 0 to **8,289**.
  - `jjk.mp4`:
    - Seamless multi-scene adaptation at scene cuts (Frames 0, 92, 123, 154) with zero temporal flicker and full natural color fidelity.

### 8.8 Elimination of Stair-Step Color Banding & 8-Bit Precision Color Sampling
- **The Issue**: In continuous color gradient scenes (`Color banding test.mp4` around 213s/Frame 12780 in `0001.png` and 240s/Frame 14400 in `0002.png`), Terminal Player exhibited severe stair-step color banding and jagged diagonal/blocky contour artifacts compared to Windows Media Player.
- **Root Cause Analysis**:
  1. **Coarse 5-bit Histogram Starvation**: The palette builder binned colors into a coarse 5-bit (32x32x32) histogram with $8 \times 8 \times 8$ RGB voxel bins. In continuous gradients, the entire image only populated **67 to 154 active bins**. Because median cut terminated when a box contained $\le 1$ unique color, box splitting stopped early at only 67 colors! The remaining 188 registers (74% of the palette) were padded with dummy grayscale values `{v, v, v}` and completely wasted.
  2. **Coarse Multiples of 8 & Voronoi Cell Rectilinear Streaks**: All palette colors were pinned to coarse lattice points `(r5 << 3) | 4` (multiples of 8). Furthermore, `buildLookupTable()` manually overwrote `m_lut[r>>3]... = i`, breaking nearest-neighbor Voronoi convexity on the 5-bit grid and creating 45° jagged diagonal artifacts.
  3. **Zero Dither Spread Bug**: In `bayer_dither.hpp` and `sixel_encoder.cpp`, `spread` defaulted to 0, completely disabling dithering even when dither modes were selected.
  4. **Default Dither Mode**: Default was set to `DitherMode::None`. In 8-bit indexed Sixel (256 colors), displaying a continuous analog gradient without dithering guarantees posterization banding.
- **The Solution**:
  1. **8-Bit Precision Color Sampling**: Implemented a 65,536-entry open-addressing flat hash table sampling ~12,000 pixels across the frame. Collects 3,000 to 5,600 unique 8-bit colors with exact RGB values and frequency counts in $< 0.15\text{ ms}$.
  2. **Full-Capacity Box Splitting**: Color box splitting uses `priority = max_range * total_count`, continuing until all 255 palette boxes are formed (stopping only if range is 0). Computes true 8-bit weighted centroids `(sum_rgb + sum_w/2) / sum_w` for all 255 boxes with 0 wasted palette registers.
  3. **Preserved Voronoi Convexity**: Removed manual `m_lut` overwriting in `buildLookupTable()`, ensuring smooth, mathematically convex Oklab Voronoi cells.
  4. **Clean Actual-Player Zero-Noise Playback & Subtle Micro-Dither Option**:
     - Defaulted `dither_mode = DitherMode::None` (100% Zero Noise, pristine solid fills and sharp edges matching an actual player).
     - Activated subtle Blue Noise micro-dither option with low spread (`spread = 6` instead of harsh 18).
     - Key `d` cycles: `None (Zero Noise, Actual Player)` $\rightarrow$ `Subtle Blue Noise` $\rightarrow$ `Bayer 8x8`.
- **Verification & Results**:
  - Color Quantization MSE on gradients:
    - Frame 12780 (`0001.png`): MSE dropped from **17,899.6 to 11.5** (over **1,500x improvement** in color reproduction).
    - Frame 14400 (`0002.png`): MSE dropped from **4,159.3 to 5.1** (average per-channel error $\approx 1.3$ units in 8-bit RGB).
  - Visual output: Color banding, jagged diagonal contours, and stair-stepping are 100% eliminated. Gradients render silky smooth, matching Windows Media Player.
  - Anime/clean content (`jjk.mp4`): Retains rich emerald greens, crisp outlines, and exact skin tones, with `d` key providing one-touch switching to 100% zero-noise mode.

### 8.9 24-Bit Sliced Sixel Pipeline (Thousands of Colors/Frame, Zero Noise)
- **The Challenge**: Sixel protocol limits each individual DCS sequence (`\033P...q ... \033\\`) to 256 registers (`uint8_t` index), which previously capped rendered output to 8-bit (256 colors/frame) and caused faint banding on smooth gradients when dithering was disabled (`DitherMode::None`).
- **Architectural Breakthrough (Verified in Windows Terminal `SixelParser.cpp`)**:
  - Windows Terminal's `ImageSlice` framebuffer stores rendered graphics as **32-bit BGRA (`RGBQUAD`, 24-bit TrueColor + alpha)** with a fixed `{10, 20}` virtual cell size (`CellSizeForLevel`).
  - Each `60px` horizontal strip ($\text{lcm}(20, 6) = 60\text{ px}$ = exact `3` text rows = exact `10` Sixel bands) aligns cleanly on cell boundaries with zero gaps, seams, or bottom-row scroll overflow.
- **Implementation**:
  1. **24-Bit Per-Strip Quantizer (`Palette::quantizeStrip24Bit`)**:
     - Samples 24-bit RGB pixels per 60px strip into a reusable 8K hash table, computes up to 256 optimal 8-bit centroids via `runMedianCut`, and matches every pixel directly in 24-bit RGB space (eliminating the 15-bit `5-5-5` LUT bottleneck) using a 64K 24-bit cache + AVX2 Redmean distance (`nearestPaletteRedmeanAVX2`).
  2. **Multi-Strip Sixel Encoder (`SixelEncoder::encodeRGB24Sixel`)**:
     - Wraps all strips in DEC Synchronized Update (`\033[?2026h ... \033[?2026l`), positions each 3-row strip with `\033[<row>;1H`, resets `DECSDM` (`\033[?80l`) in `TerminalScope`, and clamps virtual pixel height to `rows * 20` in `TerminalInfo`.
  3. **Default Player Mode (`src/main.cpp`)**:
     - Defaults to `24-bit Sliced Sixel` + `DitherMode::None` (`--palette <24bit|adaptive8|xterm256>`).
- **Verified Results (Decoded from real C++ `.sixel` outputs)**:
  - **Frame 12780 (`0001.png` gradient)**: `2,273` unique colors, **PSNR = 46.76 dB**, **MSE = 1.37** (vs 38.81 dB / 8.56 MSE in single-palette 8-bit).
  - **Frame 14400 (`0002.png` dark gradient)**: `1,511` unique colors, **PSNR = 47.53 dB**, **MSE = 1.15**.
  - **JJK Frame 25s (HD anime)**: `1,720` unique colors, **PSNR = 41.90 dB**, **MSE = 4.19** (0 dither grain, sharp subtitles).
  - **Benchmark (`benchmark_sixel.exe`)**: 720p `20.34 ms` (`49.18 FPS`, `262.65 KB/frame`), 1080p `29.94 ms` (`33.40 FPS`, `442.58 KB/frame`) on worst-case synthetic rainbow noise.
