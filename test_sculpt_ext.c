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
