#!/usr/bin/env bash
set -euo pipefail

cd "$(dirname "$0")"

echo "=== [1] sculpt_compute_bounds & sculpt_compact_tris in toy_sculpt.c ==="
grep -n -C 12 -E "sculpt_compute_bounds|sculpt_compact_tris" toy_sculpt.c || true

echo ""
echo "=== [2] Vertex / triangle limits in src/mini_blender.c ==="
grep -n -C 8 -E "8192|MAX_VERTS|MAX_TRIS|verts|tris" src/mini_blender.c | head -n 60 || true
