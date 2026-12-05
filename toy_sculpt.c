#include "toy_sculpt.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static float clamp_float(float val, float lo, float hi) {
    if (val < lo) return lo;
    if (val > hi) return hi;
    return val;
}

static SculptBox normalize_box(SculptBox b) {
    if (b.min_x > b.max_x) { float t = b.min_x; b.min_x = b.max_x; b.max_x = t; }
    if (b.min_y > b.max_y) { float t = b.min_y; b.min_y = b.max_y; b.max_y = t; }
    if (b.min_z > b.max_z) { float t = b.min_z; b.min_z = b.max_z; b.max_z = t; }
    return b;
}

static int ensure_capacity(SculptScene *scene, size_t needed) {
    if (!scene) return -1;
    if (needed <= scene->capacity) {
        return 0;
    }
    size_t new_cap = scene->capacity ? scene->capacity * 2 : 64;
    while (new_cap < needed) {
        if (new_cap > (size_t)-1 / 2) {
            return -1;
        }
        new_cap *= 2;
    }
    SculptTri *grown = (SculptTri *)realloc(scene->tris, new_cap * sizeof(SculptTri));
    if (!grown) {
        return -1;
    }
    scene->tris = grown;
    scene->capacity = new_cap;
    return 0;
}

static int push_tri(SculptScene *scene, SculptVec3 a, SculptVec3 b, SculptVec3 c) {
    if (!scene) return -1;
    if (ensure_capacity(scene, scene->count + 1) != 0) {
        return -1;
    }
    scene->tris[scene->count].a = a;
    scene->tris[scene->count].b = b;
    scene->tris[scene->count].c = c;
    scene->tris[scene->count].active = 1;
    scene->count++;
    return 0;
}

static int emit_box_tris(SculptScene *scene, SculptBox raw_box) {
    if (!scene) return -1;
    SculptBox box = normalize_box(raw_box);
    float x0 = box.min_x, x1 = box.max_x;
    float y0 = box.min_y, y1 = box.max_y;
    float z0 = box.min_z, z1 = box.max_z;

    SculptVec3 p000 = {x0, y0, z0}, p100 = {x1, y0, z0};
    SculptVec3 p110 = {x1, y1, z0}, p010 = {x0, y1, z0};
    SculptVec3 p001 = {x0, y0, z1}, p101 = {x1, y0, z1};
    SculptVec3 p111 = {x1, y1, z1}, p011 = {x0, y1, z1};

    if (push_tri(scene, p001, p101, p111) || push_tri(scene, p001, p111, p011)) return -1;
    if (push_tri(scene, p100, p000, p010) || push_tri(scene, p100, p010, p110)) return -1;
    if (push_tri(scene, p000, p001, p011) || push_tri(scene, p000, p011, p010)) return -1;
    if (push_tri(scene, p101, p100, p110) || push_tri(scene, p101, p110, p111)) return -1;
    if (push_tri(scene, p011, p111, p110) || push_tri(scene, p011, p110, p010)) return -1;
    if (push_tri(scene, p000, p100, p101) || push_tri(scene, p000, p101, p001)) return -1;

    return 0;
}

static int point_inside_box(SculptVec3 p, SculptBox box) {
    return (p.x >= box.min_x && p.x <= box.max_x) &&
           (p.y >= box.min_y && p.y <= box.max_y) &&
           (p.z >= box.min_z && p.z <= box.max_z);
}

static int tri_inside_box(SculptTri t, SculptBox raw_box) {
    SculptBox box = normalize_box(raw_box);
    SculptVec3 cen = {
        (t.a.x + t.b.x + t.c.x) / 3.0f,
        (t.a.y + t.b.y + t.c.y) / 3.0f,
        (t.a.z + t.b.z + t.c.z) / 3.0f
    };
    if (point_inside_box(cen, box)) {
        return 1;
    }
    int inside_verts = point_inside_box(t.a, box) +
                       point_inside_box(t.b, box) +
                       point_inside_box(t.c, box);
    return inside_verts >= 2;
}

static SculptVec3 relax_vertex(SculptVec3 v, SculptVec3 center, float amount) {
    float safe_amt = clamp_float(amount, 0.0f, 0.45f);
    SculptVec3 out;
    out.x = v.x + (center.x - v.x) * safe_amt;
    out.y = v.y + (center.y - v.y) * safe_amt;
    out.z = v.z + (center.z - v.z) * safe_amt;
    return out;
}

