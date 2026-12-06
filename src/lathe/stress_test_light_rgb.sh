#!/usr/bin/env bash
cd "$(dirname "$0")" || exit 1
set -euo pipefail

SRC_FILE="${1:-fabric_render.c}"
TMP_ROOT="${TMPDIR:-/tmp}"
mkdir -p "$TMP_ROOT"
WORK_DIR="$(mktemp -d "$TMP_ROOT/light_rgb_audit.XXXXXX")"
trap 'rm -rf "$WORK_DIR"' EXIT

BIN_FAST="$WORK_DIR/lrgb_fast"
BIN_SAN="$WORK_DIR/lrgb_san"

echo "=== [1/3] Strict C11 compile + ASan/UBSan ==="
gcc -std=c11 -O3 -Wall -Wextra -Werror -pedantic "$SRC_FILE" -lm -o "$BIN_FAST"
gcc -std=c11 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined "$SRC_FILE" -lm -o "$BIN_SAN"

echo "=== [2/3] RGB & HEX light verification on shapes ==="
"$BIN_SAN" --profile vase --light-rgb 196,11,27 --steps 96 --segments 96 --width 320 --height 320 --frames 2
"$BIN_SAN" --profile spool --light-hex "#C40B1B" --steps 96 --segments 96 --width 320 --height 320 --frames 2

echo "=== [3/3] Fast benchmark with custom RGB light ==="
"$BIN_FAST" --profile wave --light-rgb 196,11,27 --steps 160 --segments 160 --width 640 --height 640 --frames 6

echo "=== LIGHT RGB/HEX + SHAPE AUDIT PASSED ==="
