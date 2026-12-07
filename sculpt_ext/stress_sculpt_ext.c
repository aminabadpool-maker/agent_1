#include "sculpt_xform_ext.h"
#include "sculpt_history_stack.h"
#include <assert.h>
#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

int sculpt_checkpoint(SculptScene *scene) {
    if (!scene) return -1;
    if (scene->count > 0 && scene->count > scene->prev_capacity) {
        SculptTri *buf = (SculptTri *)realloc(scene->prev_tris, scene->count * sizeof(SculptTri));
        if (!buf) return -1;
        scene->prev_tris = buf;
        scene->prev_capacity = scene->count;
    }
    if (scene->count > 0 && scene->tris && scene->prev_tris) {
        memcpy(scene->prev_tris, scene->tris, scene->count * sizeof(SculptTri));
    }
    scene->prev_count = scene->count;
    scene->has_prev = 1;
    return 0;
}

int sculpt_undo(SculptScene *scene) {
    if (!scene || !scene->has_prev) return -1;
    if (scene->prev_count > scene->capacity) {
        SculptTri *buf = (SculptTri *)realloc(scene->tris, scene->prev_count * sizeof(SculptTri));
        if (!buf) return -1;
        scene->tris = buf;
        scene->capacity = scene->prev_count;
    }
    if (scene->prev_count > 0 && scene->prev_tris && scene->tris) {
        memcpy(scene->tris, scene->prev_tris, scene->prev_count * sizeof(SculptTri));
    }
    scene->count = scene->prev_count;
    return 0;
}

static float tri_signed_z_area(const SculptTri *t) {
    float ux = t->b.x - t->a.x;
    float uy = t->b.y - t->a.y;
    float vx = t->c.x - t->a.x;
    float vy = t->c.y - t->a.y;
    return 0.5f * (ux * vy - uy * vx);
}

static void test_overflow_and_rollback(void) {
    SculptScene scene;
    memset(&scene, 0, sizeof(scene));
    scene.capacity = 8;
    scene.tris = (SculptTri *)calloc(scene.capacity, sizeof(SculptTri));
    assert(scene.tris != NULL);

    scene.tris[0] = (SculptTri){{1.0f, 2.0f, 3.0f}, {11.0f, 2.0f, 3.0f}, {1.0f, 3.0f, 3.0f}, 1};
    scene.count = 1;

    /* Scale that overflows float must fail and roll back cleanly */
    assert(sc_ext_scale_around_center(&scene, FLT_MAX, 1.0f, 1.0f) == -1);
    assert(fabsf(scene.tris[0].a.x - 1.0f) < 1e-6f);

    /* Center on origin and undo must return exact original x=1.0f */
    assert(sc_ext_center_on_origin(&scene) == 0);
    assert(sculpt_undo(&scene) == 0);
    assert(fabsf(scene.tris[0].a.x - 1.0f) < 1e-6f);

    free(scene.tris);
    free(scene.prev_tris);
}

static void test_twenty_thousand_tris_volume(void) {
    const size_t target = 20000;
    SculptScene scene;
    memset(&scene, 0, sizeof(scene));
    scene.capacity = target;
    scene.tris = (SculptTri *)calloc(scene.capacity, sizeof(SculptTri));
    assert(scene.tris != NULL);

    for (size_t i = 0; i < target; ++i) {
        float x = (float)(i % 200) * 0.1f;
        float y = (float)(i / 200) * 0.1f;
        scene.tris[i] = (SculptTri){
            {x, y, 0.0f},
            {x + 0.05f, y, 0.0f},
            {x, y + 0.05f, 0.0f},
            1
        };
        assert(tri_signed_z_area(&scene.tris[i]) > 0.0f);
    }
    scene.count = target;

    SculptHistoryStack hist;
    assert(sc_hist_init(&hist, 4, target * sizeof(SculptTri) * 2) == 0);
    assert(sc_hist_push(&hist, &scene) == 0);

    assert(sc_ext_translate_active(&scene, 3.5f, -2.0f, 1.25f) == 0);
    assert(sc_ext_rotate_xy(&scene, (float)(M_PI / 6.0)) == 0);
    assert(sc_ext_center_on_origin(&scene) == 0);

    SculptBoundsInfo info;
    assert(sc_ext_compute_bounds(&scene, &info) == 0);
    assert(info.active_tris == target);
    assert(fabsf(info.center_x) < 1e-3f);
    assert(fabsf(info.center_y) < 1e-3f);

    assert(sc_hist_pop_undo(&hist, &scene) == 0);
    assert(scene.count == target);
    assert(fabsf(scene.tris[0].a.x - 0.0f) < 1e-6f);

    sc_hist_free(&hist);
    free(scene.tris);
    free(scene.prev_tris);
}

int main(void) {
    test_overflow_and_rollback();
    test_twenty_thousand_tris_volume();
    printf("STRICT_V2_PASSED\n");
    return 0;
}
