#!/usr/bin/env bash
set -euo pipefail

cd "$(dirname "$0")"

python3 - <<'PY'
from pathlib import Path

# 1) Increase MAX_CUSTOM_V and MAX_CUSTOM_T in src/mini_blender.c
mb_path = Path("src/mini_blender.c")
mb_src = mb_path.read_text(encoding="utf-8")
mb_src = mb_src.replace("#define MAX_CUSTOM_V 8192", "#define MAX_CUSTOM_V 262144")
mb_src = mb_src.replace("#define MAX_CUSTOM_T 16384", "#define MAX_CUSTOM_T 524288")
mb_path.write_text(mb_src, encoding="utf-8")

# 2) Harden sculpt_compute_bounds & sculpt_compact_tris in toy_sculpt.c
ts_path = Path("toy_sculpt.c")
ts_src = ts_path.read_text(encoding="utf-8")

old_bounds = """int sculpt_compute_bounds(const SculptScene *scene, SculptBox *out_box) {
    if (!scene || !out_box || !scene->tris || scene->count == 0) return -1;

    int found = 0;
    SculptBox b = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};

    for (size_t i = 0; i < scene->count; ++i) {
        if (!scene->tris[i].active) continue;"""

new_bounds = """int sculpt_compute_bounds(const SculptScene *scene, SculptBox *out_box) {
    if (!scene || !out_box || !scene->tris || scene->count == 0) return -1;

    int any_active = 0;
    for (size_t i = 0; i < scene->count; ++i) {
        if (scene->tris[i].active) { any_active = 1; break; }
    }

    int found = 0;
    SculptBox b = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};

    for (size_t i = 0; i < scene->count; ++i) {
        if (any_active && !scene->tris[i].active) continue;"""

if old_bounds in ts_src:
    ts_src = ts_src.replace(old_bounds, new_bounds, 1)

old_compact = """size_t sculpt_compact_tris(SculptScene *scene) {
    if (!scene || !scene->tris || scene->count == 0) return 0;

    size_t write_idx = 0;
    size_t dropped = 0;
    for (size_t i = 0; i < scene->count; ++i) {
        if (scene->tris[i].active) {
            if (write_idx != i) {
                scene->tris[write_idx] = scene->tris[i];
            }
            write_idx++;
        } else {
            dropped++;
        }
    }
    scene->count = write_idx;
    return dropped;
}"""

new_compact = """static int sc_is_degenerate(SculptTri t) {
    float ux = t.b.x - t.a.x, uy = t.b.y - t.a.y, uz = t.b.z - t.a.z;
    float vx = t.c.x - t.a.x, vy = t.c.y - t.a.y, vz = t.c.z - t.a.z;
    float cx = uy * vz - uz * vy;
    float cy = uz * vx - ux * vz;
    float cz = ux * vy - uy * vx;
    float area2 = sqrtf(cx * cx + cy * cy + cz * cz);
    return (!isfinite(area2) || area2 < 1e-12f) ? 1 : 0;
}

size_t sculpt_compact_tris(SculptScene *scene) {
    if (!scene || !scene->tris || scene->count == 0) return 0;

    size_t write_idx = 0;
    size_t dropped = 0;
    for (size_t i = 0; i < scene->count; ++i) {
        if (scene->tris[i].active && !sc_is_degenerate(scene->tris[i])) {
            if (write_idx != i) {
                scene->tris[write_idx] = scene->tris[i];
            }
            write_idx++;
        } else {
            dropped++;
        }
    }
    scene->count = write_idx;
    return dropped;
}"""

if old_compact in ts_src:
    ts_src = ts_src.replace(old_compact, new_compact, 1)

ts_path.write_text(ts_src, encoding="utf-8")
PY

cc -std=c11 -O3 -Wall -Wextra -Wpedantic -DMB_NO_PREVIEW src/mini_blender.c -lm -o mini_blender_pi

if [ -x "./stress_out/clean_probe" ]; then
    ./stress_out/clean_probe
    ./obj_to_scene.sh stress_out/heavy_mesh.obj stress_out/scenes/stress_scene.xml stress_out/renders > stress_out/render_raw.log 2>&1
    grep -E "Loaded XML scene|Batch finished" stress_out/render_raw.log | tail -n 5 || true
fi

git add src/mini_blender.c toy_sculpt.c
if ! git diff --cached --quiet; then
    git commit -m "fix(render,sculpt): raise custom mesh limits and harden bounds/compact"
    git push
fi
