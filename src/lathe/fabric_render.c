#define _POSIX_C_SOURCE 200809L
#include <math.h>
#include <pthread.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define MAX_RENDER_THREADS 32u

typedef enum {
    PROFILE_WAVE = 0,
    PROFILE_VASE = 1,
    PROFILE_SPOOL = 2
} ProfileKind;

typedef enum {
    WEAVE_CLASSIC = 0,
    WEAVE_TWILL = 1,
    WEAVE_RIB = 2
} WeaveStyle;

typedef struct {
    float r;
    float y;
} LatheProfilePoint;

typedef struct {
    float x, y, z;
} Vec3;

typedef struct {
    float u, v;
} Vec2;

typedef struct {
    uint32_t i0, i1, i2;
} TriIndices;

typedef struct {
    uint8_t *raw_buf;
    uint8_t *base;
    size_t capacity;
    size_t offset;
} Arena;

typedef struct {
    uint8_t *rgb;
    uint8_t *relief;
    uint32_t width;
    uint32_t height;
} FabricTexture;

typedef struct {
    float *zbuf;
    uint8_t *color;
    uint32_t width;
    uint32_t height;
} Framebuffer;

typedef struct {
    const Vec3 *positions;
    const Vec3 *normals;
    const float *cavity;
    const Vec2 *uvs;
    const TriIndices *tris;
    uint32_t vertex_count;
    uint32_t tri_count;
    double total_arc_length;
} LatheMesh;

typedef struct {
    const LatheMesh *mesh;
    const FabricTexture *tex;
    Framebuffer *fb;
    const Vec3 *cam_pos;
    const Vec3 *cam_nrm;
    Vec3 L;
    Vec3 H;
    Vec3 V;
    Vec3 light_tint;
    float spec_strength;
    float ao_strength;
    float weave_relief;
    int aa_mode;
    float cam_dist;
    float half_w;
    float half_h;
    float fov_scale;
    int32_t band_y0;
    int32_t band_y1;
    int status;
} BandWorkerArgs;

typedef struct RenderPool RenderPool;

typedef struct {
    RenderPool *pool;
    uint32_t tid;
} WorkerCtx;

struct RenderPool {
    pthread_mutex_t mtx;
    pthread_cond_t work_cond;
    pthread_cond_t done_cond;
    pthread_t spawned[MAX_RENDER_THREADS];
    WorkerCtx ctx[MAX_RENDER_THREADS];
    BandWorkerArgs args[MAX_RENDER_THREADS];
    uint8_t spawned_flag[MAX_RENDER_THREADS];
    uint32_t active_threads;
    uint32_t worker_count;
    uint32_t completed_workers;
    uint64_t epoch;
    int shutdown;
    int initialized;
};

static int is_finite_f(float x) {
    return isfinite(x) ? 1 : 0;
}

static float clamp01_f(float x) {
    if (!is_finite_f(x) || x <= 0.0f) return 0.0f;
    if (x >= 1.0f) return 1.0f;
    return x;
}

static uint8_t to_u8_f(float x) {
    if (!is_finite_f(x) || x <= 0.0f) return 0u;
    if (x >= 255.0f) return 255u;
    return (uint8_t)(x + 0.5f);
}

static int arena_init(Arena *a, size_t cap, size_t base_align) {
    if (!a || cap == 0 || base_align == 0 || (base_align & (base_align - 1u)) != 0) {
        return -1;
    }
    size_t alloc_size = cap + base_align;
    uint8_t *raw = (uint8_t *)malloc(alloc_size);
    if (!raw) {
        return -2;
    }
    uintptr_t raw_addr = (uintptr_t)raw;
    uintptr_t mask = (uintptr_t)base_align - 1u;
    uintptr_t aligned_addr = (raw_addr + mask) & ~mask;

    a->raw_buf = raw;
    a->base = (uint8_t *)aligned_addr;
    a->capacity = cap;
    a->offset = 0;
    return 0;
}

static void arena_free(Arena *a) {
    if (!a) {
        return;
    }
    free(a->raw_buf);
    a->raw_buf = NULL;
    a->base = NULL;
    a->capacity = 0;
    a->offset = 0;
}

static void *arena_alloc_aligned(Arena *a, size_t size, size_t align) {
    if (!a || !a->base || size == 0 || align == 0 || (align & (align - 1u)) != 0) {
        return NULL;
    }
    uintptr_t current = (uintptr_t)a->base + (uintptr_t)a->offset;
    uintptr_t mask = (uintptr_t)align - 1u;
    uintptr_t aligned = (current + mask) & ~mask;
    if (aligned < (uintptr_t)a->base) {
        return NULL;
    }
    size_t pad_and_size = (size_t)(aligned - (uintptr_t)a->base);
    if (size > a->capacity || pad_and_size > a->capacity - size) {
        return NULL;
    }
    a->offset = pad_and_size + size;
    return (void *)aligned;
}

static Vec3 vec3_norm(Vec3 v) {
    float len2 = v.x * v.x + v.y * v.y + v.z * v.z;
    if (!is_finite_f(len2) || len2 <= 1e-12f) {
        Vec3 fallback = {0.0f, 1.0f, 0.0f};
        return fallback;
    }
    float inv_len = 1.0f / sqrtf(len2);
    Vec3 out = {v.x * inv_len, v.y * inv_len, v.z * inv_len};
    return out;
}

