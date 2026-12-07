#include "sculpt_xform_ext.h"
#include <float.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

static int sc_ext_finite3(SculptVec3 v) {
    return isfinite(v.x) && isfinite(v.y) && isfinite(v.z);
}

static int sc_ext_tri_finite(const SculptTri *t) {
    if (!t) return 0;
    return sc_ext_finite3(t->a) && sc_ext_finite3(t->b) && sc_ext_finite3(t->c);
}

static int sc_ext_scene_all_finite(const SculptScene *scene) {
    if (!scene || scene->count == 0 || !scene->tris) return 0;
    for (size_t i = 0; i < scene->count; ++i) {
        if (!scene->tris[i].active) continue;
        if (!sc_ext_tri_finite(&scene->tris[i])) return 0;
    }
    return 1;
}

static int sc_ext_f64_to_f32_checked(double val, float *out) {
    if (!isfinite(val) || !out) return -1;
    if (val > (double)FLT_MAX || val < -(double)FLT_MAX) return -1;
    float f = (float)val;
    if (!isfinite(f)) return -1;
    *out = f;
    return 0;
}

static int sc_ext_ensure_capacity(SculptScene *scene, size_t needed) {
    if (!scene) return -1;
    if (needed > ((size_t)-1) / sizeof(SculptTri)) return -1;
    if (needed <= scene->capacity && scene->tris) return 0;

    size_t next_cap = (scene->capacity > 0) ? scene->capacity : 64;
    while (next_cap < needed) {
        if (next_cap > ((size_t)-1) / 2) {
            next_cap = needed;
            break;
        }
        next_cap *= 2;
    }

    SculptTri *grown = (SculptTri *)realloc(scene->tris, next_cap * sizeof(SculptTri));
    if (!grown) return -1;

    scene->tris = grown;
    scene->capacity = next_cap;
    return 0;
}

static int sc_ext_append_tri(SculptScene *scene, SculptVec3 a, SculptVec3 b, SculptVec3 c, int active) {
    if (!scene) return -1;
    if (!sc_ext_finite3(a) || !sc_ext_finite3(b) || !sc_ext_finite3(c)) return -1;
    if (sc_ext_ensure_capacity(scene, scene->count + 1) != 0) return -1;

    SculptTri *dst = &scene->tris[scene->count];
    dst->a = a;
    dst->b = b;
    dst->c = c;
    dst->active = active ? 1 : 0;
    scene->count++;
    return 0;
}

static int sc_ext_translate_internal(SculptScene *scene, float dx, float dy, float dz) {
    for (size_t i = 0; i < scene->count; ++i) {
        if (!scene->tris[i].active) continue;
        SculptTri *t = &scene->tris[i];
        if (sc_ext_f64_to_f32_checked((double)t->a.x + (double)dx, &t->a.x) != 0 ||
            sc_ext_f64_to_f32_checked((double)t->a.y + (double)dy, &t->a.y) != 0 ||
            sc_ext_f64_to_f32_checked((double)t->a.z + (double)dz, &t->a.z) != 0 ||
            sc_ext_f64_to_f32_checked((double)t->b.x + (double)dx, &t->b.x) != 0 ||
            sc_ext_f64_to_f32_checked((double)t->b.y + (double)dy, &t->b.y) != 0 ||
            sc_ext_f64_to_f32_checked((double)t->b.z + (double)dz, &t->b.z) != 0 ||
            sc_ext_f64_to_f32_checked((double)t->c.x + (double)dx, &t->c.x) != 0 ||
            sc_ext_f64_to_f32_checked((double)t->c.y + (double)dy, &t->c.y) != 0 ||
            sc_ext_f64_to_f32_checked((double)t->c.z + (double)dz, &t->c.z) != 0) {
            (void)sculpt_undo(scene);
            return -1;
        }
    }

    float n_min_x, n_max_x, n_min_y, n_max_y, n_min_z, n_max_z;
    if (sc_ext_f64_to_f32_checked((double)scene->last_box.min_x + (double)dx, &n_min_x) == 0 &&
        sc_ext_f64_to_f32_checked((double)scene->last_box.max_x + (double)dx, &n_max_x) == 0 &&
        sc_ext_f64_to_f32_checked((double)scene->last_box.min_y + (double)dy, &n_min_y) == 0 &&
        sc_ext_f64_to_f32_checked((double)scene->last_box.max_y + (double)dy, &n_max_y) == 0 &&
        sc_ext_f64_to_f32_checked((double)scene->last_box.min_z + (double)dz, &n_min_z) == 0 &&
        sc_ext_f64_to_f32_checked((double)scene->last_box.max_z + (double)dz, &n_max_z) == 0) {
        scene->last_box.min_x = n_min_x; scene->last_box.max_x = n_max_x;
        scene->last_box.min_y = n_min_y; scene->last_box.max_y = n_max_y;
        scene->last_box.min_z = n_min_z; scene->last_box.max_z = n_max_z;
    }
    return 0;
}

