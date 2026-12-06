#define _POSIX_C_SOURCE 200809L
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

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

static int arena_init(Arena *a, size_t cap, size_t base_align) {
    if (!a || cap == 0 || base_align == 0) {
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
    if (!a || !a->base || size == 0 || align == 0) {
        return NULL;
    }
    uintptr_t current = (uintptr_t)a->base + (uintptr_t)a->offset;
    uintptr_t mask = (uintptr_t)align - 1u;
    uintptr_t aligned = (current + mask) & ~mask;
    size_t new_offset = (size_t)(aligned - (uintptr_t)a->base) + size;
    if (new_offset > a->capacity) {
        return NULL;
    }
    a->offset = new_offset;
    return (void *)aligned;
}

typedef struct {
    const Vec3 *positions;
    const Vec3 *normals;
    const Vec2 *uvs;
    const TriIndices *tris;
    uint32_t vertex_count;
    uint32_t tri_count;
    double total_arc_length;
} LatheMesh;

static Vec3 vec3_norm(Vec3 v) {
    float len2 = v.x * v.x + v.y * v.y + v.z * v.z;
    if (len2 <= 1e-12f) {
        Vec3 fallback = {0.0f, 1.0f, 0.0f};
        return fallback;
    }
    float inv_len = 1.0f / sqrtf(len2);
    Vec3 out = {v.x * inv_len, v.y * inv_len, v.z * inv_len};
    return out;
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

    double *arc_s = (double *)arena_alloc_aligned(arena, profile_count * sizeof(double), 64);
    float *dr_ds_arr = (float *)arena_alloc_aligned(arena, profile_count * sizeof(float), 64);
    float *dy_ds_arr = (float *)arena_alloc_aligned(arena, profile_count * sizeof(float), 64);
    if (!arc_s || !dr_ds_arr || !dy_ds_arr) {
        return -2;
    }

    arc_s[0] = 0.0;
    for (size_t i = 1; i < profile_count; ++i) {
        double dr = (double)profile[i].r - (double)profile[i - 1].r;
        double dy = (double)profile[i].y - (double)profile[i - 1].y;
        double seg_len = sqrt(dr * dr + dy * dy);
        arc_s[i] = arc_s[i - 1] + seg_len;
    }

    double total_len = arc_s[profile_count - 1];
    if (total_len <= 1e-9) {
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

    uint32_t rings = (uint32_t)profile_count;
    uint32_t cols = radial_segments + 1;
    uint32_t vertex_count = rings * cols;
    uint32_t tri_count = (rings - 1) * radial_segments * 2;

    Vec3 *positions = (Vec3 *)arena_alloc_aligned(arena, (size_t)vertex_count * sizeof(Vec3), 64);
    Vec3 *normals = (Vec3 *)arena_alloc_aligned(arena, (size_t)vertex_count * sizeof(Vec3), 64);
    Vec2 *uvs = (Vec2 *)arena_alloc_aligned(arena, (size_t)vertex_count * sizeof(Vec2), 64);
    TriIndices *tris = (TriIndices *)arena_alloc_aligned(arena, (size_t)tri_count * sizeof(TriIndices), 64);

    if (!positions || !normals || !uvs || !tris) {
        return -4;
    }

    for (uint32_t r_idx = 0; r_idx < rings; ++r_idx) {
        float radius = profile[r_idx].r;
        float y_val = profile[r_idx].y;
        float v_coord = (float)((arc_s[r_idx] / total_len) * (double)v_tile_scale);
        float circ_factor = (float)((2.0 * M_PI * (double)radius) / total_len);
        float u_span = (circ_factor > 1e-4f) ? (circ_factor * u_tile_scale) : u_tile_scale;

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
    out_mesh->uvs = uvs;
    out_mesh->tris = tris;
    out_mesh->vertex_count = vertex_count;
    out_mesh->tri_count = tri_count;
    out_mesh->total_arc_length = total_len;
    return 0;
}

static int export_obj(const LatheMesh *mesh, const char *path) {
    FILE *fp = fopen(path, "w");
    if (!fp) {
        return -1;
    }

    fprintf(fp, "# Lathe mesh with arc-length UVs and analytical normals\n");
    fprintf(fp, "# Vertices: %u, Triangles: %u, ArcLength: %.6f\n",
            mesh->vertex_count, mesh->tri_count, mesh->total_arc_length);

    for (uint32_t i = 0; i < mesh->vertex_count; ++i) {
        fprintf(fp, "v %.6f %.6f %.6f\n",
                mesh->positions[i].x, mesh->positions[i].y, mesh->positions[i].z);
    }
    for (uint32_t i = 0; i < mesh->vertex_count; ++i) {
        fprintf(fp, "vt %.6f %.6f\n", mesh->uvs[i].u, mesh->uvs[i].v);
    }
    for (uint32_t i = 0; i < mesh->vertex_count; ++i) {
        fprintf(fp, "vn %.6f %.6f %.6f\n",
                mesh->normals[i].x, mesh->normals[i].y, mesh->normals[i].z);
    }
    for (uint32_t i = 0; i < mesh->tri_count; ++i) {
        uint32_t i0 = mesh->tris[i].i0 + 1;
        uint32_t i1 = mesh->tris[i].i1 + 1;
        uint32_t i2 = mesh->tris[i].i2 + 1;
        fprintf(fp, "f %u/%u/%u %u/%u/%u %u/%u/%u\n",
                i0, i0, i0, i1, i1, i1, i2, i2, i2);
    }

    fclose(fp);
    return 0;
}

static double now_sec(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

int main(int argc, char **argv) {
    size_t profile_steps = 256;
    uint32_t radial_segments = 256;
    int iterations = 1;
    const char *obj_out = NULL;

    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--steps") == 0 && i + 1 < argc) {
            profile_steps = (size_t)strtoull(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--segments") == 0 && i + 1 < argc) {
            radial_segments = (uint32_t)strtoul(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--iters") == 0 && i + 1 < argc) {
            iterations = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--obj") == 0 && i + 1 < argc) {
            obj_out = argv[++i];
        }
    }

    if (profile_steps < 4 || profile_steps > 20000 || radial_segments < 8 || radial_segments > 20000 || iterations < 1) {
        fprintf(stderr, "Invalid parameters\n");
        return 1;
    }

    const size_t arena_bytes = 256u * 1024u * 1024u;
    Arena arena;
    if (arena_init(&arena, arena_bytes, 64u) != 0) {
        fprintf(stderr, "Failed to allocate arena memory\n");
        return 2;
    }

    LatheProfilePoint *profile = (LatheProfilePoint *)arena_alloc_aligned(
        &arena, profile_steps * sizeof(LatheProfilePoint), 64);
    if (!profile) {
        fprintf(stderr, "Arena OOM on profile\n");
        arena_free(&arena);
        return 3;
    }

    for (size_t i = 0; i < profile_steps; ++i) {
        float t = (float)i / (float)(profile_steps - 1);
        float y = t * 4.0f;
        float r = 0.85f + 0.35f * sinf(t * (float)(3.0 * M_PI)) + 0.12f * cosf(t * (float)(9.0 * M_PI));
        if (r < 0.05f) {
            r = 0.05f;
        }
        profile[i].r = r;
        profile[i].y = y;
    }

    size_t checkpoint = arena.offset;
    LatheMesh mesh;
    memset(&mesh, 0, sizeof(mesh));

    double t_start = now_sec();
    for (int iter = 0; iter < iterations; ++iter) {
        arena.offset = checkpoint;
        int rc = build_lathe_mesh(&arena, profile, profile_steps, radial_segments, 4.0f, 4.0f, &mesh);
        if (rc != 0) {
            fprintf(stderr, "build_lathe_mesh failed with code %d\n", rc);
            arena_free(&arena);
            return 4;
        }
    }
    double elapsed = now_sec() - t_start;

    printf("OK | verts=%u tris=%u arc=%.4f iters=%d time=%.4fs arena_used_MB=%.2f\n",
           mesh.vertex_count,
           mesh.tri_count,
           mesh.total_arc_length,
           iterations,
           elapsed,
           (double)arena.offset / (1024.0 * 1024.0));

    if (obj_out) {
        if (export_obj(&mesh, obj_out) != 0) {
            fprintf(stderr, "Failed to write OBJ: %s\n", obj_out);
            arena_free(&arena);
            return 5;
        }
        printf("EXPORTED_OBJ=%s\n", obj_out);
    }

    arena_free(&arena);
    return 0;
}
