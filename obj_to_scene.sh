#!/usr/bin/env bash
set -euo pipefail

OBJ_IN="${1:-sculpt_out.obj}"
XML_OUT="${2:-scenes/sculpt_out.xml}"
RENDER_DIR="${3:-renders/sculpt_preview}"

if [ ! -f "$OBJ_IN" ]; then
    echo "Error: OBJ file '$OBJ_IN' not found." >&2
    exit 1
fi

mkdir -p "$(dirname "$XML_OUT")" "$RENDER_DIR"

awk '
BEGIN {
    v_count = 0
    f_count = 0
    print "<scene>"
    print "  <object name=\"sculpt_mesh\" type=\"mesh\" x=\"0.0\" y=\"0.0\" z=\"0.0\" sx=\"1.0\" sy=\"1.0\" sz=\"1.0\" rx=\"0.0\" ry=\"0.0\" rz=\"0.0\" r=\"185\" g=\"195\" b=\"215\" spec=\"0.45\" emit=\"0.02\" spin_y=\"0.4\">"
}
/^v[[:space:]]+/ {
    printf "    <v x=\"%s\" y=\"%s\" z=\"%s\" />\n", $2, $3, $4
    v_count++
}
/^f[[:space:]]+/ {
    split($2, a, "/")
    split($3, b, "/")
    split($4, c, "/")
    ia = a[1] + 0
    ib = b[1] + 0
    ic = c[1] + 0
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
echo "Generated '$XML_OUT' with $v_total vertices and $t_total triangles."

if [ ! -x "./mini_blender_pi" ]; then
    cc -std=c11 -O3 -Wall -Wextra -Wpedantic -DMB_NO_PREVIEW src/mini_blender.c -lm -o mini_blender_pi
fi

./mini_blender_pi -s "$XML_OUT" -o "$RENDER_DIR" -f 0 -n 4
echo "Rendered 4 preview frames into '$RENDER_DIR'."
ls -lh "$RENDER_DIR"
