#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="${ROOT_DIR}/build-deb"
OUT_DIR="${ROOT_DIR}/dist"

mkdir -p "${OUT_DIR}"

cmake -S "${ROOT_DIR}" -B "${BUILD_DIR}" -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build "${BUILD_DIR}" --parallel
"${BUILD_DIR}/test_render_frame"
"${BUILD_DIR}/test_play_sequence"
"${BUILD_DIR}/test_ipc"
"${BUILD_DIR}/test_protocol_invariants"

(
    cd "${BUILD_DIR}"
    cpack -G DEB
)

cp -v "${BUILD_DIR}"/*.deb "${OUT_DIR}/"
echo "[+] Built .deb package(s) in ${OUT_DIR}:"
ls -lh "${OUT_DIR}"/*.deb
