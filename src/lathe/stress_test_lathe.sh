#!/usr/bin/env bash
cd "$(dirname "$0")" || exit 1
set -euo pipefail

SRC_FILE="${1:-lathe_mesh.c}"
TMP_ROOT="${TMPDIR:-/tmp}"
mkdir -p "$TMP_ROOT"
WORK_DIR="$(mktemp -d "$TMP_ROOT/lathe_stress.XXXXXX")"
trap 'rm -rf "$WORK_DIR"' EXIT

BIN_FAST="$WORK_DIR/lathe_fast"
BIN_SAN="$WORK_DIR/lathe_san"
OBJ_SAMPLE="$WORK_DIR/lathe_heavy.obj"

echo "=== [1/4] Compiling with strict C11 flags & sanitizers ==="
gcc -std=c11 -O3 -Wall -Wextra -Werror -pedantic "$SRC_FILE" -lm -o "$BIN_FAST"
gcc -std=c11 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined "$SRC_FILE" -lm -o "$BIN_SAN"

echo "=== [2/4] Sanitizer correctness & boundary test ==="
"$BIN_SAN" --steps 64 --segments 64 --iters 3 --obj "$OBJ_SAMPLE"

echo "=== [3/4] Heavy multi-iteration stress benchmark ==="
"$BIN_FAST" --steps 1024 --segments 1024 --iters 50 --obj "$OBJ_SAMPLE"

echo "=== [4/4] OBJ geometry, UV, normal & NaN/Inf audit ==="
test -s "$OBJ_SAMPLE"
if grep -qiE '(nan|inf)' "$OBJ_SAMPLE"; then
    echo "ERROR: Found NaN or Inf in OBJ output!"
    exit 1
fi

V_CNT=$(grep -c '^v ' "$OBJ_SAMPLE")
VT_CNT=$(grep -c '^vt ' "$OBJ_SAMPLE")
VN_CNT=$(grep -c '^vn ' "$OBJ_SAMPLE")
F_CNT=$(grep -c '^f ' "$OBJ_SAMPLE")

echo "OBJ stats -> v=$V_CNT vt=$VT_CNT vn=$VN_CNT f=$F_CNT"

if [ "$V_CNT" -ne "$VT_CNT" ] || [ "$V_CNT" -ne "$VN_CNT" ]; then
    echo "ERROR: Mismatch between v, vt, and vn counts!"
    exit 1
fi

if [ "$F_CNT" -le 0 ]; then
    echo "ERROR: No faces generated!"
    exit 1
fi

if command -v blender >/dev/null 2>&1; then
    echo "Blender found -> running headless OBJ import verification..."
    blender --background --python-expr "
import bpy
bpy.ops.wm.read_factory_settings(use_empty=True)
bpy.ops.wm.obj_import(filepath='$OBJ_SAMPLE')
objs = [o for o in bpy.data.objects if o.type == 'MESH']
assert len(objs) == 1, f'Expected 1 mesh object, got {len(objs)}'
mesh = objs[0].data
assert len(mesh.vertices) == $V_CNT, f'Vert mismatch: {len(mesh.vertices)} != {$V_CNT}'
assert len(mesh.uv_layers) > 0, 'Missing UV layer in Blender import'
print('BLENDER_IMPORT_OK verts=', len(mesh.vertices), 'polys=', len(mesh.polygons))
"
else
    echo "Blender CLI not installed; OBJ structural & numeric integrity passed."
fi

echo "=== ALL STRESS TESTS PASSED ==="