int sculpt_scene_init(SculptScene *scene, size_t initial_cap) {
    if (!scene) return -1;
    memset(scene, 0, sizeof(*scene));
    if (initial_cap > 0) {
        scene->tris = (SculptTri *)malloc(initial_cap * sizeof(SculptTri));
        if (!scene->tris) return -1;
        scene->capacity = initial_cap;
    }
    scene->cube_mode = SCULPT_MODE_ADD;
    scene->material = SCULPT_MAT_WOOD;
    scene->smooth_strength = 0.12f;
    SculptBox starter = {-0.5f, 0.5f, -0.5f, 0.5f, -0.5f, 0.5f};
    scene->last_box = starter;
    scene->cube = starter;
    return 0;
}

void sculpt_scene_free(SculptScene *scene) {
    if (!scene) return;
    free(scene->tris);
    free(scene->prev_tris);
    memset(scene, 0, sizeof(*scene));
}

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
    if (scene->prev_count > 0) {
        if (ensure_capacity(scene, scene->prev_count) != 0) return -1;
        memcpy(scene->tris, scene->prev_tris, scene->prev_count * sizeof(SculptTri));
    }
    scene->count = scene->prev_count;
    return 0;
}

int sculpt_clear(SculptScene *scene) {
    if (!scene) return -1;
    if (sculpt_checkpoint(scene) != 0) return -1;
    scene->count = 0;
    return 0;
}

int sculpt_reset(SculptScene *scene) {
    if (!scene) return -1;
    if (sculpt_clear(scene) != 0) return -1;
    scene->cube_mode = SCULPT_MODE_ADD;
    scene->material = SCULPT_MAT_WOOD;
    SculptBox starter = {-0.5f, 0.5f, -0.5f, 0.5f, -0.5f, 0.5f};
    scene->last_box = starter;
    scene->cube = starter;
    return emit_box_tris(scene, starter);
}

int sculpt_spawn_starter(SculptScene *scene) {
    if (!scene) return -1;
    SculptBox ready_block = {-0.5f, 0.5f, -0.5f, 0.5f, -0.5f, 0.5f};
    return sculpt_add_box(scene, ready_block);
}

size_t sculpt_active_count(const SculptScene *scene) {
    if (!scene || !scene->tris) return 0;
    size_t active = 0;
    for (size_t i = 0; i < scene->count; ++i) {
        if (scene->tris[i].active) {
            active++;
        }
    }
    return active;
}

const char *sculpt_material_name(SculptMaterial mat) {
    switch (mat) {
        case SCULPT_MAT_STONE: return "STONE";
        case SCULPT_MAT_WOOD:
        default:               return "WOOD";
    }
}

void sculpt_set_material(SculptScene *scene, SculptMaterial mat) {
    if (!scene) return;
    if (mat == SCULPT_MAT_WOOD || mat == SCULPT_MAT_STONE) {
        scene->material = mat;
    }
}

void sculpt_toggle_material(SculptScene *scene) {
    if (!scene) return;
    scene->material = (scene->material == SCULPT_MAT_WOOD) ? SCULPT_MAT_STONE : SCULPT_MAT_WOOD;
}

void sculpt_print_status(const SculptScene *scene) {
    if (!scene) return;
    const char *mode_name = (scene->cube_mode == SCULPT_MODE_ERASE) ? "ERASE" : "ADD";
    printf("[Status] active=%zu / total=%zu | mat=%s | mode=%s | undo_ready=%s\n",
           sculpt_active_count(scene),
           scene->count,
           sculpt_material_name(scene->material),
           mode_name,
           scene->has_prev ? "yes" : "no");
}

void sculpt_set_cube_mode(SculptScene *scene, SculptCubeMode mode) {
    if (!scene) return;
    if (mode == SCULPT_MODE_ADD || mode == SCULPT_MODE_ERASE) {
        scene->cube_mode = mode;
    }
}

void sculpt_set_cube_box(SculptScene *scene, SculptBox box) {
    if (!scene) return;
    scene->cube = normalize_box(box);
}

int sculpt_add_box(SculptScene *scene, SculptBox box) {
    if (!scene) return -1;
    if (sculpt_checkpoint(scene) != 0) return -1;
    SculptBox norm = normalize_box(box);
    scene->last_box = norm;
    return emit_box_tris(scene, norm);
}

