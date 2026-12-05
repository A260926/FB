//=====================================================================
//
// reyes_grid.c - surface evaluation, conservative bounds and the
// bounded microgrid dicing / clipped submission for the Reyes path.
//
// Every microtriangle produced here is submitted through the original
// mini3d vertex_rhw_init + trapezoid + scanline raster core after a
// real six-plane homogeneous clip; no replacement rasterizer exists.
//
//=====================================================================
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "reyes_int.h"

// One evaluated grid vertex (world position, shaded color, parameter).
typedef reyes_gv rgv;

//---------------------------------------------------------------------
// scalar helpers
//---------------------------------------------------------------------

static double rd_abs(double x) { return x < 0.0 ? -x : x; }

// max |sin(2*pi*k*t)| for t in [a,b], computed analytically so that a
// whole-step sampling can never miss an interior bump of the sine.
static double reyes_sin_max(unsigned k, double a, double b) {
    double lo, hi, nlo, nhi, best;
    if (k == 0) return 0.0;
    // peaks of |sin| sit at 2*pi*k*t = pi/2 + n*pi  <=>  t = (2n+1)/(4k),
    // i.e. at odd multiples 2n+1 of 1/(4k); one lies in [a,b] iff some
    // integer n satisfies (4ka-1)/2 <= n <= (4kb-1)/2
    lo = 4.0 * (double)k * a;
    hi = 4.0 * (double)k * b;
    nlo = ceil((lo - 1.0) * 0.5);
    nhi = floor((hi - 1.0) * 0.5);
    if (nlo <= nhi) return 1.0;
    best = rd_abs(sin(2.0 * REYES_PI * (double)k * a));
    {
        double sb = rd_abs(sin(2.0 * REYES_PI * (double)k * b));
        if (sb > best) best = sb;
    }
    return best;
}

// max |cos(2*pi*k*t)| for t in [a,b], analytic (peaks at t = n/(2k)).
static double reyes_cos_max(unsigned k, double a, double b) {
    double period, lo, hi, n0, n1, best;
    if (k == 0) return 1.0;
    period = 1.0 / (2.0 * (double)k);
    lo = a / period;
    hi = b / period;
    n0 = ceil(lo);
    n1 = floor(hi);
    if (n0 <= n1) return 1.0;
    best = rd_abs(cos(2.0 * REYES_PI * (double)k * a));
    {
        double sb = rd_abs(cos(2.0 * REYES_PI * (double)k * b));
        if (sb > best) best = sb;
    }
    return best;
}

//---------------------------------------------------------------------
// surface evaluation
//---------------------------------------------------------------------

// Cubic Bernstein basis and derivative at t.
static void reyes_bernstein(double t, double b[4], double d[4]) {
    double s = 1.0 - t;
    double s2 = s * s, t2 = t * t;
    b[0] = s2 * s;       b[1] = 3.0 * s2 * t;  b[2] = 3.0 * s * t2;  b[3] = t2 * t;
    d[0] = -3.0 * s2;    d[1] = 3.0 * s2 - 6.0 * s * t;
    d[2] = 6.0 * s * t - 3.0 * t2;             d[3] = 3.0 * t2;
}

void reyes_eval(const double cp[16][3], const double axis[3], double amp,
                unsigned ku, unsigned kv, double u, double v,
                double out_p[3], double out_du[3], double out_dv[3]) {
    double bu[4], bv[4], dbu[4], dbv[4];
    double su, sv, cu, cv;
    int i, j, c;
    reyes_bernstein(u, bu, dbu);
    reyes_bernstein(v, bv, dbv);
    su = sin(2.0 * REYES_PI * (double)ku * u);
    sv = sin(2.0 * REYES_PI * (double)kv * v);
    cu = cos(2.0 * REYES_PI * (double)ku * u);
    cv = cos(2.0 * REYES_PI * (double)kv * v);
    for (c = 0; c < 3; c++) {
        double p = 0.0, du = 0.0, dv = 0.0;
        for (j = 0; j < 4; j++) {
            for (i = 0; i < 4; i++) {
                double w = cp[4 * j + i][c];
                p  += bu[i] * bv[j] * w;
                du += dbu[i] * bv[j] * w;
                dv += bu[i] * dbv[j] * w;
            }
        }
        p  += axis[c] * amp * su * sv;
        du += axis[c] * amp * (2.0 * REYES_PI * (double)ku) * cu * sv;
        dv += axis[c] * amp * (2.0 * REYES_PI * (double)kv) * su * cv;
        out_p[c] = p;
        out_du[c] = du;
        out_dv[c] = dv;
    }
}

