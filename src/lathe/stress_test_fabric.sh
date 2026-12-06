#!/usr/bin/env bash
cd "$(dirname "$0")" || exit 1
set -euo pipefail

SRC_FILE="${1:-fabric_render.c}"
TMP_ROOT="${TMPDIR:-/tmp}"
mkdir -p "$TMP_ROOT"
WORK_DIR="$(mktemp -d "$TMP_ROOT/fabric_audit.XXXXXX")"
trap 'rm -rf "$WORK_DIR"' EXIT

BIN_FAST="$WORK_DIR/fabric_fast"
BIN_SAN="$WORK_DIR/fabric_san"
PPM_OUT="$WORK_DIR/weave_test.ppm"

echo "=== [1/3] Strict C11 compile + ASan/UBSan ==="
gcc -std=c11 -O3 -Wall -Wextra -Werror -pedantic "$SRC_FILE" -lm -o "$BIN_FAST"
gcc -std=c11 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined "$SRC_FILE" -lm -o "$BIN_SAN"

echo "=== [2/3] Sanitizer check & PPM output audit ==="
"$BIN_SAN" --steps 96 --segments 96 --width 480 --height 480 --weave 20.0 --ppm "$PPM_OUT"

test -s "$PPM_OUT"
HEADER_LINE1="$(head -n 1 "$PPM_OUT")"
HEADER_LINE2="$(head -n 2 "$PPM_OUT" | tail -n 1)"
HEADER_LINE3="$(head -n 3 "$PPM_OUT" | tail -n 1)"
test "$HEADER_LINE1" = "P6"
test "$HEADER_LINE2" = "480 480"
test "$HEADER_LINE3" = "255"

echo "=== [3/3] Performance benchmark ==="
"$BIN_FAST" --steps 256 --segments 256 --width 800 --height 800 --weave 24.0

echo "=== FABRIC + ZBUFFER + LIGHTING AUDIT PASSED ==="
