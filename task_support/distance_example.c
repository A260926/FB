#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define VOXELIZER_IMPLEMENTATION
#include "voxelizer.h"

static unsigned int rgba8(unsigned char r, unsigned char g, unsigned char b, unsigned char a)
{
    // Matches vx_voxelize_snap_3dgrid's packing (alpha in the high byte).
    return ((unsigned int)a << 24) | ((unsigned int)b << 16) |
           ((unsigned int)g << 8) | (unsigned int)r;
}

static size_t maybe_index(size_t x, size_t y, size_t z, size_t w, size_t h)
{
    (void)h;
    return x + y * w + z * w * h;
}

// Independent brute force reference over a small grid: the exact answer is
// obtained without the separable transform.
static void reference_nearest(unsigned int const* grid,
    size_t w, size_t h, size_t d,
    float sx, float sy, float sz, float max_distance,
    size_t* out_index, float* out_distance)
{
    size_t volume = w * h * d;

    for (size_t i = 0; i < volume; ++i) {
        size_t bx, by, bz;
        int have = 0;
        double best = 0.0;
        size_t best_index = 0;

        bx = i % w;
        by = (i / w) % h;
        bz = i / (w * h);

        for (size_t s = 0; s < volume; ++s) {
            double dx, dy, dz, dist;

            if (grid[s] == 0) { continue; }

            dx = ((double)(s % w) - (double)bx) * sx;
            dy = ((double)((s / w) % h) - (double)by) * sy;
            dz = ((double)(s / (w * h)) - (double)bz) * sz;
            dist = sqrt(dx * dx + dy * dy + dz * dz);

            if (dist > (double)max_distance) { continue; }

            if (!have || dist < best || (dist == best && s < best_index)) {
                have = 1;
                best = dist;
                best_index = s;
            }
        }

        if (have) {
            out_index[i] = best_index;
            out_distance[i] = (float)best;
        } else {
            out_index[i] = (size_t)VX_DISTANCE_NO_SOURCE;
            out_distance[i] = max_distance;
        }
    }
}

static void expect_index(vx_distance_texture_t const* t, size_t i, size_t s, int* ok)
{
    if (t->nearest[i] != (unsigned int)s) {
        printf("  mismatch at %zu: nearest=%u expected %zu\n", i, t->nearest[i], s);
        *ok = 0;
    }
}

static void expect_distance(vx_distance_texture_t const* t, size_t i, float v, int* ok)
{
    if (t->distances[i] != v) {
        printf("  mismatch at %zu: distance=%f expected %f\n", i, (double)t->distances[i], (double)v);
        *ok = 0;
    }
}

static void expect_step(vx_distance_texture_t const* t, size_t i, double half_diagonal, int* ok)
{
    double d = t->distances[i];
    double step = d - half_diagonal;
    double expected = step > 0.0 ? step : 0.0;

    if (t->nearest[i] == VX_DISTANCE_NO_SOURCE) {
        expected = t->distances[i] - half_diagonal;
        if (expected < 0.0) { expected = 0.0; }
    }

    if (fabs((double)t->safe_steps[i] - expected) > 1e-5 * (1.0 + expected)) {
        printf("  step mismatch at %zu: %f expected %f\n",
            i, (double)t->safe_steps[i], expected);
        *ok = 0;
    }
}