//---------------------------------------------------------------------
// sub-patch extraction (de Casteljau), used for conservative bounds
//---------------------------------------------------------------------

// Split one cubic row (4 control points) at t; left goes to l, right to r.
static void reyes_split_row(const double in[4][3], double t,
                            double l[4][3], double r[4][3]) {
    int c;
    for (c = 0; c < 3; c++) {
        double p0 = in[0][c], p1 = in[1][c], p2 = in[2][c], p3 = in[3][c];
        double q0 = p0 + (p1 - p0) * t;
        double q1 = p1 + (p2 - p1) * t;
        double q2 = p2 + (p3 - p2) * t;
        double r0 = q0 + (q1 - q0) * t;
        double r1 = q1 + (q2 - q1) * t;
        double s  = r0 + (r1 - r0) * t;
        l[0][c] = p0; l[1][c] = q0; l[2][c] = r0; l[3][c] = s;
        r[0][c] = s;  r[1][c] = r1; r[2][c] = q2; r[3][c] = p3;
    }
}

// Extract rows [u0,u1] of the patch: result rows are the u-sub-curves.
static void reyes_extract_u(const double cp[16][3], double u0, double u1,
                            double out[16][3]) {
    double tmp[16][3];
    double right[16][3];
    int j, i, c;
    double t;
    // first cut at u0 keeping the right part, then cut that at u1'
    if (u0 <= 0.0) {
        for (j = 0; j < 4; j++) for (i = 0; i < 4; i++) for (c = 0; c < 3; c++)
            tmp[4 * j + i][c] = cp[4 * j + i][c];
    } else {
        for (j = 0; j < 4; j++) {
            double lin[4][3], lout[4][3], rout[4][3];
            for (i = 0; i < 4; i++) for (c = 0; c < 3; c++) lin[i][c] = cp[4 * j + i][c];
            reyes_split_row(lin, u0, lout, rout);
            for (i = 0; i < 4; i++) for (c = 0; c < 3; c++) tmp[4 * j + i][c] = rout[i][c];
        }
    }
    t = (u0 >= 1.0) ? 1.0 : (u1 - u0) / (1.0 - u0);
    if (t > 1.0) t = 1.0;
    if (t >= 1.0) {
        for (j = 0; j < 4; j++) for (i = 0; i < 4; i++) for (c = 0; c < 3; c++)
            out[4 * j + i][c] = tmp[4 * j + i][c];
    } else {
        for (j = 0; j < 4; j++) {
            double lin[4][3], lout[4][3], rout[4][3];
            for (i = 0; i < 4; i++) for (c = 0; c < 3; c++) lin[i][c] = tmp[4 * j + i][c];
            reyes_split_row(lin, t, lout, rout);
            for (i = 0; i < 4; i++) for (c = 0; c < 3; c++) out[4 * j + i][c] = lout[i][c];
        }
    }
    (void)right;
}

void reyes_subpatch(const double cp[16][3], double u0, double u1,
                    double v0, double v1, double out[16][3]) {
    double urows[16][3];
    double trans[16][3];
    int j, i, c;
    // restrict rows to [u0,u1]
    reyes_extract_u(cp, u0, u1, urows);
    // transpose so v-columns become rows, restrict to [v0,v1], transpose back
    for (j = 0; j < 4; j++) for (i = 0; i < 4; i++) for (c = 0; c < 3; c++)
        trans[4 * i + j][c] = urows[4 * j + i][c];
    reyes_extract_u(trans, v0, v1, trans);
    for (j = 0; j < 4; j++) for (i = 0; i < 4; i++) for (c = 0; c < 3; c++)
        out[4 * j + i][c] = trans[4 * i + j][c];
}

//---------------------------------------------------------------------
// conservative bounds
//---------------------------------------------------------------------

