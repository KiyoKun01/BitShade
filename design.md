# Technical & Visual Design Document
## Project Codename: SixelCinema (Terminal MPV)
### High-Performance Hardware-Accelerated Terminal Video Player

---

## 1. Deep Dive: The Sixel Protocol & Escape Sequence Grammar

### 1.1 Sixel Protocol Specification
Sixel (Six Pixels) is an ANSI/DEC raster graphics format that encodes rectangular bitmap data into printable ASCII escape sequences.

```
       DCS Header          Palette Definitions        Band Data               Terminator
+-----------------------+-----------------------+----------------------+-----------------------+
|  \033 P 0 ; 0 ; 8 q   |  #0;2;100;0;0 ...     |  #0 ~~~!120~ $       |         \033 \        |
|  (Enter Sixel Mode)   |  (Set Color Registers)|  (Band 0, Color 0)   |    (End Sixel Mode)   |
+-----------------------+-----------------------+----------------------+-----------------------+
```

- **DCS Introducer**: `\033P` (ASCII `ESC P` or hex `0x1B 0x50`).
- **Format Parameters**: `P1; P2; P3 q`
  - `P1`: Pixel aspect ratio (`0` or `7` = 1:1 square pixels, `9` = 2:1).
  - `P2`: Background color mode (`0` = Device default, `1` = Set background to color 0, `2` = Preserve background/transparent).
  - `P3`: Grid size (`8` = 8-pixel horizontal grid resolution).
- **Color Definition Grammar**: `# <id> ; 2 ; <r%> ; <g%> ; <b%>`
  - Sets palette index `id` (0..255).
  - Color values are specified as percentages from `0` to `100`.
- **Active Color Selector**: `# <id>` selects color register `id` for subsequent pixel characters.
- **Carriage Return (`$`)**: Resets horizontal cursor position to column 0 of the *current* 6-pixel band. Enables layering multiple colors within the same 6-pixel strip!
- **Newline (`-`)**: Advances vertical position down by 6 pixels and resets horizontal position to column 0.
- **Run-Length Encoding (RLE)**: `! <repeat_count> <character>`
  - Example: `!80~` outputs 80 consecutive `~` characters (all 6 bits set).
- **String Terminator (`ST`)**: `\033\` (ASCII `ESC \` or hex `0x1B 0x5C`).

---

## 2. Mathematical Pipeline of Sixel Rendering

```mermaid
flowchart LR
    YUV["YUV420p Decoded Frame"] -->|SIMD Matrix Multiply| RGB["RGB24 Frame (64-byte aligned)"]
    RGB -->|SIMD Bayer 8x8 Dither| Dithered["Dithered RGB Buffer"]
    Dithered -->|3D LUT Quantization| Indexed["8-bit Indexed Image"]
    Indexed -->|Slice into 6-row Bands| BandSlices["Band Slices (H=6, W=1920)"]
    BandSlices -->|SIMD Bitplane Pack| SixelChars["6-bit ASCII Characters (? to ~)"]
    SixelChars -->|Fast Run-Length Scan| RLEStream["RLE Escape Stream (!count char)"]
    RLEStream -->|Consolidated Write| OutputBuffer["Final Terminal Escape Buffer"]