int sculpt_clone_box(SculptScene *scene, SculptBox src, float dx, float dy, float dz) {
    if (!scene) return -1;
    SculptBox norm_src = normalize_box(src);
    SculptBox moved = {
        norm_src.min_x + dx, norm_src.max_x + dx,
        norm_src.min_y + dy, norm_src.max_y + dy,
        norm_src.min_z + dz, norm_src.max_z + dz
    };
    return sculpt_add_box(scene, moved);
}

size_t sculpt_apply_cube(SculptScene *scene) {
    if (!scene) return 0;
    if (sculpt_checkpoint(scene) != 0) return 0;

    if (scene->cube_mode == SCULPT_MODE_ADD) {
        if (emit_box_tris(scene, scene->cube) == 0) {
            scene->last_box = normalize_box(scene->cube);
            return 12;
        }
        return 0;
    }

    size_t erased = 0;
    for (size_t i = 0; i < scene->count; ++i) {
        if (scene->tris[i].active && tri_inside_box(scene->tris[i], scene->cube)) {
            scene->tris[i].active = 0;
            erased++;
        }
    }
    return erased;
}

void sculpt_smooth_step(SculptScene *scene, float amount) {
    if (!scene || scene->count == 0 || !scene->tris) return;
    if (sculpt_checkpoint(scene) != 0) return;

    SculptVec3 sum = {0.0f, 0.0f, 0.0f};
    size_t active_tris = 0;
    for (size_t i = 0; i < scene->count; ++i) {
        if (!scene->tris[i].active) continue;
        sum.x += (scene->tris[i].a.x + scene->tris[i].b.x + scene->tris[i].c.x) / 3.0f;
        sum.y += (scene->tris[i].a.y + scene->tris[i].b.y + scene->tris[i].c.y) / 3.0f;
        sum.z += (scene->tris[i].a.z + scene->tris[i].b.z + scene->tris[i].c.z) / 3.0f;
        active_tris++;
    }
    if (active_tris == 0) return;

    SculptVec3 center = {
        sum.x / (float)active_tris,
        sum.y / (float)active_tris,
        sum.z / (float)active_tris
    };

    for (size_t i = 0; i < scene->count; ++i) {
        if (!scene->tris[i].active) continue;
        scene->tris[i].a = relax_vertex(scene->tris[i].a, center, amount);
        scene->tris[i].b = relax_vertex(scene->tris[i].b, center, amount);
        scene->tris[i].c = relax_vertex(scene->tris[i].c, center, amount);
    }
}


int sculpt_spawn_ring(SculptScene *scene, int segments, float radius, float piece_size) {
    if (!scene) return -1;
    if (segments < 3) segments = 8;
    if (segments > 64) segments = 64;
    if (radius <= 0.05f) radius = 1.2f;
    if (piece_size <= 0.02f) piece_size = 0.28f;

    if (sculpt_checkpoint(scene) != 0) return -1;
    float half = piece_size * 0.5f;
    for (int i = 0; i < segments; ++i) {
        float angle = (2.0f * 3.14159265f * (float)i) / (float)segments;
        float cx = cosf(angle) * radius;
        float cy = sinf(angle) * radius;
        SculptBox seg = {cx - half, cx + half, cy - half, cy + half, -half, half};
        scene->last_box = seg;
        if (emit_box_tris(scene, seg) != 0) {
            return -1;
        }
    }
    return 0;
}

int sculpt_pull_chunk(SculptScene *scene, float dx, float dy, float dz) {
    if (!scene) return -1;
    SculptBox moved = {
        scene->last_box.min_x + dx, scene->last_box.max_x + dx,
        scene->last_box.min_y + dy, scene->last_box.max_y + dy,
        scene->last_box.min_z + dz, scene->last_box.max_z + dz
    };
    return sculpt_add_box(scene, moved);
}

size_t sculpt_pop_chunk(SculptScene *scene) {
    if (!scene || scene->count == 0 || !scene->tris) return 0;
    if (sculpt_checkpoint(scene) != 0) return 0;

    size_t start = (scene->count >= 12) ? (scene->count - 12) : 0;
    size_t removed = 0;
    for (size_t i = scene->count; i > start; --i) {
        if (scene->tris[i - 1].active) {
            scene->tris[i - 1].active = 0;
            removed++;
        }
    }
    return removed;
}