void reyes_bound(const double sub[16][3], const double axis[3], double amp,
                 unsigned ku, unsigned kv, double u0, double u1,
                 double v0, double v1, double bmin[3], double bmax[3]) {
    double smax_u = reyes_sin_max(ku, u0, u1);
    double smax_v = reyes_sin_max(kv, v0, v1);
    double reach = rd_abs(amp) * smax_u * smax_v;
    int k, c;
    for (c = 0; c < 3; c++) {
        double mn = sub[0][c], mx = sub[0][c];
        for (k = 1; k < 16; k++) {
            if (sub[k][c] < mn) mn = sub[k][c];
            if (sub[k][c] > mx) mx = sub[k][c];
        }
        // the displacement can push the surface along axis by up to reach
        bmin[c] = mn - reach * rd_abs(axis[c]);
        bmax[c] = mx + reach * rd_abs(axis[c]);
    }
}

void reyes_deriv_bound(const double sub[16][3], const double axis[3],
                       double amp, unsigned ku, unsigned kv,
                       double u0, double u1, double v0, double v1,
                       double du[3], double dv[3]) {
    int i, j, c;
    // displacement derivative bounds tightened to the actual uv range:
    // d/du [A sin(2pi ku u) sin(2pi kv v)] = A 2pi ku cos(..) sin(..)
    double du_s = rd_abs(amp) * 2.0 * REYES_PI * (double)ku *
                  reyes_cos_max(ku, u0, u1) * reyes_sin_max(kv, v0, v1);
    double dv_s = rd_abs(amp) * 2.0 * REYES_PI * (double)kv *
                  reyes_sin_max(ku, u0, u1) * reyes_cos_max(kv, v0, v1);
    for (c = 0; c < 3; c++) {
        double mu = 0.0, mv = 0.0, d;
        for (j = 0; j < 4; j++) {
            for (i = 0; i < 3; i++) {
                d = rd_abs(sub[4 * j + i + 1][c] - sub[4 * j + i][c]);
                if (d > mu) mu = d;
            }
        }
        for (j = 0; j < 3; j++) {
            for (i = 0; i < 4; i++) {
                d = rd_abs(sub[4 * (j + 1) + i][c] - sub[4 * j + i][c]);
                if (d > mv) mv = d;
            }
        }
        // Bezier derivative is bounded by degree * max control difference.
        // The sub-patch control points describe the curve over [u0,u1]
        // ([v0,v1]); convert to a bound on the GLOBAL u/v derivative by
        // dividing out the parameter range, so it is commensurate with
        // the (global) displacement derivative below.
        du[c] = 3.0 * mu / (u1 - u0) + du_s * rd_abs(axis[c]);
        dv[c] = 3.0 * mv / (v1 - v0) + dv_s * rd_abs(axis[c]);
    }
}

double reyes_min_view_z(const reyes_ctx *ctx, const double bmin[3],
                        const double bmax[3]) {
    double best = 0.0;
    int xi, yi, zi;
    for (xi = 0; xi < 2; xi++) for (yi = 0; yi < 2; yi++) for (zi = 0; zi < 2; zi++) {
        double x = xi ? bmax[0] : bmin[0];
        double y = yi ? bmax[1] : bmin[1];
        double z = zi ? bmax[2] : bmin[2];
        double vz = ctx->view[0][2] * x + ctx->view[1][2] * y +
                    ctx->view[2][2] * z + ctx->view[3][2];
        if ((xi | yi | zi) == 0 || vz < best) best = vz;
    }
    return best;
}

double reyes_screen_rate(const reyes_ctx *ctx, const double du[3],
                         const double dv[3], double zeff,
                         double *out_u, double *out_v) {
    double hw = ctx->vw * 0.5, hh = ctx->vh * 0.5;
    double ax, ay, ru, rv;
    ax = hw * (ctx->p00 * du[0] + du[2]) / zeff;
    ay = hh * (ctx->p11 * du[1] + du[2]) / zeff;
    ru = sqrt(ax * ax + ay * ay);
    ax = hw * (ctx->p00 * dv[0] + dv[2]) / zeff;
    ay = hh * (ctx->p11 * dv[1] + dv[2]) / zeff;
    rv = sqrt(ax * ax + ay * ay);
    if (out_u) *out_u = ru;
    if (out_v) *out_v = rv;
    return ru > rv ? ru : rv;
}

//---------------------------------------------------------------------
// boundary edge granularity
//---------------------------------------------------------------------

