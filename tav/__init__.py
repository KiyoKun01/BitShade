"""TAV - Terminal Audio Video player wrapper package."""

from __future__ import annotations

import os
import subprocess
import sys
from pathlib import Path

__version__ = "2.0.0"
__all__ = ["__version__", "get_binary_path", "main"]


def get_binary_path() -> Path:
    """Return the path to the bundled TAV native executable."""
    exe_name = "tav.exe" if sys.platform == "win32" else "tav"
    bin_path = Path(__file__).resolve().parent / "_bin" / exe_name
    if bin_path.is_file():
        return bin_path
    raise FileNotFoundError(
        f"Bundled TAV binary not found at '{bin_path}'. "
        "Reinstall the 'tav' package or build with CMake."
    )


def main() -> int:
    """CLI entry point invoking the native TAV binary."""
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
