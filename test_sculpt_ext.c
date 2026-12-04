#include "toy_sculpt.h"
#include <stdio.h>

int main(void) {
    SculptScene sc;
    if (sculpt_scene_init(&sc, 128) != 0) {
        fprintf(stderr, "Failed to init SculptScene\n");
        return 1;
    }

    SculptBox b0 = {-0.5f, 0.5f, 0.0f, 1.0f, -0.5f, 0.5f};
    sculpt_add_box(&sc, b0);

    sculpt_spawn_stairs(&sc, 3, 1.0f, 0.25f, 0.3f);
    sculpt_mirror_x(&sc, 1.5f);
    sculpt_translate_active(&sc, 0.0f, 0.1f, 0.0f);
    sculpt_scale_active(&sc, 1.1f, 1.0f, 1.1f);

    SculptBox bounds;
    if (sculpt_compute_bounds(&sc, &bounds) == 0) {
        printf("Bounds X=[%.2f, %.2f] Y=[%.2f, %.2f] Z=[%.2f, %.2f]\n",
               bounds.min_x, bounds.max_x, bounds.min_y, bounds.max_y, bounds.min_z, bounds.max_z);
    }

    printf("Surface area: %.3f | count before compact: %zu\n", sculpt_surface_area(&sc), sc.count);
    size_t dropped = sculpt_compact_tris(&sc);
    printf("Dropped inactive tris: %zu | count after compact: %zu\n", dropped, sc.count);

    if (sculpt_export_obj(&sc, "sculpt_out.obj") == 0) {
        printf("Exported sculpt_out.obj successfully.\n");
    }

    sculpt_scene_free(&sc);
    return 0;
}