static void check_exact_tie(int* ok)
{
    unsigned int grid[20];
    vx_distance_texture_t* t;
    size_t nearest[20];
    float distances[20];
    size_t w = 5, h = 4, d = 1;
    double half_diagonal = 0.5 * sqrt(1.0 + 1.0 + 1.0);

    memset(grid, 0, sizeof(grid));
    // Two seeds exactly 2 cells from cell (2,0) and from cell (0,2), one on
    // each axis, with different colors.
    grid[maybe_index(0, 0, 0, w, h)] = rgba8(255, 0, 0, 255);   // red  at linear 0
    grid[maybe_index(2, 2, 0, w, h)] = rgba8(0, 0, 255, 255);   // blue at linear 12

    // Both probes must be exactly equidistant from the two seeds:
    //   probe (2,0): |(2,0)-(0,0)| = 2 and |(2,0)-(2,2)| = 2
    //   probe (0,2): |(0,2)-(0,0)| = 2 and |(0,2)-(2,2)| = 2
    assert(sqrt(2.0 * 2.0 + 0.0) == sqrt(0.0 + 2.0 * 2.0));
    assert(sqrt(0.0 + 2.0 * 2.0) == sqrt(2.0 * 2.0 + 0.0));

    t = vx_distance_texture_from_3dgrid(grid, w, h, d, 1.0f, 1.0f, 1.0f, 10.0f);
    assert(t);

    reference_nearest(grid, w, h, d, 1.0f, 1.0f, 1.0f, 10.0f, nearest, distances);

    expect_index(t, maybe_index(2, 0, 0, w, h), 0, ok);  // tie: smallest linear index wins
    expect_distance(t, maybe_index(2, 0, 0, w, h), 2.0f, ok);
    // Cell (0,2) is also exactly 2.0 from both seeds; index 0 is the smallest.
    expect_index(t, maybe_index(0, 2, 0, w, h), 0, ok);
    expect_distance(t, maybe_index(0, 2, 0, w, h), 2.0f, ok);

    // Verify the words used for the two seeds really are different colors.
    assert(grid[0] != grid[12]);

    for (size_t i = 0; i < w * h * d; ++i) {
        if (nearest[i] != (size_t)VX_DISTANCE_NO_SOURCE) {
            expect_index(t, i, nearest[i], ok);
            expect_distance(t, i, distances[i], ok);
        } else {
            assert(t->nearest[i] == VX_DISTANCE_NO_SOURCE);
            expect_distance(t, i, 10.0f, ok);
        }
        expect_step(t, i, half_diagonal, ok);
    }

    // Steps measured from each cell center: seed cells get 0, far cells get
    // their own center distance minus the occupied half diagonal.
    expect_step(t, 0, half_diagonal, ok);
    assert(t->safe_steps[0] == 0.0f);

    vx_distance_texture_free(t);
    puts("exact tie (two seeds, different colors): ok");
}

static void check_nonuniform_axes(int* ok)
{
    unsigned int grid[6 * 5 * 4];
    vx_distance_texture_t* t;
    size_t nearest[6 * 5 * 4];
    float distances[6 * 5 * 4];
    size_t w = 6, h = 5, d = 4;
    float sx = 0.5f, sy = 1.0f, sz = 2.0f;
    double half_diagonal = 0.5 * sqrt((double)sx * sx + (double)sy * sy + (double)sz * sz);

    memset(grid, 0, sizeof(grid));
    // A sparse, non-uniform set of seeds across all three depths.
    grid[maybe_index(4, 1, 2, w, h)] = rgba8(10, 20, 30, 255);
    grid[maybe_index(0, 4, 0, w, h)] = rgba8(200, 0, 0, 128);
    grid[maybe_index(5, 0, 3, w, h)] = rgba8(0, 200, 0, 255);

    t = vx_distance_texture_from_3dgrid(grid, w, h, d, sx, sy, sz, 100.0f);
    assert(t);

    reference_nearest(grid, w, h, d, sx, sy, sz, 100.0f, nearest, distances);

    for (size_t i = 0; i < w * h * d; ++i) {
        if (nearest[i] != (size_t)VX_DISTANCE_NO_SOURCE) {
            expect_index(t, i, nearest[i], ok);
            if (fabs(t->distances[i] - distances[i]) > 1e-4 * (1.0 + distances[i])) {
                printf("  distance mismatch at %zu: %f expected %f\n",
                    i, (double)t->distances[i], (double)distances[i]);
                *ok = 0;
            }
        } else {
            assert(t->nearest[i] == VX_DISTANCE_NO_SOURCE);
        }
        expect_step(t, i, half_diagonal, ok);
    }

    vx_distance_texture_free(t);
    puts("non-uniform cell sizes, 4-deep grid: ok");
}