int sc_ext_is_valid_scene(const SculptScene *scene) {
    if (!scene) return 0;
    if (scene->count > 0 && !scene->tris) return 0;
    if (scene->count > scene->capacity) return 0;
    return 1;
}

int sc_ext_compute_bounds(const SculptScene *scene, SculptBoundsInfo *out_info) {
    if (!sc_ext_is_valid_scene(scene) || !out_info) return -1;

    memset(out_info, 0, sizeof(*out_info));
    out_info->total_tris = scene->count;

    int found = 0;
    for (size_t i = 0; i < scene->count; ++i) {
        const SculptTri *t = &scene->tris[i];
        if (!t->active) continue;
        if (!sc_ext_tri_finite(t)) return -1;

        const SculptVec3 pts[3] = { t->a, t->b, t->c };
        for (int p = 0; p < 3; ++p) {
            if (!found) {
                out_info->min_x = out_info->max_x = pts[p].x;
                out_info->min_y = out_info->max_y = pts[p].y;
                out_info->min_z = out_info->max_z = pts[p].z;
                found = 1;
            } else {
                if (pts[p].x < out_info->min_x) out_info->min_x = pts[p].x;
                if (pts[p].x > out_info->max_x) out_info->max_x = pts[p].x;
                if (pts[p].y < out_info->min_y) out_info->min_y = pts[p].y;
                if (pts[p].y > out_info->max_y) out_info->max_y = pts[p].y;
                if (pts[p].z < out_info->min_z) out_info->min_z = pts[p].z;
                if (pts[p].z > out_info->max_z) out_info->max_z = pts[p].z;
            }
        }
        out_info->active_tris++;
    }

    if (!found) return -1;
    double cx = 0.5 * ((double)out_info->min_x + (double)out_info->max_x);
    double cy = 0.5 * ((double)out_info->min_y + (double)out_info->max_y);
    double cz = 0.5 * ((double)out_info->min_z + (double)out_info->max_z);
    if (sc_ext_f64_to_f32_checked(cx, &out_info->center_x) != 0 ||
        sc_ext_f64_to_f32_checked(cy, &out_info->center_y) != 0 ||
        sc_ext_f64_to_f32_checked(cz, &out_info->center_z) != 0) {
        return -1;
    }
    return 0;
}

int sc_ext_translate_active(SculptScene *scene, float dx, float dy, float dz) {
    if (!sc_ext_is_valid_scene(scene) || scene->count == 0) return -1;
    if (!isfinite(dx) || !isfinite(dy) || !isfinite(dz)) return -1;
    if (sculpt_checkpoint(scene) != 0) return -1;
    return sc_ext_translate_internal(scene, dx, dy, dz);
}

