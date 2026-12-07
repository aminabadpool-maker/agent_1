#include "sculpt_xform_ext.h"
#include "sculpt_history_stack.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

int main(void) {
    SculptScene scene;
    memset(&scene, 0, sizeof(scene));
    scene.capacity = 16;
    scene.tris = (SculptTri *)calloc(scene.capacity, sizeof(SculptTri));
    assert(scene.tris != NULL);

    SculptTri t0 = {
        {1.0f, 0.0f, 0.0f},
        {2.0f, 0.0f, 0.0f},
        {1.0f, 1.0f, 0.0f},
        1
    };
    scene.tris[0] = t0;
    scene.count = 1;

    SculptHistoryStack hist;
    assert(sc_hist_init(&hist, 8, 1024 * 1024) == 0);
    assert(sc_hist_push(&hist, &scene) == 0);

    assert(sc_ext_translate_active(&scene, 1.0f, 2.0f, -1.0f) == 0);
    assert(sc_hist_push(&hist, &scene) == 0);

    assert(sc_ext_mirror_x_safe(&scene, 0.0f) == 0);
    assert(scene.count == 2);

    assert(sc_ext_rotate_xy(&scene, 1.5707963f) == 0);
    assert(sc_ext_snap_grid(&scene, 0.5f) == 0);
    assert(sc_ext_center_on_origin(&scene) == 0);

    SculptBoundsInfo info;
    assert(sc_ext_compute_bounds(&scene, &info) == 0);
    assert(info.active_tris == 2);

    assert(sc_hist_pop_undo(&hist, &scene) == 0);
    assert(sc_hist_pop_undo(&hist, &scene) == 0);
    assert(scene.count == 1);
    assert(fabsf(scene.tris[0].a.x - 1.0f) < 1e-4f);

    sc_hist_free(&hist);
    free(scene.tris);
    free(scene.prev_tris);
    printf("ALL_TESTS_PASSED\n");
    return 0;
}
