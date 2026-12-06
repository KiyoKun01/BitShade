#!/usr/bin/env bash
set -euo pipefail

# BITSHADE one-shot installer for Linux (x86_64)
# Usage:
#   curl -fsSL https://raw.githubusercontent.com/KiyoKun01/BitShade/main/install.sh | bash

REPO="KiyoKun01/BitShade"
FALLBACK_VERSION="2.1.2"
VERSION="${BITSHADE_VERSION:-}"
INSTALL_DIR="${BITSHADE_INSTALL_DIR:-}"
LOCAL_ARCHIVE="${BITSHADE_LOCAL_ARCHIVE:-}"
SKIP_DEPS="${BITSHADE_SKIP_DEPS:-0}"

OS="$(uname -s)"
ARCH="$(uname -m)"

if [[ "$OS" != "Linux" ]]; then
    echo "[!] install.sh is intended for Linux. On Windows, run:" >&2
    echo "    irm https://raw.githubusercontent.com/$REPO/main/install.ps1 | iex" >&2
    exit 1
fi

if [[ "$ARCH" != "x86_64" && "$ARCH" != "amd64" ]]; then
    echo "[!] Prebuilt Linux binaries target x86_64 (found $ARCH). Please build from source with CMake." >&2
    exit 1
fi

SUDO=""
if [[ "$(id -u)" -ne 0 ]] && command -v sudo >/dev/null 2>&1; then
    SUDO="sudo"
fi

detect_pkg_mgr() {
    for pm in apt-get pacman dnf yum zypper apk; do
        if command -v "$pm" >/dev/null 2>&1; then
            echo "$pm"
            return 0
        fi
    done
    echo ""
}

PKG_MGR="$(detect_pkg_mgr)"

fetch_file() {
    local url="$1"
    local out="$2"
    if command -v curl >/dev/null 2>&1; then
        curl -fsSL -H "User-Agent: BitShade-Installer" "$url" -o "$out"
    elif command -v wget >/dev/null 2>&1; then
        wget -qO "$out" "$url"
    else
        echo "[!] Neither curl nor wget is available." >&2
        return 1
    fi
}

fetch_text() {
    local url="$1"
    if command -v curl >/dev/null 2>&1; then
        curl -fsSL -H "User-Agent: BitShade-Installer" "$url"
    elif command -v wget >/dev/null 2>&1; then
        wget -qO- "$url"
    else
        return 1
    fi
}

install_system_packages() {
    local need_curl=0
    local need_ffmpeg=0
    local need_tar=0

    command -v curl >/dev/null 2>&1 || command -v wget >/dev/null 2>&1 || need_curl=1
    command -v tar >/dev/null 2>&1 || need_tar=1
    if [[ "$SKIP_DEPS" != "1" ]]; then
        if ! command -v ffmpeg >/dev/null 2>&1 || ! command -v ffprobe >/dev/null 2>&1; then
            need_ffmpeg=1
        fi
    fi

    if [[ "$need_curl" -eq 0 && "$need_tar" -eq 0 && "$need_ffmpeg" -eq 0 ]]; then
        return 0
    fi

    if [[ -z "$PKG_MGR" ]]; then
        if [[ "$need_ffmpeg" -eq 1 ]]; then
            echo "[!] Could not find a supported package manager to install ffmpeg automatically." >&2
        fi
        return 0
    fi

    if [[ "$(id -u)" -ne 0 && -z "$SUDO" ]]; then
        echo "[!] Missing dependencies (ffmpeg/curl/tar) and sudo is unavailable; please install them as root." >&2
        return 1
    fi

    echo "[*] Installing missing dependencies via $PKG_MGR..."
    case "$PKG_MGR" in
        apt-get)
            $SUDO apt-get update -qq
            $SUDO apt-get install -y ca-certificates curl tar ffmpeg
            ;;
        pacman)
            $SUDO pacman -Sy --needed --noconfirm ca-certificates curl tar ffmpeg
            ;;
        dnf|yum)
            $SUDO "$PKG_MGR" install -y curl tar
            if [[ "$need_ffmpeg" -eq 1 ]]; then
                $SUDO "$PKG_MGR" install -y ffmpeg || {
                    echo "[!] 'ffmpeg' may require enabling RPM Fusion on $PKG_MGR." >&2
                }
            fi
            ;;
        zypper)
            $SUDO zypper --non-interactive install curl tar ffmpeg
            ;;
        apk)
            $SUDO apk add --no-cache ca-certificates curl tar ffmpeg
            ;;
    esac
}

echo "========================================================="
echo " BITSHADE - One-Shot Linux Installer"
echo "========================================================="

install_system_packages

TMP_DIR="$(mktemp -d)"
trap 'rm -rf "$TMP_DIR"' EXIT

TAR_URL=""
DEB_URL=""
ARCH_URL=""
SUMS_URL=""

if [[ -n "$LOCAL_ARCHIVE" ]]; then
    if [[ ! -f "$LOCAL_ARCHIVE" ]]; then
        echo "[!] BITSHADE_LOCAL_ARCHIVE not found: $LOCAL_ARCHIVE" >&2
        exit 1
    fi