int sculpt_slice_layers(SculptScene *scene, SculptBox raw_box, int layers, float gap) {
    if (!scene) return -1;
    if (layers < 2) layers = 2;
    if (layers > 256) layers = 256;
    if (gap < 0.0f) gap = 0.0f;
    if (gap > 0.2f) gap = 0.2f;

    if (sculpt_checkpoint(scene) != 0) return -1;

    SculptBox box = normalize_box(raw_box);
    float total_h = box.max_y - box.min_y;
    if (total_h < 0.001f) total_h = 1.0f;

    float total_gap = gap * (float)(layers - 1);
    float usable_h = total_h - total_gap;
    if (usable_h < 0.01f * (float)layers) {
        gap = 0.0f;
        usable_h = total_h;
    }

    float sheet_h = usable_h / (float)layers;
    float cur_y = box.min_y;

    for (int i = 0; i < layers; ++i) {
        SculptBox sheet = {
            box.min_x, box.max_x,
            cur_y, cur_y + sheet_h,
            box.min_z, box.max_z
        };
        scene->last_box = sheet;
        if (emit_box_tris(scene, sheet) != 0) {
            return -1;
        }
        cur_y += sheet_h + gap;
    }
    return 0;
}

int sculpt_new_scene(SculptScene *scene) {
    if (!scene) return -1;
    if (sculpt_clear(scene) != 0) return -1;
    scene->cube_mode = SCULPT_MODE_ADD;
    SculptBox fresh_cube = {-0.5f, 0.5f, -0.5f, 0.5f, -0.5f, 0.5f};
    scene->cube = fresh_cube;
    scene->last_box = fresh_cube;
    return emit_box_tris(scene, fresh_cube);
}
SculptShortcut sculpt_map_char(char ch) {
    if (ch >= 'A' && ch <= 'Z') {
        ch = (char)(ch - 'A' + 'a');
    }
    switch (ch) {
        case 'c': return SCULPT_KEY_CLONE;
        case 'a':
        case 'd': return SCULPT_KEY_ATTACH_ADD;
        case 'r': return SCULPT_KEY_ERASE_CUBE;
        case 's': return SCULPT_KEY_SMOOTH;
        case 'u': return SCULPT_KEY_UNDO;
        case 'x':
        case '0': return SCULPT_KEY_SAFE_RESET;
        case 'b':
        case '1': return SCULPT_KEY_STARTER;
        case '?':
        case 'i': return SCULPT_KEY_STATUS;
        case 'm':
        case 't': return SCULPT_KEY_TOGGLE_MAT;
        case 'o': return SCULPT_KEY_RING;
        case 'p': return SCULPT_KEY_PULL_CHUNK;
        case 'k': return SCULPT_KEY_POP_CHUNK;
        case 'l': return SCULPT_KEY_SLICE_LAYERS;
        case 'n': return SCULPT_KEY_NEW_SCENE;
        default:  return SCULPT_KEY_NONE;
    }
}

int sculpt_handle_shortcut(SculptScene *scene, SculptShortcut key) {
    if (!scene) return -1;
    switch (key) {
        case SCULPT_KEY_CLONE:
            return sculpt_clone_box(scene, scene->last_box, 0.65f, 0.0f, 0.0f);
        case SCULPT_KEY_ATTACH_ADD:
            sculpt_set_cube_mode(scene, SCULPT_MODE_ADD);
            return sculpt_add_box(scene, scene->cube);
        case SCULPT_KEY_ERASE_CUBE:
            sculpt_set_cube_mode(scene, SCULPT_MODE_ERASE);
            (void)sculpt_apply_cube(scene);
            return 0;
        case SCULPT_KEY_SMOOTH:
            sculpt_smooth_step(scene, scene->smooth_strength);
            return 0;
        case SCULPT_KEY_UNDO:
            return sculpt_undo(scene);
        case SCULPT_KEY_SAFE_RESET:
            return sculpt_reset(scene);
        case SCULPT_KEY_STARTER:
            return sculpt_spawn_starter(scene);
        case SCULPT_KEY_STATUS:
            sculpt_print_status(scene);
            return 0;
        case SCULPT_KEY_TOGGLE_MAT:
            sculpt_toggle_material(scene);
            return 0;
        case SCULPT_KEY_RING:
            return sculpt_spawn_ring(scene, 8, 1.2f, 0.28f);
        case SCULPT_KEY_PULL_CHUNK:
            return sculpt_pull_chunk(scene, 0.45f, 0.20f, 0.0f);
        case SCULPT_KEY_POP_CHUNK:
            (void)sculpt_pop_chunk(scene);
            return 0;
        case SCULPT_KEY_SLICE_LAYERS:
            return sculpt_slice_layers(scene, scene->cube, 12, 0.01f);
        case SCULPT_KEY_NEW_SCENE:
            return sculpt_new_scene(scene);
        case SCULPT_KEY_NONE:
        default:
            return 0;
    }
}