static void check_narrow_band(int* ok)
{
    unsigned int grid[6 * 5 * 4];
    vx_distance_texture_t* t;
    size_t nearest[6 * 5 * 4];
    float distances[6 * 5 * 4];
    size_t w = 6, h = 5, d = 4;
    float max_distance = 1.5f;
    double half_diagonal = 0.5 * sqrt(3.0);
    size_t volume = w * h * d;

    memset(grid, 0, sizeof(grid));
    grid[maybe_index(1, 1, 1, w, h)] = rgba8(50, 50, 50, 255);

    t = vx_distance_texture_from_3dgrid(grid, w, h, d, 1.0f, 1.0f, 1.0f, max_distance);
    assert(t);

    reference_nearest(grid, w, h, d, 1.0f, 1.0f, 1.0f, max_distance, nearest, distances);

    for (size_t i = 0; i < volume; ++i) {
        if (nearest[i] != (size_t)VX_DISTANCE_NO_SOURCE) {
            expect_index(t, i, nearest[i], ok);
            expect_distance(t, i, distances[i], ok);
        } else {
            // Outside the band: clamp to max_distance and no source marker.
            if (t->nearest[i] != VX_DISTANCE_NO_SOURCE) {
                printf("  band mismatch at %zu: nearest=%u expected no source\n",
                    i, t->nearest[i]);
                *ok = 0;
            }
            expect_distance(t, i, max_distance, ok);
        }
        expect_step(t, i, half_diagonal, ok);
    }

    // A cell just outside the band: center distance 2 > 1.5.
    expect_index(t, maybe_index(3, 1, 1, w, h), 0xffffffffu, ok);
    expect_distance(t, maybe_index(3, 1, 1, w, h), 1.5f, ok);

    vx_distance_texture_free(t);
    puts("narrow band: ok");
}

static void check_empty_field(int* ok)
{
    unsigned int grid[4 * 3 * 2];
    vx_distance_texture_t* t;
    size_t w = 4, h = 3, d = 2;
    float max_distance = 2.5f;
    double half_diagonal = 0.5 * sqrt(3.0);
    size_t volume = w * h * d;

    memset(grid, 0, sizeof(grid));

    t = vx_distance_texture_from_3dgrid(grid, w, h, d, 1.0f, 1.0f, 1.0f, max_distance);
    assert(t);

    for (size_t i = 0; i < volume; ++i) {
        if (t->nearest[i] != VX_DISTANCE_NO_SOURCE) {
            printf("  empty mismatch at %zu: nearest=%u\n", i, t->nearest[i]);
            *ok = 0;
        }
        expect_distance(t, i, max_distance, ok);
        expect_step(t, i, half_diagonal, ok);
        // Truncated distance minus the same half diagonal, clamped at zero.
        if (t->safe_steps[i] != 0.0f) {
            double expected = (double)max_distance - half_diagonal;
            if (fabs((double)t->safe_steps[i] - expected) > 1e-5) {
                printf("  empty step mismatch at %zu\n", i);
                *ok = 0;
            }
        }
    }

    vx_distance_texture_free(t);
    puts("empty texture field: ok");
}

static void check_legacy_interfaces(void)
{
    vx_mesh_t* m = vx_mesh_alloc(3, 3);
    vx_point_cloud_t* p;
    vx_mesh_t* voxel_mesh;

    m->vertices[0] = (vx_vertex_t){ .x = -0.6f, .y = 0.1f, .z = 0 };
    m->vertices[1] = (vx_vertex_t){ .x = 1.6f, .y = 0.1f, .z = 0 };
    m->vertices[2] = (vx_vertex_t){ .x = 0.3f, .y = 1.4f, .z = 0 };
    for (int i = 0; i < 3; ++i) { m->indices[i] = (unsigned int)i; }

    p = vx_voxelize_pc(m, 1, 1, 1, 0.01f);
    assert(p && p->nvertices > 0);
    vx_point_cloud_free(p);

    voxel_mesh = vx_voxelize(m, 0.25f, 0.25f, 0.25f, 0.01f);
    assert(voxel_mesh && voxel_mesh->nvertices > 0);
    vx_mesh_free(voxel_mesh);

    vx_mesh_free(m);
    puts("legacy mesh and point cloud interfaces: ok");
}