unsigned reyes_edge_gran(const reyes_ctx *ctx, const reyes_patch *p,
                         int is_u, double e, double t0, double t1) {
    // The edge curve is a cubic Bezier built from the patch control points
    // (displacement is zero on the four boundary edges, and its derivative
    // along the edge vanishes there too).  The granularity is a pure
    // function of the edge so that both sides of a shared edge agree.
    double bp[4][3];
    double bu[4], bv[4], db[4];
    double de[3], bmin[3], bmax[3], zeff, rate, g;
    double su, sv;
    int i, j, c, k;
    (void)t0; (void)t1;
    reyes_bernstein(e, bu, db);
    reyes_bernstein(e, bv, db);
    for (k = 0; k < 4; k++) {
        for (c = 0; c < 3; c++) {
            double acc = 0.0;
            if (is_u) {
                // v = e constant, curve over u: P_i = sum_j B_j(v=e) cp[4j+i]
                for (j = 0; j < 4; j++) acc += bv[j] * p->cp[4 * j + k][c];
            } else {
                // u = e constant, curve over v: P_j = sum_i B_i(u=e) cp[4j+i]
                for (i = 0; i < 4; i++) acc += bu[i] * p->cp[4 * k + i][c];
            }
            bp[k][c] = acc;
        }
    }
    su = sin(2.0 * REYES_PI * (double)p->ku * (is_u ? 0.0 : e));
    sv = sin(2.0 * REYES_PI * (double)p->kv * (is_u ? e : 0.0));
    // displacement magnitude along the edge: |A * sin(other param)|
    {
        double dm = rd_abs(p->amplitude) * rd_abs(is_u ? sv : su);
        for (c = 0; c < 3; c++) {
            de[c] = 0.0;
            bmin[c] = bp[0][c];
            bmax[c] = bp[0][c];
        }
        for (k = 0; k < 3; k++) {
            for (c = 0; c < 3; c++) {
                double d = rd_abs(bp[k + 1][c] - bp[k][c]);
                if (d > de[c]) de[c] = d;
            }
        }
        for (c = 0; c < 3; c++) {
            de[c] = 3.0 * de[c] + dm * 2.0 * REYES_PI *
                    (double)(is_u ? p->ku : p->kv) * rd_abs(ctx->axis[c]);
            for (k = 1; k < 4; k++) {
                if (bp[k][c] < bmin[c]) bmin[c] = bp[k][c];
                if (bp[k][c] > bmax[c]) bmax[c] = bp[k][c];
            }
            bmin[c] -= dm * rd_abs(ctx->axis[c]);
            bmax[c] += dm * rd_abs(ctx->axis[c]);
        }
    }
    zeff = reyes_min_view_z(ctx, bmin, bmax);
    if (zeff < ctx->near_z) zeff = ctx->near_z;
    {
        double hw = ctx->vw * 0.5, hh = ctx->vh * 0.5;
        double ax = hw * (ctx->p00 * de[0] + de[2]) / zeff;
        double ay = hh * (ctx->p11 * de[1] + de[2]) / zeff;
        rate = sqrt(ax * ax + ay * ay);
    }
    if (rate <= 0.0) return 0;
    g = ceil(log(rate / ctx->step_px) / log(2.0));
    return g > 0.0 ? (unsigned)g : 0;
}

//---------------------------------------------------------------------
// six-plane homogeneous clip + production raster submission
//---------------------------------------------------------------------

typedef struct {
    vector_t pos;           // clip coordinates
    float u, v;             // texture coordinates (surface uv)
    float r, g, b;          // shaded color
} rclip_v;

static float rclip_plane(const rclip_v *v, int plane) {
    switch (plane) {
    case 0: return v->pos.x + v->pos.w;     // x >= -w
    case 1: return v->pos.w - v->pos.x;     // x <=  w
    case 2: return v->pos.y + v->pos.w;     // y >= -w
    case 3: return v->pos.w - v->pos.y;     // y <=  w
    case 4: return v->pos.z;                // z >= 0
    default: return v->pos.w - v->pos.z;    // z <=  w
    }
}

