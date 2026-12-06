"""BITSHADE - Terminal Video Player wrapper package."""

from __future__ import annotations

import os
import shutil
import subprocess
import sys
import tempfile
import urllib.request
import zipfile
from pathlib import Path

__version__ = "2.1.2"
__all__ = ["__version__", "ensure_dependencies", "get_binary_path", "main"]

_FFMPEG_WINDOWS_URL = "https://www.gyan.dev/ffmpeg/builds/ffmpeg-release-essentials.zip"


def get_binary_path() -> Path:
    """Return the path to the bundled BitShade native executable."""
    exe_name = "bitshade.exe" if sys.platform == "win32" else "bitshade"
    bin_path = Path(__file__).resolve().parent / "_bin" / exe_name
    if bin_path.is_file():
        return bin_path
    raise FileNotFoundError(
        f"Bundled BitShade binary not found at '{bin_path}'. "
        "Reinstall the 'bitshade' package or build with CMake."
    )


def _find_tool(name: str, env_var: str) -> Path | None:
    env_val = os.environ.get(env_var)
    if env_val:
        p = Path(env_val)
        if p.is_file():
            return p

    found = shutil.which(name)
    if found:
        return Path(found)

    if sys.platform == "win32":
        exe = f"{name}.exe"
        candidates: list[Path] = []
        local_app = os.environ.get("LOCALAPPDATA")
        if local_app:
            candidates.append(Path(local_app) / "BitShade" / "bin" / exe)
            candidates.append(Path(local_app) / "Microsoft" / "WinGet" / "Links" / exe)
        user_profile = os.environ.get("USERPROFILE")
        if user_profile:
            candidates.append(Path(user_profile) / "scoop" / "apps" / "ffmpeg" / "current" / "bin" / exe)
            candidates.append(Path(user_profile) / "scoop" / "shims" / exe)
        program_data = os.environ.get("ProgramData")
        if program_data:
            candidates.append(Path(program_data) / "chocolatey" / "bin" / exe)
        candidates.extend([
            Path(r"C:\ffmpeg\bin") / exe,
            Path(r"C:\Program Files\ffmpeg\bin") / exe,
        ])
    else:
        candidates = [
            Path("/usr/bin") / name,
            Path("/usr/local/bin") / name,
            Path("/opt/homebrew/bin") / name,
        ]

    return next((c for c in candidates if c.is_file()), None)


def _install_ffmpeg_windows(dest_dir: Path) -> bool:
    for mgr, cmd in (
        ("winget", ["winget", "install", "--id", "Gyan.FFmpeg", "-e", "--accept-package-agreements", "--accept-source-agreements", "--silent"]),
        ("scoop", ["scoop", "install", "ffmpeg"]),
        ("choco", ["choco", "install", "ffmpeg", "-y"]),
    ):
        exe = shutil.which(mgr)
        if not exe:
            continue
        print(f"[*] Installing missing FFmpeg dependency via {mgr}...", file=sys.stderr)
        res = subprocess.run([exe, *cmd[1:]], check=False)
        if res.returncode == 0 and _find_tool("ffmpeg", "FFMPEG_PATH") and _find_tool("ffprobe", "FFPROBE_PATH"):
            return True

    print(f"[*] Downloading standalone FFmpeg essentials to {dest_dir}...", file=sys.stderr)
    dest_dir.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory() as tmp_dir:
        archive = Path(tmp_dir) / "ffmpeg.zip"
        req = urllib.request.Request(_FFMPEG_WINDOWS_URL, headers={"User-Agent": "bitshade-installer"})
        with urllib.request.urlopen(req, timeout=120) as resp, archive.open("wb") as out:
            shutil.copyfileobj(resp, out)
        with zipfile.ZipFile(archive, "r") as zf:
            for member in zf.infolist():
                base = Path(member.filename).name.lower()
                if base in ("ffmpeg.exe", "ffprobe.exe"):
                    with zf.open(member, "r") as src, (dest_dir / base).open("wb") as dst:
                        shutil.copyfileobj(src, dst)

    return (_find_tool("ffmpeg", "FFMPEG_PATH") is not None) and (_find_tool("ffprobe", "FFPROBE_PATH") is not None)


