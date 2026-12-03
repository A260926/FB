/*
 * distance_example.c
 *
 * Example and self-check for the voxelizer distance texture API added on top of
 * the existing 3D RGBA output:
 *
 *   - non-uniform physical cell spacing on x / y / z;
 *   - two seeds at exactly equal Euclidean distance with different colors,
 *     verifying that the smallest original linear index wins
 *     (including a cross-axis tie where the smaller index is not on the
 *      symmetric x line);
 *   - an independent brute-force oracle checking every cell of every small
 *     grid (nearest seed index, true distance, capped flag and safe step);
 *   - a cell outside the maximum search distance (outside the narrow band);
 *   - an entirely empty RGBA field (plus alpha=0 RGB-only pixels that must be
 *     ignored);
 *   - an end-to-end run feeding a real vx_voxelize_snap_3dgrid() result;
 *   - a deterministic randomized cross-check against the brute-force oracle.
 *
 * Build/run via task_support/distance_example.sh or, from the repository root:
 *
 *   cc -std=c99 -O2 -Wall -Wextra -I. task_support/distance_example.c -lm \
 *      -o /tmp/distance_example && /tmp/distance_example
 *
 * The program exits non-zero if any check fails.
 */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define VOXELIZER_IMPLEMENTATION
#include "voxelizer.h"

static int g_check_failures = 0;

