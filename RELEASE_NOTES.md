# BITSHADE v2.1.1 — Terminal Video Player

**Every frame. Every shade. In your terminal.**

## What's New in v2.1.1

### One-Shot Fresh-System Installation & Auto-Dependencies
- **Windows One-Shot (`irm | iex`)**: Added [`install.ps1`](install.ps1) — automatically detects and installs missing `ffmpeg` / `ffprobe` (`winget` → `scoop` → `choco` → standalone `gyan.dev` zip fallback), downloads `bitshade.exe`, verifies `SHA256SUMS.txt` when present, and updates User `PATH`.
- **Linux One-Shot (`curl | bash`)**: Added [`install.sh`](install.sh) — automatically installs missing `ffmpeg`, `ffprobe`, `curl`, and `tar` (`apt-get`, `pacman`, `dnf`/`yum`, `zypper`, `apk`) and installs the native `.deb`, `.pkg.tar.zst`, or binary release.
- **Scoop & WinGet Support**: Added [`bucket/bitshade.json`](bucket/bitshade.json) (declaring `ffmpeg` dependency) and WinGet 1.6 portable manifests under [`packaging/winget/KiyoKun01.BitShade/`](packaging/winget/KiyoKun01.BitShade) (declaring `Gyan.FFmpeg`).
- **`pip` Dependency Auto-Bootstrap**: Updated the `bitshade` Python wrapper (`--install-deps` and first-playback check) to automatically install missing `ffmpeg` / `ffprobe` on fresh setups.
- **Zero-VCRedist Windows Binary**: Enabled MSVC static runtime linking (`/MT`) so `bitshade.exe` depends only on `KERNEL32.dll`, and added `%LOCALAPPDATA%\BitShade\bin\` and `%LOCALAPPDATA%\Microsoft\WinGet\Links\` discovery paths to `FFmpegPipeDecoder`.

### Repository & Documentation
- Renamed GitHub links and packaging metadata from `Terminal-Player` to `BitShade`.
- Added native playable GitHub demo player and top brand badges in [`README.md`](README.md), alongside [`CONTRIBUTING.md`](CONTRIBUTING.md) and [`SECURITY.md`](SECURITY.md).
- Release workflow now publishes `SHA256SUMS.txt` and automatically syncs Scoop/WinGet manifest checksums on tagged releases.

### Release Artifacts
- **Windows x64**: `bitshade-2.1.1-py3-none-win_amd64.whl`, `bitshade-2.1.1-windows-x64.zip`
- **Linux x86_64**: `bitshade-2.1.1-py3-none-linux_x86_64.whl`, `bitshade_2.1.1_amd64.deb`, `bitshade-2.1.1-linux-x86_64.tar.gz`
- **Arch Linux**: `bitshade-2.1.1-1-x86_64.pkg.tar.zst`
- **Source & Checksums**: `bitshade-2.1.1.tar.gz`, `SHA256SUMS.txt`

**Full Changelog**: https://github.com/KiyoKun01/BitShade/compare/v2.1.0...v2.1.1
