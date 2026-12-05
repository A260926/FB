//=====================================================================
//
// reyes.c - bounded microgrid pipeline orchestration.
//
// Split phase builds a per-patch quadtree (capacity driven), a
// reconciliation phase fixes shared boundary station granularities
// (including cross-patch shared edges matched by edge_id), and the
// render phase streams leaf grids through reyes_grid.c into the
// original mini3d raster path, with optional hierarchical occlusion
// culling against the actually committed depth.
//
//=====================================================================
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "reyes_int.h"

//---------------------------------------------------------------------
// quadtree
//---------------------------------------------------------------------

typedef struct rnode {
    double u0, u1, v0, v1;      // parametric range
    unsigned depth;
    int is_leaf;
    int culled;                 // fully outside the six frustum planes
    unsigned ni, nj;            // interior grid resolution (leaf)
    unsigned segs[4];           // boundary segments per edge (leaf)
    double bmin[3], bmax[3];    // conservative displaced AABB
    struct rnode *ch[4];        // children: (u,v) = 00,10,01,11
} rnode;

typedef struct {
    const reyes_patch *in;      // caller patch
    rnode *root;
    unsigned gran[4];           // reconciled granularity of the 4 edges
} rpatch;

typedef struct {
    reyes_ctx ctx;
    rpatch *rp;
    size_t nrp;
    unsigned max_depth;
    unsigned max_grid;
} rwork;

//---------------------------------------------------------------------
// frustum / occlusion bound checks
//---------------------------------------------------------------------

// Transform a world AABB corner to clip space (row-vector convention:
// output component j = sum_i input_i * M[i][j]).
static void rclip_point(const reyes_ctx *ctx, const double p[3], double out[4]) {
    double vx = ctx->view[0][0] * p[0] + ctx->view[1][0] * p[1] +
                ctx->view[2][0] * p[2] + ctx->view[3][0];
    double vy = ctx->view[0][1] * p[0] + ctx->view[1][1] * p[1] +
                ctx->view[2][1] * p[2] + ctx->view[3][1];
    double vz = ctx->view[0][2] * p[0] + ctx->view[1][2] * p[1] +
                ctx->view[2][2] * p[2] + ctx->view[3][2];
    out[0] = ctx->proj[0][0] * vx;
    out[1] = ctx->proj[1][1] * vy;
    out[2] = ctx->proj[2][2] * vz + ctx->proj[3][2];
    out[3] = vz;
}

static int rclip_outside(const double c[4], int plane) {
    switch (plane) {
    case 0: return c[0] < -c[3];
    case 1: return c[0] >  c[3];
    case 2: return c[1] < -c[3];
    case 3: return c[1] >  c[3];
    case 4: return c[2] <  0.0;
    default: return c[2] >  c[3];
    }
}

// Conservative six-plane rejection of a displaced AABB.  A block that
// crosses the eye plane is never rejected (its homogeneous bounds are
// not corner-representable).
static int reyes_frustum_out(reyes_ctx *ctx, const double bmin[3],
                             const double bmax[3]) {
    double c[8][4];
    int i, plane, xi, yi, zi;
    ctx->stats->bound_tests++;
    for (xi = 0; xi < 2; xi++) for (yi = 0; yi < 2; yi++) for (zi = 0; zi < 2; zi++) {
        double p[3];
        p[0] = xi ? bmax[0] : bmin[0];
        p[1] = yi ? bmax[1] : bmin[1];
        p[2] = zi ? bmax[2] : bmin[2];
        i = xi * 4 + yi * 2 + zi;
        rclip_point(ctx, p, c[i]);
        if (c[i][3] <= 0.0) return 0;       // crosses the eye plane
    }
    for (plane = 0; plane < 6; plane++) {
        int all = 1;
        for (i = 0; i < 8; i++) {
            if (!rclip_outside(c[i], plane)) { all = 0; break; }
        }
        if (all) return 1;
    }
    return 0;
}

