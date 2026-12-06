#!/usr/bin/env bash
set -euo pipefail

SRC_FILE="${1:-fabric_render.c}"
MP4_OUT="${2:-$PWD/turntable_fabric.mp4}"
FRAMES="${3:-24}"
FPS="${4:-12}"
TMP_ROOT="${TMPDIR:-/tmp}"
mkdir -p "$TMP_ROOT"
WORK_DIR="$(mktemp -d "$TMP_ROOT/mp4_encode.XXXXXX")"
trap 'rm -rf "$WORK_DIR"' EXIT

BIN_FAST="$WORK_DIR/turntable_fast"
BIN_SAN="$WORK_DIR/turntable_san"
PREFIX_OUT="$WORK_DIR/frame"

echo "=== [1/4] Strict C11 compile + ASan/UBSan ==="
gcc -std=c11 -O3 -Wall -Wextra -Werror -pedantic "$SRC_FILE" -lm -o "$BIN_FAST"
gcc -std=c11 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined "$SRC_FILE" -lm -o "$BIN_SAN"

echo "=== [2/4] Sanitizer & PPM sequence check ==="
"$BIN_SAN" --steps 128 --segments 128 --width 640 --height 640 --frames "$FRAMES" --weave 20.0 --ppm-prefix "$PREFIX_OUT"

FIRST_PPM="${PREFIX_OUT}_000.ppm"
test -s "$FIRST_PPM"
test "$(head -n 1 "$FIRST_PPM")" = "P6"
test "$(head -n 2 "$FIRST_PPM" | tail -n 1)" = "640 640"
test "$(head -n 3 "$FIRST_PPM" | tail -n 1)" = "255"

echo "=== [3/4] Encoding MP4 via FFmpeg ==="
if ! command -v ffmpeg >/dev/null 2>&1; then
    echo "ffmpeg not found in PATH" >&2
    exit 1
fi

mkdir -p "$(dirname "$MP4_OUT")"
ffmpeg -y -framerate "$FPS" -i "${PREFIX_OUT}_%03d.ppm" \
    -c:v libx264 -pix_fmt yuv420p -crf 18 -preset medium -movflags +faststart \
    "$MP4_OUT"

test -s "$MP4_OUT"
echo "=== [4/4] MP4 AUDIT PASSED: $MP4_OUT ($(wc -c < "$MP4_OUT") bytes) ==="
