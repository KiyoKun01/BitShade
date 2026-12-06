# BITSHADE v2.1.2 — Terminal Video Player

**Every frame. Every shade. In your terminal.**

## What's New in v2.1.2

### Protocol Safety, Reliability & Terminal Compatibility
- **Loop-Safe Terminal Output (`writeStdoutAll`)**: Replaced single unchecked `write()` / `WriteFile()` calls with full-buffer retry loops handling short writes, `EINTR`, `EAGAIN`/`EWOULDBLOCK`, and clean broken-pipe shutdown so DCS (`\033P...\033\\`) and DEC Synchronized Update (`\033[?2026h` / `\033[?2026l`) frames cannot be truncated mid-stream.
- **DEC Private Color Registers & Clean Teardown**: Enabled `\033[?1070h` (private color registers per Sixel image for `xterm`/DEC compliance) and `\033[?8452h` on setup, and prefixed `TerminalScope` exit/signal cleanup with `\033\\\033[?2026l` to close any interrupted DCS/sync block before restoring the terminal.
- **POSIX Arrow Key Fix**: Disambiguated CSI/SS3 arrow sequences (`\033[A..D`, `\033OD`) from standalone `ESC` so arrow seeking works reliably on Linux without triggering quit.

### Encoder Efficiency, Telemetry & Benchmark Fixes
- **Unused Palette Pruning & Strip Temporal Cache**: Compacted unused register slots in per-strip palettes and added inter-frame strip caching in Sliced Multi-Palette Sixel (`--no-strip-cache` to disable), cutting full-frame `1080p` payloads from `~443 KB` to `~319 KB` (`~161 KB` at `50%` static strip reuse).
- **Displayed FPS & Drop Telemetry**: Tracked real rolling `displayed-fps` / `actual-fps` and `drop-frame-count` in IPC `get_property` plus `--stats` summary output, and added canonical `--palette sliced` (preserving `24bit` as an alias).
- **Fixed Encoder Benchmark & New Invariant Suite**: Eliminated identical-frame delta skipping from `benchmark_sixel`, documented CPU-buffer-only measurement scope and Sixel `0–100%` color limits accurately, and added `test_protocol_invariants` to CMake, Debian, Arch, and GitHub Actions CI.

### Release Artifacts
- **Windows x64**: `bitshade-2.1.2-py3-none-win_amd64.whl`, `bitshade-2.1.2-windows-x64.zip`
- **Linux x86_64**: `bitshade-2.1.2-py3-none-linux_x86_64.whl`, `bitshade_2.1.2_amd64.deb`, `bitshade-2.1.2-linux-x86_64.tar.gz`
- **Arch Linux**: `bitshade-2.1.2-1-x86_64.pkg.tar.zst`
- **Source & Checksums**: `bitshade-2.1.2.tar.gz`, `SHA256SUMS.txt`

**Full Changelog**: https://github.com/KiyoKun01/BitShade/compare/v2.1.1...v2.1.2