static float vec3_dot(Vec3 a, Vec3 b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

static Vec3 vec3_rot_y(Vec3 v, float cos_yaw, float sin_yaw) {
    Vec3 out = {
        cos_yaw * v.x + sin_yaw * v.z,
        v.y,
        -sin_yaw * v.x + cos_yaw * v.z
    };
    return out;
}

static Vec3 vec3_rot_x(Vec3 v, float cos_p, float sin_p) {
    Vec3 out = {
        v.x,
        cos_p * v.y - sin_p * v.z,
        sin_p * v.y + cos_p * v.z
    };
    return out;
}

static float fast_pow28_f(float x) {
    if (x <= 0.0f) {
        return 0.0f;
    }
    float x2 = x * x;
    float x4 = x2 * x2;
    float x8 = x4 * x4;
    float x16 = x8 * x8;
    return x16 * x8 * x4;
}

static Vec3 lathe_analytical_normal(float dr_ds, float dy_ds, float theta) {
    float c = cosf(theta);
    float s = sinf(theta);
    float sign = (dy_ds >= 0.0f) ? 1.0f : -1.0f;
    Vec3 n = {
        sign * dy_ds * c,
        -sign * dr_ds,
        sign * dy_ds * s
    };
    return vec3_norm(n);
}

static int parse_profile_kind(const char *name, ProfileKind *out_kind) {
    if (!name || !out_kind) {
        return -1;
    }
    if (strcmp(name, "wave") == 0) {
        *out_kind = PROFILE_WAVE;
        return 0;
    }
    if (strcmp(name, "vase") == 0) {
        *out_kind = PROFILE_VASE;
        return 0;
    }
    if (strcmp(name, "spool") == 0) {
        *out_kind = PROFILE_SPOOL;
        return 0;
    }
    return -1;
}

static int parse_weave_style(const char *name, WeaveStyle *out_style) {
    if (!name || !out_style) {
        return -1;
    }
    if (strcmp(name, "weave") == 0) {
        *out_style = WEAVE_CLASSIC;
        return 0;
    }
    if (strcmp(name, "twill") == 0) {
        *out_style = WEAVE_TWILL;
        return 0;
    }
    if (strcmp(name, "rib") == 0) {
        *out_style = WEAVE_RIB;
        return 0;
    }
    return -1;
}

static int parse_rgb_triplet(const char *spec, uint8_t *out_r, uint8_t *out_g, uint8_t *out_b) {
    if (!spec || !out_r || !out_g || !out_b) {
        return -1;
    }
    unsigned int r = 0, g = 0, b = 0;
    if (sscanf(spec, "%u,%u,%u", &r, &g, &b) != 3) {
        return -1;
    }
    if (r > 255u || g > 255u || b > 255u) {
        return -1;
    }
    *out_r = (uint8_t)r;
    *out_g = (uint8_t)g;
    *out_b = (uint8_t)b;
    return 0;
}

static int parse_hex_color(const char *spec, uint8_t *out_r, uint8_t *out_g, uint8_t *out_b) {
    if (!spec || !out_r || !out_g || !out_b) {
        return -1;
    }
    const char *p = (spec[0] == '#') ? (spec + 1) : spec;
    if (strlen(p) != 6) {
        return -1;
    }
    unsigned int hex = 0;
    if (sscanf(p, "%6x", &hex) != 1) {
        return -1;
    }
    *out_r = (uint8_t)((hex >> 16) & 0xFFu);
    *out_g = (uint8_t)((hex >> 8) & 0xFFu);
    *out_b = (uint8_t)(hex & 0xFFu);
    return 0;
}

static int parse_vec3_triplet(const char *spec, Vec3 *out_v) {
    if (!spec || !out_v) {
        return -1;
    }
    float x = 0.0f, y = 0.0f, z = 0.0f;
    if (sscanf(spec, "%f,%f,%f", &x, &y, &z) != 3) {
        return -1;
    }
    if (!is_finite_f(x) || !is_finite_f(y) || !is_finite_f(z)) {
        return -1;
    }
    float len2 = x * x + y * y + z * z;
    if (len2 <= 1e-9f) {
        return -1;
    }
    out_v->x = x;
    out_v->y = y;
    out_v->z = z;
    return 0;
}

static void fill_profile(LatheProfilePoint *profile, size_t steps, ProfileKind kind) {
    for (size_t i = 0; i < steps; ++i) {
        float t = (steps > 1) ? ((float)i / (float)(steps - 1)) : 0.0f;
        profile[i].y = t * 4.0f;
        float r_val = 0.85f;

        if (kind == PROFILE_WAVE) {
            r_val = 0.85f + 0.35f * sinf(t * (float)(3.0 * M_PI)) + 0.10f * cosf(t * (float)(8.0 * M_PI));
        } else if (kind == PROFILE_VASE) {
            float belly = sinf(t * (float)M_PI);
            float neck_taper = 0.25f * powf(t, 2.0f);
            float lip_flare = 0.18f * expf(-powf((t - 0.96f) / 0.05f, 2.0f));
            r_val = 0.55f + 0.72f * belly - neck_taper + lip_flare;
        } else {
            float flange = 0.45f * (expf(-powf(t / 0.12f, 2.0f)) + expf(-powf((t - 1.0f) / 0.12f, 2.0f)));
            r_val = 0.48f + flange;
        }

        if (!is_finite_f(r_val) || r_val < 0.08f) {
            r_val = 0.08f;
        }
        profile[i].r = r_val;
    }
}

static int build_lathe_mesh(
    Arena *arena,
    const LatheProfilePoint *profile,
    size_t profile_count,
    uint32_t radial_segments,
    float u_tile_scale,
    float v_tile_scale,
    LatheMesh *out_mesh
) {
    if (!arena || !profile || profile_count < 2 || radial_segments < 3 || !out_mesh) {
        return -1;
    }
    if (!is_finite_f(u_tile_scale) || !is_finite_f(v_tile_scale) ||
        u_tile_scale <= 0.0f || v_tile_scale <= 0.0f) {
        return -1;
    }

    for (size_t i = 0; i < profile_count; ++i) {
        if (!is_finite_f(profile[i].r) || !is_finite_f(profile[i].y) || profile[i].r < 0.0f) {
            return -1;
        }
    }

    double *arc_s = (double *)arena_alloc_aligned(arena, profile_count * sizeof(double), 64);
    float *dr_ds_arr = (float *)arena_alloc_aligned(arena, profile_count * sizeof(float), 64);
    float *dy_ds_arr = (float *)arena_alloc_aligned(arena, profile_count * sizeof(float), 64);
    float *ring_cav = (float *)arena_alloc_aligned(arena, profile_count * sizeof(float), 64);
    if (!arc_s || !dr_ds_arr || !dy_ds_arr || !ring_cav) {
        return -2;
    }

    arc_s[0] = 0.0;
    for (size_t i = 1; i < profile_count; ++i) {
        double dr = (double)profile[i].r - (double)profile[i - 1].r;
        double dy = (double)profile[i].y - (double)profile[i - 1].y;
        arc_s[i] = arc_s[i - 1] + sqrt(dr * dr + dy * dy);
    }

    double total_len = arc_s[profile_count - 1];
    if (!isfinite(total_len) || total_len <= 1e-9) {
        return -3;
    }

    for (size_t i = 0; i < profile_count; ++i) {
        size_t i_prev = (i == 0) ? 0 : (i - 1);
        size_t i_next = (i + 1 == profile_count) ? (profile_count - 1) : (i + 1);
        double ds = arc_s[i_next] - arc_s[i_prev];
        if (ds <= 1e-9) {
            dr_ds_arr[i] = 0.0f;
            dy_ds_arr[i] = 1.0f;
        } else {
            double dr = (double)profile[i_next].r - (double)profile[i_prev].r;
            double dy = (double)profile[i_next].y - (double)profile[i_prev].y;
            double inv_ds = 1.0 / ds;
            dr_ds_arr[i] = (float)(dr * inv_ds);
            dy_ds_arr[i] = (float)(dy * inv_ds);
        }
    }

    for (size_t i = 0; i < profile_count; ++i) {
        size_t i_prev = (i == 0) ? 0 : (i - 1);
        size_t i_next = (i + 1 == profile_count) ? (profile_count - 1) : (i + 1);
        double ds = arc_s[i_next] - arc_s[i_prev];
        float curv = 0.0f;
        if (ds > 1e-9) {
            curv = (float)(((double)dr_ds_arr[i_next] - (double)dr_ds_arr[i_prev]) / ds);
        }
        /* Concave inner/crevice pockets (curv > 0) get slightly darker cavity occlusion. */
        float pocket = clamp01_f(0.5f + curv * 0.25f);
        ring_cav[i] = pocket;
    }

    uint32_t rings = (uint32_t)profile_count;
    uint32_t cols = radial_segments + 1;
    uint32_t vertex_count = rings * cols;
    uint32_t tri_count = (rings - 1) * radial_segments * 2;

    Vec3 *positions = (Vec3 *)arena_alloc_aligned(arena, (size_t)vertex_count * sizeof(Vec3), 64);
    Vec3 *normals = (Vec3 *)arena_alloc_aligned(arena, (size_t)vertex_count * sizeof(Vec3), 64);
    float *cavity = (float *)arena_alloc_aligned(arena, (size_t)vertex_count * sizeof(float), 64);
    Vec2 *uvs = (Vec2 *)arena_alloc_aligned(arena, (size_t)vertex_count * sizeof(Vec2), 64);
    TriIndices *tris = (TriIndices *)arena_alloc_aligned(arena, (size_t)tri_count * sizeof(TriIndices), 64);

    if (!positions || !normals || !cavity || !uvs || !tris) {
        return -4;
    }

    for (uint32_t r_idx = 0; r_idx < rings; ++r_idx) {
        float radius = profile[r_idx].r;
        float y_val = profile[r_idx].y;
        float v_coord = (float)((arc_s[r_idx] / total_len) * (double)v_tile_scale);
        float circ_factor = (float)((2.0 * M_PI * (double)radius) / total_len);
        float u_span = (circ_factor > 1e-4f) ? (circ_factor * u_tile_scale) : u_tile_scale;
        float c_val = ring_cav[r_idx];

        for (uint32_t c_idx = 0; c_idx < cols; ++c_idx) {
            float t_norm = (float)c_idx / (float)radial_segments;
            float theta = t_norm * (float)(2.0 * M_PI);
            float cos_t = cosf(theta);
            float sin_t = sinf(theta);

            uint32_t v_id = r_idx * cols + c_idx;
            positions[v_id].x = radius * cos_t;
            positions[v_id].y = y_val;
            positions[v_id].z = radius * sin_t;

            normals[v_id] = lathe_analytical_normal(dr_ds_arr[r_idx], dy_ds_arr[r_idx], theta);
            cavity[v_id] = c_val;

            uvs[v_id].u = t_norm * u_span;
            uvs[v_id].v = v_coord;
        }
    }

    uint32_t t_ptr = 0;
    for (uint32_t r_idx = 0; r_idx < rings - 1; ++r_idx) {
        for (uint32_t c_idx = 0; c_idx < radial_segments; ++c_idx) {
            uint32_t a = r_idx * cols + c_idx;
            uint32_t b = (r_idx + 1) * cols + c_idx;
            uint32_t c = (r_idx + 1) * cols + (c_idx + 1);
            uint32_t d = r_idx * cols + (c_idx + 1);

            tris[t_ptr].i0 = a;
            tris[t_ptr].i1 = b;
            tris[t_ptr].i2 = c;
            t_ptr++;

            tris[t_ptr].i0 = a;
            tris[t_ptr].i1 = c;
            tris[t_ptr].i2 = d;
            t_ptr++;
        }
    }

    out_mesh->positions = positions;
    out_mesh->normals = normals;
    out_mesh->cavity = cavity;
    out_mesh->uvs = uvs;
    out_mesh->tris = tris;
    out_mesh->vertex_count = vertex_count;
    out_mesh->tri_count = tri_count;
    out_mesh->total_arc_length = total_len;
    return 0;
}

static int generate_weave_texture(
    Arena *arena,
    uint32_t width,
    uint32_t height,
    float weave_freq,
    WeaveStyle style,
    FabricTexture *out_tex
) {
    if (!arena || !out_tex || width < 8 || height < 8 || width > 4096 || height > 4096) {
        return -1;
    }
    if (!is_finite_f(weave_freq) || weave_freq < 1.0f || weave_freq > 256.0f) {
        return -1;
    }

    size_t byte_count = (size_t)width * (size_t)height * 3u;
    size_t rel_count = (size_t)width * (size_t)height;
    uint8_t *buf = (uint8_t *)arena_alloc_aligned(arena, byte_count, 64);
    uint8_t *rel = (uint8_t *)arena_alloc_aligned(arena, rel_count, 64);
    if (!buf || !rel) {
        return -2;
    }

    for (uint32_t y = 0; y < height; ++y) {
        float v = ((float)y + 0.5f) / (float)height;
        for (uint32_t x = 0; x < width; ++x) {
            float u = ((float)x + 0.5f) / (float)width;

            float warp_phase = u * weave_freq * 2.0f * (float)M_PI;
            float weft_phase = v * weave_freq * 2.0f * (float)M_PI;

            float warp_strand = 0.5f + 0.5f * cosf(warp_phase);
            float weft_strand = 0.5f + 0.5f * cosf(weft_phase);
            float micro_grain = 0.5f + 0.5f * sinf((u * 8.0f + v * 8.0f) * weave_freq * (float)M_PI);

            float strand_mix = 0.5f;
            if (style == WEAVE_CLASSIC) {
                int checker = (((int)floorf(u * weave_freq)) + ((int)floorf(v * weave_freq))) & 1;
                strand_mix = (checker == 0)
                    ? (0.70f * warp_strand + 0.30f * weft_strand)
                    : (0.70f * weft_strand + 0.30f * warp_strand);
            } else if (style == WEAVE_TWILL) {
                float diag = 0.5f + 0.5f * cosf((u + v) * weave_freq * 2.0f * (float)M_PI);
                strand_mix = 0.55f * diag + 0.25f * warp_strand + 0.20f * weft_strand;
            } else {
                float rib_wave = 0.5f + 0.5f * cosf(v * weave_freq * 3.0f * (float)M_PI);
                strand_mix = 0.75f * rib_wave + 0.25f * warp_strand;
            }

            float shade = clamp01_f(0.35f + 0.55f * strand_mix + 0.10f * micro_grain);

            float r_f = (0.88f * shade + 0.07f * warp_strand) * 255.0f;
            float g_f = (0.73f * shade + 0.05f * weft_strand) * 255.0f;
            float b_f = (0.50f * shade + 0.03f * micro_grain) * 255.0f;

            size_t px = (size_t)y * (size_t)width + (size_t)x;
            size_t idx = px * 3u;
            buf[idx + 0u] = to_u8_f(r_f);
            buf[idx + 1u] = to_u8_f(g_f);
            buf[idx + 2u] = to_u8_f(b_f);

            float relief_val = clamp01_f(0.75f * strand_mix + 0.25f * micro_grain);
            rel[px] = to_u8_f(relief_val * 255.0f);
        }
    }

    out_tex->rgb = buf;
    out_tex->relief = rel;
    out_tex->width = width;
    out_tex->height = height;
    return 0;
}

static int sample_texture_strict(
    const FabricTexture *tex,
    float u,
    float v,
    Vec3 *out_rgb,
    float *out_relief
) {
    if (!tex || !tex->rgb || !tex->relief || !out_rgb || !out_relief ||
        tex->width == 0 || tex->height == 0) {
        return -1;
    }
    if (!is_finite_f(u) || !is_finite_f(v)) {
        return -2;
    }

    float u_wrap = u - floorf(u);
    float v_wrap = v - floorf(v);
    if (u_wrap < 0.0f) u_wrap += 1.0f;
    if (v_wrap < 0.0f) v_wrap += 1.0f;
    if (u_wrap >= 1.0f) u_wrap = 0.0f;
    if (v_wrap >= 1.0f) v_wrap = 0.0f;

    uint32_t x = (uint32_t)(u_wrap * (float)tex->width);
    uint32_t y = (uint32_t)(v_wrap * (float)tex->height);
    if (x >= tex->width) x = tex->width - 1u;
    if (y >= tex->height) y = tex->height - 1u;

    const float inv_255 = 1.0f / 255.0f;
    size_t px = (size_t)y * (size_t)tex->width + (size_t)x;
    size_t idx = px * 3u;
    out_rgb->x = (float)tex->rgb[idx + 0u] * inv_255;
    out_rgb->y = (float)tex->rgb[idx + 1u] * inv_255;
    out_rgb->z = (float)tex->rgb[idx + 2u] * inv_255;
    *out_relief = (float)tex->relief[px] * inv_255;
    return 0;
}

static int fb_init(Arena *arena, uint32_t w, uint32_t h, Framebuffer *fb) {
    if (!arena || !fb || w < 16 || h < 16 || w > 4096 || h > 4096) {
        return -1;
    }
    size_t px_count = (size_t)w * (size_t)h;
    fb->zbuf = (float *)arena_alloc_aligned(arena, px_count * sizeof(float), 64);
    fb->color = (uint8_t *)arena_alloc_aligned(arena, px_count * 3u, 64);
    if (!fb->zbuf || !fb->color) {
        return -2;
    }
    fb->width = w;
    fb->height = h;
    return 0;
}

static void fb_clear(Framebuffer *fb, uint8_t bg_r, uint8_t bg_g, uint8_t bg_b) {
    size_t px_count = (size_t)fb->width * (size_t)fb->height;
    for (size_t i = 0; i < px_count; ++i) {
        fb->zbuf[i] = 1e30f;
        size_t c_idx = i * 3u;
        fb->color[c_idx + 0u] = bg_r;
        fb->color[c_idx + 1u] = bg_g;
        fb->color[c_idx + 2u] = bg_b;
    }
}

static float edge_fn(float ax, float ay, float bx, float by, float cx, float cy) {
    return (cx - ax) * (by - ay) - (cy - ay) * (bx - ax);
}

static int shade_sample(
    const BandWorkerArgs *w,
    float cx,
    float cy,
    float sx0, float sy0, float z0,
    float sx1, float sy1, float z1,
    float sx2, float sy2, float z2,
    float inv_area,
    Vec3 n0, Vec3 n1, Vec3 n2,
    float c0, float c1, float c2,
    Vec2 uv0, Vec2 uv1, Vec2 uv2,
    float *out_depth,
    Vec3 *out_rgb
) {
    float bw0 = edge_fn(sx1, sy1, sx2, sy2, cx, cy) * inv_area;
    float bw1 = edge_fn(sx2, sy2, sx0, sy0, cx, cy) * inv_area;
    float bw2 = 1.0f - bw0 - bw1;

    int inside = ((bw0 >= 0.0f && bw1 >= 0.0f && bw2 >= 0.0f) ||
                  (bw0 <= 0.0f && bw1 <= 0.0f && bw2 <= 0.0f)) ? 1 : 0;
    if (!inside) {
        return 1;
    }

    float depth = bw0 * z0 + bw1 * z1 + bw2 * z2;
    if (!is_finite_f(depth) || depth <= 0.1f) {
        return -2;
    }

    float u = bw0 * uv0.u + bw1 * uv1.u + bw2 * uv2.u;
    float v = bw0 * uv0.v + bw1 * uv1.v + bw2 * uv2.v;

    Vec3 tex_c = {1.0f, 1.0f, 1.0f};
    float relief_val = 0.5f;
    if (sample_texture_strict(w->tex, u, v, &tex_c, &relief_val) != 0) {
        return -3;
    }

    Vec3 n = vec3_norm((Vec3){
        bw0 * n0.x + bw1 * n1.x + bw2 * n2.x,
        bw0 * n0.y + bw1 * n1.y + bw2 * n2.y,
        bw0 * n0.z + bw1 * n1.z + bw2 * n2.z
    });

    /* Subtle thread-relief normal perturbation for tactile cloth/rib sheen. */
    if (w->weave_relief > 0.0f) {
        float bump = (relief_val - 0.5f) * 2.0f * w->weave_relief;
        n = vec3_norm((Vec3){
            n.x + bump * 0.35f,
            n.y + bump * 0.35f,
            n.z + bump * 0.15f
        });
    }

    float cav = clamp01_f(bw0 * c0 + bw1 * c1 + bw2 * c2);
    float ao = 1.0f - w->ao_strength * (1.0f - cav) * 0.55f;
    if (ao < 0.25f) ao = 0.25f;

    float ndotl = fabsf(vec3_dot(n, w->L));
    float spec = 0.0f;
    if (w->spec_strength > 0.0f) {
        float ndoth = vec3_dot(n, w->H);
        if (ndoth > 0.0f) {
            spec = fast_pow28_f(ndoth) * w->spec_strength * (0.65f + 0.35f * relief_val);
        }
    }

    float rim = 0.0f;
    if (w->ao_strength > 0.0f) {
        float ndotv = clamp01_f(fabsf(vec3_dot(n, w->V)));
        float edge_rim = powf(1.0f - ndotv, 3.0f);
        rim = edge_rim * 0.14f * w->ao_strength;
    }

    float lit = (0.20f + 0.80f * ndotl) * ao + rim;
    float r_out = (tex_c.x * lit * w->light_tint.x + spec * w->light_tint.x) * 255.0f;
    float g_out = (tex_c.y * lit * w->light_tint.y + spec * w->light_tint.y) * 255.0f;
    float b_out = (tex_c.z * lit * w->light_tint.z + spec * w->light_tint.z) * 255.0f;

    if (!is_finite_f(r_out) || !is_finite_f(g_out) || !is_finite_f(b_out)) {
        return -4;
    }

    *out_depth = depth;
    out_rgb->x = r_out;
    out_rgb->y = g_out;
    out_rgb->z = b_out;
    return 0;
}

static int rasterize_band(const BandWorkerArgs *w) {
    const LatheMesh *mesh = w->mesh;
    Framebuffer *fb = w->fb;

    for (uint32_t t = 0; t < mesh->tri_count; ++t) {
        uint32_t i0 = mesh->tris[t].i0;
        uint32_t i1 = mesh->tris[t].i1;
        uint32_t i2 = mesh->tris[t].i2;

        Vec3 c0_p = w->cam_pos[i0];
        Vec3 c1_p = w->cam_pos[i1];
        Vec3 c2_p = w->cam_pos[i2];

        float z0 = c0_p.z + w->cam_dist;
        float z1 = c1_p.z + w->cam_dist;
        float z2 = c2_p.z + w->cam_dist;
        if (z0 <= 0.1f || z1 <= 0.1f || z2 <= 0.1f) {
            continue;
        }

        float sx0 = w->half_w + (c0_p.x * w->fov_scale) / z0;
        float sy0 = w->half_h - (c0_p.y * w->fov_scale) / z0;

        float sx1 = w->half_w + (c1_p.x * w->fov_scale) / z1;
        float sy1 = w->half_h - (c1_p.y * w->fov_scale) / z1;

        float sx2 = w->half_w + (c2_p.x * w->fov_scale) / z2;
        float sy2 = w->half_h - (c2_p.y * w->fov_scale) / z2;

        float area = edge_fn(sx0, sy0, sx1, sy1, sx2, sy2);
        if (!is_finite_f(area) || fabsf(area) <= 1e-6f) {
            continue;
        }

        int32_t x0 = (int32_t)floorf(fminf(sx0, fminf(sx1, sx2)));
        int32_t x1 = (int32_t)ceilf(fmaxf(sx0, fmaxf(sx1, sx2)));
        int32_t y0 = (int32_t)floorf(fminf(sy0, fminf(sy1, sy2)));
        int32_t y1 = (int32_t)ceilf(fmaxf(sy0, fmaxf(sy1, sy2)));

        if (x0 < 0) x0 = 0;
        if (x1 >= (int32_t)fb->width) x1 = (int32_t)fb->width - 1;
        if (y0 < w->band_y0) y0 = w->band_y0;
        if (y1 > w->band_y1) y1 = w->band_y1;
        if (x0 > x1 || y0 > y1) {
            continue;
        }

        float inv_area = 1.0f / area;

        Vec3 n0 = w->cam_nrm[i0];
        Vec3 n1 = w->cam_nrm[i1];
        Vec3 n2 = w->cam_nrm[i2];

        float cv0 = mesh->cavity[i0];
        float cv1 = mesh->cavity[i1];
        float cv2 = mesh->cavity[i2];

        Vec2 uv0 = mesh->uvs[i0];
        Vec2 uv1 = mesh->uvs[i1];
        Vec2 uv2 = mesh->uvs[i2];

        for (int32_t py = y0; py <= y1; ++py) {
            for (int32_t px = x0; px <= x1; ++px) {
                size_t p_idx = (size_t)py * (size_t)fb->width + (size_t)px;

                if (w->aa_mode == 0) {
                    float depth = 0.0f;
                    Vec3 rgb = {0.0f, 0.0f, 0.0f};
                    int s_rc = shade_sample(
                        w, (float)px + 0.5f, (float)py + 0.5f,
                        sx0, sy0, z0, sx1, sy1, z1, sx2, sy2, z2,
                        inv_area, n0, n1, n2, cv0, cv1, cv2, uv0, uv1, uv2,
                        &depth, &rgb);
                    if (s_rc < 0) return s_rc;
                    if (s_rc > 0 || depth >= fb->zbuf[p_idx]) continue;

                    fb->zbuf[p_idx] = depth;
                    size_t c_idx = p_idx * 3u;
                    fb->color[c_idx + 0u] = to_u8_f(rgb.x);
                    fb->color[c_idx + 1u] = to_u8_f(rgb.y);
                    fb->color[c_idx + 2u] = to_u8_f(rgb.z);
                } else {
                    static const float ox[4] = {0.25f, 0.75f, 0.25f, 0.75f};
                    static const float oy[4] = {0.25f, 0.25f, 0.75f, 0.75f};
                    float acc_r = 0.0f, acc_g = 0.0f, acc_b = 0.0f;
                    float best_z = 1e30f;
                    int hits = 0;

                    for (int k = 0; k < 4; ++k) {
                        float d_k = 0.0f;
                        Vec3 rgb_k = {0.0f, 0.0f, 0.0f};
                        int s_rc = shade_sample(
                            w, (float)px + ox[k], (float)py + oy[k],
                            sx0, sy0, z0, sx1, sy1, z1, sx2, sy2, z2,
                            inv_area, n0, n1, n2, cv0, cv1, cv2, uv0, uv1, uv2,
                            &d_k, &rgb_k);
                        if (s_rc < 0) return s_rc;
                        if (s_rc == 0 && d_k < fb->zbuf[p_idx]) {
                            acc_r += rgb_k.x;
                            acc_g += rgb_k.y;
                            acc_b += rgb_k.z;
                            if (d_k < best_z) best_z = d_k;
                            hits++;
                        }
                    }

                    if (hits > 0) {
                        float inv_h = 1.0f / (float)hits;
                        fb->zbuf[p_idx] = best_z;
                        size_t c_idx = p_idx * 3u;
                        fb->color[c_idx + 0u] = to_u8_f(acc_r * inv_h);
                        fb->color[c_idx + 1u] = to_u8_f(acc_g * inv_h);
                        fb->color[c_idx + 2u] = to_u8_f(acc_b * inv_h);
                    }
                }
            }
        }
    }

    return 0;
}

static void *pool_worker_loop(void *raw_ctx) {
    WorkerCtx *wctx = (WorkerCtx *)raw_ctx;
    RenderPool *pool = wctx->pool;
    uint32_t tid = wctx->tid;
    uint64_t seen_epoch = 0;

    for (;;) {
        pthread_mutex_lock(&pool->mtx);
        while (!pool->shutdown && pool->epoch == seen_epoch) {
            pthread_cond_wait(&pool->work_cond, &pool->mtx);
        }
        if (pool->shutdown) {
            pthread_mutex_unlock(&pool->mtx);
            break;
        }
        seen_epoch = pool->epoch;
        BandWorkerArgs local_args = pool->args[tid];
        pthread_mutex_unlock(&pool->mtx);

        int rc = rasterize_band(&local_args);

        pthread_mutex_lock(&pool->mtx);
        pool->args[tid].status = rc;
        pool->completed_workers++;
        if (pool->completed_workers >= pool->worker_count) {
            pthread_cond_signal(&pool->done_cond);
        }
        pthread_mutex_unlock(&pool->mtx);
    }

    return NULL;
}

static int render_pool_init(RenderPool *pool, uint32_t requested_threads, uint32_t fb_height) {
    if (!pool || requested_threads == 0 || requested_threads > MAX_RENDER_THREADS || fb_height == 0) {
        return -1;
    }
    memset(pool, 0, sizeof(*pool));

    if (pthread_mutex_init(&pool->mtx, NULL) != 0) {
        return -2;
    }
    if (pthread_cond_init(&pool->work_cond, NULL) != 0) {
        pthread_mutex_destroy(&pool->mtx);
        return -3;
    }
    if (pthread_cond_init(&pool->done_cond, NULL) != 0) {
        pthread_cond_destroy(&pool->work_cond);
        pthread_mutex_destroy(&pool->mtx);
        return -4;
    }

    uint32_t active = requested_threads;
    if (active > fb_height) {
        active = fb_height;
    }
    if (active == 0) {
        active = 1;
    }

    pool->active_threads = active;
    pool->worker_count = (active > 1u) ? (active - 1u) : 0u;
    pool->completed_workers = 0;
    pool->epoch = 0;
    pool->shutdown = 0;

    for (uint32_t w_idx = 0; w_idx < pool->worker_count; ++w_idx) {
        uint32_t tid = w_idx + 1u;
        pool->ctx[tid].pool = pool;
        pool->ctx[tid].tid = tid;
        if (pthread_create(&pool->spawned[tid], NULL, pool_worker_loop, &pool->ctx[tid]) == 0) {
            pool->spawned_flag[tid] = 1u;
        } else {
            pool->shutdown = 1;
            pthread_cond_broadcast(&pool->work_cond);
            for (uint32_t j = 1u; j < tid; ++j) {
                if (pool->spawned_flag[j]) {
                    pthread_join(pool->spawned[j], NULL);
                }
            }
            pthread_cond_destroy(&pool->done_cond);
            pthread_cond_destroy(&pool->work_cond);
            pthread_mutex_destroy(&pool->mtx);
            return -5;
        }
    }

    pool->initialized = 1;
    return 0;
}

static void render_pool_destroy(RenderPool *pool) {
    if (!pool || !pool->initialized) {
        return;
    }

    pthread_mutex_lock(&pool->mtx);
    pool->shutdown = 1;
    pthread_cond_broadcast(&pool->work_cond);
    pthread_mutex_unlock(&pool->mtx);

    for (uint32_t tid = 1u; tid < pool->active_threads; ++tid) {
        if (pool->spawned_flag[tid]) {
            pthread_join(pool->spawned[tid], NULL);
            pool->spawned_flag[tid] = 0u;
        }
    }

    pthread_cond_destroy(&pool->done_cond);
    pthread_cond_destroy(&pool->work_cond);
    pthread_mutex_destroy(&pool->mtx);
    pool->initialized = 0;
}

static int render_lathe_zbuffer_pooled(
    RenderPool *pool,
    const LatheMesh *mesh,
    const FabricTexture *tex,
    Framebuffer *fb,
    Vec3 *scratch_cam_pos,
    Vec3 *scratch_cam_nrm,
    Vec3 light_dir,
    Vec3 light_tint,
    float spec_strength,
    float ao_strength,
    float weave_relief,
    int aa_mode,
    float cam_dist,
    float cam_y,
    float cam_pitch_rad,
    float yaw_rad
) {
    if (!pool || !pool->initialized || !mesh || !tex || !fb ||
        !scratch_cam_pos || !scratch_cam_nrm || cam_dist <= 0.5f ||
        !is_finite_f(cam_y) || !is_finite_f(cam_pitch_rad) || !is_finite_f(yaw_rad) ||
        !is_finite_f(spec_strength) || spec_strength < 0.0f || spec_strength > 2.0f ||
        !is_finite_f(ao_strength) || ao_strength < 0.0f || ao_strength > 1.5f ||
        !is_finite_f(weave_relief) || weave_relief < 0.0f || weave_relief > 1.5f ||
        !is_finite_f(light_tint.x) || !is_finite_f(light_tint.y) || !is_finite_f(light_tint.z)) {
        return -1;
    }

    float cos_yaw = cosf(yaw_rad);
    float sin_yaw = sinf(yaw_rad);
    float cos_p = cosf(cam_pitch_rad);
    float sin_p = sinf(cam_pitch_rad);

    Vec3 L = vec3_norm(light_dir);
    Vec3 V = vec3_norm((Vec3){0.0f, sin_p * 0.6f + 0.25f, cos_p});
    Vec3 H = vec3_norm((Vec3){L.x + V.x, L.y + V.y, L.z + V.z});

    for (uint32_t v_idx = 0; v_idx < mesh->vertex_count; ++v_idx) {
        Vec3 wp = vec3_rot_y(mesh->positions[v_idx], cos_yaw, sin_yaw);
        wp.y -= cam_y;
        scratch_cam_pos[v_idx] = vec3_rot_x(wp, cos_p, sin_p);
        scratch_cam_nrm[v_idx] = vec3_rot_x(vec3_rot_y(mesh->normals[v_idx], cos_yaw, sin_yaw), cos_p, sin_p);
    }

    float w = (float)fb->width;
    float h = (float)fb->height;
    float half_w = w * 0.5f;
    float half_h = h * 0.5f;
    float fov_scale = 0.65f * (w < h ? w : h);

    uint32_t active = pool->active_threads;
    uint32_t rows_per_band = fb->height / active;
    uint32_t rem_rows = fb->height % active;
    int32_t cur_y = 0;

    for (uint32_t tid = 0; tid < active; ++tid) {
        uint32_t span = rows_per_band + (tid < rem_rows ? 1u : 0u);
        int32_t y_start = cur_y;
        int32_t y_end = cur_y + (int32_t)span - 1;
        cur_y += (int32_t)span;

        pool->args[tid].mesh = mesh;
        pool->args[tid].tex = tex;
        pool->args[tid].fb = fb;
        pool->args[tid].cam_pos = scratch_cam_pos;
        pool->args[tid].cam_nrm = scratch_cam_nrm;
        pool->args[tid].L = L;
        pool->args[tid].H = H;
        pool->args[tid].V = V;
        pool->args[tid].light_tint = light_tint;
        pool->args[tid].spec_strength = spec_strength;
        pool->args[tid].ao_strength = ao_strength;
        pool->args[tid].weave_relief = weave_relief;
        pool->args[tid].aa_mode = aa_mode;
        pool->args[tid].cam_dist = cam_dist;
        pool->args[tid].half_w = half_w;
        pool->args[tid].half_h = half_h;
        pool->args[tid].fov_scale = fov_scale;
        pool->args[tid].band_y0 = y_start;
        pool->args[tid].band_y1 = y_end;
        pool->args[tid].status = 0;
    }

    if (pool->worker_count == 0) {
        return rasterize_band(&pool->args[0]);
    }

    pthread_mutex_lock(&pool->mtx);
    pool->completed_workers = 0;
    pool->epoch++;
    pthread_cond_broadcast(&pool->work_cond);
    pthread_mutex_unlock(&pool->mtx);

    int main_status = rasterize_band(&pool->args[0]);

    pthread_mutex_lock(&pool->mtx);
    while (pool->completed_workers < pool->worker_count) {
        pthread_cond_wait(&pool->done_cond, &pool->mtx);
    }
    int fail_code = main_status;
    for (uint32_t tid = 1u; tid < active; ++tid) {
        if (pool->args[tid].status != 0 && fail_code == 0) {
            fail_code = pool->args[tid].status;
        }
    }
    pthread_mutex_unlock(&pool->mtx);

    return fail_code;
}

static int write_ppm_p6(const Framebuffer *fb, const char *path) {
    if (!fb || !fb->color || !path) {
        return -1;
    }
    FILE *fp = fopen(path, "wb");
    if (!fp) {
        return -2;
    }
    if (fprintf(fp, "P6\n%u %u\n255\n", fb->width, fb->height) < 0) {
        fclose(fp);
        return -3;
    }
    size_t expected = (size_t)fb->width * (size_t)fb->height * 3u;
    size_t written = fwrite(fb->color, 1u, expected, fp);
    fclose(fp);
    return (written == expected) ? 0 : -4;
}

static double now_sec(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

int main(int argc, char **argv) {
    size_t profile_steps = 128;
    uint32_t radial_segments = 128;
    uint32_t width = 640;
    uint32_t height = 640;
    uint32_t frames = 1;
    uint32_t thread_count = 4;
    float yaw_deg = 0.0f;
    float cam_y = 2.0f;
    float cam_pitch_deg = 0.0f;
    float cam_dist = 4.8f;
    float weave_freq = 18.0f;
    float spec_strength = 0.18f;
    float ao_strength = 0.35f;
    float weave_relief = 0.35f;
    int aa_mode = 0;
    Vec3 light_dir = {0.55f, 0.75f, 0.75f};
    uint8_t l_r = 212u;
    uint8_t l_g = 196u;
    uint8_t l_b = 172u;
    ProfileKind profile_kind = PROFILE_WAVE;
    WeaveStyle weave_style = WEAVE_CLASSIC;
    const char *ppm_prefix = NULL;

    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--steps") == 0 && i + 1 < argc) {
            profile_steps = (size_t)strtoull(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--segments") == 0 && i + 1 < argc) {
            radial_segments = (uint32_t)strtoul(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--width") == 0 && i + 1 < argc) {
            width = (uint32_t)strtoul(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--height") == 0 && i + 1 < argc) {
            height = (uint32_t)strtoul(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--frames") == 0 && i + 1 < argc) {
            frames = (uint32_t)strtoul(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--threads") == 0 && i + 1 < argc) {
            thread_count = (uint32_t)strtoul(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--yaw") == 0 && i + 1 < argc) {
            yaw_deg = strtof(argv[++i], NULL);
        } else if (strcmp(argv[i], "--cam-y") == 0 && i + 1 < argc) {
            cam_y = strtof(argv[++i], NULL);
        } else if (strcmp(argv[i], "--cam-pitch") == 0 && i + 1 < argc) {
            cam_pitch_deg = strtof(argv[++i], NULL);
        } else if (strcmp(argv[i], "--cam-dist") == 0 && i + 1 < argc) {
            cam_dist = strtof(argv[++i], NULL);
        } else if (strcmp(argv[i], "--weave") == 0 && i + 1 < argc) {
            weave_freq = strtof(argv[++i], NULL);
        } else if (strcmp(argv[i], "--spec-strength") == 0 && i + 1 < argc) {
            spec_strength = strtof(argv[++i], NULL);
        } else if (strcmp(argv[i], "--ao-strength") == 0 && i + 1 < argc) {
            ao_strength = strtof(argv[++i], NULL);
        } else if (strcmp(argv[i], "--weave-relief") == 0 && i + 1 < argc) {
            weave_relief = strtof(argv[++i], NULL);
        } else if (strcmp(argv[i], "--aa-mode") == 0 && i + 1 < argc) {
            aa_mode = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--light-dir") == 0 && i + 1 < argc) {
            if (parse_vec3_triplet(argv[++i], &light_dir) != 0) {
                fprintf(stderr, "Invalid --light-dir (expected x,y,z with non-zero length)\n");
                return 1;
            }
        } else if (strcmp(argv[i], "--weave-style") == 0 && i + 1 < argc) {
            if (parse_weave_style(argv[++i], &weave_style) != 0) {
                fprintf(stderr, "Unknown --weave-style (use weave|twill|rib)\n");
                return 1;
            }
        } else if (strcmp(argv[i], "--light-rgb") == 0 && i + 1 < argc) {
            if (parse_rgb_triplet(argv[++i], &l_r, &l_g, &l_b) != 0) {
                fprintf(stderr, "Invalid --light-rgb (expected R,G,B in 0..255)\n");
                return 1;
            }
        } else if (strcmp(argv[i], "--light-hex") == 0 && i + 1 < argc) {
            if (parse_hex_color(argv[++i], &l_r, &l_g, &l_b) != 0) {
                fprintf(stderr, "Invalid --light-hex (expected RRGGBB or #RRGGBB)\n");
                return 1;
            }
        } else if (strcmp(argv[i], "--profile") == 0 && i + 1 < argc) {
            if (parse_profile_kind(argv[++i], &profile_kind) != 0) {
                fprintf(stderr, "Unknown profile (use wave|vase|spool)\n");
                return 1;
            }
        } else if (strcmp(argv[i], "--ppm-prefix") == 0 && i + 1 < argc) {
            ppm_prefix = argv[++i];
        }
    }

    if (frames == 0 || frames > 360 || thread_count == 0 || thread_count > MAX_RENDER_THREADS ||
        (aa_mode != 0 && aa_mode != 1) ||
        !is_finite_f(yaw_deg) || !is_finite_f(cam_y) || !is_finite_f(cam_pitch_deg) ||
        !is_finite_f(cam_dist) || cam_dist <= 0.5f ||
        !is_finite_f(spec_strength) || spec_strength < 0.0f || spec_strength > 2.0f ||
        !is_finite_f(ao_strength) || ao_strength < 0.0f || ao_strength > 1.5f ||
        !is_finite_f(weave_relief) || weave_relief < 0.0f || weave_relief > 1.5f) {
        fprintf(stderr, "Invalid camera/frame/threads/aa/ao/relief arguments\n");
        return 1;
    }

    const size_t arena_bytes = 256u * 1024u * 1024u;
    Arena arena;
    if (arena_init(&arena, arena_bytes, 64u) != 0) {
        fprintf(stderr, "Arena init failed\n");
        return 2;
    }

    LatheProfilePoint *profile = (LatheProfilePoint *)arena_alloc_aligned(
        &arena, profile_steps * sizeof(LatheProfilePoint), 64);
    if (!profile) {
        fprintf(stderr, "Profile alloc failed\n");
        arena_free(&arena);
        return 3;
    }

    fill_profile(profile, profile_steps, profile_kind);

    FabricTexture tex;
    if (generate_weave_texture(&arena, 512u, 512u, weave_freq, weave_style, &tex) != 0) {
        fprintf(stderr, "Weave texture generation failed\n");
        arena_free(&arena);
        return 4;
    }

    Framebuffer fb;
    if (fb_init(&arena, width, height, &fb) != 0) {
        fprintf(stderr, "Framebuffer alloc failed\n");
        arena_free(&arena);
        return 5;
    }

    LatheMesh mesh;
    memset(&mesh, 0, sizeof(mesh));
    if (build_lathe_mesh(&arena, profile, profile_steps, radial_segments, 6.0f, 6.0f, &mesh) != 0) {
        fprintf(stderr, "Lathe build failed\n");
        arena_free(&arena);
        return 6;
    }

    Vec3 *cam_pos_cache = (Vec3 *)arena_alloc_aligned(&arena, (size_t)mesh.vertex_count * sizeof(Vec3), 64);
    Vec3 *cam_nrm_cache = (Vec3 *)arena_alloc_aligned(&arena, (size_t)mesh.vertex_count * sizeof(Vec3), 64);
    if (!cam_pos_cache || !cam_nrm_cache) {
        fprintf(stderr, "Vertex cache alloc failed\n");
        arena_free(&arena);
        return 6;
    }

    RenderPool pool;
    if (render_pool_init(&pool, thread_count, fb.height) != 0) {
        fprintf(stderr, "Render pool init failed\n");
        arena_free(&arena);
        return 6;
    }

    Vec3 light_tint = {
        (float)l_r / 255.0f * 1.25f,
        (float)l_g / 255.0f * 1.25f,
        (float)l_b / 255.0f * 1.25f
    };

    float pitch_rad = cam_pitch_deg * (float)(M_PI / 180.0);
    double t0 = now_sec();
    size_t px_total = (size_t)fb.width * (size_t)fb.height;
    uint64_t total_shaded = 0;

    for (uint32_t f = 0; f < frames; ++f) {
        float cur_deg = yaw_deg + ((frames > 1) ? ((360.0f * (float)f) / (float)frames) : 0.0f);
        float cur_rad = cur_deg * (float)(M_PI / 180.0);

        fb_clear(&fb, 26u, 22u, 20u);
        int r_rc = render_lathe_zbuffer_pooled(
            &pool, &mesh, &tex, &fb, cam_pos_cache, cam_nrm_cache,
            light_dir, light_tint, spec_strength, ao_strength, weave_relief, aa_mode,
            cam_dist, cam_y, pitch_rad, cur_rad);
        if (r_rc != 0) {
            fprintf(stderr, "Frame %u render failed with code %d\n", f, r_rc);
            render_pool_destroy(&pool);
            arena_free(&arena);
            return 7;
        }

        uint32_t frame_shaded = 0;
        for (size_t i = 0; i < px_total; ++i) {
            if (!is_finite_f(fb.zbuf[i])) {
                fprintf(stderr, "Non-finite zbuf at frame %u pixel %zu\n", f, i);
                render_pool_destroy(&pool);
                arena_free(&arena);
                return 8;
            }
            if (fb.zbuf[i] < 1e29f) {
                frame_shaded++;
            }
        }
        if (frame_shaded == 0) {
            fprintf(stderr, "Zero shaded pixels on frame %u\n", f);
            render_pool_destroy(&pool);
            arena_free(&arena);
            return 9;
        }
        total_shaded += frame_shaded;

        if (ppm_prefix) {
            char out_path[512];
            int n = snprintf(out_path, sizeof(out_path), "%s_%03u.ppm", ppm_prefix, f);
            if (n <= 0 || (size_t)n >= sizeof(out_path) || write_ppm_p6(&fb, out_path) != 0) {
                fprintf(stderr, "Failed writing frame PPM %u\n", f);
                render_pool_destroy(&pool);
                arena_free(&arena);
                return 10;
            }
        }
    }

    double elapsed = now_sec() - t0;
    printf("POLISH_OK | threads=%u aa=%d ao=%.2f relief=%.2f frames=%u verts=%u tris=%u shaded_px=%llu time=%.4fs arena_used_MB=%.2f\n",
           pool.active_threads,
           aa_mode,
           ao_strength,
           weave_relief,
           frames,
           mesh.vertex_count,
           mesh.tri_count,
           (unsigned long long)total_shaded,
           elapsed,
           (double)arena.offset / (1024.0 * 1024.0));

    render_pool_destroy(&pool);
    arena_free(&arena);
    return 0;
}
