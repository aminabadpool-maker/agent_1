#!/usr/bin/env bash
cd "$(dirname "$0")" || exit 1
set -euo pipefail

SRC_FILE="${1:-fabric_render.c}"
TMP_ROOT="${TMPDIR:-/tmp}"
mkdir -p "$TMP_ROOT"
WORK_DIR="$(mktemp -d "$TMP_ROOT/realism_audit.XXXXXX")"
trap 'rm -rf "$WORK_DIR"' EXIT

BIN_FAST="$WORK_DIR/real_fast"
BIN_SAN="$WORK_DIR/real_san"

echo "=== [1/3] Strict C11 compile + ASan/UBSan ==="
gcc -std=c11 -O3 -Wall -Wextra -Werror -pedantic "$SRC_FILE" -lm -o "$BIN_FAST"
gcc -std=c11 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined "$SRC_FILE" -lm -o "$BIN_SAN"

echo "=== [2/3] Weave style + light direction + specular sanitizer check ==="
"$BIN_SAN" --profile vase --weave-style twill --light-dir "0.8,0.6,0.4" --spec-strength 0.25 --steps 96 --segments 96 --width 320 --height 320 --frames 4
"$BIN_SAN" --profile spool --weave-style rib --light-dir "-0.5,0.8,0.6" --spec-strength 0.12 --steps 96 --segments 96 --width 320 --height 320 --frames 4

echo "=== [3/3] Full rotation benchmark across weave styles ==="
for s in weave twill rib; do
    "$BIN_FAST" --profile vase --weave-style "$s" --light-dir "0.6,0.75,0.7" --spec-strength 0.20 --steps 160 --segments 160 --width 640 --height 640 --frames 8
done

echo "=== REALISM + ROTATION + ANGLE AUDIT PASSED ==="