static void check_grid_integration(int* ok)
{
    vx_mesh_t* m = vx_color_mesh_alloc(3, 3);
    unsigned int* grid;
    vx_distance_texture_t* t;
    size_t w, h, d, volume;
    size_t nearest[6 * 5 * 4];
    float distances[6 * 5 * 4];

    m->vertices[0] = (vx_vertex_t){ .x = -1.0f, .y = -1.0f, .z = -1.0f };
    m->vertices[1] = (vx_vertex_t){ .x = 1.0f, .y = -0.7f, .z = 0.75f };
    m->vertices[2] = (vx_vertex_t){ .x = -0.5f, .y = 1.0f, .z = 0.2f };
    for (int i = 0; i < 3; ++i) {
        m->indices[i] = (unsigned int)i;
        m->colors[i].r = 1.0f;
    }

    w = 6; h = 5; d = 4;
    volume = w * h * d;
    grid = vx_voxelize_snap_3dgrid(m, (unsigned int)w, (unsigned int)h, (unsigned int)d);
    assert(grid);

    // The texture really has occupied (alpha non-zero) and empty cells.
    {
        size_t hits = 0;
        for (size_t i = 0; i < volume; ++i) {
            if (((grid[i] >> 24) & 0xffu) != 0) { ++hits; }
        }
        assert(hits > 0 && hits < volume);
    }

    t = vx_distance_texture_from_3dgrid(grid, (unsigned int)w, (unsigned int)h,
        (unsigned int)d, 0.4f, 0.4f, 0.4f, 100.0f);
    assert(t);
    reference_nearest(grid, w, h, d, 0.4f, 0.4f, 0.4f, 100.0f, nearest, distances);

    for (size_t i = 0; i < volume; ++i) {
        if (nearest[i] != (size_t)VX_DISTANCE_NO_SOURCE) {
            expect_index(t, i, nearest[i], ok);
            if (fabs(t->distances[i] - distances[i]) > 1e-4 * (1.0 + distances[i])) {
                printf("  integration distance mismatch at %zu\n", i);
                *ok = 0;
            }
        }
        // The occupied cell centers themselves are sources (distance 0).
        if (((grid[i] >> 24) & 0xffu) != 0) {
            expect_index(t, i, i, ok);
            expect_distance(t, i, 0.0f, ok);
        }
    }

    vx_distance_texture_free(t);
    free(grid);
    vx_mesh_free(m);
    puts("snap_3dgrid -> distance texture integration: ok");
}

