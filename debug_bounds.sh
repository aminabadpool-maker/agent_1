#!/usr/bin/env bash
set -euo pipefail

cd "$(dirname "$0")"
mkdir -p stress_out

cat <<'C_EOF' > stress_out/dbg_b.c
#include "../toy_sculpt.h"
#include <stdio.h>

int main(void) {
    SculptScene sc;
    int rc_init = sculpt_scene_init(&sc, 4096);
    printf("init=%d count=%zu cap=%zu\n", rc_init, sc.count, sc.capacity);

    SculptBox box = {-0.6f, 0.6f, 0.0f, 1.2f, -0.6f, 0.6f};
    int rc_box = sculpt_add_box(&sc, box);
    int rc_grid = sculpt_spawn_grid(&sc, 8, 8, 0.35f, 0.12f);
    int rc_pil = sculpt_spawn_pillar(&sc, 16, 0.30f, 1.50f, 8);
    int rc_st = sculpt_spawn_stairs(&sc, 8, 0.50f, 0.15f, 0.20f);
    printf("spawn: box=%d grid=%d pil=%d st=%d count=%zu\n",
           rc_box, rc_grid, rc_pil, rc_st, sc.count);

    int rc_mir = sculpt_mirror_x(&sc, 4.0f);
    int rc_tr = sculpt_translate_active(&sc, 0.25f, 0.10f, -0.25f);
    int rc_sc = sculpt_scale_active(&sc, 1.02f, 0.98f, 1.02f);
    printf("xform: mir=%d tr=%d sc=%d count=%zu\n", rc_mir, rc_tr, rc_sc, sc.count);

    SculptBox b;
    int rc_b = sculpt_compute_bounds(&sc, &b);
    printf("bounds_rc=%d count=%zu tris_ptr=%p\n", rc_b, sc.count, (void *)sc.tris);

    sculpt_scene_free(&sc);
    return 0;
}
C_EOF

cc -std=c11 -O2 -Wall -Wextra -Wpedantic stress_out/dbg_b.c toy_sculpt.c -lm -o stress_out/dbg_b
./stress_out/dbg_b