def _install_ffmpeg_posix() -> bool:
    if sys.platform == "darwin" and shutil.which("brew"):
        print("[*] Installing missing FFmpeg dependency via Homebrew...", file=sys.stderr)
        return subprocess.run(["brew", "install", "ffmpeg"], check=False).returncode == 0

    sudo = ["sudo"] if (hasattr(os, "geteuid") and os.geteuid() != 0 and shutil.which("sudo")) else []
    commands: list[tuple[str, list[str]]] = [
        ("apt-get", [*sudo, "apt-get", "update"]),
        ("pacman", [*sudo, "pacman", "-Sy", "--needed", "--noconfirm", "ffmpeg"]),
        ("dnf", [*sudo, "dnf", "install", "-y", "ffmpeg"]),
        ("zypper", [*sudo, "zypper", "install", "-y", "ffmpeg"]),
        ("apk", [*sudo, "apk", "add", "--no-cache", "ffmpeg"]),
    ]
    for mgr, cmd in commands:
        if not shutil.which(mgr):
            continue
        print(f"[*] Installing missing FFmpeg dependency via {mgr}...", file=sys.stderr)
        if mgr == "apt-get":
            if subprocess.run(cmd, check=False).returncode != 0:
                continue
            rc = subprocess.run([*sudo, "apt-get", "install", "-y", "ffmpeg"], check=False).returncode
        else:
            rc = subprocess.run(cmd, check=False).returncode
        if rc == 0 and _find_tool("ffmpeg", "FFMPEG_PATH") and _find_tool("ffprobe", "FFPROBE_PATH"):
            return True
    return False


def ensure_dependencies(force: bool = False) -> bool:
    """Ensure ffmpeg and ffprobe are installed, installing them automatically if missing."""
    ffmpeg_bin = _find_tool("ffmpeg", "FFMPEG_PATH")
    ffprobe_bin = _find_tool("ffprobe", "FFPROBE_PATH")

    if not force and ffmpeg_bin and ffprobe_bin:
        os.environ.setdefault("FFMPEG_PATH", str(ffmpeg_bin))
        os.environ.setdefault("FFPROBE_PATH", str(ffprobe_bin))
        return True

    ok = False
    if sys.platform == "win32":
        dest = Path(os.environ.get("LOCALAPPDATA", Path.home() / "AppData" / "Local")) / "BitShade" / "bin"
        ok = _install_ffmpeg_windows(dest)
    else:
        ok = _install_ffmpeg_posix()

    ffmpeg_bin = _find_tool("ffmpeg", "FFMPEG_PATH")
    ffprobe_bin = _find_tool("ffprobe", "FFPROBE_PATH")
    if ffmpeg_bin:
        os.environ["FFMPEG_PATH"] = str(ffmpeg_bin)
    if ffprobe_bin:
        os.environ["FFPROBE_PATH"] = str(ffprobe_bin)
    return ok and (ffmpeg_bin is not None) and (ffprobe_bin is not None)


def main() -> int:
    """CLI entry point invoking the native BitShade binary."""
    raw_args = sys.argv[1:]
    if "--install-deps" in raw_args:
        ok = ensure_dependencies(force=False)
        if ok:
            print(f"[+] Dependencies ready: FFMPEG_PATH={os.environ.get('FFMPEG_PATH')}, FFPROBE_PATH={os.environ.get('FFPROBE_PATH')}")
            return 0
        print("[!] Failed to automatically install FFmpeg/FFprobe.", file=sys.stderr)
        return 1

    skip_dep_check = (
        not raw_args
        or any(a in ("--version", "-v", "--help", "-h") for a in raw_args)
        or os.environ.get("BITSHADE_NO_AUTO_DEPS") == "1"
    )
    if not skip_dep_check:
        try:
            ensure_dependencies(force=False)
        except Exception as exc:
            print(f"[!] Warning: dependency bootstrap failed ({exc})", file=sys.stderr)

    binary = str(get_binary_path())
    args = [binary, *raw_args]

    if sys.platform != "win32":
        os.execve(binary, args, os.environ)

    try:
        completed = subprocess.run(args, check=False, env=os.environ)
        return completed.returncode
    except KeyboardInterrupt:
        return 130


if __name__ == "__main__":
    sys.exit(main())