int sc_ext_scale_around_center(SculptScene *scene, float sx, float sy, float sz) {
    if (!sc_ext_is_valid_scene(scene) || scene->count == 0) return -1;
    if (!isfinite(sx) || !isfinite(sy) || !isfinite(sz)) return -1;
    if (fabsf(sx) < 1e-5f || fabsf(sy) < 1e-5f || fabsf(sz) < 1e-5f) return -1;

    SculptBoundsInfo info;
    if (sc_ext_compute_bounds(scene, &info) != 0 || info.active_tris == 0) return -1;
    if (sculpt_checkpoint(scene) != 0) return -1;

    double cx = (double)info.center_x;
    double cy = (double)info.center_y;
    double cz = (double)info.center_z;

    for (size_t i = 0; i < scene->count; ++i) {
        if (!scene->tris[i].active) continue;
        SculptTri *t = &scene->tris[i];
        double ax = cx + ((double)t->a.x - cx) * (double)sx;
        double ay = cy + ((double)t->a.y - cy) * (double)sy;
        double az = cz + ((double)t->a.z - cz) * (double)sz;

        double bx = cx + ((double)t->b.x - cx) * (double)sx;
        double by = cy + ((double)t->b.y - cy) * (double)sy;
        double bz = cz + ((double)t->b.z - cz) * (double)sz;

        double ex = cx + ((double)t->c.x - cx) * (double)sx;
        double ey = cy + ((double)t->c.y - cy) * (double)sy;
        double ez = cz + ((double)t->c.z - cz) * (double)sz;

        if (sc_ext_f64_to_f32_checked(ax, &t->a.x) != 0 ||
            sc_ext_f64_to_f32_checked(ay, &t->a.y) != 0 ||
            sc_ext_f64_to_f32_checked(az, &t->a.z) != 0 ||
            sc_ext_f64_to_f32_checked(bx, &t->b.x) != 0 ||
            sc_ext_f64_to_f32_checked(by, &t->b.y) != 0 ||
            sc_ext_f64_to_f32_checked(bz, &t->b.z) != 0 ||
            sc_ext_f64_to_f32_checked(ex, &t->c.x) != 0 ||
            sc_ext_f64_to_f32_checked(ey, &t->c.y) != 0 ||
            sc_ext_f64_to_f32_checked(ez, &t->c.z) != 0) {
            (void)sculpt_undo(scene);
            return -1;
        }
    }
    return 0;
}

int sc_ext_mirror_x_safe(SculptScene *scene, float plane_x) {
    if (!sc_ext_is_valid_scene(scene) || scene->count == 0) return -1;
    if (!isfinite(plane_x)) return -1;
    if (sc_ext_compute_bounds(scene, &(SculptBoundsInfo){0}) != 0) return -1;
    if (sculpt_checkpoint(scene) != 0) return -1;

    size_t original_count = scene->count;
    for (size_t i = 0; i < original_count; ++i) {
        if (!scene->tris[i].active) continue;
        SculptVec3 ma = scene->tris[i].a;
        SculptVec3 mb = scene->tris[i].b;
        SculptVec3 mc = scene->tris[i].c;

        if (sc_ext_f64_to_f32_checked(2.0 * (double)plane_x - (double)ma.x, &ma.x) != 0 ||
            sc_ext_f64_to_f32_checked(2.0 * (double)plane_x - (double)mb.x, &mb.x) != 0 ||
            sc_ext_f64_to_f32_checked(2.0 * (double)plane_x - (double)mc.x, &mc.x) != 0 ||
            sc_ext_append_tri(scene, ma, mc, mb, 1) != 0) {
            (void)sculpt_undo(scene);
            return -1;
        }
    }
    return 0;
}

static int sc_ext_rot2d_safe(SculptVec3 p, double c, double s, int axis_mode, SculptVec3 *out) {
    double r0, r1;
    if (axis_mode == 0) {
        r0 = c * (double)p.x - s * (double)p.y;
        r1 = s * (double)p.x + c * (double)p.y;
        *out = p;
        return (sc_ext_f64_to_f32_checked(r0, &out->x) == 0 &&
                sc_ext_f64_to_f32_checked(r1, &out->y) == 0) ? 0 : -1;
    } else {
        r0 = c * (double)p.x - s * (double)p.z;
        r1 = s * (double)p.x + c * (double)p.z;
        *out = p;
        return (sc_ext_f64_to_f32_checked(r0, &out->x) == 0 &&
                sc_ext_f64_to_f32_checked(r1, &out->z) == 0) ? 0 : -1;
    }
}

