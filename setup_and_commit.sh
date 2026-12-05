#!/usr/bin/env bash
set -euo pipefail

cd "$(dirname "$0")"

# ۱. به‌روزرسانی obj_to_scene.sh با شمارنده آرگومان موقعیتی + تنظیمات متریال و چرخش
cat <<'OBJ_EOF' > obj_to_scene.sh
#!/usr/bin/env bash
set -euo pipefail

OBJ_IN="sculpt_out.obj"
XML_OUT="scenes/sculpt_out.xml"
RENDER_DIR="renders/sculpt_preview"
FRAMES="4"

RGB_R="${RGB_R:-185}"
RGB_G="${RGB_G:-195}"
RGB_B="${RGB_B:-215}"
SPEC="${SPEC:-0.45}"
EMIT="${EMIT:-0.02}"
SPIN_Y="${SPIN_Y:-0.4}"

pos_idx=0
while [ "$#" -gt 0 ]; do
    case "$1" in
        --obj)      OBJ_IN="$2"; shift 2 ;;
        --xml)      XML_OUT="$2"; shift 2 ;;
        --out)      RENDER_DIR="$2"; shift 2 ;;
        --frames)   FRAMES="$2"; shift 2 ;;
        --rgb)      RGB_R="$2"; RGB_G="$3"; RGB_B="$4"; shift 4 ;;
        --r)        RGB_R="$2"; shift 2 ;;
        --g)        RGB_G="$2"; shift 2 ;;
        --b)        RGB_B="$2"; shift 2 ;;
        --spec)     SPEC="$2"; shift 2 ;;
        --emit)     EMIT="$2"; shift 2 ;;
        --spin-y)   SPIN_Y="$2"; shift 2 ;;
        *)
            pos_idx=$((pos_idx + 1))
            case "$pos_idx" in
                1) OBJ_IN="$1" ;;
                2) XML_OUT="$1" ;;
                3) RENDER_DIR="$1" ;;
            esac
            shift
            ;;
    esac
done

if [ ! -f "$OBJ_IN" ]; then
    echo "Error: OBJ file '$OBJ_IN' not found." >&2
    exit 1
fi

mkdir -p "$(dirname "$XML_OUT")" "$RENDER_DIR"

awk \
    -v r="$RGB_R" \
    -v g="$RGB_G" \
    -v b="$RGB_B" \
    -v spec="$SPEC" \
    -v emit="$EMIT" \
    -v spin_y="$SPIN_Y" '
BEGIN {
    v_count = 0
    f_count = 0
    print "<scene>"
    printf "  <object name=\"sculpt_mesh\" type=\"mesh\" x=\"0.0\" y=\"0.0\" z=\"0.0\" sx=\"1.0\" sy=\"1.0\" sz=\"1.0\" rx=\"0.0\" ry=\"0.0\" rz=\"0.0\" r=\"%s\" g=\"%s\" b=\"%s\" spec=\"%s\" emit=\"%s\" spin_y=\"%s\">\n", r, g, b, spec, emit, spin_y
}
/^v[[:space:]]+/ {
    printf "    <v x=\"%s\" y=\"%s\" z=\"%s\" />\n", $2, $3, $4
    v_count++
}
/^f[[:space:]]+/ {
    split($2, fa, "/")
    split($3, fb, "/")
    split($4, fc, "/")
    ia = fa[1] + 0
    ib = fb[1] + 0
    ic = fc[1] + 0
    if (ia >= 1 && ia <= v_count && ib >= 1 && ib <= v_count && ic >= 1 && ic <= v_count) {
        printf "    <tri v0=\"%d\" v1=\"%d\" v2=\"%d\" />\n", ia - 1, ib - 1, ic - 1
        f_count++
    }
}
END {
    print "  </object>"
    print "</scene>"
    if (f_count == 0) {
        exit 2
    }
}
' "$OBJ_IN" > "$XML_OUT"

v_total=$(grep -c "<v " "$XML_OUT" || true)
t_total=$(grep -c "<tri " "$XML_OUT" || true)
echo "Generated '$XML_OUT' ($v_total verts, $t_total tris) | RGB=($RGB_R,$RGB_G,$RGB_B) spec=$SPEC emit=$EMIT spin_y=$SPIN_Y"

if [ ! -x "./mini_blender_pi" ]; then
    cc -std=c11 -O3 -Wall -Wextra -Wpedantic -DMB_NO_PREVIEW src/mini_blender.c -lm -o mini_blender_pi
fi

./mini_blender_pi -s "$XML_OUT" -o "$RENDER_DIR" -f 0 -n "$FRAMES"
OBJ_EOF
chmod +x obj_to_scene.sh

# ۲. به‌روزرسانی test_sculpt_ext.c برای تست sculpt_spawn_grid و sculpt_spawn_pillar
cat <<'TEST_EOF' > test_sculpt_ext.c
#include "toy_sculpt.h"
#include <stdio.h>

int main(void) {
    SculptScene sc;
    if (sculpt_scene_init(&sc, 256) != 0) {
        fprintf(stderr, "Failed to init SculptScene\n");
        return 1;
    }

    SculptBox base_box = {-0.5f, 0.5f, 0.0f, 1.0f, -0.5f, 0.5f};
    sculpt_add_box(&sc, base_box);

    sculpt_spawn_grid(&sc, 3, 3, 0.6f, 0.15f);
    sculpt_spawn_pillar(&sc, 6, 0.25f, 0.80f, 3);
    sculpt_spawn_stairs(&sc, 2, 0.8f, 0.2f, 0.25f);
    sculpt_mirror_x(&sc, 1.5f);
    sculpt_translate_active(&sc, 0.0f, 0.05f, 0.0f);
    sculpt_scale_active(&sc, 1.05f, 1.0f, 1.05f);

    SculptBox bounds;
    if (sculpt_compute_bounds(&sc, &bounds) == 0) {
        printf("Bounds X=[%.2f, %.2f] Y=[%.2f, %.2f] Z=[%.2f, %.2f]\n",
               bounds.min_x, bounds.max_x, bounds.min_y, bounds.max_y, bounds.min_z, bounds.max_z);
    }

    printf("Surface area: %.3f | tris: %zu\n", sculpt_surface_area(&sc), sc.count);
    sculpt_compact_tris(&sc);

    if (sculpt_export_obj(&sc, "sculpt_out.obj") != 0) {
        fprintf(stderr, "Failed to export sculpt_out.obj\n");
        sculpt_scene_free(&sc);
        return 1;
    }

    sculpt_scene_free(&sc);
    return 0;
}
TEST_EOF

cc -std=c11 -O3 -Wall -Wextra -Wpedantic test_sculpt_ext.c toy_sculpt.c -lm -o test_sculpt_ext
./test_sculpt_ext

RGB_R=235 RGB_G=165 RGB_B=85 SPEC=0.6 EMIT=0.05 SPIN_Y=0.8 ./obj_to_scene.sh sculpt_out.obj scenes/sculpt_out.xml renders/sculpt_preview

rm -f test_sculpt_ext

git add obj_to_scene.sh test_sculpt_ext.c scenes/sculpt_out.xml
if ! git diff --cached --quiet; then
    git commit -m "feat(sculpt): add material/spin controls to obj_to_scene and grid/pillar tests"
    git push
fi
