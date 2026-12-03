# Security Policy

## Supported Versions

Security fixes and patches are applied to the latest release series on `main`:

| Version | Supported |
| :--- | :--- |
| `2.1.x` | Yes |
| `< 2.1.0` | No |

---

## Reporting a Vulnerability

Please **do not** report security vulnerabilities through public GitHub issues, pull requests, or discussions.

Instead, report vulnerabilities privately via GitHub's advisory workflow:

- Open a private security report at [GitHub Security Advisories](https://github.com/KiyoKun01/BitShade/security/advisories/new).
- If private vulnerability reporting is disabled on your view, contact the maintainer (`@KiyoKun01`) privately to coordinate disclosure before posting details publicly.

When submitting a report, please include as much of the following as possible:

- Affected BitShade version / commit hash, OS, and terminal emulator
- Steps to reproduce or a minimal proof of concept (sample media input, CLI flags, or JSON IPC payload)
- Potential security impact (e.g., command injection, buffer overflow, local privilege/IPC boundary bypass, or terminal escape injection)

We aim to acknowledge reports within a few days and work with you to validate and release a fix before coordinated public disclosure.

---

## Security Considerations & Best Practices

- **JSON IPC Server (`--input-ipc-server`):** When enabled, BitShade accepts playback and seek commands over a local Windows Named Pipe (`\\.\pipe\...`) or POSIX `AF_UNIX` domain socket. On multi-user systems, place UNIX sockets inside user-owned private directories (e.g., `$XDG_RUNTIME_DIR` or a `0700` directory) rather than world-writable shared paths.
- **External Media Tools (`ffmpeg` / `ffprobe`) & Streams:** Decoding relies on your installed `ffmpeg` and `ffprobe` binaries and supports `http://`, `https://`, and `rtsp://` inputs. Keep FFmpeg updated to receive upstream codec/demuxer security patches, and avoid opening untrusted remote streams or media files from unknown sources.
- **Untrusted Terminals & Inputs:** BitShade renders frames using DEC/Sixel graphics sequences; avoid playing untrusted media streams in environments where terminal emulator Sixel/control sequence parsers are outdated or unpatched.
