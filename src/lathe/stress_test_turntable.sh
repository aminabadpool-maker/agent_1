#!/usr/bin/env bash
cd "$(dirname "$0")" || exit 1
set -euo pipefail

SRC_FILE="${1:-fabric_render.c}"
TMP_ROOT="${TMPDIR:-/tmp}"
mkdir -p "$TMP_ROOT"
WORK_DIR="$(mktemp -d "$TMP_ROOT/turntable_audit.XXXXXX")"
trap 'rm -rf "$WORK_DIR"' EXIT

BIN_FAST="$WORK_DIR/turntable_fast"
BIN_SAN="$WORK_DIR/turntable_san"
PREFIX_OUT="$WORK_DIR/frame"

echo "=== [1/3] Strict C11 compile + ASan/UBSan ==="
gcc -std=c11 -O3 -Wall -Wextra -Werror -pedantic "$SRC_FILE" -lm -o "$BIN_FAST"
gcc -std=c11 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined "$SRC_FILE" -lm -o "$BIN_SAN"

echo "=== [2/3] Multi-angle sanitizer & PPM sequence audit ==="
"$BIN_SAN" --steps 96 --segments 96 --width 320 --height 320 --frames 4 --weave 20.0 --ppm-prefix "$PREFIX_OUT"

for idx in 000 001 002 003; do
    f_path="${PREFIX_OUT}_${idx}.ppm"
    test -s "$f_path"
    test "$(head -n 1 "$f_path")" = "P6"
    test "$(head -n 2 "$f_path" | tail -n 1)" = "320 320"
    test "$(head -n 3 "$f_path" | tail -n 1)" = "255"
done

echo "=== [3/3] Turntable performance benchmark ==="
"$BIN_FAST" --steps 160 --segments 160 --width 640 --height 640 --frames 8 --weave 24.0

echo "=== TURNTABLE + FABRIC + ZBUFFER AUDIT PASSED ==="