#define CHECK(cond)                                                            \
    do {                                                                      \
        if (!(cond)) {                                                        \
            printf("  CHECK FAILED at %s:%d: %s\n", __FILE__, __LINE__,       \
                   #cond);                                                    \
            ++g_check_failures;                                               \
        }                                                                     \
    } while (0)

/* Same ABGR8888 packing as vx__rgbaf32_to_abgr8888(): alpha in the top byte. */
static unsigned int pack_rgba(int r, int g, int b, int a)
{
    return ((unsigned int)(a & 0xff) << 24) |
           ((unsigned int)(b & 0xff) << 16) |
           ((unsigned int)(g & 0xff) <<  8) |
           ((unsigned int)(r & 0xff) <<  0);
}

static int channel_r(unsigned int px) { return (int)((px >> 0) & 0xffu); }
static int channel_g(unsigned int px) { return (int)((px >> 8) & 0xffu); }
static int channel_b(unsigned int px) { return (int)((px >> 16) & 0xffu); }
static int channel_a(unsigned int px) { return (int)((px >> 24) & 0xffu); }

static size_t linear_index(unsigned int x, unsigned int y, unsigned int z,
                           unsigned int width, unsigned int height)
{
    return (size_t)x + (size_t)y * width + (size_t)z * (size_t)width * height;
}

/*
 * Independent reference oracle: for every cell, scan every alpha-nonzero pixel
 * directly (O(N * occupied)) and compute the true physical center distance.
 * Exactly equal squared distances resolve to the smallest linear index, matching
 * the specification. Returns the number of mismatching cells.
 */
static int brute_force_check(const unsigned int* rgba,
                             unsigned int width,
                             unsigned int height,
                             unsigned int depth,
                             float spacing_x,
                             float spacing_y,
                             float spacing_z,
                             float max_distance,
                             const vx_distance_field_t* df,
                             int report_mismatches)
{
    size_t n = (size_t)width * height * depth;
    double hd = 0.5 * sqrt((double)spacing_x * spacing_x +
                            (double)spacing_y * spacing_y +
                            (double)spacing_z * spacing_z);
    double cap = (double)max_distance;
    int mismatches = 0;
    size_t i, j;

    CHECK(df != NULL);
    if (!df) {
        return 1;
    }

    for (i = 0; i < n; ++i) {
        unsigned int ix = (unsigned int)(i % width);
        unsigned int iy = (unsigned int)((i / width) % height);
        unsigned int iz = (unsigned int)(i / ((size_t)width * height));
        double best2 = INFINITY;
        unsigned int best_index = VX_DISTANCE_NO_SOURCE;

        for (j = 0; j < n; ++j) {
            unsigned int jx, jy, jz;
            double dx, dy, dz, d2;

            if ((rgba[j] & 0xff000000u) == 0u) {
                continue; /* alpha zero: not a surface cell */
            }

            jx = (unsigned int)(j % width);
            jy = (unsigned int)((j / width) % height);
            jz = (unsigned int)(j / ((size_t)width * height));

            dx = ((double)ix - (double)jx) * (double)spacing_x;
            dy = ((double)iy - (double)jy) * (double)spacing_y;
            dz = ((double)iz - (double)jz) * (double)spacing_z;
            d2 = dx * dx + dy * dy + dz * dz;

            if (d2 < best2 || (d2 == best2 && (unsigned int)j < best_index)) {
                best2 = d2;
                best_index = (unsigned int)j;
            }
        }

        {
            int has = best_index != VX_DISTANCE_NO_SOURCE &&
                      sqrt(best2) <= cap;
            double true_distance = has ? sqrt(best2) : cap;
            double expected_step = true_distance - hd;
            float got_distance = df->distance[i];
            float got_step = df->safe_step[i];

            if (expected_step < 0.0) {
                expected_step = 0.0;
            }

            if (df->width != width || df->height != height || df->depth != depth ||
                df->has_source[i] != (unsigned char)has ||
                df->source[i] != (has ? best_index : VX_DISTANCE_NO_SOURCE)) {
                ++mismatches;
                if (report_mismatches) {
                    printf("  MISMATCH idx=%zu coords=(%u,%u,%u): "
                           "flag got %u want %d, source got %u want %u\n",
                           i, ix, iy, iz, df->has_source[i], has,
                           df->source[i], has ? best_index : VX_DISTANCE_NO_SOURCE);
                }
            }

            if (fabs((double)got_distance - true_distance) >
                    1e-5 * fmax(1.0, fabs(true_distance)) + 1e-7) {
                ++mismatches;
                if (report_mismatches) {
                    printf("  MISMATCH idx=%zu: distance got %.8f want %.8f\n",
                           i, got_distance, true_distance);
                }
            }

            if (fabs((double)got_step - expected_step) >
                    1e-5 * fmax(1.0, expected_step) + 1e-7) {
                ++mismatches;
                if (report_mismatches) {
                    printf("  MISMATCH idx=%zu: step got %.8f want %.8f\n",
                           i, got_step, expected_step);
                }
            }
        }
    }

    return mismatches;
}

static void print_cell_row(const vx_distance_field_t* df,
                           const unsigned int* rgba,
                           unsigned int x,
                           unsigned int y,
                           unsigned int z,
                           unsigned int width,
                           unsigned int height)
{
    size_t i = linear_index(x, y, z, width, height);
    unsigned int source = df->source[i];

    printf("    cell (%u,%u,%u) texidx=%5zu | ", x, y, z, i);
    if (df->has_source[i]) {
        unsigned int px = rgba[source];
        printf("nearest seed texidx=%5u color RGBA=(%3d,%3d,%3d,%3d) "
               "dist=%9.6f step=%9.6f\n",
               source, channel_r(px), channel_g(px), channel_b(px), channel_a(px),
               df->distance[i], df->safe_step[i]);
    } else {
        printf("nearest seed texidx=  none [no-source] truncated dist=%9.6f "
               "step=%9.6f\n",
               df->distance[i], df->safe_step[i]);
    }
}

/*
 * Scenario 1: non-uniform spacing (1.0, 2.0, 3.0) and two exactly equidistant
 * seeds on the same x line around the midpoint cell (3,2,1).
 *
 *   seed A: (1,2,1) texidx = 1 + 7*2 + 35*1 = 50, red
 *   seed B: (5,2,1) texidx = 5 + 7*2 + 35*1 = 54, blue
 *   probe : (3,2,1) texidx = 52, distance to both = 2*spacing_x = 2.0
 *
 * The tie must select texidx 50 (smallest index). cap = 5.0 leaves the far
 * corner cells (0,0,0) / (6,0,0) at sqrt(26) ~= 5.099 just outside the band.
 */
static int scenario_tie_and_band(void)
{
    enum { W = 7, H = 5, D = 4 };
    const float sx = 1.0f, sy = 2.0f, sz = 3.0f, cap = 5.0f;
    const size_t n = (size_t)W * H * D;
    const double hd = 0.5 * sqrt((double)sx * sx + (double)sy * sy + (double)sz * sz);
    unsigned int* grid = calloc(n, sizeof(unsigned int));
    vx_distance_field_t* df;
    int mismatches;
    size_t tie_index = linear_index(3, 2, 1, W, H);
    size_t seed_a = linear_index(1, 2, 1, W, H);
    size_t seed_b = linear_index(5, 2, 1, W, H);
    size_t out_band = linear_index(0, 0, 0, W, H);
    size_t inside = linear_index(3, 2, 0, W, H);
    double expected_tie_step = 2.0 - hd;
    double expected_out_step = (double)cap - hd;

    printf("\n[1] Non-uniform spacing (sx=%.1f sy=%.1f sz=%.1f), cap=%.1f\n",
           sx, sy, sz, cap);
    printf("    occupied seeds: texidx %zu at (1,2,1) red RGBA=(255,40,40,255)\n",
           seed_a);
    printf("                    texidx %zu at (5,2,1) blue RGBA=(40,80,255,255)\n",
           seed_b);
    CHECK(grid != NULL);
    if (!grid) {
        return 1;
    }

    grid[seed_a] = pack_rgba(255, 40, 40, 255);
    grid[seed_b] = pack_rgba(40, 80, 255, 255);
    CHECK(grid[seed_a] != grid[seed_b]); /* colors differ */

    df = vx_distance_field_from_rgba3d(grid, W, H, D, sx, sy, sz, cap);
    CHECK(df != NULL);
    if (!df) {
        free(grid);
        return 1;
    }

    printf("    key cells (printed nearest seed index / distance / step):\n");
    print_cell_row(df, grid, 3, 2, 1, W, H); /* exact tie midpoint */
    print_cell_row(df, grid, 1, 2, 1, W, H); /* seed A itself */
    print_cell_row(df, grid, 5, 2, 1, W, H); /* seed B itself */
    print_cell_row(df, grid, 3, 2, 0, W, H); /* inside band, sqrt(13) */
    print_cell_row(df, grid, 0, 0, 0, W, H); /* just outside narrow band */

    /* The required tie semantics: equal distance -> smallest linear index. */
    CHECK(df->has_source[tie_index] == 1);
    CHECK(df->source[tie_index] == (unsigned int)seed_a);
    CHECK(df->source[tie_index] != (unsigned int)seed_b);
    CHECK(fabs((double)df->distance[tie_index] - 2.0) < 1e-6);
    CHECK(fabs((double)df->safe_step[tie_index] - expected_tie_step) < 1e-6);
    printf("    tie verdict: probe texidx=%zu -> nearest seed texidx=%u "
           "(expected %zu); distance=%.6f (expected 2.000000); step=%.6f "
           "(expected %.6f, half-diagonal=%.6f)\n",
           tie_index, df->source[tie_index], seed_a,
           df->distance[tie_index], df->safe_step[tie_index],
           expected_tie_step, hd);

    /* Occupied cells are their own nearest center: zero distance and step. */
    CHECK(df->source[seed_a] == (unsigned int)seed_a);
    CHECK(df->source[seed_b] == (unsigned int)seed_b);
    CHECK(df->distance[seed_a] == 0.0f && df->safe_step[seed_a] == 0.0f);
    CHECK(df->distance[seed_b] == 0.0f && df->safe_step[seed_b] == 0.0f);

    /* Outside the cap: truncated distance, explicit no-source, cap - hd step. */
    CHECK(df->has_source[out_band] == 0);
    CHECK(df->source[out_band] == VX_DISTANCE_NO_SOURCE);
    CHECK(fabs((double)df->distance[out_band] - (double)cap) < 1e-6);
    CHECK(fabs((double)df->safe_step[out_band] - expected_out_step) < 1e-6);
    printf("    out-of-band cell (0,0,0) texidx=%zu: true nearest distance is "
           "sqrt(26)=%.6f > cap; reported dist=%.6f, flag=0, step=%.6f\n",
           out_band, sqrt(26.0), df->distance[out_band],
           df->safe_step[out_band]);

    CHECK(df->has_source[inside] == 1);
    CHECK(df->source[inside] == (unsigned int)seed_a);
    CHECK(fabs((double)df->distance[inside] - sqrt(13.0)) < 1e-6);

    mismatches = brute_force_check(grid, W, H, D, sx, sy, sz, cap, df, 1);
    printf("    independent brute-force cell-by-cell check: %zu cells, "
           "%d mismatch(es)\n", n, mismatches);
    CHECK(mismatches == 0);

    vx_distance_field_free(df);
    free(grid);
    return mismatches;
}

/*
 * Scenario 2: cross-axis exact tie with non-uniform spacing where the winner
 * by smallest global linear index is the seed reached along Y (texidx 7) and
 * not the seed reached along X (texidx 10).
 *
 *   grid W=5 H=5 D=2, spacing (1, 2, 3)
 *   probe P = (2,2,0) texidx 12
 *   seed A = (0,2,0) texidx 10, dx=-2 * sx=1 -> physical offset 2
 *   seed B = (2,1,0) texidx  7, dy=-1 * sy=2 -> physical offset 2
 *   Both are exactly distance 2.0 from P; min index is 7 (yellow).
 */
static int scenario_cross_axis_tie(void)
{
    enum { W = 5, H = 5, D = 2 };
    const float sx = 1.0f, sy = 2.0f, sz = 3.0f, cap = 10.0f;
    const size_t n = (size_t)W * H * D;
    unsigned int* grid = calloc(n, sizeof(unsigned int));
    vx_distance_field_t* df;
    int mismatches;
    size_t probe = linear_index(2, 2, 0, W, H);
    size_t seed_a = linear_index(0, 2, 0, W, H); /* 10 */
    size_t seed_b = linear_index(2, 1, 0, W, H); /*  7 */

    printf("\n[2] Cross-axis exact tie, spacing (%.1f, %.1f, %.1f)\n",
           sx, sy, sz);
    printf("    probe (2,2,0) texidx=%zu; tied seeds texidx=%zu (green, x axis) "
           "and texidx=%zu (yellow, y axis)\n", probe, seed_a, seed_b);

    CHECK(grid != NULL);
    if (!grid) {
        return 1;
    }
    grid[seed_a] = pack_rgba(40, 220, 80, 255);  /* green */
    grid[seed_b] = pack_rgba(255, 220, 40, 255);  /* yellow */

    df = vx_distance_field_from_rgba3d(grid, W, H, D, sx, sy, sz, cap);
    CHECK(df != NULL);
    if (!df) {
        free(grid);
        return 1;
    }

    print_cell_row(df, grid, 2, 2, 0, W, H);

    CHECK(df->has_source[probe] == 1);
    CHECK(df->source[probe] == (unsigned int)seed_b);
    CHECK(df->source[probe] != (unsigned int)seed_a);
    CHECK(fabs((double)df->distance[probe] - 2.0) < 1e-6);
    printf("    tie verdict: smallest linear index %zu wins (got %u); "
           "distance=%.6f step=%.6f\n",
           seed_b, df->source[probe], df->distance[probe],
           df->safe_step[probe]);

    mismatches = brute_force_check(grid, W, H, D, sx, sy, sz, cap, df, 1);
    printf("    independent brute-force cell-by-cell check: %zu cells, "
           "%d mismatch(es)\n", n, mismatches);
    CHECK(mismatches == 0);

    vx_distance_field_free(df);
    free(grid);
    return mismatches;
}

/* Scenario 3: a completely empty texture field; alpha=0 RGB words are ignored. */
static int scenario_empty_field(void)
{
    enum { W = 4, H = 3, D = 2 };
    const float sx = 1.0f, sy = 1.0f, sz = 1.0f, cap = 3.0f;
    const size_t n = (size_t)W * H * D;
    const double hd = 0.5 * sqrt(3.0);
    const double expected_step = cap - hd;
    unsigned int* grid = calloc(n, sizeof(unsigned int));
    vx_distance_field_t* df;
    int mismatches;

    printf("\n[3] Empty RGBA field (all alpha zero), spacing (%.1f,%.1f,%.1f), "
           "cap=%.1f\n", sx, sy, sz, cap);

    CHECK(grid != NULL);
    if (!grid) {
        return 1;
    }
    /* RGB payload with alpha 0 must NOT count as an occupied surface. */
    grid[linear_index(0, 0, 0, W, H)] = pack_rgba(255, 0, 0, 0);
    grid[linear_index(W - 1, H - 1, D - 1, W, H)] = pack_rgba(0, 255, 0, 0);

    df = vx_distance_field_from_rgba3d(grid, W, H, D, sx, sy, sz, cap);
    CHECK(df != NULL);
    if (!df) {
        free(grid);
        return 1;
    }

    print_cell_row(df, grid, 0, 0, 0, W, H);
    print_cell_row(df, grid, W - 1, H - 1, D - 1, W, H);

    for (size_t i = 0; i < n; ++i) {
        CHECK(df->has_source[i] == 0);
        CHECK(df->source[i] == VX_DISTANCE_NO_SOURCE);
        CHECK(fabs((double)df->distance[i] - (double)cap) < 1e-6);
        CHECK(fabs((double)df->safe_step[i] - expected_step) < 1e-6);
    }
    printf("    all %zu cells: flag=0 source=VX_DISTANCE_NO_SOURCE "
           "distance=%.6f (cap) step=%.6f\n", n, cap, expected_step);

    mismatches = brute_force_check(grid, W, H, D, sx, sy, sz, cap, df, 1);
    printf("    independent brute-force cell-by-cell check: %zu cells, "
           "%d mismatch(es)\n", n, mismatches);
    CHECK(mismatches == 0);

    vx_distance_field_free(df);
    free(grid);
    return mismatches;
}

/* Scenario 4: feed the real vx_voxelize_snap_3dgrid() RGBA8 output. */
static int scenario_real_voxelizer_grid(void)
{
    vx_mesh_t* mesh = vx_color_mesh_alloc(3, 3);
    unsigned int* rgba;
    vx_distance_field_t* df;
    int occupied = 0;
    int mismatches;
    const float sx = 0.5f, sy = 0.75f, sz = 1.25f, cap = 4.0f;
    enum { W = 5, H = 4, D = 3 };
    size_t n = (size_t)W * H * D;
    size_t first_empty = (size_t)-1;
    size_t i;

    printf("\n[4] End-to-end with vx_voxelize_snap_3dgrid(mesh, %d,%d,%d)\n",
           W, H, D);

    CHECK(mesh != NULL);
    if (!mesh) {
        return 1;
    }

    mesh->vertices[0] = (vx_vertex_t){ .x = -1.0f, .y = -1.0f, .z = -1.0f };
    mesh->vertices[1] = (vx_vertex_t){ .x = 1.0f, .y = -0.7f, .z = 0.75f };
    mesh->vertices[2] = (vx_vertex_t){ .x = -0.5f, .y = 1.0f, .z = 0.2f };
    for (int k = 0; k < 3; ++k) {
        mesh->indices[k] = (unsigned int)k;
        mesh->colors[k].r = 1.0f;
        mesh->colors[k].g = 0.5f;
        mesh->colors[k].b = 0.25f;
    }

    rgba = vx_voxelize_snap_3dgrid(mesh, W, H, D);
    CHECK(rgba != NULL);
    if (!rgba) {
        vx_mesh_free(mesh);
        return 1;
    }

    for (i = 0; i < n; ++i) {
        if ((rgba[i] & 0xff000000u) != 0u) {
            ++occupied;
        } else if (first_empty == (size_t)-1) {
            first_empty = i;
        }
    }
    printf("    real RGBA8 volume: %d occupied alpha cells out of %zu\n",
           occupied, n);
    CHECK(occupied > 0 && occupied < (int)n);

    df = vx_distance_field_from_rgba3d(rgba, W, H, D, sx, sy, sz, cap);
    CHECK(df != NULL);
    if (!df) {
        free(rgba);
        vx_mesh_free(mesh);
        return 1;
    }

    /* Every surface cell is its own nearest center. */
    for (i = 0; i < n; ++i) {
        if ((rgba[i] & 0xff000000u) != 0u) {
            CHECK(df->has_source[i] == 1);
            CHECK(df->source[i] == (unsigned int)i);
            CHECK(df->distance[i] == 0.0f);
            CHECK(df->safe_step[i] == 0.0f);
        }
    }

    if (first_empty != (size_t)-1) {
        unsigned int ex = (unsigned int)(first_empty % W);
        unsigned int ey = (unsigned int)((first_empty / W) % H);
        unsigned int ez = (unsigned int)(first_empty / ((size_t)W * H));
        print_cell_row(df, rgba, ex, ey, ez, W, H);
    }

    mismatches = brute_force_check(rgba, W, H, D, sx, sy, sz, cap, df, 1);
    printf("    independent brute-force cell-by-cell check: %zu cells, "
           "%d mismatch(es)\n", n, mismatches);
    CHECK(mismatches == 0);

    vx_distance_field_free(df);
    free(rgba);
    vx_mesh_free(mesh);
    return mismatches;
}

/* Scenario 5: deterministic randomized grids against the brute-force oracle. */
static int scenario_random_stress(void)
{
    static const float spacing_choices[] = { 0.5f, 1.0f, 1.5f, 2.0f, 3.0f };
    const int trials = 256;
    int total_mismatches = 0;
    int t;

    printf("\n[5] Deterministic randomized stress: %d small grids vs brute force\n",
           trials);
    srand(20261204u);

    for (t = 0; t < trials; ++t) {
        unsigned int W = 1u + (unsigned int)rand() % 6u;
        unsigned int H = 1u + (unsigned int)rand() % 5u;
        unsigned int D = 1u + (unsigned int)rand() % 4u;
        size_t n = (size_t)W * H * D;
        unsigned int* grid = calloc(n, sizeof(unsigned int));
        vx_distance_field_t* df;
        float sx = spacing_choices[rand() % 5];
        float sy = spacing_choices[rand() % 5];
        float sz = spacing_choices[rand() % 5];
        float cap = 0.5f + (float)(rand() % 9) * 0.5f; /* 0.5 .. 4.5 */
        int seed_count = 0;
        int mismatches;

        if (!grid) {
            printf("  allocation failure in random stress\n");
            return 1;
        }

        /* Random occupied set; may be empty or fully occupied. */
        for (size_t i = 0; i < n; ++i) {
            if ((rand() % 100) < 35) {
                grid[i] = pack_rgba(rand() & 0xff, rand() & 0xff,
                                    rand() & 0xff, 255);
                ++seed_count;
            }
        }
        /* Force an empty grid occasionally to cover the all-empty path. */
        if (t % 37 == 0) {
            memset(grid, 0, n * sizeof(unsigned int));
            seed_count = 0;
        }

        df = vx_distance_field_from_rgba3d(grid, W, H, D, sx, sy, sz, cap);
        if (!df) {
            printf("  distance field returned NULL for W=%u H=%u D=%u "
                   "sx=%.2f sy=%.2f sz=%.2f cap=%.2f seeds=%d\n",
                   W, H, D, sx, sy, sz, cap, seed_count);
            free(grid);
            total_mismatches += 1;
            continue;
        }

        mismatches = brute_force_check(grid, W, H, D, sx, sy, sz, cap, df, 0);
        if (mismatches) {
            printf("  random trial %d mismatch: W=%u H=%u D=%u "
                   "sx=%.2f sy=%.2f sz=%.2f cap=%.2f seeds=%d\n",
                   t, W, H, D, sx, sy, sz, cap, seed_count);
            /* Re-run with reporting for the first failing trial. */
            brute_force_check(grid, W, H, D, sx, sy, sz, cap, df, 1);
            total_mismatches += mismatches;
        }

        vx_distance_field_free(df);
        free(grid);
    }

    printf("    randomized stress finished, total mismatches=%d\n",
           total_mismatches);
    CHECK(total_mismatches == 0);
    return total_mismatches;
}

int main(void)
{
    int rc = 0;

    printf("Voxelizer distance texture example");
    printf(" (x-fastest RGBA8 input, separable 3D distance transform)\n");

    rc += scenario_tie_and_band();
    rc += scenario_cross_axis_tie();
    rc += scenario_empty_field();
    rc += scenario_real_voxelizer_grid();
    rc += scenario_random_stress();

    /* Argument validation sanity checks. */
    {
        unsigned int dummy[4] = { pack_rgba(255, 0, 0, 255), 0, 0, 0 };
        CHECK(vx_distance_field_from_rgba3d(NULL, 2, 2, 1, 1, 1, 1, 1) == NULL);
        CHECK(vx_distance_field_from_rgba3d(dummy, 0, 2, 1, 1, 1, 1, 1) == NULL);
        CHECK(vx_distance_field_from_rgba3d(dummy, 2, 2, 1, 0.0f, 1, 1, 1) == NULL);
        CHECK(vx_distance_field_from_rgba3d(dummy, 2, 2, 1, 1, -2.0f, 1, 1) == NULL);
        CHECK(vx_distance_field_from_rgba3d(dummy, 2, 2, 1, 1, 1, 1, -0.1f) == NULL);
        CHECK(vx_distance_field_from_rgba3d(dummy, 2, 2, 1, 1, 1, 1, INFINITY) == NULL);
        vx_distance_field_free(NULL);
    }

    if (g_check_failures != 0 || rc != 0) {
        printf("\nDISTANCE-FIELD EXAMPLE FAILED: %d check failure(s), "
               "oracle mismatch count %d\n", g_check_failures, rc);
        return 1;
    }

    printf("\nDISTANCE-FIELD EXAMPLE ok: non-uniform-spacing=ok "
           "exact-tie-min-index=ok cross-axis-tie=ok band-out-truncation=ok "
           "empty-field=ok real-3dgrid=ok randomized-oracle=ok\n");
    return 0;
}
