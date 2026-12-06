# Contributing to BITSHADE

Thank you for your interest in contributing to **BITSHADE**! Every bug report, performance improvement, terminal compatibility fix, and documentation update helps make terminal video playback faster and cleaner.

---

## Development Setup

### Prerequisites

- **C++20 compiler** with **AVX2** support (MSVC 2022+, GCC 10+, or Clang)
- **CMake 3.20+** (Ninja recommended)
- **FFmpeg & FFprobe** available on `PATH` (or via `FFMPEG_PATH` / `FFPROBE_PATH`)
- **Python 3.8+** (optional, for building the `bitshade` pip wrapper or running `tests/decode_sixel.py`)

### Clone & Build

```bash
git clone https://github.com/KiyoKun01/BitShade.git
cd BitShade
```

**Windows (x64 Native Tools Command Prompt / `vcvars64.bat`):**

```powershell
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
ninja -C build
```

**Linux:**

```bash
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
```

---

## Running Tests & Benchmarks

Run all built-in tests and benchmarks after every change before opening a pull request:

```bash
./build/test_render_frame
./build/test_play_sequence
./build/test_ipc
./build/test_protocol_invariants
./build/benchmark_sixel
```

*(On Windows, run `.\build\test_render_frame.exe`, `.\build\test_play_sequence.exe`, `.\build\test_ipc.exe`, `.\build\test_protocol_invariants.exe`, and `.\build\benchmark_sixel.exe`.)*

If you modify packaging metadata or the Python CLI wrapper, also verify the wheel build cleanly:

```bash
python -m pip wheel --no-build-isolation --no-deps -w dist .
```

---

## Code Guidelines

- **Keep dependencies minimal:** Core video/audio decoding uses `ffmpeg`/`ffprobe` pipes, audio playback uses embedded `include/audio/miniaudio.h`, and the JSON IPC server (`include/ipc/`, `src/ipc/`) has zero external JSON dependencies. Please discuss before introducing new third-party dependencies.
- **Compiler cleanliness:** Keep code C++20 compliant (`bitshade::` namespaces) with zero new warnings under GCC/Clang (`-Wall -Wextra`) and MSVC (`/W4`).
- **SIMD & Scalar parity:** Changes to Sixel quantization or bit-packing (`src/sixel/bitpacker_avx2.cpp`) must keep identical behavior with the scalar path (`src/sixel/bitpacker_scalar.cpp`).
- **Terminal state & I/O safety:** Always write frame buffers using `terminal::writeStdoutAll` (never ignore `write()` / `WriteFile()` short writes), preserve RAII cleanup in `terminal::TerminalScope` (`\033\\\033[?2026l`, `?1070h`/`?8452h`), and handle POSIX CSI arrow sequences safely without misreading them as standalone `ESC` quit.
- **Honest benchmarks & protocol invariants:** Never benchmark identical static frames with temporal caching enabled, state clearly whether numbers reflect CPU encoding vs terminal rendering, keep docs accurate about protocol limits (Sixel `0–100%` integer RGB registers, `<= 256` colors per slice), and keep `test_protocol_invariants` passing on every change.
- **Documentation & tests:** Update `README.md` or add regression coverage in `tests/` when changing CLI flags, IPC commands/properties, or rendering behavior.

---

## Submitting Changes

1. Fork the repository and create a topic branch from `main`.
2. Make focused, self-contained changes and verify all test targets pass.
3. Use clear commit messages (e.g., `feat: ...`, `fix: ...`, `docs: ...`, `perf: ...`).
4. Open a pull request against `main` describing what changed, why, and which tests/terminals you verified it on (Windows Terminal, WezTerm, Foot, iTerm2, XTerm, etc.).

## License

By contributing to BITSHADE, you agree that your contributions will be licensed under the **GNU General Public License v3.0** (see [LICENSE](LICENSE)).
