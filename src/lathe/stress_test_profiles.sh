#!/usr/bin/env bash
cd "$(dirname "$0")" || exit 1
set -euo pipefail

SRC_FILE="${1:-fabric_render.c}"
TMP_ROOT="${TMPDIR:-/tmp}"
mkdir -p "$TMP_ROOT"
WORK_DIR="$(mktemp -d "$TMP_ROOT/profile_audit.XXXXXX")"
trap 'rm -rf "$WORK_DIR"' EXIT

BIN_FAST="$WORK_DIR/prof_fast"
BIN_SAN="$WORK_DIR/prof_san"

echo "=== [1/3] Strict C11 compile + ASan/UBSan ==="
gcc -std=c11 -O3 -Wall -Wextra -Werror -pedantic "$SRC_FILE" -lm -o "$BIN_FAST"
gcc -std=c11 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined "$SRC_FILE" -lm -o "$BIN_SAN"

echo "=== [2/3] Multi-profile + camera angle sanitizer tests ==="
"$BIN_SAN" --profile wave --steps 96 --segments 96 --width 320 --height 320 --frames 2 --cam-y 2.0 --cam-pitch 10.0 --cam-dist 4.8
"$BIN_SAN" --profile vase --steps 96 --segments 96 --width 320 --height 320 --frames 2 --cam-y 2.1 --cam-pitch 18.0 --cam-dist 5.0
"$BIN_SAN" --profile spool --steps 96 --segments 96 --width 320 --height 320 --frames 2 --cam-y 2.0 --cam-pitch -12.0 --cam-dist 4.9

echo "=== [3/3] Fast benchmark across profiles ==="
for p in wave vase spool; do
    "$BIN_FAST" --profile "$p" --steps 160 --segments 160 --width 640 --height 640 --frames 6 --cam-y 2.0 --cam-pitch 14.0 --cam-dist 4.8
done

echo "=== PROFILE + CAMERA + FABRIC AUDIT PASSED ==="