static void rclip_interp(rclip_v *out, const rclip_v *a, const rclip_v *b, float t) {
    out->pos.x = a->pos.x + (b->pos.x - a->pos.x) * t;
    out->pos.y = a->pos.y + (b->pos.y - a->pos.y) * t;
    out->pos.z = a->pos.z + (b->pos.z - a->pos.z) * t;
    out->pos.w = a->pos.w + (b->pos.w - a->pos.w) * t;
    out->u = a->u + (b->u - a->u) * t;
    out->v = a->v + (b->v - a->v) * t;
    out->r = a->r + (b->r - a->r) * t;
    out->g = a->g + (b->g - a->g) * t;
    out->b = a->b + (b->b - a->b) * t;
}

// Clip a triangle against the six CVV planes in homogeneous space and
// submit the visible part through vertex_rhw_init + trapezoid/scanline.
static void reyes_submit_clipped(device_t *device, const rclip_v tri[3]) {
    rclip_v poly[16];
    int n = 3, plane, i;
    for (i = 0; i < 3; i++) poly[i] = tri[i];
    for (plane = 0; plane < 6 && n > 0; plane++) {
        rclip_v out[16];
        int m = 0;
        for (i = 0; i < n; i++) {
            const rclip_v *a = &poly[i];
            const rclip_v *b = &poly[(i + 1) % n];
            float fa = rclip_plane(a, plane);
            float fb = rclip_plane(b, plane);
            if (fa >= 0.0f) {
                out[m++] = *a;
                if (fb < 0.0f) {
                    rclip_v x;
                    rclip_interp(&x, a, b, fa / (fa - fb));
                    out[m++] = x;
                }
            } else if (fb >= 0.0f) {
                rclip_v x;
                rclip_interp(&x, a, b, fa / (fa - fb));
                out[m++] = x;
            }
        }
        for (i = 0; i < m; i++) poly[i] = out[i];
        n = m;
    }
    if (n < 3) return;
    // homogenize, initialize rhw and walk the production trapezoid path
    {
        vertex_t vt[16];
        point_t p;
        for (i = 0; i < n; i++) {
            transform_homogenize(&device->transform, &p, &poly[i].pos);
            vt[i].pos = p;
            vt[i].pos.w = poly[i].pos.w;
            vt[i].tc.u = poly[i].u;
            vt[i].tc.v = poly[i].v;
            vt[i].color.r = poly[i].r;
            vt[i].color.g = poly[i].g;
            vt[i].color.b = poly[i].b;
            vt[i].rhw = 1.0f;
            vertex_rhw_init(&vt[i]);
        }
        for (i = 1; i + 1 < n; i++) {
            trapezoid_t traps[2];
            int count = trapezoid_init_triangle(traps, &vt[0], &vt[i], &vt[i + 1]);
            if (count >= 1) device_render_trap(device, &traps[0]);
            if (count >= 2) device_render_trap(device, &traps[1]);
        }
    }
}

// Emit one microtriangle: debug callback (pre-clip world data) then the
// production clipped raster path.
static void reyes_emit(reyes_ctx *ctx, size_t patch_index,
                       const rgv *a, const rgv *b, const rgv *c) {
    device_t *device = ctx->device;
    rclip_v tri[3];
    const rgv *vs[3];
    int i;
    ctx->stats->emitted_triangles++;
    if (ctx->opt->microtriangle) {
        reyes_vertex rv[3];
        rv[0].world[0] = a->w[0]; rv[0].world[1] = a->w[1]; rv[0].world[2] = a->w[2];
        rv[0].uv[0] = a->u; rv[0].uv[1] = a->v;
        rv[1].world[0] = b->w[0]; rv[1].world[1] = b->w[1]; rv[1].world[2] = b->w[2];
        rv[1].uv[0] = b->u; rv[1].uv[1] = b->v;
        rv[2].world[0] = c->w[0]; rv[2].world[1] = c->w[1]; rv[2].world[2] = c->w[2];
        rv[2].uv[0] = c->u; rv[2].uv[1] = c->v;
        ctx->opt->microtriangle(patch_index, rv, ctx->opt->user);
    }
    vs[0] = a; vs[1] = b; vs[2] = c;
    for (i = 0; i < 3; i++) {
        vertex_t src;
        memset(&src, 0, sizeof(src));
        src.pos.x = (float)vs[i]->w[0];
        src.pos.y = (float)vs[i]->w[1];
        src.pos.z = (float)vs[i]->w[2];
        src.pos.w = 1.0f;
        transform_apply(&device->transform, &tri[i].pos, &src.pos);
        tri[i].u = (float)vs[i]->u;
        tri[i].v = (float)vs[i]->v;
        tri[i].r = vs[i]->r;
        tri[i].g = vs[i]->g;
        tri[i].b = vs[i]->b;
    }
    reyes_submit_clipped(device, tri);
}

