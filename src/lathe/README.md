# Lathe Mesh Generator (src/lathe)

Bare-metal C11 surface-of-revolution (Lathe) mesh builder for deterministic memory use, low-stretch UV mapping, and high-throughput geometry generation on constrained hardware such as Raspberry Pi.

## Key Design Principles

* Static Arena Allocation (Arena): Pre-allocated 64-byte aligned arena stores profile metrics and mesh buffers with zero per-frame malloc/free churn, avoiding heap fragmentation and keeping buffer reuse deterministic.
* Arc-Length UV Mapping: Vertical coordinate v uses cumulative arc length along the 2D (r, y) profile scaled by v_tile_scale, while horizontal span scales with circumference and u_tile_scale to reduce texture stretching on curved surfaces such as fabric weaves.
* Analytical Surface Normals: Normals come directly from the revolution parameterization around the Y axis using central-difference profile derivatives and Jacobian sign orientation for smooth shading.

## Stress Testing and Verification

Run the build, sanitizer, benchmark, and .obj audit suite:

    chmod +x stress_test_lathe.sh
    ./stress_test_lathe.sh lathe_mesh.c

Checks performed by stress_test_lathe.sh:
1. Strict C11 compilation (-std=c11 -O3 -Wall -Wextra -Werror -pedantic) plus AddressSanitizer and UndefinedBehaviorSanitizer (-fsanitize=address,undefined).
2. High-density multi-iteration benchmarks (over 1M vertices and 2M triangles) with elapsed time and arena usage.
3. OBJ structural checks (v, vt, vn, f counts, non-empty file, no NaN/Inf) and optional headless Blender import verification.