```

### 2.1 Color Space Conversion: SIMD Fixed-Point YUV420p to RGB24
Decoded video frames arrive in planar `YUV420p` format. Standard floating-point conversion is computationally prohibitive at 60 FPS. We apply fixed-point integer arithmetic scaled by $2^{14} = 16384$:

$$\begin{aligned}
R &= \text{clamp}\left( Y + \frac{22970 \cdot (V - 128)}{16384}, 0, 255 \right) \\
G &= \text{clamp}\left( Y - \frac{5638 \cdot (U - 128) + 11700 \cdot (V - 128)}{16384}, 0, 255 \right) \\
B &= \text{clamp}\left( Y + \frac{29032 \cdot (U - 128)}{16384}, 0, 255 \right)
\end{aligned}$$

Vectorized via AVX2 using `_mm256_madd_epi16`, `_mm256_srai_epi32`, and `_mm256_packs_epi32`.

### 2.2 Palette Quantization: Fixed 6x6x6 RGB Cube + Grayscale
Per-frame dynamic palette generation (e.g. Median-Cut or k-means) takes 25–45ms per 1080p frame—completely violating the 16.6ms 60 FPS budget.

SixelCinema utilizes a **Static Pre-baked Uniform 240-Color Master Palette**:
- **216 Uniform Cube Colors**: $6 \times 6 \times 6$ levels: $R, G, B \in \{0, 51, 102, 153, 204, 255\}$.
- **24 Grayscale Levels**: Linearly spaced from 0 to 255 to eliminate banding in shadows and highlights.
- **16 Custom OSD Colors**: High-contrast UI colors (neon cyan, amber, pure red, progress green).

#### Index Mapping Algorithm:
For any input $(R, G, B)$, fast integer division maps to cube coordinates:
$$i_R = \left\lfloor \frac{R + 25}{51} \right\rfloor, \quad i_G = \left\lfloor \frac{G + 25}{51} \right\rfloor, \quad i_B = \left\lfloor \frac{B + 25}{51} \right\rfloor$$
$$\text{Index}_{cube} = 36 \cdot i_R + 6 \cdot i_G + i_B$$
This maps any 24-bit RGB pixel to an 8-bit palette index in **less than 3 CPU clock cycles** using a 32KB pre-baked 3D LUT (`uint8_t lut[32][32][32]`).

### 2.3 Bayer Ordered Dithering Formulation
Error-diffusion dithering (Floyd-Steinberg) introduces pseudo-random noise across adjacent pixels. This noise fragments contiguous runs, causing Sixel escape sequences to balloon from 250 KB to over 4 MB per frame!

SixelCinema implements **Bayer $8 \times 8$ Ordered Dithering**:
The normalized Bayer matrix $M_8$ is defined recursively:
$$M_2 = \frac{1}{4} \begin{bmatrix} 0 & 2 \\ 3 & 1 \end{bmatrix}, \quad M_{2N} = \frac{1}{4N^2} \begin{bmatrix} 4N^2 M_N & 4N^2 M_N + 2 \\ 4N^2 M_N + 3 & 4N^2 M_N + 1 \end{bmatrix}$$

For a pixel at coordinate $(x, y)$ with color channel $C \in \{R, G, B\}$:
$$C_{dithered}(x, y) = \text{clamp}\left( C(x, y) + \left( M_8(x \pmod 8, y \pmod 8) - 0.5 \right) \times \text{Spread}, 0, 255 \right)$$

Because $M_8$ is spatially periodic and deterministic:
1. Flat and gradient areas produce repeating color index patterns.
2. The subsequent RLE compressor achieves **compression ratios exceeding 82%**.
3. Terminal PTY throughput drops from 280 MB/s to a manageable **25–45 MB/s at 1080p 60 FPS**.

---

## 3. High-Speed 6-Pixel Column Packing & SIMD Vectorization

### 3.1 Sixel Character Math
A single Sixel character represents a vertical column of 6 pixels:
```
Pixel Row 0 (Top)    ---> Bit 0 (Value 1)
Pixel Row 1          ---> Bit 1 (Value 2)
Pixel Row 2          ---> Bit 2 (Value 4)
Pixel Row 3          ---> Bit 3 (Value 8)
Pixel Row 4          ---> Bit 4 (Value 16)
Pixel Row 5 (Bottom) ---> Bit 5 (Value 32)
------------------------------------------
Total 6-bit Value V  in [0 .. 63]
ASCII Character      = 63 + V   (in range '?' [0x3F] to '~' [0x7E])
```

### 3.2 Parallel Band Extraction Algorithm
For each band $B \in [0 .. (H/6 - 1)]$:
1. **Active Color Identification**: Scan the $6 \times W$ indexed pixel block. Build a 256-bit bitmask `active_colors` of indices present in this band.
2. **Per-Color Bitplane Generation**: For each set bit $C$ in `active_colors`:
   - Emit color selector: `# <C>`.
   - For column $x \in [0 .. W-1]$:
     $$\text{mask}(x) = \sum_{k=0}^5 \left( \text{Pixel}(B \cdot 6 + k, x) == C \right) \cdot 2^k$$
     $$\text{sixel\_char}(x) = 63 + \text{mask}(x)$$
   - Apply fast RLE scan:
     - If count $\ge 3$: emit `!<count><char>`
     - If count $< 3$: emit character literals
   - Emit `$`.
3. Terminate band with `-`.