//---------------------------------------------------------------------
// leaf dicing
//---------------------------------------------------------------------

// Evaluate one grid vertex (position, analytic normal, shaded color).
static void reyes_shade_vertex(const reyes_ctx *ctx, const reyes_patch *p,
                               double u, double v, rgv *out) {
    double pos[3], du[3], dv[3], n[3];
    double len, ndotl, f;
    reyes_eval(p->cp, ctx->axis, p->amplitude, p->ku, p->kv, u, v, pos, du, dv);
    n[0] = du[1] * dv[2] - du[2] * dv[1];
    n[1] = du[2] * dv[0] - du[0] * dv[2];
    n[2] = du[0] * dv[1] - du[1] * dv[0];
    len = sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    if (len > 0.0) {
        n[0] /= len; n[1] /= len; n[2] /= len;
    }
    ndotl = n[0] * ctx->light[0] + n[1] * ctx->light[1] + n[2] * ctx->light[2];
    if (ndotl < 0.0) ndotl = 0.0;
    f = ctx->opt->ambient + (1.0 - ctx->opt->ambient) * ndotl;
    out->w[0] = pos[0]; out->w[1] = pos[1]; out->w[2] = pos[2];
    out->r = (float)(p->color[0] * f);
    out->g = (float)(p->color[1] * f);
    out->b = (float)(p->color[2] * f);
    out->u = u;
    out->v = v;
}

