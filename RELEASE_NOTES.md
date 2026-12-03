# BITSHADE v2.1.0 — Terminal Video Player

**Every frame. Every shade. In your terminal.**

## What's New in v2.1.0

### Brand & Visual Identity
- **Rebranded to BITSHADE**: Updated CLI binary (`bitshade`), C++20 `bitshade::` namespaces, CMake targets (`bitshade_core`, `bitshade`), Python wrapper package (`bitshade`), Debian/Ubuntu (`apt`), and Arch Linux (`pacman`) packages.
- **Monochrome Vector Identity**: Added transparent monochrome vector logo, horizontal wordmark, and showcase banner under `assets/` (`#446d92` dual-triangle prism + `#24496b` terminal prompt bar and typography).

### Backend JSON IPC Server (`--input-ipc-server`)
- **Cross-Platform IPC Transport**: Control live BitShade playback from external scripts, frontends, or status bars over Windows Named Pipes (`--input-ipc-server=\\.\pipe\bitshade`) or POSIX `AF_UNIX` stream sockets (`--input-ipc-server=/tmp/bitshade.sock`), with zero external dependencies.
- **JSON & Plain-Text Command Protocol**: Supports newline-delimited JSON requests (`{"command": [...], "request_id": ...}`) as well as space-separated text commands.
- **Supported Commands**: `quit`, `stop`, `cycle`, `get_property`, `set_property`, `add`, `seek`, `observe_property`, `unobserve_property`, `show_text`, `get_version`, `client_name`.
- **Supported Properties**: `pause`, `mute`, `volume`, `time-pos`, `playback-time`, `duration`, `percent-pos`, `eof-reached`, `path`, `filename`, `media-title`, `width`, `height`, `osd-width`, `osd-height`, `fps`, `estimated-vf-fps`, `osd`, `dither`, `palette`, `audio`, `has-audio`.
- **Asynchronous Events**: Emits `file-loaded`, `seek`, `pause`, `unpause`, `end-file`, and `property-change`.
- **Paused Redraw & Seek-While-Paused**: Clean cached RGB frame redraw allows live volume, OSD, palette, dither, and seek updates to render immediately while paused.

### Rendering, Terminal Sizing & Layout
- **24-Bit Sliced Sixel Default**: Clean zero-noise 60px strip palette mode preserves sharp edges and crisp subtitles without dither grain, alongside optional `adaptive8` (Oklab LUT + Blue Noise / Bayer 8x8) and `xterm256` modes.
- **Full-Grid Terminal Sizing**: Queries `XTWINOPS` pixel geometry (`CSI 14t` / `CSI 16t`, up to `3840x2160`) and ignores ConPTY fallback 16px metrics when actual grid geometry is available.
- **Dedicated Bottom OSD Dock**: Renders playback status, scrub bar, audio level, and notifications in a dedicated `30px` dock below the video frame instead of overlapping the video.

### Testing & Packaging
- Added `test_ipc` unit & local socket/named-pipe round-trip test binary and integrated it into GitHub Actions (Linux, Arch, Windows) and Arch `PKGBUILD` `check()`.
- Prebuilt packages attached to this release:
  - **Windows x64**: `bitshade-2.1.0-py3-none-win_amd64.whl`, `bitshade-2.1.0-windows-x64.zip`
  - **Linux x86_64**: `bitshade-2.1.0-py3-none-linux_x86_64.whl`, `bitshade_2.1.0_amd64.deb`, `bitshade-2.1.0-linux-x86_64.tar.gz`
  - **Arch Linux**: `bitshade-2.1.0-1-x86_64.pkg.tar.zst`
  - **Source**: `bitshade-2.1.0.tar.gz`

**Full Changelog**: https://github.com/KiyoKun01/Terminal-Player/compare/v2.0.0...v2.1.0