static void check_randomized(int* ok)
{
    enum { W = 7, H = 6, D = 5, VOLUME = W * H * D };
    unsigned int grid[VOLUME];
    size_t nearest[VOLUME];
    float distances[VOLUME];
    unsigned int seed = 12345u;

    for (int trial = 0; trial < 40; ++trial) {
        float sx = 0.25f + (float)(trial % 5) * 0.5f;
        float sy = 0.5f + (float)((trial / 5) % 4) * 0.75f;
        float sz = 1.0f + (float)((trial / 7) % 3) * 1.25f;
        float max_distance = trial % 3 == 0 ? 2.0f : (trial % 3 == 1 ? 6.0f : 1000.0f);
        vx_distance_texture_t* t;
        double half_diagonal = 0.5 * sqrt((double)sx * sx + (double)sy * sy + (double)sz * sz);
        size_t occupied = 0;

        for (size_t i = 0; i < VOLUME; ++i) {
            seed = seed * 1103515245u + 12345u;
            // Sparse occupancy so most cells are far from any source.
            if ((seed >> 16) % 9 < 2) {
                grid[i] = rgba8((unsigned char)(seed & 0xff),
                    (unsigned char)((seed >> 8) & 0xff),
                    (unsigned char)((seed >> 16) & 0xff),
                    (unsigned char)(((seed >> 24) & 0xff) | 1u));
                ++occupied;
            } else {
                grid[i] = 0;
            }
        }
        if (occupied == 0) { grid[0] = rgba8(1, 2, 3, 255); }

        t = vx_distance_texture_from_3dgrid(grid, W, H, D, sx, sy, sz, max_distance);
        assert(t);
        reference_nearest(grid, W, H, D, sx, sy, sz, max_distance, nearest, distances);

        for (size_t i = 0; i < VOLUME; ++i) {
            if (nearest[i] != (size_t)VX_DISTANCE_NO_SOURCE) {
                double got = (double)t->distances[i];
                double want = (double)distances[i];

                if (t->nearest[i] != (unsigned int)nearest[i]) {
                    // Allow a different index only when it is an exact tie.
                    size_t s = t->nearest[i];
                    double sx_off = ((double)(s % W) - (double)(i % W)) * sx;
                    double sy_off = ((double)((s / W) % H) - (double)((i / W) % H)) * sy;
                    double sz_off = ((double)(s / (W * H)) - (double)(i / (W * H))) * sz;
                    double alt = sqrt(sx_off * sx_off + sy_off * sy_off + sz_off * sz_off);
                    if (fabs(alt - want) > 1e-6 * (1.0 + want) || s >= (size_t)nearest[i]) {
                        printf("  random %d: nearest at %zu = %u, expected %zu\n",
                            trial, i, t->nearest[i], nearest[i]);
                        *ok = 0;
                    }
                }
                if (fabs(got - want) > 1e-4 * (1.0 + want)) {
                    printf("  random %d: distance at %zu = %f, expected %f\n",
                        trial, i, got, want);
                    *ok = 0;
                }
            } else {
                if (t->nearest[i] != VX_DISTANCE_NO_SOURCE) {
                    printf("  random %d: cell %zu should have no source\n", trial, i);
                    *ok = 0;
                }
                expect_distance(t, i, max_distance, ok);
            }
            expect_step(t, i, half_diagonal, ok);
        }

        vx_distance_texture_free(t);
    }

    puts("randomized separable transform vs brute force: ok");
}

static void check_invalid_arguments(void)
{
    unsigned int grid[8];

    memset(grid, 0, sizeof(grid));

    assert(vx_distance_texture_from_3dgrid(NULL, 2, 2, 2, 1, 1, 1, 10) == NULL);
    assert(vx_distance_texture_from_3dgrid(grid, 0, 2, 2, 1, 1, 1, 10) == NULL);
    assert(vx_distance_texture_from_3dgrid(grid, 2, 0, 2, 1, 1, 1, 10) == NULL);
    assert(vx_distance_texture_from_3dgrid(grid, 2, 2, 0, 1, 1, 1, 10) == NULL);
    assert(vx_distance_texture_from_3dgrid(grid, 2, 2, 2, 0, 1, 1, 10) == NULL);
    assert(vx_distance_texture_from_3dgrid(grid, 2, 2, 2, -1, 1, 1, 10) == NULL);
    assert(vx_distance_texture_from_3dgrid(grid, 2, 2, 2, 1, 0, 1, 10) == NULL);
    assert(vx_distance_texture_from_3dgrid(grid, 2, 2, 2, 1, 1, -2, 10) == NULL);
    assert(vx_distance_texture_from_3dgrid(grid, 2, 2, 2, 1, 1, 1, -1) == NULL);
    assert(vx_distance_texture_from_3dgrid(grid, 2, 2, 2, 1, 1, 1,
        (float)INFINITY) == NULL);

    vx_distance_texture_free(NULL);
    puts("invalid arguments: ok");
}

static void check_three_way_tie(int* ok)
{
    // Three corners of a unit square, seen from the center: all three are
    // sqrt(2) away, so the smallest linear index wins even when it is not an
    // immediate neighbour in the parabola envelope.
    unsigned int grid[9];
    vx_distance_texture_t* t;

    memset(grid, 0, sizeof(grid));
    grid[0] = rgba8(255, 0, 0, 255);     // (0,0), linear 0
    grid[2] = rgba8(0, 255, 0, 255);     // (2,0), linear 2
    grid[6] = rgba8(0, 0, 255, 255);     // (0,2), linear 6

    t = vx_distance_texture_from_3dgrid(grid, 3, 3, 1, 1, 1, 1, 10.0f);
    assert(t);

    expect_index(t, 4, 0, ok);                               // center (1,1)
    expect_distance(t, 4, (float)sqrt(2.0), ok);

    vx_distance_texture_free(t);
    puts("three-way exact tie: ok");
}

