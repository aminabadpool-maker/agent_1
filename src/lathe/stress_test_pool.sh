#!/usr/bin/env bash
cd "$(dirname "$0")" || exit 1
set -euo pipefail

SRC_FILE="${1:-fabric_render.c}"
TMP_ROOT="${TMPDIR:-/tmp}"
mkdir -p "$TMP_ROOT"
WORK_DIR="$(mktemp -d "$TMP_ROOT/pool_audit.XXXXXX")"
trap 'rm -rf "$WORK_DIR"' EXIT

BIN_FAST="$WORK_DIR/pool_fast"
BIN_SAN="$WORK_DIR/pool_san"

echo "=== [1/3] Strict C11 + pthread compile + ASan/UBSan ==="
gcc -std=c11 -O3 -Wall -Wextra -Werror -pedantic "$SRC_FILE" -lm -pthread -o "$BIN_FAST"
gcc -std=c11 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined "$SRC_FILE" -lm -pthread -o "$BIN_SAN"

echo "=== [2/3] Sanitizer multi-frame pool check (12 frames, 4 threads) ==="
"$BIN_SAN" --profile vase --weave-style twill --spec-strength 0.22 --steps 128 --segments 128 --width 640 --height 640 --frames 12 --threads 4

echo "=== [3/3] Multi-frame high-res benchmark (1280x1280, 36 frames): 1 thread vs 4 threads ==="
"$BIN_FAST" --profile spool --weave-style rib --weave 26.0 --light-dir "0.60,0.70,0.80" --spec-strength 0.18 --steps 280 --segments 280 --width 1280 --height 1280 --frames 36 --threads 1
"$BIN_FAST" --profile spool --weave-style rib --weave 26.0 --light-dir "0.60,0.70,0.80" --spec-strength 0.18 --steps 280 --segments 280 --width 1280 --height 1280 --frames 36 --threads 4

echo "=== PERSISTENT THREAD POOL AUDIT PASSED ==="
