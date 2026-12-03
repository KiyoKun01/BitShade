"""BITSHADE - Terminal Video Player wrapper package."""

from __future__ import annotations

import os
import subprocess
import sys
from pathlib import Path

__version__ = "2.1.0"
__all__ = ["__version__", "get_binary_path", "main"]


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


def main() -> int:
    """CLI entry point invoking the native BitShade binary."""
    binary = str(get_binary_path())
    args = [binary, *sys.argv[1:]]

    if sys.platform != "win32":
        os.execv(binary, args)

    try:
        completed = subprocess.run(args, check=False)
        return completed.returncode
    except KeyboardInterrupt:
        return 130


if __name__ == "__main__":
    sys.exit(main())
