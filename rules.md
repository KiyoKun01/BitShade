# Engineering Rules & Guidelines
## Project Codename: SixelCinema (Terminal MPV)
### High-Performance Hardware-Accelerated Terminal Video Player

---

## 1. Core Engineering Principles

1. **Performance is a First-Class Requirement**: Every microsecond in the rendering loop counts. A 60 FPS target provides a rigid **16.66 millisecond budget** per frame. Audio, video decode, dithering, Sixel encoding, and I/O writes must collectively complete well within this window.
2. **Deterministic Memory Footprint**: No memory allocations (`malloc`, `free`, `new`, `delete`, `std::vector::resize`, `std::string` reallocations) may occur within the playback hot path.
3. **Terminal State Invariant**: The user's terminal environment is sacred. Under zero circumstances may the application leave the terminal in a broken state (raw mode stuck, cursor hidden, or alternate screen unreleased) upon termination or crash.
4. **Data-Oriented Design (DOD)**: Structure data for sequential cache access and SIMD vectorization. Avoid deep object-oriented inheritance trees and pointer chasing.

---

## 2. C++ Language & Modern Standards

- **Standard**: Strictly **C++20** (`-std=c++20` or `/std:c++20`).
- **Standard Library Features**: Utilize `std::span`, `std::string_view`, `std::atomic`, `std::jthread`, `std::stop_token`, and `<chrono>`.
- **Compiler Support**: Clang 15+, GCC 12+, MSVC 2022 (v143+).
- **Prohibited C++ Constructs**:
  - `dynamic_cast` and RTTI in hot paths.
  - C++ exceptions (`throw`/`catch`) inside real-time rendering and audio loops (use `std::expected` or error code enums).
  - Heavy templates that induce code bloat without measurable inlining benefits.

---

## 3. Concurrency & Synchronization Rules

### 3.1 Lock-Free Real-Time Paths
- The **Audio Callback** and **Video Rendering / Presentation Loop** must be completely lock-free.
- **Rule CR-01**: Never call `std::mutex::lock()`, `std::condition_variable::wait()`, or any OS blocking primitive inside the audio callback or frame presentation loop.
- **Rule CR-02**: Inter-thread communication between Demuxer -> Decoder -> Encoder -> Presentation must use bounded, lock-free **Single-Producer Single-Consumer (SPSC)** ring buffers.
- **Rule CR-03**: Atomic operations must use explicit memory orderings (`std::memory_order_relaxed`, `std::memory_order_acquire`, `std::memory_order_release`). Avoid blanket `std::memory_order_seq_cst` where acquire-release semantics suffice.

### 3.2 Thread Lifetime Management
- Use `std::jthread` to ensure cooperative cancellation via `std::stop_token` and deterministic thread joining on shutdown.
- Threads must be named for debugging (e.g., via `pthread_setname_np` on Linux/macOS or `SetThreadDescription` on Windows).

---

## 4. Memory Management & Alignment Rules

### 4.1 Zero-Allocation Hot Path
- **Rule MR-01**: All frame buffers, packet buffers, intermediate RGB grids, and Sixel character buffers must be allocated during pipeline initialization (or dynamically resized only upon terminal resize events).
- **Rule MR-02**: Strings and escape sequences must be constructed using pre-allocated memory buffers (`std::span<char>` or custom fixed-capacity scratch arenas) rather than `std::stringstream` or standard dynamic string concatenation (`+`).

### 4.2 Cache Alignment & SIMD Boundaries
- **Rule MR-03**: All image and pixel buffers must be aligned to **64-byte boundaries** (`alignas(64)`) to enable unaligned-penalty-free AVX2 and AVX-512 vector load/store instructions (`_mm256_load_si256` / `_mm256_store_si256`).
- **Rule MR-04**: Pixel stride (pitch) must be rounded up to multiples of 32 or 64 bytes to eliminate edge masking branches in SIMD inner loops.

---

## 5. SIMD & Vectorization Rules

- **Rule SR-01**: Every SIMD-accelerated routine (color space conversion, Bayer dithering, Sixel bit packing) must provide two implementations:
  1. High-performance vectorized path (AVX2 / SSE4.1 / ARM NEON)
  2. Standard portable scalar fallback (C++20 loop)
- **Rule SR-02**: Dynamic CPU feature detection must be performed at application startup. Function pointers or strategy dispatchers must be resolved once during startup, never checked conditionally inside per-frame loops.
- **Rule SR-03**: Vectorized functions must be isolated in dedicated translation units or namespaces (`simd::avx2`, `simd::scalar`) to prevent compiler flag pollution across the codebase.

---

## 6. Terminal Safety & Hygiene Rules

```mermaid
stateDiagram-v2
    [*] --> ShellState : Standard Shell
    ShellState --> Initializing : Launch Player
    Initializing --> RawAlternate : Save attributes, Enable Alternate Screen, Hide Cursor, Set Raw Mode
    RawAlternate --> PlaybackLoop : Render Sixel Frames & Process Keys
    PlaybackLoop --> SafeRestoration : User exits ('q', ESC, EOF) or Error
    PlaybackLoop --> SignalTrap : SIGINT (Ctrl+C), SIGTERM, SIGWINCH
    SignalTrap --> SafeRestoration : Restore Terminal Attributes
    SafeRestoration --> ShellState : Show Cursor, Leave Alternate Screen, Restore Canonical Mode
```

### 6.1 RAII Terminal Scope Guard
- **Rule TR-01**: Terminal state management must be enclosed in an RAII class [`TerminalScope`](file:///s:/Testing%20Projects/terminal%20player/architecture.md).
- **Rule TR-02**: The destructor of [`TerminalScope`](file:///s:/Testing%20Projects/terminal%20player/architecture.md) must unconditionally execute the terminal reset sequence:
  ```cpp
  // Exit alternate screen, reset text attributes, show cursor
  const char* reset_seq = "\033[?1049l\033[0m\033[?25h";
  write(STDOUT_FILENO, reset_seq, strlen(reset_seq));
  tcsetattr(STDIN_FILENO, TCSANOW, &orig_termios);
  ```
- **Rule TR-03**: Global signal handlers (`SIGINT`, `SIGTERM`, `SIGQUIT`, `SIGABRT`) must write to a signal-safe atomic stop token or directly trigger the terminal restoration cleanup before terminating the process.

### 6.2 Synchronized Updates
- **Rule TR-04**: All frame rendering must be wrapped in DEC Mode 2026 sequences (`\033[?2026h` before frame emission, `\033[?2026l` immediately after frame emission) to prevent terminal emulator tearing and partial render artifacts.

---

## 7. Code Formatting & Repository Standards

- **Formatting**: Adhere to `clang-format` based on modern Google/LLVM style with 4-space indentation and 100-column line limit.
- **Naming Conventions**:
  - Types / Classes / Structs: `PascalCase` (e.g., `SixelEncoder`, `FrameScheduler`)
  - Functions / Methods: `camelCase` (e.g., `encodeBand`, `submitFrame`)
  - Variables / Parameters: `snake_case` (e.g., `frame_pts`, `pixel_buffer`)
  - Member Variables: `m_` prefix or trailing underscore (e.g., `m_sample_rate` or `sample_rate_`)
  - Constants & Enums: `kPascalCase` or `ALL_CAPS` (e.g., `kMaxColorIndices`)
- **Documentation**: All public class APIs and mathematical algorithms must be documented with concise Doxygen-style docstrings explaining invariants, thread safety, and computational complexity.