int sculpt_handle_char(SculptScene *scene, char ch) {
    if (!scene) return -1;
    return sculpt_handle_shortcut(scene, sculpt_map_char(ch));
}

void sculpt_run_tutorial_35s(SculptScene *scene) {
    if (!scene) return;

    SculptBox torso = {-1.0f, 1.0f, -0.4f, 0.4f, -0.5f, 0.5f};
    SculptBox neck  = { 0.6f, 1.2f,  0.2f, 1.0f, -0.3f, 0.3f};
    sculpt_add_box(scene, torso);
    sculpt_add_box(scene, neck);
    printf("[0-10s] Step 1: Simple blocks placed (doesn't have to be perfect yet!).\n");

    SculptBox head_src = {0.9f, 1.6f, 0.8f, 1.3f, -0.25f, 0.25f};
    sculpt_clone_box(scene, head_src, 0.0f, 0.0f, 0.0f);
    printf("[10-20s] Step 2: Cloned & attached a new block onto the form.\n");

    sculpt_smooth_step(scene, scene->smooth_strength);
    printf("[20-30s] Step 3: Applied gentle smooth step.\n");

    SculptBox eraser_tip = {1.35f, 1.65f, 1.05f, 1.35f, -0.3f, 0.3f};
    sculpt_set_cube_mode(scene, SCULPT_MODE_ERASE);
    sculpt_set_cube_box(scene, eraser_tip);
    size_t carved = sculpt_apply_cube(scene);
    printf("[30-40s] Step 4: Eraser cube trimmed %zu triangles (safe reset/undo ready).\n", carved);
}

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static SculptVec3 sc_sub(SculptVec3 a, SculptVec3 b) {
    SculptVec3 r = {a.x - b.x, a.y - b.y, a.z - b.z};
    return r;
}

static SculptVec3 sc_cross(SculptVec3 a, SculptVec3 b) {
    SculptVec3 r = {
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x
    };
    return r;
}

static float sc_len(SculptVec3 v) {
    return sqrtf(v.x * v.x + v.y * v.y + v.z * v.z);
}

static float sc_tri_area(SculptTri t) {
    SculptVec3 e1 = sc_sub(t.b, t.a);
    SculptVec3 e2 = sc_sub(t.c, t.a);
    return 0.5f * sc_len(sc_cross(e1, e2));
}

static int sc_ensure_capacity(SculptScene *scene, size_t needed) {
    if (!scene) return -1;
    if (needed <= scene->capacity) return 0;

    size_t next_cap = scene->capacity > 0 ? scene->capacity : 64;
    while (next_cap < needed) {
        if (next_cap > (size_t)-1 / 2) return -1;
        next_cap *= 2;
    }

    SculptTri *grown = (SculptTri *)realloc(scene->tris, next_cap * sizeof(SculptTri));
    if (!grown) return -1;

    scene->tris = grown;
    scene->capacity = next_cap;
    return 0;
}

static int sc_append_tri(SculptScene *scene, SculptVec3 a, SculptVec3 b, SculptVec3 c, int active) {
    if (!scene) return -1;
    if (sc_ensure_capacity(scene, scene->count + 1) != 0) return -1;

    scene->tris[scene->count].a = a;
    scene->tris[scene->count].b = b;
    scene->tris[scene->count].c = c;
    scene->tris[scene->count].active = active ? 1 : 0;
    scene->count++;
    return 0;
}

int sculpt_compute_bounds(const SculptScene *scene, SculptBox *out_box) {
    if (!scene || !out_box || !scene->tris || scene->count == 0) return -1;

    int any_active = 0;
    for (size_t i = 0; i < scene->count; ++i) {
        if (scene->tris[i].active) { any_active = 1; break; }
    }

    int found = 0;
    SculptBox b = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};

    for (size_t i = 0; i < scene->count; ++i) {
        if (any_active && !scene->tris[i].active) continue;
        const SculptVec3 pts[3] = {scene->tris[i].a, scene->tris[i].b, scene->tris[i].c};
        for (int p = 0; p < 3; ++p) {
            if (!found) {
                b.min_x = b.max_x = pts[p].x;
                b.min_y = b.max_y = pts[p].y;
                b.min_z = b.max_z = pts[p].z;
                found = 1;
            } else {
                if (pts[p].x < b.min_x) b.min_x = pts[p].x;
                if (pts[p].x > b.max_x) b.max_x = pts[p].x;
                if (pts[p].y < b.min_y) b.min_y = pts[p].y;
                if (pts[p].y > b.max_y) b.max_y = pts[p].y;
                if (pts[p].z < b.min_z) b.min_z = pts[p].z;
                if (pts[p].z > b.max_z) b.max_z = pts[p].z;
            }
        }
    }

    if (!found) return -1;
    *out_box = b;
    return 0;
}

