#ifndef SCULPT_XFORM_EXT_H
#define SCULPT_XFORM_EXT_H

#include <stddef.h>
#include "../toy_sculpt.h"

typedef struct {
    size_t active_tris;
    size_t total_tris;
    float min_x, max_x;
    float min_y, max_y;
    float min_z, max_z;
    float center_x, center_y, center_z;
} SculptBoundsInfo;

int sc_ext_is_valid_scene(const SculptScene *scene);
int sc_ext_compute_bounds(const SculptScene *scene, SculptBoundsInfo *out_info);
int sc_ext_translate_active(SculptScene *scene, float dx, float dy, float dz);
int sc_ext_scale_around_center(SculptScene *scene, float sx, float sy, float sz);
int sc_ext_mirror_x_safe(SculptScene *scene, float plane_x);
int sc_ext_rotate_xy(SculptScene *scene, float angle_rad);
int sc_ext_rotate_xz(SculptScene *scene, float angle_rad);
int sc_ext_center_on_origin(SculptScene *scene);
int sc_ext_snap_grid(SculptScene *scene, float grid_size);

#endif /* SCULPT_XFORM_EXT_H */
