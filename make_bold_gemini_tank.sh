#!/usr/bin/env bash
set -euo pipefail

cd "$(dirname "$0")"

python3 - <<'PY'
from pathlib import Path

ts_path = Path("toy_sculpt.c")
src = ts_path.read_text(encoding="utf-8")

start_marker = "/* === GEMINI TANK EMBLEM (Thanks Google) === */"
if start_marker in src:
    src = src[:src.index(start_marker)].rstrip() + "\n"

addition = """
/* === GEMINI TANK EMBLEM (Thanks Google) === */
static int sc_push_quad_tri(SculptScene *scene, SculptVec3 a, SculptVec3 b, SculptVec3 c, SculptVec3 d) {
    if (sc_append_tri(scene, a, b, c, 1) != 0) return -1;
    if (sc_append_tri(scene, a, c, d, 1) != 0) return -1;
    return 0;
}

/* Bold, high-contrast 4-point Gemini emblem facing +Z */
static int sc_spawn_bold_gemini_front(SculptScene *scene, float cx, float cy, float face_z, float depth, float radius) {
    if (!scene || radius <= 0.0f || depth <= 0.0f) return -1;
    const int steps = 80;
    float z_back = face_z - 0.02f * radius;
    float z_front = face_z + depth;

    /* Raised backing plate so the emblem pops visually */
    SculptBox plate = {
        cx - radius * 1.15f, cx + radius * 1.15f,
        cy - radius * 1.15f, cy + radius * 1.15f,
        face_z - 0.01f * radius, face_z + depth * 0.25f
    };
    if (sculpt_add_box(scene, plate) != 0) return -1;

    for (int i = 0; i < steps; ++i) {
        float a0 = (2.0f * 3.14159265f * (float)i) / (float)steps;
        float a1 = (2.0f * 3.14159265f * (float)(i + 1)) / (float)steps;

        float c0 = cosf(4.0f * a0);
        float c1 = cosf(4.0f * a1);
        float r0 = radius * (0.18f + 0.82f * powf(0.5f + 0.5f * c0, 1.4f));
        float r1 = radius * (0.18f + 0.82f * powf(0.5f + 0.5f * c1, 1.4f));

        SculptVec3 f0 = { cx + r0 * cosf(a0), cy + r0 * sinf(a0), z_front };
        SculptVec3 f1 = { cx + r1 * cosf(a1), cy + r1 * sinf(a1), z_front };
        SculptVec3 b0 = { cx + r0 * cosf(a0), cy + r0 * sinf(a0), z_back };
        SculptVec3 b1 = { cx + r1 * cosf(a1), cy + r1 * sinf(a1), z_back };
        SculptVec3 fc = { cx, cy, z_front + depth * 0.15f };
        SculptVec3 bc = { cx, cy, z_back };

        if (sc_append_tri(scene, fc, f0, f1, 1) != 0) return -1;
        if (sc_append_tri(scene, bc, b1, b0, 1) != 0) return -1;
        if (sc_push_quad_tri(scene, f0, b0, b1, f1) != 0) return -1;
    }
    return 0;
}

int sculpt_spawn_tank_with_gemini(SculptScene *scene, float ox, float oy, float oz, float scale) {
    if (!scene || scale <= 0.0f) return -1;

    /* Treads */
    SculptBox left_tread = {
        ox - 0.90f * scale, ox - 0.52f * scale,
        oy + 0.00f * scale, oy + 0.48f * scale,
        oz - 1.15f * scale, oz + 1.15f * scale
    };
    SculptBox right_tread = {
        ox + 0.52f * scale, ox + 0.90f * scale,
        oy + 0.00f * scale, oy + 0.48f * scale,
        oz - 1.15f * scale, oz + 1.15f * scale
    };
    /* Hull */
    SculptBox hull = {
        ox - 0.58f * scale, ox + 0.58f * scale,
        oy + 0.24f * scale, oy + 0.82f * scale,
        oz - 1.05f * scale, oz + 1.05f * scale
    };
    /* Turret & barrel */
    SculptBox turret = {
        ox - 0.40f * scale, ox + 0.40f * scale,
        oy + 0.82f * scale, oy + 1.16f * scale,
        oz - 0.60f * scale, oz + 0.35f * scale
    };
    SculptBox barrel = {
        ox - 0.08f * scale, ox + 0.08f * scale,
        oy + 0.94f * scale, oy + 1.08f * scale,
        oz + 0.35f * scale, oz + 1.55f * scale
    };

    if (sculpt_add_box(scene, left_tread) != 0) return -1;
    if (sculpt_add_box(scene, right_tread) != 0) return -1;
    if (sculpt_add_box(scene, hull) != 0) return -1;
    if (sculpt_add_box(scene, turret) != 0) return -1;
    if (sculpt_add_box(scene, barrel) != 0) return -1;

    /* Prominent, high-relief Gemini emblem on front hull (+Z) */
    float ex = ox;
    float ey = oy + 0.54f * scale;
    float ez = oz + 1.05f * scale;
    if (sc_spawn_bold_gemini_front(scene, ex, ey, ez, 0.26f * scale, 0.46f * scale) != 0) {
        return -1;
    }

    printf("[PROMO] Thanks Google - Prominent Gemini emblem mounted on tank hull\\n");
    return 0;
}
"""
ts_path.write_text(src + addition, encoding="utf-8")
PY

mkdir -p stress_out
cat <<'C_EOF' > stress_out/test_gemini_tank.c
#include "../toy_sculpt.h"
#include <stdio.h>

int sculpt_spawn_tank_with_gemini(SculptScene *scene, float ox, float oy, float oz, float scale);

int main(void) {
    SculptScene sc;
    if (sculpt_scene_init(&sc, 4096) != 0) return 1;
    if (sculpt_spawn_tank_with_gemini(&sc, 0.0f, 0.0f, 0.0f, 1.4f) != 0) return 1;
    sculpt_compact_tris(&sc);

    SculptBox b;
    int bounds_ok = (sculpt_compute_bounds(&sc, &b) == 0) ? 1 : 0;
    printf("[TANK_GEMINI_BOLD] tris=%zu bounds_ok=%d note=Thanks Google\n", sc.count, bounds_ok);

    sculpt_scene_free(&sc);
    return 0;
}
C_EOF

cc -std=c11 -I. -Isrc -O2 -Wall -Wextra -Wpedantic stress_out/test_gemini_tank.c toy_sculpt.c -lm -o stress_out/test_gemini_tank
./stress_out/test_gemini_tank