float sculpt_surface_area(const SculptScene *scene) {
    if (!scene || !scene->tris || scene->count == 0) return 0.0f;

    float total = 0.0f;
    for (size_t i = 0; i < scene->count; ++i) {
        if (scene->tris[i].active) {
            total += sc_tri_area(scene->tris[i]);
        }
    }
    return total;
}

int sculpt_translate_active(SculptScene *scene, float dx, float dy, float dz) {
    if (!scene || !scene->tris || scene->count == 0) return -1;
    if (sculpt_checkpoint(scene) != 0) return -1;

    for (size_t i = 0; i < scene->count; ++i) {
        if (!scene->tris[i].active) continue;
        scene->tris[i].a.x += dx; scene->tris[i].a.y += dy; scene->tris[i].a.z += dz;
        scene->tris[i].b.x += dx; scene->tris[i].b.y += dy; scene->tris[i].b.z += dz;
        scene->tris[i].c.x += dx; scene->tris[i].c.y += dy; scene->tris[i].c.z += dz;
    }

    scene->last_box.min_x += dx; scene->last_box.max_x += dx;
    scene->last_box.min_y += dy; scene->last_box.max_y += dy;
    scene->last_box.min_z += dz; scene->last_box.max_z += dz;
    return 0;
}

int sculpt_scale_active(SculptScene *scene, float sx, float sy, float sz) {
    if (!scene || !scene->tris || scene->count == 0) return -1;
    if (fabsf(sx) < 1e-5f || fabsf(sy) < 1e-5f || fabsf(sz) < 1e-5f) return -1;

    SculptBox bounds;
    if (sculpt_compute_bounds(scene, &bounds) != 0) return -1;
    if (sculpt_checkpoint(scene) != 0) return -1;

    float cx = 0.5f * (bounds.min_x + bounds.max_x);
    float cy = 0.5f * (bounds.min_y + bounds.max_y);
    float cz = 0.5f * (bounds.min_z + bounds.max_z);

    for (size_t i = 0; i < scene->count; ++i) {
        if (!scene->tris[i].active) continue;
        SculptTri *t = &scene->tris[i];
        t->a.x = cx + (t->a.x - cx) * sx;
        t->a.y = cy + (t->a.y - cy) * sy;
        t->a.z = cz + (t->a.z - cz) * sz;

        t->b.x = cx + (t->b.x - cx) * sx;
        t->b.y = cy + (t->b.y - cy) * sy;
        t->b.z = cz + (t->b.z - cz) * sz;

        t->c.x = cx + (t->c.x - cx) * sx;
        t->c.y = cy + (t->c.y - cy) * sy;
        t->c.z = cz + (t->c.z - cz) * sz;
    }
    return 0;
}

int sculpt_mirror_x(SculptScene *scene, float plane_x) {
    if (!scene || !scene->tris || scene->count == 0) return -1;
    size_t original_count = scene->count;
    if (original_count == 0) return -1;
    if (sculpt_checkpoint(scene) != 0) return -1;

    for (size_t i = 0; i < original_count; ++i) {
        if (!scene->tris[i].active) continue;
        SculptVec3 ma = scene->tris[i].a;
        SculptVec3 mb = scene->tris[i].b;
        SculptVec3 mc = scene->tris[i].c;

        ma.x = 2.0f * plane_x - ma.x;
        mb.x = 2.0f * plane_x - mb.x;
        mc.x = 2.0f * plane_x - mc.x;

        /* Flip winding order (swap b and c) to preserve outward normals */
        if (sc_append_tri(scene, ma, mc, mb, 1) != 0) {
            return -1;
        }
    }
    return 0;
}