void reyes_dice_grid(reyes_ctx *ctx, size_t patch_index,
                     const reyes_patch *p, double u0, double u1,
                     double v0, double v1, unsigned ni, unsigned nj,
                     const unsigned segs[4]) {
    rgv *verts = (rgv *)ctx->scratch;
    rgv *grid = verts;                       // (ni+1) x (nj+1) interior
    rgv *bnd;                                // boundary loop, M vertices
    unsigned gw = ni + 1, gh = nj + 1;
    unsigned m, i, j, k, total;
    unsigned bcount;
    double cx, cy;
    reyes_stats *st = ctx->stats;

    // ---- evaluate interior grid vertices (inset from the boundary) ----
    for (j = 0; j < gh; j++) {
        double v = v0 + (v1 - v0) * (double)(j + 1) / (double)(nj + 2);
        for (i = 0; i < gw; i++) {
            double u = u0 + (u1 - u0) * (double)(i + 1) / (double)(ni + 2);
            reyes_shade_vertex(ctx, p, u, v, &grid[j * gw + i]);
        }
    }

    // ---- evaluate boundary stations (edges: u=u0, u=u1, v=v0, v=v1) ----
    m = segs[0] + segs[1] + segs[2] + segs[3];
    bnd = grid + (size_t)gw * gh;
    bcount = 0;
    // bottom edge v=v0, u from u0 to u1 (CCW)
    for (k = 0; k < segs[2]; k++) {
        double u = u0 + (u1 - u0) * (double)k / (double)segs[2];
        reyes_shade_vertex(ctx, p, u, v0, &bnd[bcount++]);
    }
    // right edge u=u1, v from v0 to v1
    for (k = 0; k < segs[1]; k++) {
        double v = v0 + (v1 - v0) * (double)k / (double)segs[1];
        reyes_shade_vertex(ctx, p, u1, v, &bnd[bcount++]);
    }
    // top edge v=v1, u from u1 to u0
    for (k = 0; k < segs[3]; k++) {
        double u = u1 - (u1 - u0) * (double)k / (double)segs[3];
        reyes_shade_vertex(ctx, p, u, v1, &bnd[bcount++]);
    }
    // left edge u=u0, v from v1 to v0
    for (k = 0; k < segs[0]; k++) {
        double v = v1 - (v1 - v0) * (double)k / (double)segs[0];
        reyes_shade_vertex(ctx, p, u0, v, &bnd[bcount++]);
    }

    total = gw * gh + bcount;
    st->shaded_vertices += total;
    if (st->peak_grid_vertices < total) st->peak_grid_vertices = total;
    if (st->peak_live_vertices < total) st->peak_live_vertices = total;

    // ---- interior grid triangles ----
    for (j = 0; j + 1 < gh; j++) {
        for (i = 0; i + 1 < gw; i++) {
            const rgv *v00 = &grid[j * gw + i];
            const rgv *v10 = &grid[j * gw + i + 1];
            const rgv *v01 = &grid[(j + 1) * gw + i];
            const rgv *v11 = &grid[(j + 1) * gw + i + 1];
            reyes_emit(ctx, patch_index, v00, v10, v11);
            reyes_emit(ctx, patch_index, v00, v11, v01);
        }
    }

    // ---- transition annulus: boundary loop stitched to the inner loop ----
    cx = (u0 + u1) * 0.5;
    cy = (v0 + v1) * 0.5;
    {
        // inner loop: interior grid boundary in CCW order
        unsigned kmax = 2 * (ni + nj);
        unsigned *iloop = ctx->aux_iloop;
        double *oa = ctx->aux_oa;
        double *ia = ctx->aux_ia;
        unsigned *ov = ctx->aux_ov;
        unsigned *iv = ctx->aux_iv;
        k = 0;
        for (i = 0; i < ni; i++) iloop[k++] = i;                        // bottom row
        for (j = 0; j < nj; j++) iloop[k++] = j * gw + ni;              // right col
        for (i = 0; i < ni; i++) iloop[k++] = nj * gw + (ni - i);       // top row
        for (j = 0; j < nj; j++) iloop[k++] = (nj - j) * gw;            // left col
        // angles of both loops around the leaf center, then rotate each
        // loop to start at its smallest angle and merge by angle
        {
            unsigned os = 0, is = 0, t;
            double best;
            for (t = 0; t < m; t++) {
                oa[t] = atan2(bnd[t].v - cy, bnd[t].u - cx);
                if (oa[t] < 0.0) oa[t] += 2.0 * REYES_PI;
            }
            for (t = 0; t < kmax; t++) {
                const rgv *gv = &grid[iloop[t]];
                ia[t] = atan2(gv->v - cy, gv->u - cx);
                if (ia[t] < 0.0) ia[t] += 2.0 * REYES_PI;
            }
            best = oa[0];
            for (t = 1; t < m; t++) if (oa[t] < best) { best = oa[t]; os = t; }
            best = ia[0];
            for (t = 1; t < kmax; t++) if (ia[t] < best) { best = ia[t]; is = t; }
            for (t = 0; t < m; t++) {
                unsigned src = (os + t) % m;
                ov[t] = src;
                oa[t] = atan2(bnd[src].v - cy, bnd[src].u - cx);
                if (oa[t] < 0.0) oa[t] += 2.0 * REYES_PI;
                if (t > 0 && oa[t] < oa[t - 1]) oa[t] += 2.0 * REYES_PI;
            }
            oa[m] = oa[0] + 2.0 * REYES_PI;
            ov[m] = ov[0];
            for (t = 0; t < kmax; t++) {
                unsigned src = (is + t) % kmax;
                iv[t] = iloop[src];
                {
                    const rgv *gv = &grid[iloop[src]];
                    ia[t] = atan2(gv->v - cy, gv->u - cx);
                    if (ia[t] < 0.0) ia[t] += 2.0 * REYES_PI;
                    if (t > 0 && ia[t] < ia[t - 1]) ia[t] += 2.0 * REYES_PI;
                }
            }
            ia[kmax] = ia[0] + 2.0 * REYES_PI;
            iv[kmax] = iv[0];
        }
        // merge the two loops by angle, emitting the annulus triangles
        {
            unsigned o = 0, ii = 0;
            while (o < m || ii < kmax) {
                if (ii >= kmax || (o < m && oa[o + 1] <= ia[ii + 1])) {
                    reyes_emit(ctx, patch_index, &bnd[ov[o]], &bnd[ov[o + 1]],
                               &grid[iv[ii]]);
                    o++;
                } else {
                    reyes_emit(ctx, patch_index, &bnd[ov[o]], &grid[iv[ii]],
                               &grid[iv[ii + 1]]);
                    ii++;
                }
            }
        }
    }
}