// Conservative hierarchical occlusion test against the committed depth:
// cull only when every pixel of the projection range is covered and
// strictly in front of the whole displaced block.
static int reyes_occluded(reyes_ctx *ctx, const double bmin[3],
                          const double bmax[3]) {
    device_t *device = ctx->device;
    double sxmin = 0.0, sxmax = 0.0, symin = 0.0, symax = 0.0;
    double zmin = 0.0;
    float max_rhw;
    int i, xi, yi, zi, x, y, ix0, ix1, iy0, iy1;
    ctx->stats->bound_tests++;
    for (xi = 0; xi < 2; xi++) for (yi = 0; yi < 2; yi++) for (zi = 0; zi < 2; zi++) {
        double p[3], c[4], sx, sy, vz;
        p[0] = xi ? bmax[0] : bmin[0];
        p[1] = yi ? bmax[1] : bmin[1];
        p[2] = zi ? bmax[2] : bmin[2];
        rclip_point(ctx, p, c);
        if (c[3] <= 0.0) return 0;          // crosses the eye plane
        sx = (c[0] / c[3] + 1.0) * ctx->vw * 0.5;
        sy = (1.0 - c[1] / c[3]) * ctx->vh * 0.5;
        vz = ctx->view[0][2] * p[0] + ctx->view[1][2] * p[1] +
             ctx->view[2][2] * p[2] + ctx->view[3][2];
        i = xi * 4 + yi * 2 + zi;
        if (i == 0) {
            sxmin = sxmax = sx; symin = symax = sy; zmin = vz;
        } else {
            if (sx < sxmin) sxmin = sx;
            if (sx > sxmax) sxmax = sx;
            if (sy < symin) symin = sy;
            if (sy > symax) symax = sy;
            if (vz < zmin) zmin = vz;
        }
    }
    if (zmin <= 0.0) return 0;
    // nearest possible fragment rhw, computed in the same float precision
    // the rasterizer uses so equal depths compare equal (never culled)
    max_rhw = 1.0f / (float)zmin;
    ix0 = (int)floor(sxmin); if (ix0 < 0) ix0 = 0;
    iy0 = (int)floor(symin); if (iy0 < 0) iy0 = 0;
    ix1 = (int)ceil(sxmax);  if (ix1 > device->width - 1) ix1 = device->width - 1;
    iy1 = (int)ceil(symax);  if (iy1 > device->height - 1) iy1 = device->height - 1;
    if (ix0 > ix1 || iy0 > iy1) return 0;
    for (y = iy0; y <= iy1; y++) {
        const float *zb = device->zbuffer[y];
        for (x = ix0; x <= ix1; x++) {
            if (zb[x] <= max_rhw) return 0; // uncovered or not strictly nearer
        }
    }
    return 1;
}

//---------------------------------------------------------------------
// quadtree construction (capacity driven split)
//---------------------------------------------------------------------

// Compute the leaf dice resolution for a node range and test capacity.
static int reyes_node_leaf(reyes_ctx *ctx, const reyes_patch *p, rnode *nd,
                           unsigned max_grid) {
    double sub[16][3];
    double du[3], dv[3], ru, rv, zeff;
    size_t need;
    reyes_subpatch(p->cp, nd->u0, nd->u1, nd->v0, nd->v1, sub);
    reyes_bound(sub, ctx->axis, p->amplitude, p->ku, p->kv,
                nd->u0, nd->u1, nd->v0, nd->v1, nd->bmin, nd->bmax);
    if (reyes_frustum_out(ctx, nd->bmin, nd->bmax)) {
        nd->culled = 1;
        nd->is_leaf = 1;
        return 1;
    }
    reyes_deriv_bound(sub, ctx->axis, p->amplitude, p->ku, p->kv,
                      nd->u0, nd->u1, nd->v0, nd->v1, du, dv);
    zeff = reyes_min_view_z(ctx, nd->bmin, nd->bmax);
    if (zeff < ctx->near_z) zeff = ctx->near_z;
    reyes_screen_rate(ctx, du, dv, zeff, &ru, &rv);
    nd->ni = (unsigned)ceil((nd->u1 - nd->u0) * ru / ctx->step_px);
    nd->nj = (unsigned)ceil((nd->v1 - nd->v0) * rv / ctx->step_px);
    if (nd->ni < 1) nd->ni = 1;
    if (nd->nj < 1) nd->nj = 1;
    need = (size_t)(nd->ni + 1) * (nd->nj + 1) + 8;
    nd->is_leaf = (need <= max_grid);
    return 1;
}