int sculpt_spawn_grid(SculptScene *scene, int rows, int cols, float cell_size, float spacing) {
    if (!scene) return -1;
    if (rows < 1) rows = 1;
    if (rows > 32) rows = 32;
    if (cols < 1) cols = 1;
    if (cols > 32) cols = 32;
    if (cell_size <= 0.02f) cell_size = 0.25f;
    if (spacing < 0.0f) spacing = 0.0f;

    if (sculpt_checkpoint(scene) != 0) return -1;

    float step = cell_size + spacing;
    float half = 0.5f * cell_size;

    for (int r = 0; r < rows; ++r) {
        for (int c = 0; c < cols; ++c) {
            float x = (float)c * step;
            float z = (float)r * step;
            SculptBox box = {x - half, x + half, -half, half, z - half, z + half};
            scene->last_box = box;
            if (sculpt_add_box(scene, box) != 0) return -1;
        }
    }
    return 0;
}

int sculpt_spawn_stairs(SculptScene *scene, int steps, float width, float step_h, float step_d) {
    if (!scene) return -1;
    if (steps < 1) steps = 1;
    if (steps > 64) steps = 64;
    if (width <= 0.05f) width = 1.0f;
    if (step_h <= 0.02f) step_h = 0.2f;
    if (step_d <= 0.02f) step_d = 0.3f;

    if (sculpt_checkpoint(scene) != 0) return -1;

    float half_w = 0.5f * width;
    for (int i = 0; i < steps; ++i) {
        float top_y = (float)(i + 1) * step_h;
        float z_max = -((float)i * step_d);
        float z_min = z_max - step_d;
        SculptBox step_box = {-half_w, half_w, 0.0f, top_y, z_min, z_max};
        scene->last_box = step_box;
        if (sculpt_add_box(scene, step_box) != 0) return -1;
    }
    return 0;
}

int sculpt_spawn_pillar(SculptScene *scene, int segments, float radius, float height, int rings) {
    if (!scene) return -1;
    if (segments < 4) segments = 8;
    if (segments > 64) segments = 64;
    if (radius <= 0.05f) radius = 0.5f;
    if (height <= 0.05f) height = 2.0f;
    if (rings < 1) rings = 1;
    if (rings > 32) rings = 32;

    if (sculpt_checkpoint(scene) != 0) return -1;

    float ring_h = height / (float)rings;
    float seg_w = (2.0f * 3.14159265f * radius) / (float)segments;
    float half_t = 0.25f * seg_w;

    for (int r = 0; r < rings; ++r) {
        float y0 = (float)r * ring_h;
        float y1 = y0 + ring_h;
        for (int s = 0; s < segments; ++s) {
            float angle = (2.0f * 3.14159265f * (float)s) / (float)segments;
            float cx = cosf(angle) * radius;
            float cz = sinf(angle) * radius;
            SculptBox b = {cx - half_t, cx + half_t, y0, y1, cz - half_t, cz + half_t};
            scene->last_box = b;
            if (sculpt_add_box(scene, b) != 0) return -1;
        }
    }
    return 0;
}

static int sc_is_degenerate(SculptTri t) {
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
}

int sculpt_export_obj(const SculptScene *scene, const char *path) {
    if (!scene || !path || path[0] == '\0' || !scene->tris) return -1;

    FILE *fp = fopen(path, "w");
    if (!fp) return -1;

    fprintf(fp, "# toy_sculpt OBJ export\n");
    fprintf(fp, "g sculpt_mesh\n");

    size_t v_index = 1;
    for (size_t i = 0; i < scene->count; ++i) {
        if (!scene->tris[i].active) continue;
        const SculptTri *t = &scene->tris[i];
        fprintf(fp, "v %.6f %.6f %.6f\n", t->a.x, t->a.y, t->a.z);
        fprintf(fp, "v %.6f %.6f %.6f\n", t->b.x, t->b.y, t->b.z);
        fprintf(fp, "v %.6f %.6f %.6f\n", t->c.x, t->c.y, t->c.z);
        fprintf(fp, "f %zu %zu %zu\n", v_index, v_index + 1, v_index + 2);
        v_index += 3;
    }

    fclose(fp);
    return 0;
}

/* === GEMINI TANK EMBLEM (Thanks Google) === */
static int sc_push_quad_tri(SculptScene *scene, SculptVec3 a, SculptVec3 b, SculptVec3 c, SculptVec3 d) {
    if (sc_append_tri(scene, a, b, c, 1) != 0) return -1;
    if (sc_append_tri(scene, a, c, d, 1) != 0) return -1;
    return 0;
}

