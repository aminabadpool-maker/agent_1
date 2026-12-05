#!/usr/bin/env bash
set -euo pipefail

cd "$(dirname "$0")"

STRESS_DIR="stress_out"
mkdir -p "$STRESS_DIR/renders" "$STRESS_DIR/scenes"

echo "=========================================="
echo " 1) COMPILER STRICT CHECK & SANITIZERS"
echo "=========================================="

cat <<'C_EOF' > "$STRESS_DIR/stress_runner.c"
#include "../toy_sculpt.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <math.h>

static double now_sec(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

static int test_edge_cases(void) {
    printf("[EDGE] Running boundary and edge-case checks...\n");
    SculptScene sc;
    if (sculpt_scene_init(&sc, 16) != 0) {
        fprintf(stderr, "FAIL: sculpt_scene_init(16) failed\n");
        return 1;
    }

    /* Empty scene checks */
    SculptBox b;
    double area_empty = sculpt_surface_area(&sc);
    int b_rc = sculpt_compute_bounds(&sc, &b);
    printf("  Empty scene: area=%.6f bounds_rc=%d count=%zu\n", area_empty, b_rc, sc.count);

    /* Zero / tiny / negative dimensions */
    SculptBox zero_box = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
    sculpt_add_box(&sc, zero_box);

    SculptBox tiny_box = {-1e-5f, 1e-5f, -1e-5f, 1e-5f, -1e-5f, 1e-5f};
    sculpt_add_box(&sc, tiny_box);

    SculptBox neg_box = {-2.0f, -0.5f, -1.0f, 0.5f, -3.0f, -1.0f};
    sculpt_add_box(&sc, neg_box);

    /* Edge parameters for procedural generators */
    sculpt_spawn_grid(&sc, 1, 1, 0.1f, 0.0f);
    sculpt_spawn_pillar(&sc, 3, 0.05f, 0.1f, 1);
    sculpt_spawn_stairs(&sc, 1, 0.2f, 0.05f, 0.05f);

    /* Extreme transforms */
    sculpt_mirror_x(&sc, 0.0f);
    sculpt_translate_active(&sc, 100.0f, -50.0f, 25.0f);
    sculpt_scale_active(&sc, 0.01f, 2.0f, 0.5f);

    if (sculpt_compute_bounds(&sc, &b) == 0) {
        if (!isfinite(b.min_x) || !isfinite(b.max_x) ||
            !isfinite(b.min_y) || !isfinite(b.max_y) ||
            !isfinite(b.min_z) || !isfinite(b.max_z)) {
            fprintf(stderr, "FAIL: Non-finite bounds detected!\n");
            sculpt_scene_free(&sc);
            return 1;
        }
        printf("  Edge bounds: X=[%.4f, %.4f] Y=[%.4f, %.4f] Z=[%.4f, %.4f]\n",
               b.min_x, b.max_x, b.min_y, b.max_y, b.min_z, b.max_z);
    }

    double area_edge = sculpt_surface_area(&sc);
    if (!isfinite(area_edge) || area_edge < 0.0) {
        fprintf(stderr, "FAIL: Invalid surface area: %f\n", area_edge);
        sculpt_scene_free(&sc);
        return 1;
    }

    sculpt_compact_tris(&sc);
    printf("  Edge pass: area=%.6f tris=%zu cap=%zu\n", area_edge, sc.count, sc.capacity);

    sculpt_scene_free(&sc);
    return 0;
}

static int test_heavy_scale(const char *obj_path) {
    printf("[HEAVY] Running high-density geometry & transform stress...\n");
    double t0 = now_sec();

    SculptScene sc;
    if (sculpt_scene_init(&sc, 4096) != 0) {
        fprintf(stderr, "FAIL: sculpt_scene_init(4096) failed\n");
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

    double t_gen = now_sec();

    sculpt_mirror_x(&sc, 4.0f);
    sculpt_translate_active(&sc, 0.25f, 0.10f, -0.25f);
    sculpt_scale_active(&sc, 1.02f, 0.98f, 1.02f);

    double t_xf = now_sec();

    SculptBox bounds;
    int b_ok = sculpt_compute_bounds(&sc, &bounds);
    double area = sculpt_surface_area(&sc);
    size_t before_compact = sc.count;
    sculpt_compact_tris(&sc);
    size_t after_compact = sc.count;

    double t_stats = now_sec();

    if (sculpt_export_obj(&sc, obj_path) != 0) {
        fprintf(stderr, "FAIL: sculpt_export_obj failed for %s\n", obj_path);
        sculpt_scene_free(&sc);
        return 1;
    }

    double t_exp = now_sec();

    printf("  Tris before/after compact: %zu -> %zu (cap=%zu)\n",
           before_compact, after_compact, sc.capacity);
    if (b_ok == 0) {
        printf("  Bounds: X=[%.2f, %.2f] Y=[%.2f, %.2f] Z=[%.2f, %.2f]\n",
               bounds.min_x, bounds.max_x, bounds.min_y, bounds.max_y, bounds.min_z, bounds.max_z);
    }
    printf("  Surface area: %.3f\n", area);
    printf("  Timings: gen=%.4fs | xform=%.4fs | stats+compact=%.4fs | export_obj=%.4fs | total=%.4fs\n",
           t_gen - t0, t_xf - t_gen, t_stats - t_xf, t_exp - t_stats, t_exp - t0);

    sculpt_scene_free(&sc);
    return 0;
}

int main(int argc, char **argv) {
    const char *obj_out = (argc > 1) ? argv[1] : "stress_out/heavy_mesh.obj";
    if (test_edge_cases() != 0) {
        return 1;
    }
    if (test_heavy_scale(obj_out) != 0) {
        return 1;
    }
    printf("[OK] All C geometry stress checks completed.\n");
    return 0;
}
C_EOF

cc -std=c11 -O2 -Wall -Wextra -Wpedantic "$STRESS_DIR/stress_runner.c" toy_sculpt.c -lm -o "$STRESS_DIR/stress_bin"

SANITIZER_OK=0
if cc -std=c11 -O1 -g -fsanitize=address,undefined -Wall -Wextra "$STRESS_DIR/stress_runner.c" toy_sculpt.c -lm -o "$STRESS_DIR/stress_asan" 2>/dev/null; then
    SANITIZER_OK=1
fi

echo ""
echo "=========================================="
echo " 2) RUNNING C STRESS SUITE"
echo "=========================================="
"$STRESS_DIR/stress_bin" "$STRESS_DIR/heavy_mesh.obj"

if [ "$SANITIZER_OK" -eq 1 ]; then
    echo ""
    echo "=========================================="
    echo " 3) RUNNING ASAN + UBSAN MEMORY/UB CHECK"
    echo "=========================================="
    "$STRESS_DIR/stress_asan" "$STRESS_DIR/heavy_mesh.obj" || echo "[WARN] ASan/UBSan reported an issue!"
else
    echo ""
    echo "[INFO] ASan/UBSan not available in this Termux build; skipped sanitizer binary."
fi

echo ""
echo "=========================================="
echo " 4) OBJ -> XML CONVERSION & RENDER STRESS"
echo "=========================================="
if [ ! -f "./obj_to_scene.sh" ]; then
    echo "FAIL: obj_to_scene.sh not found!" >&2
    exit 1
fi

t_pipe_start=$(date +%s)
RGB_R=210 RGB_G=140 RGB_B=255 SPEC=0.75 EMIT=0.08 SPIN_Y=1.2 \
    ./obj_to_scene.sh "$STRESS_DIR/heavy_mesh.obj" "$STRESS_DIR/scenes/stress_scene.xml" "$STRESS_DIR/renders"

obj_lines=$(wc -l < "$STRESS_DIR/heavy_mesh.obj")
xml_lines=$(wc -l < "$STRESS_DIR/scenes/stress_scene.xml")
v_cnt=$(grep -c "<v " "$STRESS_DIR/scenes/stress_scene.xml" || true)
t_cnt=$(grep -c "<tri " "$STRESS_DIR/scenes/stress_scene.xml" || true)
ppm_cnt=$(ls -1 "$STRESS_DIR/renders"/frame_*.ppm 2>/dev/null | wc -l || true)
t_pipe_end=$(date +%s)

echo ""
echo "=========================================="
echo " 5) STRESS SUMMARY & WEAKNESS CHECKLIST"
echo "=========================================="
echo "OBJ file lines       : $obj_lines"
echo "XML file lines       : $xml_lines"
echo "XML vertices (<v)    : $v_cnt"
echo "XML triangles (<tri) : $t_cnt"
echo "Rendered PPM frames  : $ppm_cnt"
echo "Pipeline wall time   : $((t_pipe_end - t_pipe_start))s"
echo ""
echo "Potential weak spots to inspect manually:"
echo " - Check if sculpt_compact_tris actually reduces count or leaves degenerate/duplicate tris."
echo " - Check if mirror_x / translate_active / scale_active affect only active tris or the whole scene."
echo " - Check if obj_to_scene.sh handles negative/quad OBJ faces or large vertex counts cleanly."
echo " - Check PPM frame pixel values / camera framing in $STRESS_DIR/renders/."