static rnode *reyes_node_new(double u0, double u1, double v0, double v1,
                             unsigned depth) {
    rnode *nd = (rnode *)calloc(1, sizeof(rnode));
    if (!nd) return NULL;
    nd->u0 = u0; nd->u1 = u1; nd->v0 = v0; nd->v1 = v1;
    nd->depth = depth;
    return nd;
}

// Recursively split until every leaf's grid fits capacity (with a small
// margin for boundary stations); the reconciliation loop refines later.
static int reyes_build(reyes_ctx *ctx, const reyes_patch *p, rnode *nd,
                       unsigned max_grid, unsigned max_depth) {
    double um, vm;
    int k;
    reyes_node_leaf(ctx, p, nd, max_grid);
    if (nd->is_leaf) return 1;
    if (nd->depth >= max_depth) return 0;   // cannot satisfy within max_depth
    um = (nd->u0 + nd->u1) * 0.5;
    vm = (nd->v0 + nd->v1) * 0.5;
    nd->ch[0] = reyes_node_new(nd->u0, um, nd->v0, vm, nd->depth + 1);
    nd->ch[1] = reyes_node_new(um, nd->u1, nd->v0, vm, nd->depth + 1);
    nd->ch[2] = reyes_node_new(nd->u0, um, vm, nd->v1, nd->depth + 1);
    nd->ch[3] = reyes_node_new(um, nd->u1, vm, nd->v1, nd->depth + 1);
    for (k = 0; k < 4; k++) {
        if (!nd->ch[k]) return -1;
    }
    ctx->stats->split_nodes++;
    for (k = 0; k < 4; k++) {
        int r = reyes_build(ctx, p, nd->ch[k], max_grid, max_depth);
        if (r != 1) return r;
    }
    return 1;
}

static void reyes_node_free(rnode *nd) {
    int k;
    if (!nd) return;
    for (k = 0; k < 4; k++) reyes_node_free(nd->ch[k]);
    free(nd);
}

//---------------------------------------------------------------------
// boundary granularity reconciliation
//---------------------------------------------------------------------

// Collect leaves into a flat list (uv order).
static int reyes_collect(rnode *nd, rnode **out, size_t *n, size_t cap) {
    int k;
    if (nd->is_leaf) {
        if (nd->culled) return 1;
        if (*n >= cap) return 0;
        out[(*n)++] = nd;
        return 1;
    }
    for (k = 0; k < 4; k++) {
        if (!reyes_collect(nd->ch[k], out, n, cap)) return 0;
    }
    return 1;
}

static size_t reyes_count_leaves(rnode *nd) {
    int k;
    size_t n = 0;
    if (nd->is_leaf) return nd->culled ? 0 : 1;
    for (k = 0; k < 4; k++) n += reyes_count_leaves(nd->ch[k]);
    return n;
}

// Split one leaf into four children (used by the capacity loop).
static int reyes_split_leaf(reyes_ctx *ctx, const reyes_patch *p, rnode *nd,
                            unsigned max_depth) {
    double um, vm;
    int k;
    if (nd->depth >= max_depth) return 0;
    um = (nd->u0 + nd->u1) * 0.5;
    vm = (nd->v0 + nd->v1) * 0.5;
    nd->ch[0] = reyes_node_new(nd->u0, um, nd->v0, vm, nd->depth + 1);
    nd->ch[1] = reyes_node_new(um, nd->u1, nd->v0, vm, nd->depth + 1);
    nd->ch[2] = reyes_node_new(nd->u0, um, vm, nd->v1, nd->depth + 1);
    nd->ch[3] = reyes_node_new(um, nd->u1, vm, nd->v1, nd->depth + 1);
    for (k = 0; k < 4; k++) {
        if (!nd->ch[k]) return -1;
        reyes_node_leaf(ctx, p, nd->ch[k], 0);
        nd->ch[k]->is_leaf = 1;             // capacity re-checked next pass
    }
    nd->is_leaf = 0;
    ctx->stats->split_nodes++;
    return 1;
}