int sc_ext_rotate_xy(SculptScene *scene, float angle_rad) {
    if (!sc_ext_is_valid_scene(scene) || scene->count == 0 || !isfinite(angle_rad)) return -1;
    if (sc_ext_compute_bounds(scene, &(SculptBoundsInfo){0}) != 0) return -1;
    if (sculpt_checkpoint(scene) != 0) return -1;

    double c = cos((double)angle_rad);
    double s = sin((double)angle_rad);
    for (size_t i = 0; i < scene->count; ++i) {
        if (!scene->tris[i].active) continue;
        SculptTri *t = &scene->tris[i];
        if (sc_ext_rot2d_safe(t->a, c, s, 0, &t->a) != 0 ||
            sc_ext_rot2d_safe(t->b, c, s, 0, &t->b) != 0 ||
            sc_ext_rot2d_safe(t->c, c, s, 0, &t->c) != 0) {
            (void)sculpt_undo(scene);
            return -1;
        }
    }
    return sc_ext_scene_all_finite(scene) ? 0 : -1;
}

int sc_ext_rotate_xz(SculptScene *scene, float angle_rad) {
    if (!sc_ext_is_valid_scene(scene) || scene->count == 0 || !isfinite(angle_rad)) return -1;
    if (sc_ext_compute_bounds(scene, &(SculptBoundsInfo){0}) != 0) return -1;
    if (sculpt_checkpoint(scene) != 0) return -1;

    double c = cos((double)angle_rad);
    double s = sin((double)angle_rad);
    for (size_t i = 0; i < scene->count; ++i) {
        if (!scene->tris[i].active) continue;
        SculptTri *t = &scene->tris[i];
        if (sc_ext_rot2d_safe(t->a, c, s, 1, &t->a) != 0 ||
            sc_ext_rot2d_safe(t->b, c, s, 1, &t->b) != 0 ||
            sc_ext_rot2d_safe(t->c, c, s, 1, &t->c) != 0) {
            (void)sculpt_undo(scene);
            return -1;
        }
    }
    return sc_ext_scene_all_finite(scene) ? 0 : -1;
}

int sc_ext_center_on_origin(SculptScene *scene) {
    SculptBoundsInfo info;
    if (sc_ext_compute_bounds(scene, &info) != 0 || info.active_tris == 0) return -1;
    if (sculpt_checkpoint(scene) != 0) return -1;
    return sc_ext_translate_internal(scene, -info.center_x, -info.center_y, -info.center_z);
}

static int sc_ext_snap_val_safe(float v, float step, float *out_val) {
    double q = (double)v / (double)step;
    if (!isfinite(q)) return -1;
    double r = round(q) * (double)step;
    return sc_ext_f64_to_f32_checked(r, out_val);
}

int sc_ext_snap_grid(SculptScene *scene, float grid_size) {
    if (!sc_ext_is_valid_scene(scene) || scene->count == 0) return -1;
    if (!isfinite(grid_size) || grid_size <= 1e-4f) return -1;
    if (sc_ext_compute_bounds(scene, &(SculptBoundsInfo){0}) != 0) return -1;
    if (sculpt_checkpoint(scene) != 0) return -1;

    for (size_t i = 0; i < scene->count; ++i) {
        if (!scene->tris[i].active) continue;
        SculptTri *t = &scene->tris[i];
        if (sc_ext_snap_val_safe(t->a.x, grid_size, &t->a.x) != 0 ||
            sc_ext_snap_val_safe(t->a.y, grid_size, &t->a.y) != 0 ||
            sc_ext_snap_val_safe(t->a.z, grid_size, &t->a.z) != 0 ||
            sc_ext_snap_val_safe(t->b.x, grid_size, &t->b.x) != 0 ||
            sc_ext_snap_val_safe(t->b.y, grid_size, &t->b.y) != 0 ||
            sc_ext_snap_val_safe(t->b.z, grid_size, &t->b.z) != 0 ||
            sc_ext_snap_val_safe(t->c.x, grid_size, &t->c.x) != 0 ||
            sc_ext_snap_val_safe(t->c.y, grid_size, &t->c.y) != 0 ||
            sc_ext_snap_val_safe(t->c.z, grid_size, &t->c.z) != 0) {
            (void)sculpt_undo(scene);
            return -1;
        }
    }
    return 0;
}
