#!/usr/bin/env bash
set -euo pipefail

cd "$(dirname "$0")"
mkdir -p stress_out/scenes stress_out/renders

cat <<'C_EOF' > stress_out/clean_probe.c
#include "../toy_sculpt.h"
#include <stdio.h>
#include <time.h>

static double ms_now(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec * 1e-6;
}

int main(void) {
    double t0 = ms_now();
    SculptScene sc;
    if (sculpt_scene_init(&sc, 4096) != 0) {
        printf("[FAIL] scene_init\n");
        return 1;
    }

    for (int i = 0; i < 12; ++i) {
        float ox = (float)(i % 4) * 2.5f;
        float oz = (float)(i / 4) * 2.5f;
        SculptBox box = {ox - 0.6f, ox + 0.6f, 0.0f, 1.2f, oz - 0.6f, oz + 0.6f};
        sculpt_add_box(&sc, box);
        sculpt_spawn_grid(&sc, 8, 8, 0.35f, 0.12f);
        sculpt_spawn_pillar(&sc, 16, 0.30f, 1.50f, 8);
        sculpt_spawn_stairs(&sc, 8, 0.50f, 0.15f, 0.20f);
    }

    sculpt_mirror_x(&sc, 4.0f);
    sculpt_translate_active(&sc, 0.25f, 0.10f, -0.25f);
    sculpt_scale_active(&sc, 1.02f, 0.98f, 1.02f);

    size_t before_c = sc.count;
    sculpt_compact_tris(&sc);

    SculptBox b;
    int b_rc = sculpt_compute_bounds(&sc, &b); int bounds_ok = (b_rc == 0) ? 1 : 0;
    double area = sculpt_surface_area(&sc);

    if (sculpt_export_obj(&sc, "stress_out/heavy_mesh.obj") != 0) {
        printf("[FAIL] export_obj\n");
        sculpt_scene_free(&sc);
        return 1;
    }

    double dt = ms_now() - t0;
    printf("[LOG:C_GEOM] ok=1 ms=%.1f tris_before=%zu tris_after=%zu cap=%zu area=%.3f bounds_ok=%d\n",
           dt, before_c, sc.count, sc.capacity, area, bounds_ok);

    sculpt_scene_free(&sc);
    return 0;
}
C_EOF

cc -std=c11 -O2 -Wall -Wextra -Wpedantic stress_out/clean_probe.c toy_sculpt.c -lm -o stress_out/clean_probe
./stress_out/clean_probe

./obj_to_scene.sh stress_out/heavy_mesh.obj stress_out/scenes/stress_scene.xml stress_out/renders > stress_out/render_raw.log 2>&1

xml_v=$(grep -c "<v " stress_out/scenes/stress_scene.xml || true)
xml_t=$(grep -c "<tri " stress_out/scenes/stress_scene.xml || true)
loaded_line=$(grep -E "Loaded XML scene|verts,|tris," stress_out/render_raw.log | tail -n 1 || true)
batch_line=$(grep -E "Batch finished" stress_out/render_raw.log | tail -n 1 || true)

echo "[LOG:XML_OUT] verts=$xml_v tris=$xml_t"
echo "[LOG:RENDERER] ${loaded_line:-none} | ${batch_line:-none}"