// Reconcile boundary granularities for one patch and fill leaf segs[].
// Shared original edges additionally take the neighbor patch's value.
static int reyes_reconcile(reyes_ctx *ctx, rpatch *rp, rnode **leaves,
                           size_t nleaves, unsigned max_grid) {
    const reyes_patch *p = rp->in;
    size_t a, b;
    unsigned depth = 0;
    int overflow = 0;
    (void)ctx;
    for (a = 0; a < nleaves; a++) {
        rnode *L = leaves[a];
        unsigned g[4];
        int e;
        // original edges start from the reconciled patch granularity
        g[0] = (L->u0 == 0.0) ? rp->gran[0] : 0;
        g[1] = (L->u1 == 1.0) ? rp->gran[1] : 0;
        g[2] = (L->v0 == 0.0) ? rp->gran[2] : 0;
        g[3] = (L->v1 == 1.0) ? rp->gran[3] : 0;
        // internal edges: scan neighbors sharing the edge line
        for (e = 0; e < 4; e++) {
            double line, lo, hi;
            int vertical = (e < 2);
            unsigned gg = g[e];
            if (vertical) {
                line = (e == 0) ? L->u0 : L->u1;
                lo = L->v0; hi = L->v1;
                if ((e == 0 && line == 0.0) || (e == 1 && line == 1.0)) {
                    // original edge: already handled above
                } else {
                    gg = reyes_edge_gran(ctx, p, 0, line, lo, hi);
                }
            } else {
                line = (e == 2) ? L->v0 : L->v1;
                lo = L->u0; hi = L->u1;
                if ((e == 2 && line == 0.0) || (e == 3 && line == 1.0)) {
                    // original edge
                } else {
                    gg = reyes_edge_gran(ctx, p, 1, line, lo, hi);
                }
            }
            if (gg < L->depth) gg = L->depth;
            for (b = 0; b < nleaves; b++) {
                rnode *M = leaves[b];
                double mlo, mhi;
                if (M == L) continue;
                if (vertical) {
                    if (M->u0 != line && M->u1 != line) continue;
                    mlo = M->v0; mhi = M->v1;
                } else {
                    if (M->v0 != line && M->v1 != line) continue;
                    mlo = M->u0; mhi = M->u1;
                }
                if (mlo < hi && mhi > lo && M->depth > gg) gg = M->depth;
            }
            g[e] = gg;
        }
        for (e = 0; e < 4; e++) {
            unsigned shift = g[e] - L->depth;
            if (shift > 20) shift = 20;     // absurd boundary forces -1 later
            L->segs[e] = 1u << shift;
        }
        {
            size_t need = (size_t)(L->ni + 1) * (L->nj + 1) +
                          L->segs[0] + L->segs[1] + L->segs[2] + L->segs[3];
            if (need > max_grid) overflow = 1;
        }
        if (L->depth > depth) depth = L->depth;
    }
    return overflow ? 0 : 1;
}

//---------------------------------------------------------------------
// render traversal
//---------------------------------------------------------------------

static void reyes_render_node(reyes_ctx *ctx, size_t patch_index,
                              const reyes_patch *p, rnode *nd) {
    int k;
    if (nd->culled) return;
    if (ctx->opt->occlusion && reyes_occluded(ctx, nd->bmin, nd->bmax)) {
        ctx->stats->occluded_nodes++;
        return;
    }
    if (nd->is_leaf) {
        reyes_dice_grid(ctx, patch_index, p, nd->u0, nd->u1, nd->v0, nd->v1,
                        nd->ni, nd->nj, nd->segs);
        ctx->stats->diced_grids++;
        return;
    }
    for (k = 0; k < 4; k++) reyes_render_node(ctx, patch_index, p, nd->ch[k]);
}

//---------------------------------------------------------------------
// validation
//---------------------------------------------------------------------

static int reyes_finite3(const double v[3]) {
    return isfinite(v[0]) && isfinite(v[1]) && isfinite(v[2]);
}