static void check_boundary_and_degenerate(int* ok)
{
    // max_distance == 0: only occupied centers qualify; all steps are zero.
    {
        unsigned int grid[9];
        vx_distance_texture_t* t;

        memset(grid, 0, sizeof(grid));
        grid[4] = rgba8(9, 9, 9, 255);
        t = vx_distance_texture_from_3dgrid(grid, 3, 3, 1, 1, 1, 1, 0.0f);
        assert(t);
        for (size_t i = 0; i < 9; ++i) {
            if (i == 4) {
                expect_index(t, i, 4, ok);
                expect_distance(t, i, 0.0f, ok);
            } else {
                assert(t->nearest[i] == VX_DISTANCE_NO_SOURCE);
                expect_distance(t, i, 0.0f, ok);
            }
            if (t->safe_steps[i] != 0.0f) {
                printf("  max_distance=0 step at %zu should be 0\n", i);
                *ok = 0;
            }
        }
        vx_distance_texture_free(t);
    }

    // Distance exactly equal to max_distance must stay a valid source.
    {
        unsigned int grid[5];
        vx_distance_texture_t* t;

        memset(grid, 0, sizeof(grid));
        grid[0] = rgba8(1, 1, 1, 255);
        t = vx_distance_texture_from_3dgrid(grid, 5, 1, 1, 1, 1, 1, 2.0f);
        assert(t);
        expect_index(t, 2, 0, ok);
        expect_distance(t, 2, 2.0f, ok);
        expect_index(t, 3, 0xffffffffu, ok);  // 3 > 2
        expect_distance(t, 3, 2.0f, ok);
        vx_distance_texture_free(t);
    }

    // Every cell occupied: each cell is its own nearest source.
    {
        unsigned int grid[12];
        vx_distance_texture_t* t;

        memset(grid, 0, sizeof(grid));
        for (size_t i = 0; i < 12; ++i) { grid[i] = rgba8(0, 0, 0, 255); }
        t = vx_distance_texture_from_3dgrid(grid, 4, 3, 1, 1, 1, 1, 10.0f);
        assert(t);
        for (size_t i = 0; i < 12; ++i) {
            expect_index(t, i, i, ok);
            expect_distance(t, i, 0.0f, ok);
        }
        vx_distance_texture_free(t);
    }

    // Degenerate aspect ratios: one cell thick on two axes.
    {
        unsigned int grid[6];
        vx_distance_texture_t* t;

        memset(grid, 0, sizeof(grid));
        grid[5] = rgba8(1, 2, 3, 255);
        t = vx_distance_texture_from_3dgrid(grid, 6, 1, 1, 2.0f, 2.0f, 2.0f, 100.0f);
        assert(t);
        for (size_t i = 0; i < 6; ++i) {
            expect_index(t, i, 5, ok);
            expect_distance(t, i, (float)((double)(5 - i) * 2.0), ok);
        }
        vx_distance_texture_free(t);

        memset(grid, 0, sizeof(grid));
        grid[5] = rgba8(1, 2, 3, 255);
        t = vx_distance_texture_from_3dgrid(grid, 1, 1, 6, 3.0f, 3.0f, 3.0f, 100.0f);
        assert(t);
        for (size_t i = 0; i < 6; ++i) {
            expect_index(t, i, 5, ok);
            expect_distance(t, i, (float)((double)(5 - i) * 3.0), ok);
        }
        vx_distance_texture_free(t);
    }

    puts("boundary, degenerate aspect ratios, max_distance 0: ok");
}



static void print_probe(char const* label, vx_distance_texture_t const* t, size_t i)
{
    if (t->nearest[i] == VX_DISTANCE_NO_SOURCE) {
        printf("  %-24s index=%zu nearest=NO_SOURCE distance=%.3f safe_step=%.3f\n",
            label, i, (double)t->distances[i], (double)t->safe_steps[i]);
    } else {
        printf("  %-24s index=%zu nearest=%u distance=%.3f safe_step=%.3f\n",
            label, i, t->nearest[i], (double)t->distances[i], (double)t->safe_steps[i]);
    }
}

