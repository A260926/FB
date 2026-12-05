//=====================================================================
//
// reyes.h - bounded microgrid (Reyes-style) surface pipeline for mini3d
//
// Renders bicubic patches with procedural sinusoidal displacement by
// split/dice directly into the original mini3d trapezoid/scanline
// raster path.  See README.md ("Reyes surface pipeline") for the
// control point layout, memory limits and failure returns.
//
//=====================================================================
#ifndef REYES_H
#define REYES_H

#include <stddef.h>
#include <stdint.h>
#include "mini3d.h"

#ifdef __cplusplus
extern "C" {
#endif

// A bicubic Bezier patch with procedural displacement.
// cp[4*j+i] is the control point at (u=i/3, v=j/3); u,v in [0,1].
// World surface: S(u,v) = sum_i sum_j B_i^3(u) B_j^3(v) cp[4*j+i]
//                        + displacement_axis * amplitude
//                          * sin(2*pi*ku*u) * sin(2*pi*kv*v)
// The displacement is exactly zero on all four boundary edges.
typedef struct {
    double cp[16][3], color[3], amplitude;
    unsigned ku, kv;
    uint64_t edge_id[4];        // edge order: u=0, u=1, v=0, v=1
    unsigned edge_reverse[4];   // local t maps to common t or 1-t
} reyes_patch;

typedef struct { double world[3], uv[2]; } reyes_vertex;

typedef struct {
    unsigned max_grid_vertices, max_depth;
    double max_edge_pixels, near_z, far_z;
    double displacement_axis[3], light_dir[3], ambient;
    int occlusion;
    void (*microtriangle)(size_t patch, const reyes_vertex vertices[3], void *user);
    void *user;
} reyes_options;

typedef struct {
    size_t bound_tests, split_nodes, diced_grids, shaded_vertices;
    size_t emitted_triangles, occluded_nodes, peak_grid_vertices, peak_live_vertices;
} reyes_stats;

// Returns  1 on success (device color/depth and *stats are published),
//          0 on parameter/allocation errors,
//         -1 when fineness/capacity cannot be met within max_depth.
// On any failure the device color/depth, device state and *stats keep
// their previous values.
int reyes_render(device_t *device, const reyes_patch *patches, size_t count,
                 const reyes_options *options, reyes_stats *stats);

#ifdef __cplusplus
}
#endif

#endif /* REYES_H */