static int reyes_check_device(const device_t *d, double near_z, double far_z) {
    static const double ident[4][4] = {
        {1,0,0,0},{0,1,0,0},{0,0,1,0},{0,0,0,1}
    };
    const matrix_t *w = &d->transform.world;
    const matrix_t *p = &d->transform.projection;
    const matrix_t *v = &d->transform.view;
    double ez22, ez32, tol;
    int i, j;
    if (d->width <= 0 || d->height <= 0 || !d->framebuffer || !d->zbuffer)
        return 0;
    if (d->render_state != RENDER_STATE_COLOR)
        return 0;
    for (i = 0; i < 4; i++) for (j = 0; j < 4; j++) {
        if (!isfinite(v->m[i][j])) return 0;
        if (fabs(w->m[i][j] - ident[i][j]) > 1e-4) return 0;
    }
    // projection must be a matrix_set_perspective result matching near/far
    ez22 = far_z / (far_z - near_z);
    ez32 = -near_z * far_z / (far_z - near_z);
    tol = 1e-3;
    if (!(p->m[0][0] > 0.0f) || !(p->m[1][1] > 0.0f)) return 0;
    if (fabs(p->m[2][2] - ez22) > tol * (1.0 + fabs(ez22))) return 0;
    if (fabs(p->m[3][2] - ez32) > tol * (1.0 + fabs(ez32))) return 0;
    if (fabs(p->m[2][3] - 1.0) > tol) return 0;
    if (fabs(p->m[0][1]) > tol || fabs(p->m[0][2]) > tol || fabs(p->m[0][3]) > tol)
        return 0;
    if (fabs(p->m[1][0]) > tol || fabs(p->m[1][2]) > tol || fabs(p->m[1][3]) > tol)
        return 0;
    if (fabs(p->m[2][0]) > tol || fabs(p->m[2][1]) > tol) return 0;
    if (fabs(p->m[3][0]) > tol || fabs(p->m[3][1]) > tol || fabs(p->m[3][3]) > tol)
        return 0;
    return 1;
}

static int reyes_check_patch(const reyes_patch *p) {
    int k, c;
    if (p->ku < 1 || p->ku > 8 || p->kv < 1 || p->kv > 8) return 0;
    for (c = 0; c < 3; c++) {
        if (!isfinite(p->color[c]) || p->color[c] < 0.0 || p->color[c] > 1.0)
            return 0;
        if (!isfinite(p->amplitude)) return 0;
    }
    for (k = 0; k < 16; k++) {
        if (!reyes_finite3(p->cp[k])) return 0;
    }
    return 1;
}

//---------------------------------------------------------------------
// main entry
//---------------------------------------------------------------------