/* Bold, high-contrast 4-point Gemini emblem facing +Z */
static int sc_spawn_bold_gemini_front(SculptScene *scene, float cx, float cy, float face_z, float depth, float radius) {
    if (!scene || radius <= 0.0f || depth <= 0.0f) return -1;
    const int steps = 80;
    float z_back = face_z - 0.02f * radius;
    float z_front = face_z + depth;

    /* Raised backing plate so the emblem pops visually */
    SculptBox plate = {
        cx - radius * 1.15f, cx + radius * 1.15f,
        cy - radius * 1.15f, cy + radius * 1.15f,
        face_z - 0.01f * radius, face_z + depth * 0.25f
    };
    if (sculpt_add_box(scene, plate) != 0) return -1;

    for (int i = 0; i < steps; ++i) {
        float a0 = (2.0f * 3.14159265f * (float)i) / (float)steps;
        float a1 = (2.0f * 3.14159265f * (float)(i + 1)) / (float)steps;

        float c0 = cosf(4.0f * a0);
        float c1 = cosf(4.0f * a1);
        float r0 = radius * (0.18f + 0.82f * powf(0.5f + 0.5f * c0, 1.4f));
        float r1 = radius * (0.18f + 0.82f * powf(0.5f + 0.5f * c1, 1.4f));

        SculptVec3 f0 = { cx + r0 * cosf(a0), cy + r0 * sinf(a0), z_front };
        SculptVec3 f1 = { cx + r1 * cosf(a1), cy + r1 * sinf(a1), z_front };
        SculptVec3 b0 = { cx + r0 * cosf(a0), cy + r0 * sinf(a0), z_back };
        SculptVec3 b1 = { cx + r1 * cosf(a1), cy + r1 * sinf(a1), z_back };
        SculptVec3 fc = { cx, cy, z_front + depth * 0.15f };
        SculptVec3 bc = { cx, cy, z_back };

        if (sc_append_tri(scene, fc, f0, f1, 1) != 0) return -1;
        if (sc_append_tri(scene, bc, b1, b0, 1) != 0) return -1;
        if (sc_push_quad_tri(scene, f0, b0, b1, f1) != 0) return -1;
    }
    return 0;
}

int sculpt_spawn_tank_with_gemini(SculptScene *scene, float ox, float oy, float oz, float scale) {
    if (!scene || scale <= 0.0f) return -1;

    /* Treads */
    SculptBox left_tread = {
        ox - 0.90f * scale, ox - 0.52f * scale,
        oy + 0.00f * scale, oy + 0.48f * scale,
        oz - 1.15f * scale, oz + 1.15f * scale
    };
    SculptBox right_tread = {
        ox + 0.52f * scale, ox + 0.90f * scale,
        oy + 0.00f * scale, oy + 0.48f * scale,
        oz - 1.15f * scale, oz + 1.15f * scale
    };
    /* Hull */
    SculptBox hull = {
        ox - 0.58f * scale, ox + 0.58f * scale,
        oy + 0.24f * scale, oy + 0.82f * scale,
        oz - 1.05f * scale, oz + 1.05f * scale
    };
    /* Turret & barrel */
    SculptBox turret = {
        ox - 0.40f * scale, ox + 0.40f * scale,
        oy + 0.82f * scale, oy + 1.16f * scale,
        oz - 0.60f * scale, oz + 0.35f * scale
    };
    SculptBox barrel = {
        ox - 0.08f * scale, ox + 0.08f * scale,
        oy + 0.94f * scale, oy + 1.08f * scale,
        oz + 0.35f * scale, oz + 1.55f * scale
    };

    if (sculpt_add_box(scene, left_tread) != 0) return -1;
    if (sculpt_add_box(scene, right_tread) != 0) return -1;
    if (sculpt_add_box(scene, hull) != 0) return -1;
    if (sculpt_add_box(scene, turret) != 0) return -1;
    if (sculpt_add_box(scene, barrel) != 0) return -1;

    /* Prominent, high-relief Gemini emblem on front hull (+Z) */
    float ex = ox;
    float ey = oy + 0.54f * scale;
    float ez = oz + 1.05f * scale;
    if (sc_spawn_bold_gemini_front(scene, ex, ey, ez, 0.26f * scale, 0.46f * scale) != 0) {
        return -1;
    }

    printf("[PROMO] Thanks Google - Prominent Gemini emblem mounted on tank hull\n");
    return 0;
}