### 3.3 AVX2 Vectorized Bitplane Packing
```cpp
// Pseudocode for AVX2 32-column comparison against target color C:
__m256i target = _mm256_set1_epi8(C);
__m256i row0 = _mm256_loadu_si256((__m256i*)&band_pixels[0 * width + x]);
__m256i row1 = _mm256_loadu_si256((__m256i*)&band_pixels[1 * width + x]);
...
__m256i row5 = _mm256_loadu_si256((__m256i*)&band_pixels[5 * width + x]);

// Compare equal (0xFF if equal, 0x00 otherwise)
__m256i m0 = _mm256_and_si256(_mm256_cmpeq_epi8(row0, target), _mm256_set1_epi8(1 << 0));
__m256i m1 = _mm256_and_si256(_mm256_cmpeq_epi8(row1, target), _mm256_set1_epi8(1 << 1));
__m256i m2 = _mm256_and_si256(_mm256_cmpeq_epi8(row2, target), _mm256_set1_epi8(1 << 2));
__m256i m3 = _mm256_and_si256(_mm256_cmpeq_epi8(row3, target), _mm256_set1_epi8(1 << 3));
__m256i m4 = _mm256_and_si256(_mm256_cmpeq_epi8(row4, target), _mm256_set1_epi8(1 << 4));
__m256i m5 = _mm256_and_si256(_mm256_cmpeq_epi8(row5, target), _mm256_set1_epi8(1 << 5));

// Combine bitplanes
__m256i sixel_bits = _mm256_or_si256(m0, _mm256_or_si256(m1, _mm256_or_si256(m2,
                     _mm256_or_si256(m3, _mm256_or_si256(m4, m5)))));
// Add 63 ('?') to produce valid ASCII Sixel characters
__m256i sixel_chars = _mm256_add_epi8(sixel_bits, _mm256_set1_epi8(63));
```
Processes **32 horizontal columns per iteration in ~8 CPU cycles**!

---

## 4. Temporal Delta Band Tracking (Inter-Frame Compression)

To achieve reliable 60 FPS over terminal PTYs, static or low-motion regions of consecutive frames must not be resent.

```mermaid
graph TD
    Current["Current Frame Band i"] --> HashCurr["64-bit Spatially-Sampled Hash"]
    Previous["Previous Frame Band i"] --> HashPrev["Stored 64-bit Hash"]
    HashCurr --> Comp{"Hashes Equal?"}
    HashPrev --> Comp
    Comp -- Yes --> Skip["Mark Band Clean: Skip Sixel Emission (Emit '-' leap)"]
    Comp -- No --> MSE{"Compute Pixel Delta (MSE)"}
    MSE -- Below Threshold --> Skip
    MSE -- Above Threshold --> Encode["Mark Band Dirty: Dispatch to Sixel Worker"]
```

### Delta Leaping Mechanisms:
1. **Intra-Sixel Leap**: Emitting `-` without preceding color data advances down 6 vertical pixels instantaneously with 1 byte.
2. **Multi-Band ANSI Leap**: If more than 5 consecutive bands are clean, terminate Sixel mode (`\033\`), issue ANSI Cursor Position `\033[<row>;0H`, and start a new DCS Sixel sequence `\033Pq` at the next dirty band.

---

## 5. Visual Interface & On-Screen Display (OSD) Design

### 5.1 Layout & Visual Mockup
The OSD is rendered non-intrusively at the bottom 24 pixels of the terminal or composited over the Sixel image before final encoding.

```
+-----------------------------------------------------------------------------------------+
|                                                                                         |
|                                                                                         |
|                                    [ VIDEO FRAME ]                                      |
|                                                                                         |
|                                                                                         |
|-----------------------------------------------------------------------------------------|
| [▶ PLAY] 00:23:45 / 01:48:12 ━━━━━━━━━━━━━━●━━━━━━━━━━━━━━━━━━━━━━━━━━━━ [Vol: 85%] [1.0x]|
+-----------------------------------------------------------------------------------------+
```

### 5.2 OSD Components Specification:
1. **Playback State**:
   - `[▶ PLAY]`, `[⏸ PAUSE]`, `[⏩ 2.0x]`, `[⏪ SEEK -5s]`
2. **Timecode Display**:
   - Current Position: `HH:MM:SS` (or `MM:SS`)
   - Duration: `HH:MM:SS`
   - Cache fill indicator / dropped frame counter (in debug mode `d`)
3. **Smooth Scrub / Progress Bar**:
   - High-resolution rendering using Unicode block characters:
     - Filled: `█` (U+2588)
     - Cursor: `●` (U+25CF) or `◆` (U+25C6)
     - Empty track: `━` (U+2501) or `░` (U+2591)
4. **Volume Indicator**:
   - Dynamic icon: `[🔈 20%]`, `[🔉 60%]`, `[🔊 100%]`, `[🔇 MUTE]`
5. **Transient OSD Popup**:
   - Fades out 1.5 seconds after the last user keystroke to preserve unobstructed full-screen viewing.