static void demo(void)
{
    unsigned int grid[6 * 5 * 4];
    vx_distance_texture_t* t;
    size_t w = 6, h = 5, d = 4;
    size_t seed_a, seed_b, probe_a, probe_b, band_out, empty_cell = 0;

    memset(grid, 0, sizeof(grid));
    // Distance between centers uses the physical cell sizes (0.5, 1, 2).
    // seed_a (0,0,0) and seed_b (4,0,0) lie 2.0 world units apart on X.
    // Cell (2,2,0) is dx=2 cells, dy=2 cells from either seed, so both are
    // sqrt(1.0 + 4.0) away: an exact tie resolved to the smaller index.
    // Cell (2,0,0) is 1.0 world unit from each seed on X.
    seed_a = maybe_index(0, 0, 0, w, h);
    seed_b = maybe_index(4, 0, 0, w, h);
    grid[seed_a] = rgba8(255, 0, 0, 255);   // red
    grid[seed_b] = rgba8(0, 0, 255, 255);   // blue
    grid[maybe_index(3, 3, 2, w, h)] = rgba8(0, 200, 0, 255);

    t = vx_distance_texture_from_3dgrid(grid, w, h, d, 0.5f, 1.0f, 2.0f, 8.0f);
    assert(t);

    // Probe equidistant from both seeds: cell (2,2,0) lies two cells along
    // X and two cells along Y from either seed, so both are
    //   sqrt((2 * 0.5)^2 + (2 * 1.0)^2) = sqrt(5)
    // apart: an exact tie that must pick the smaller linear index.
    probe_a = maybe_index(2, 2, 0, w, h);
    probe_b = maybe_index(2, 0, 0, w, h);   // 2*0.5 = 1.0 from each on X
    band_out = maybe_index(5, 4, 3, w, h);

    printf("distance texture %zux%zux%zu, cell sizes 0.5/1/2\n", w, h, d);
    printf("seeds: linear %zu (red), linear %zu (blue)\n", seed_a, seed_b);
    print_probe("equidistant cell", t, probe_a);
    print_probe("equidistant cell 2", t, probe_b);
    print_probe("far cell", t, band_out);
    print_probe("green seed cell", t, maybe_index(3, 3, 2, w, h));

    vx_distance_texture_free(t);

    // Narrow band around a single seed, plus a fully empty field.
    memset(grid, 0, sizeof(grid));
    grid[maybe_index(1, 1, 1, w, h)] = rgba8(50, 50, 50, 255);
    t = vx_distance_texture_from_3dgrid(grid, w, h, d, 1.0f, 1.0f, 1.0f, 1.5f);
    assert(t);
    printf("narrow band (max_distance 1.5), single seed at linear %zu\n",
        maybe_index(1, 1, 1, w, h));
    print_probe("in band", t, maybe_index(2, 1, 1, w, h));
    print_probe("outside band", t, maybe_index(3, 1, 1, w, h));
    vx_distance_texture_free(t);

    memset(grid, 0, sizeof(grid));
    t = vx_distance_texture_from_3dgrid(grid, w, h, d, 1.0f, 1.0f, 1.0f, 2.5f);
    assert(t);
    printf("empty texture field (max_distance 2.5)\n");
    print_probe("empty cell", t, empty_cell);
    vx_distance_texture_free(t);
}

int main(void)
{
    int ok = 1;

    demo();
    check_legacy_interfaces();
    check_grid_integration(&ok);
    check_exact_tie(&ok);
    check_three_way_tie(&ok);
    check_nonuniform_axes(&ok);
    check_narrow_band(&ok);
    check_empty_field(&ok);
    check_randomized(&ok);
    check_invalid_arguments();
    check_boundary_and_degenerate(&ok);

    if (!ok) {
        puts("FAILED");
        return 1;
    }
    puts("ALL CHECKS PASSED");
    return 0;
}
