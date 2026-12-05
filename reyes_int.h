//=====================================================================
//
// reyes_int.h - internal interface shared by reyes.c and reyes_grid.c
//
//=====================================================================
#ifndef REYES_INT_H
#define REYES_INT_H

#include "mini3d.h"
#include "reyes.h"

#define REYES_PI 3.14159265358979323846

// One evaluated grid vertex (world position, shaded color, parameter).
typedef struct {
    double w[3];
    float  r, g, b;
    double u, v;
} reyes_gv;

// Per-call shared context (camera constants, normalized options).
typedef struct {
    device_t *device;
    const reyes_options *opt;
    reyes_stats *stats;
    double p00, p11;            // projection scales (m[0][0], m[1][1])
    double vw, vh;              // viewport size in pixels
    double view[4][4];          // view matrix (double copy)
    double proj[4][4];          // projection matrix (double copy)
    double near_z, far_z;
    double axis[3];             // normalized displacement axis
    double light[3];            // normalized light direction
    double step_px;             // max_edge_pixels / 2.5 (fineness quantum)
    void *scratch;              // per-leaf vertex buffer (max_grid_vertices)
    // preallocated annulus work arrays (sized from max_grid_vertices)
    unsigned *aux_iloop, *aux_ov, *aux_iv;
    double *aux_oa, *aux_ia;
} reyes_ctx;

// ---- reyes_grid.c: evaluation, bounds, dicing, clipped submission ----

// Evaluate the displaced surface and its analytic partial derivatives.
void reyes_eval(const double cp[16][3], const double axis[3], double amp,
                unsigned ku, unsigned kv, double u, double v,
                double out_p[3], double out_du[3], double out_dv[3]);

// Extract the sub-patch control points for uv range via de Casteljau.
void reyes_subpatch(const double cp[16][3], double u0, double u1,
                    double v0, double v1, double out[16][3]);

// Conservative displaced AABB of the sub-patch over [u0,u1]x[v0,v1].
// sub holds the sub-patch control points for that range.
void reyes_bound(const double sub[16][3], const double axis[3], double amp,
                 unsigned ku, unsigned kv, double u0, double u1,
                 double v0, double v1, double bmin[3], double bmax[3]);

// Per-component bounds of dS/du and dS/dv over the sub-patch uv range.
void reyes_deriv_bound(const double sub[16][3], const double axis[3],
                       double amp, unsigned ku, unsigned kv,
                       double u0, double u1, double v0, double v1,
                       double du[3], double dv[3]);

// Max screen-space length (pixels) of a world step of size (du,dv) at
// view depth >= zeff.
double reyes_screen_rate(const reyes_ctx *ctx, const double du[3],
                         const double dv[3], double zeff,
                         double *out_u, double *out_v);

// Conservative min view-space z of a world AABB (8 corners).
double reyes_min_view_z(const reyes_ctx *ctx, const double bmin[3],
                        const double bmax[3]);

// Boundary station granularity (log2 segments) for one patch edge curve.
// is_u: 1 for a v=const edge (parameter u), 0 for a u=const edge.
unsigned reyes_edge_gran(const reyes_ctx *ctx, const reyes_patch *p,
                         int is_u, double e, double t0, double t1);

// Dice one leaf: evaluate interior grid + boundary stations, triangulate
// (interior grid + transition annulus) and emit every microtriangle to
// the staging raster through the production clip/trapezoid path.
// segs[4] are the boundary segment counts for edges u=u0,u=u1,v=v0,v=v1.
// Updates stats (shaded_vertices, emitted_triangles, peaks).
void reyes_dice_grid(reyes_ctx *ctx, size_t patch_index,
                     const reyes_patch *p, double u0, double u1,
                     double v0, double v1, unsigned ni, unsigned nj,
                     const unsigned segs[4]);

#endif /* REYES_INT_H */