else
    RELEASE_JSON=""
    if [[ -z "$VERSION" ]]; then
        RELEASE_JSON="$(fetch_text "https://api.github.com/repos/$REPO/releases/latest" || true)"
    fi

    if [[ -n "$RELEASE_JSON" ]]; then
        TAR_URL="$(printf '%s\n' "$RELEASE_JSON" | grep -oE 'https://[^"]+linux-x86_64\.tar\.gz' | head -n1 || true)"
        DEB_URL="$(printf '%s\n' "$RELEASE_JSON" | grep -oE 'https://[^"]+\.deb' | head -n1 || true)"
        ARCH_URL="$(printf '%s\n' "$RELEASE_JSON" | grep -oE 'https://[^"]+\.pkg\.tar\.zst' | head -n1 || true)"
        SUMS_URL="$(printf '%s\n' "$RELEASE_JSON" | grep -oE 'https://[^"]+SHA256SUMS\.txt' | head -n1 || true)"
        TAG="$(printf '%s\n' "$RELEASE_JSON" | sed -n 's/.*"tag_name"[[:space:]]*:[[:space:]]*"\([^"]*\)".*/\1/p' | head -n1 || true)"
        VER="${TAG#v}"
    else
        VER="${VERSION#v}"
        if [[ -z "$VER" ]]; then
            VER="$FALLBACK_VERSION"
        fi
    fi

    VER="${VER:-$FALLBACK_VERSION}"
    TAR_URL="${TAR_URL:-https://github.com/$REPO/releases/download/v${VER}/bitshade-${VER}-linux-x86_64.tar.gz}"
fi

verify_sha256_if_available() {
    local file_path="$1"
    local asset_name="$2"
    if [[ -z "$SUMS_URL" ]]; then
        return 0
    fi
    local sums_file="$TMP_DIR/SHA256SUMS.txt"
    if fetch_file "$SUMS_URL" "$sums_file" 2>/dev/null; then
        local expected
        expected="$(grep -F " $asset_name" "$sums_file" | awk '{print $1}' | head -n1 || true)"
        if [[ -n "$expected" ]]; then
            local actual
            actual="$(sha256sum "$file_path" | awk '{print $1}')"
            if [[ "$expected" != "$actual" ]]; then
                echo "[!] SHA256 mismatch for $asset_name (expected $expected, got $actual)" >&2
                exit 1
            fi
            echo "[+] SHA256 checksum verified for $asset_name."
        fi
    fi
}

INSTALLED=0

if [[ -z "$LOCAL_ARCHIVE" && -z "$INSTALL_DIR" ]]; then
    if [[ "$PKG_MGR" == "apt-get" && -n "$DEB_URL" ]] && { [[ "$(id -u)" -eq 0 ]] || [[ -n "$SUDO" ]]; }; then
        DEB_NAME="$(basename "${DEB_URL%%\?*}")"
        echo "[*] Downloading Debian package $DEB_NAME..."
        if fetch_file "$DEB_URL" "$TMP_DIR/$DEB_NAME"; then
            verify_sha256_if_available "$TMP_DIR/$DEB_NAME" "$DEB_NAME"
            $SUDO apt-get install -y "$TMP_DIR/$DEB_NAME"
            INSTALLED=1
        fi
    elif [[ "$PKG_MGR" == "pacman" && -n "$ARCH_URL" ]] && { [[ "$(id -u)" -eq 0 ]] || [[ -n "$SUDO" ]]; }; then
        PKG_NAME="$(basename "${ARCH_URL%%\?*}")"
        echo "[*] Downloading Arch package $PKG_NAME..."
        if fetch_file "$ARCH_URL" "$TMP_DIR/$PKG_NAME"; then
            verify_sha256_if_available "$TMP_DIR/$PKG_NAME" "$PKG_NAME"
            $SUDO pacman -U --noconfirm "$TMP_DIR/$PKG_NAME"
            INSTALLED=1
        fi
    fi
fi

if [[ "$INSTALLED" -eq 0 ]]; then
    ARCHIVE_PATH="$TMP_DIR/bitshade-linux-x86_64.tar.gz"
    if [[ -n "$LOCAL_ARCHIVE" ]]; then
        cp "$LOCAL_ARCHIVE" "$ARCHIVE_PATH"
    else
        echo "[*] Downloading $TAR_URL..."
        fetch_file "$TAR_URL" "$ARCHIVE_PATH"
        verify_sha256_if_available "$ARCHIVE_PATH" "$(basename "${TAR_URL%%\?*}")"
    fi

    mkdir -p "$TMP_DIR/extract"
    tar -xzf "$ARCHIVE_PATH" -C "$TMP_DIR/extract"
    BIN_SRC="$(find "$TMP_DIR/extract" -type f -name bitshade | head -n1 || true)"
    if [[ -z "$BIN_SRC" ]]; then
        echo "[!] Archive did not contain bitshade binary." >&2
        exit 1
    fi

    if [[ -z "$INSTALL_DIR" ]]; then
        if [[ "$(id -u)" -eq 0 || -w "/usr/local/bin" || -n "$SUDO" ]]; then
            INSTALL_DIR="/usr/local/bin"
        else
            INSTALL_DIR="$HOME/.local/bin"
        fi
    fi

    if [[ -w "$INSTALL_DIR" || ( ! -e "$INSTALL_DIR" && -w "$(dirname "$INSTALL_DIR")" ) ]]; then
        mkdir -p "$INSTALL_DIR"
        install -m 0755 "$BIN_SRC" "$INSTALL_DIR/bitshade"
    else
        $SUDO mkdir -p "$INSTALL_DIR"
        $SUDO install -m 0755 "$BIN_SRC" "$INSTALL_DIR/bitshade"
    fi
    echo "[+] Installed binary to $INSTALL_DIR/bitshade"
fi

if command -v bitshade >/dev/null 2>&1; then
    echo ""
    bitshade --version
    echo ""
    echo "Run: bitshade <video_file_or_url>"
elif [[ -n "$INSTALL_DIR" && -x "$INSTALL_DIR/bitshade" ]]; then
    echo ""
    "$INSTALL_DIR/bitshade" --version
    echo ""
    echo "[!] Add $INSTALL_DIR to your PATH:"
    echo "    export PATH=\"$INSTALL_DIR:\$PATH\""
fi