int reyes_render(device_t *device, const reyes_patch *patches, size_t count,
                 const reyes_options *options, reyes_stats *stats) {
    reyes_ctx ctx;
    reyes_stats local_stats;
    rpatch *rp = NULL;
    rnode ***leaf_lists = NULL;
    size_t *leaf_counts = NULL;
    double alen, llen;
    size_t i, j, a, b;
    int rc = 1;
    device_t *dev = device;

    memset(&ctx, 0, sizeof(ctx));
    memset(&local_stats, 0, sizeof(local_stats));
    ctx.stats = &local_stats;

    // ---- parameter validation (failures keep device/stats untouched) ----
    if (!dev || !options || !stats) return 0;
    if (count > 0 && !patches) return 0;
    if (options->max_edge_pixels < 0.25 || options->max_edge_pixels > 4.0) return 0;
    if (options->max_depth < 1 || options->max_depth > 16) return 0;
    if (options->max_grid_vertices < 16 || options->max_grid_vertices > 4096) return 0;
    if (!isfinite(options->ambient) || options->ambient < 0.0 || options->ambient > 1.0)
        return 0;
    if (!isfinite(options->near_z) || !isfinite(options->far_z)) return 0;
    if (!(options->near_z > 0.0) || !(options->near_z < options->far_z)) return 0;
    if (!reyes_finite3(options->displacement_axis) ||
        !reyes_finite3(options->light_dir)) return 0;
    alen = sqrt(options->displacement_axis[0] * options->displacement_axis[0] +
                options->displacement_axis[1] * options->displacement_axis[1] +
                options->displacement_axis[2] * options->displacement_axis[2]);
    llen = sqrt(options->light_dir[0] * options->light_dir[0] +
                options->light_dir[1] * options->light_dir[1] +
                options->light_dir[2] * options->light_dir[2]);
    if (!(alen > 0.0) || !(llen > 0.0)) return 0;
    if (!reyes_check_device(dev, options->near_z, options->far_z)) return 0;
    for (i = 0; i < count; i++) {
        if (!reyes_check_patch(&patches[i])) return 0;
    }
    // nonzero edge_id must appear on exactly two edges
    for (i = 0; i < count; i++) {
        for (j = 0; j < 4; j++) {
            uint64_t id = patches[i].edge_id[j];
            size_t n = 0;
            if (id == 0) continue;
            for (a = 0; a < count; a++) {
                for (b = 0; b < 4; b++) {
                    if (patches[a].edge_id[b] == id) n++;
                }
            }
            if (n != 2) return 0;
        }
    }

    // ---- empty scene: success, color/depth preserved, stats all zero ----
    if (count == 0) {
        memset(stats, 0, sizeof(*stats));
        return 1;
    }

    // ---- shared context ----
    ctx.device = dev;
    ctx.opt = options;
    ctx.p00 = dev->transform.projection.m[0][0];
    ctx.p11 = dev->transform.projection.m[1][1];
    ctx.vw = (double)dev->width;
    ctx.vh = (double)dev->height;
    ctx.near_z = options->near_z;
    ctx.far_z = options->far_z;
    ctx.step_px = options->max_edge_pixels / 2.5;
    for (i = 0; i < 4; i++) {
        for (j = 0; j < 4; j++) {
            ctx.view[i][j] = dev->transform.view.m[i][j];
            ctx.proj[i][j] = dev->transform.projection.m[i][j];
        }
    }
    for (i = 0; i < 3; i++) {
        ctx.axis[i] = options->displacement_axis[i] / alen;
        ctx.light[i] = options->light_dir[i] / llen;
    }
    ctx.scratch = malloc(sizeof(reyes_gv) * (size_t)options->max_grid_vertices);
    rp = (rpatch *)calloc(count, sizeof(rpatch));
    leaf_lists = (rnode ***)calloc(count, sizeof(rnode **));
    leaf_counts = (size_t *)calloc(count, sizeof(size_t));
    // preallocate the annulus work arrays once so the render phase has
    // no allocation (and hence no allocation failure) at all
    ctx.aux_iloop = (unsigned *)malloc(sizeof(unsigned) * 4 * options->max_grid_vertices);
    ctx.aux_ov = (unsigned *)malloc(sizeof(unsigned) * (options->max_grid_vertices + 1));
    ctx.aux_iv = (unsigned *)malloc(sizeof(unsigned) * (4 * options->max_grid_vertices + 1));
    ctx.aux_oa = (double *)malloc(sizeof(double) * (options->max_grid_vertices + 1));
    ctx.aux_ia = (double *)malloc(sizeof(double) * (4 * options->max_grid_vertices + 1));
    if (!ctx.scratch || !rp || !leaf_lists || !leaf_counts ||
        !ctx.aux_iloop || !ctx.aux_ov || !ctx.aux_iv || !ctx.aux_oa || !ctx.aux_ia) {
        rc = 0;
        goto done;
    }

    // ---- split phase: build one quadtree per patch ----
    for (i = 0; i < count; i++) {
        rp[i].in = &patches[i];
        rp[i].root = reyes_node_new(0.0, 1.0, 0.0, 1.0, 0);
        if (!rp[i].root) { rc = 0; goto done; }
        {
            int r = reyes_build(&ctx, rp[i].in, rp[i].root,
                                options->max_grid_vertices, options->max_depth);
            if (r == 0) { rc = -1; goto done; }
            if (r < 0) { rc = 0; goto done; }
        }
    }

    // ---- capacity loop: reconcile granularities, split overflows ----
    for (i = 0; i < count; i++) {
        leaf_counts[i] = reyes_count_leaves(rp[i].root);
        leaf_lists[i] = (rnode **)calloc(leaf_counts[i] ? leaf_counts[i] : 1,
                                         sizeof(rnode *));
        if (!leaf_lists[i]) { rc = 0; goto done; }
    }
    {
        int again = 1;
        unsigned guard = 0;
        while (again) {
            int any_overflow = 0;
            if (++guard > options->max_depth + 4) { rc = -1; goto done; }
            // refresh leaf lists
            for (i = 0; i < count; i++) {
                size_t n = 0;
                size_t want = reyes_count_leaves(rp[i].root);
                if (want > leaf_counts[i]) {
                    rnode **nl = (rnode **)realloc(leaf_lists[i],
                                                   want * sizeof(rnode *));
                    if (!nl) { rc = 0; goto done; }
                    leaf_lists[i] = nl;
                    leaf_counts[i] = want;
                }
                if (!reyes_collect(rp[i].root, leaf_lists[i], &n, leaf_counts[i])) {
                    rc = 0; goto done;
                }
                leaf_counts[i] = n;
            }
            // original edge granularity: curve need + deepest adjacent leaf
            for (i = 0; i < count; i++) {
                int e;
                for (e = 0; e < 4; e++) {
                    int is_u = (e >= 2);
                    double ev = (e == 1 || e == 3) ? 1.0 : 0.0;
                    unsigned g = reyes_edge_gran(&ctx, rp[i].in, is_u, ev, 0.0, 1.0);
                    for (a = 0; a < leaf_counts[i]; a++) {
                        rnode *L = leaf_lists[i][a];
                        int touch =
                            (e == 0 && L->u0 == 0.0) || (e == 1 && L->u1 == 1.0) ||
                            (e == 2 && L->v0 == 0.0) || (e == 3 && L->v1 == 1.0);
                        if (touch && L->depth > g) g = L->depth;
                    }
                    rp[i].gran[e] = g;
                }
            }
            // shared edges: both sides use the same granularity
            for (i = 0; i < count; i++) {
                for (j = 0; j < 4; j++) {
                    uint64_t id = rp[i].in->edge_id[j];
                    if (!id) continue;
                    for (a = 0; a < count; a++) {
                        for (b = 0; b < 4; b++) {
                            if ((a != i || b != j) && rp[a].in->edge_id[b] == id) {
                                unsigned g = rp[i].gran[j] > rp[a].gran[b] ?
                                             rp[i].gran[j] : rp[a].gran[b];
                                rp[i].gran[j] = g;
                                rp[a].gran[b] = g;
                            }
                        }
                    }
                }
            }
            // reconcile leaf boundary segments and test capacity
            for (i = 0; i < count; i++) {
                if (!reyes_reconcile(&ctx, &rp[i], leaf_lists[i], leaf_counts[i],
                                     options->max_grid_vertices)) {
                    any_overflow = 1;
                }
            }
            if (!any_overflow) again = 0;
            else {
                // split every overflowing leaf
                for (i = 0; i < count; i++) {
                    for (a = 0; a < leaf_counts[i]; a++) {
                        rnode *L = leaf_lists[i][a];
                        size_t need = (size_t)(L->ni + 1) * (L->nj + 1) +
                                      L->segs[0] + L->segs[1] + L->segs[2] + L->segs[3];
                        if (need > options->max_grid_vertices) {
                            int r = reyes_split_leaf(&ctx, rp[i].in, L,
                                                     options->max_depth);
                            if (r == 0) { rc = -1; goto done; }
                            if (r < 0) { rc = 0; goto done; }
                        }
                    }
                }
            }
        }
    }

    // ---- render phase: stream leaf grids through the raster path ----
    for (i = 0; i < count; i++) {
        reyes_render_node(&ctx, i, rp[i].in, rp[i].root);
    }

    // success: publish stats
    *stats = local_stats;

done:
    if (rp) {
        for (i = 0; i < count; i++) reyes_node_free(rp[i].root);
    }
    if (leaf_lists) {
        for (i = 0; i < count; i++) free(leaf_lists[i]);
    }
    free(leaf_lists);
    free(leaf_counts);
    free(rp);
    free(ctx.aux_iloop);
    free(ctx.aux_ov);
    free(ctx.aux_iv);
    free(ctx.aux_oa);
    free(ctx.aux_ia);
    free(ctx.scratch);
    return rc;
}
