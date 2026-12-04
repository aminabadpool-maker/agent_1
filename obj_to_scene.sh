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
