/*
task_tests/implicit.c - TASK_CHECK suite for the implicit curve mesh.

Three registered groups:
  algebra : independent Bernstein evaluation of the source curves, checks the
            KLM attribute zero sets and the sign change across the curves for
            S / loop / cusp / quadratic / line shapes.
  winding : an independent horizontal-ray winding oracle that isolates the
            roots of the original cubic y(t) polynomials (never the mesh,
            never a flatten), compared against tpImplicitMeshWinding on grids
            and random points for holes, self intersections, reversed
            contours and shared split edges.
  reuse   : source lifetime / edit / failure preservation / repeated build,
            and non uniform scale + shear + reflection of mesh vertices with
            the KLM fields untouched; plus a point where a coarse fixed
            polyline flatten is wrong after zoom but the implicit mesh is right.

Only C99, the standard library and the public Tarp/Tarp.h declarations are
used; no GL context or window is created.
*/

#include "check.h"
#include <Tarp/Tarp.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ================================================================== */
/* independent curve description (float faithful, as stored in Tarp)    */
/* ================================================================== */

typedef struct
{
    double p[4][2]; /* paired cubic controls: A, C0, C1, B */
} TiCurve;

typedef struct
{
    TiCurve * c;
    int n;
} TiContour;

/* round a double control through the tpFloat (float) storage, exactly as the
   path bridge will read it back */
static double ff(double v)
{
    return (double)(float)v;
}

static void tc_set(TiCurve * c,
                   double ax, double ay, double c0x, double c0y,
                   double c1x, double c1y, double bx, double by)
{
    c->p[0][0] = ff(ax); c->p[0][1] = ff(ay);
    c->p[1][0] = ff(c0x); c->p[1][1] = ff(c0y);
    c->p[2][0] = ff(c1x); c->p[2][1] = ff(c1y);
    c->p[3][0] = ff(bx);  c->p[3][1] = ff(by);
}

static double tc_eval_x(const TiCurve * c, double t)
{
    double u = 1.0 - t;
    return u * u * u * c->p[0][0] + 3.0 * u * u * t * c->p[1][0] +
           3.0 * u * t * t * c->p[2][0] + t * t * t * c->p[3][0];
}

static double tc_eval_y(const TiCurve * c, double t)
{
    double u = 1.0 - t;
    return u * u * u * c->p[0][1] + 3.0 * u * u * t * c->p[1][1] +
           3.0 * u * t * t * c->p[2][1] + t * t * t * c->p[3][1];
}

/* ================================================================== */
/* independent cubic root isolation for the horizontal ray oracle       */
/* ================================================================== */

static int oracle_quad_roots(double a, double b, double c, double * r)
{
    int n = 0;
    if (fabs(a) < 1e-18)
    {
        if (fabs(b) > 1e-18)
            r[n++] = -c / b;
        return n;
    }
    {
        double d = b * b - 4.0 * a * c;
        double sc = fabs(b * b) + fabs(4.0 * a * c) + 1.0;
        if (d < -1e-12 * sc)
            return 0;
        if (d < 0.0)
            d = 0.0;
        {
            double s = sqrt(d);
            r[n++] = (-b + s) / (2.0 * a);
            r[n++] = (-b - s) / (2.0 * a);
        }
    }
    return n;
}

/* all real roots of c3 t^3+c2 t^2+c1 t+c0 in [0,1], isolated via the
   derivative extrema brackets and bisected independently of the library */
static int oracle_cubic_roots01(double c3, double c2, double c1, double c0,
                                double * roots, int maxr)
{
    double pts[8];
    int npts = 2, nr = 0, i, j;
    double qr[2];
    int nq;
    double fscale = fabs(c3) + fabs(c2) + fabs(c1) + fabs(c0) + 1.0;

    pts[0] = 0.0;
    pts[1] = 1.0;
    if (fabs(c3) < 1e-18)
    {
        double q[2];
        int n = oracle_quad_roots(c2, c1, c0, q);
        for (i = 0; i < n && nr < maxr; ++i)
            if (q[i] >= -1e-10 && q[i] <= 1.0 + 1e-10)
                roots[nr++] = q[i] < 0 ? 0 : (q[i] > 1 ? 1 : q[i]);
        return nr;
    }
    nq = oracle_quad_roots(3.0 * c3, 2.0 * c2, c1, qr);
    for (i = 0; i < nq && npts < 8; ++i)
        if (qr[i] >= -0.25 && qr[i] <= 1.25)
            pts[npts++] = qr[i];
    for (i = 0; i < npts; ++i)
        for (j = i + 1; j < npts; ++j)
            if (pts[j] < pts[i])
            {
                double t = pts[i];
                pts[i] = pts[j];
                pts[j] = t;
            }
    for (i = 0; i + 1 < npts; ++i)
    {
        double lo = pts[i], hi = pts[i + 1];
        double flo = ((c3 * lo + c2) * lo + c1) * lo + c0;
        double fhi = ((c3 * hi + c2) * hi + c1) * hi + c0;
        if (fabs(flo) <= 1e-11 * fscale && nr < maxr)
            roots[nr++] = lo < 0 ? 0 : (lo > 1 ? 1 : lo);
        if (fabs(fhi) <= 1e-11 * fscale && nr < maxr)
            roots[nr++] = hi < 0 ? 0 : (hi > 1 ? 1 : hi);
        if (flo * fhi > 0.0)
            continue;
        {
            double l = lo, h = hi, fl = flo;
            int it;
            for (it = 0; it < 70; ++it)
            {
                double m = 0.5 * (l + h);
                double fm = ((c3 * m + c2) * m + c1) * m + c0;
                if (fl * fm <= 0.0)
                    h = m;
                else
                {
                    l = m;
                    fl = fm;
                }
            }
            if (nr < maxr)
                roots[nr++] = 0.5 * (l + h);
        }
    }
    for (i = 0; i < nr; ++i)
        for (j = i + 1; j < nr; ++j)
            if (fabs(roots[j] - roots[i]) < 1e-9)
            {
                roots[j] = roots[nr - 1];
                --nr;
                --j;
            }
    return nr;
}

/* Signed winding of a set of closed contour curves at (qx,qy) using a
   horizontal ray towards +x and upward crossing direction. Each contour
   descriptor lists the chain curves; Tarp's tpPathClose additionally closes
   the last anchor back to the first with a straight endpoint-handle cubic
   (a line), which is included here exactly as the bridge emits it. */
static int oracle_winding(const TiContour * contours, int nc, double qx, double qy)
{
    int w = 0;
    int ci, k;
    for (ci = 0; ci < nc; ++ci)
    {
        const TiCurve * cs = contours[ci].c;
        int n = contours[ci].n;
        for (k = 0; k < n; ++k)
        {
            const TiCurve * c = &cs[k];
            double cy[4];
            double r[8];
            int nr, i;
            cy[0] = c->p[0][1];
            cy[1] = -3.0 * c->p[0][1] + 3.0 * c->p[1][1];
            cy[2] = 3.0 * c->p[0][1] - 6.0 * c->p[1][1] + 3.0 * c->p[2][1];
            cy[3] = -c->p[0][1] + 3.0 * c->p[1][1] - 3.0 * c->p[2][1] + c->p[3][1];
            nr = oracle_cubic_roots01(cy[3], cy[2], cy[1], cy[0] - qy, r, 8);
            for (i = 0; i < nr; ++i)
            {
                double t = r[i];
                double x, dy;
                if (t < -1e-10 || t > 1.0 + 1e-10)
                    continue;
                t = t < 0 ? 0 : (t > 1 ? 1 : t);
                x = tc_eval_x(c, t);
                if (x <= qx + 1e-12)
                    continue; /* only crossings to the right of the query */
                dy = (3.0 * cy[3] * t + 2.0 * cy[2]) * t + cy[1];
                if (dy > 1e-12)
                    ++w;
                else if (dy < -1e-12)
                    --w;
            }
        }
        /* implicit closing chord: last curve endpoint -> first curve start */
        {
            double ax = cs[n - 1].p[3][0], ay = cs[n - 1].p[3][1];
            double bx = cs[0].p[0][0], by = cs[0].p[0][1];
            if ((ay <= qy && by > qy) || (by <= qy && ay > qy))
            {
                double t = (qy - ay) / (by - ay);
                double x = ax + (bx - ax) * t;
                if (x > qx + 1e-9)
                    w += (by > ay) ? 1 : -1;
            }
        }
    }
    return w;
}

/* dense polyline distance from a point to all curves (for skipping the band
   around curves in grid comparisons) */
static double point_seg_dist(double px, double py,
                             double ax, double ay, double bx, double by)
{
    double vx = bx - ax, vy = by - ay;
    double wx = px - ax, wy = py - ay;
    double L2 = vx * vx + vy * vy;
    double t = L2 > 0.0 ? (wx * vx + wy * vy) / L2 : 0.0;
    double cx, cy, dx, dy;
    t = t < 0 ? 0 : (t > 1 ? 1 : t);
    cx = ax + t * vx;
    cy = ay + t * vy;
    dx = px - cx;
    dy = py - cy;
    return sqrt(dx * dx + dy * dy);
}

static double oracle_min_distance(const TiContour * contours, int nc,
                                  double qx, double qy)
{
    double best = 1e300;
    int ci, k, s;
    for (ci = 0; ci < nc; ++ci)
    {
        const TiCurve * cs = contours[ci].c;
        int n = contours[ci].n;
        for (k = 0; k < n; ++k)
        {
            const TiCurve * c = &cs[k];
            double px = tc_eval_x(c, 0.0), py = tc_eval_y(c, 0.0);
            for (s = 1; s <= 128; ++s)
            {
                double t = (double)s / 128.0;
                double x = tc_eval_x(c, t), y = tc_eval_y(c, t);
                double d = point_seg_dist(qx, qy, px, py, x, y);
                if (d < best) best = d;
                px = x; py = y;
            }
        }
        /* closing chord */
        {
            double d = point_seg_dist(qx, qy,
                                      cs[n - 1].p[3][0], cs[n - 1].p[3][1],
                                      cs[0].p[0][0], cs[0].p[0][1]);
            if (d < best) best = d;
        }
    }
    return best;
}

/* distance to every triangle edge of the mesh (shared auxiliary edges are
   part of the contract's exclusion band around triangle boundaries) */
static double mesh_min_edge_distance(const tpImplicitMesh * m, double qx, double qy)
{
    double best = 1e300;
    size_t i;
    for (i = 0; i < m->count; ++i)
    {
        const tpImplicitTriangle * t = &m->triangles[i];
        int e;
        for (e = 0; e < 3; ++e)
        {
            const tpImplicitVertex * a = &t->v[e];
            const tpImplicitVertex * b = &t->v[(e + 1) % 3];
            double d = point_seg_dist(qx, qy, a->x, a->y, b->x, b->y);
            if (d < best) best = d;
        }
    }
    return best;
}

static void contours_bbox(const TiContour * contours, int nc,
                          double * minx, double * miny, double * maxx, double * maxy)
{
    int ci, k, q;
    *minx = *miny = 1e300;
    *maxx = *maxy = -1e300;
    for (ci = 0; ci < nc; ++ci)
        for (k = 0; k < contours[ci].n; ++k)
            for (q = 0; q < 4; ++q)
            {
                double x = contours[ci].c[k].p[q][0];
                double y = contours[ci].c[k].p[q][1];
                if (x < *minx) *minx = x;
                if (x > *maxx) *maxx = x;
                if (y < *miny) *miny = y;
                if (y > *maxy) *maxy = y;
            }
}

/* ================================================================== */
/* Tarp path construction from descriptors                             */
/* ================================================================== */

static tpPath new_path_from_contours(const TiContour * contours, int nc)
{
    tpPath p = tpPathCreate();
    int ci, k;
    for (ci = 0; ci < nc; ++ci)
    {
        const TiCurve * cs = contours[ci].c;
        int n = contours[ci].n;
        tpPathMoveTo(p, (tpFloat)cs[0].p[0][0], (tpFloat)cs[0].p[0][1]);
        for (k = 0; k < n; ++k)
        {
            tpPathCubicCurveTo(p,
                (tpFloat)cs[k].p[1][0], (tpFloat)cs[k].p[1][1],
                (tpFloat)cs[k].p[2][0], (tpFloat)cs[k].p[2][1],
                (tpFloat)cs[k].p[3][0], (tpFloat)cs[k].p[3][1]);
        }
        tpPathClose(p);
    }
    return p;
}

static int build_mesh(const TiContour * contours, int nc, tpImplicitMesh * m)
{
    tpPath p = new_path_from_contours(contours, nc);
    tpBool ok = tpPathBuildImplicitMesh(p, m);
    tpPathDestroy(p);
    return ok == tpFalse;
}

/* deterministic pseudo random in [0,1) */
static unsigned rng_state = 123456789u;
static double rnd(void)
{
    rng_state = rng_state * 1103515245u + 12345u;
    return (double)(rng_state >> 8) / 16777216.0;
}

/* ================================================================== */
/* mesh inspection helpers (test side barycentric interpolation)        */
/* ================================================================== */

static int tri_bary(const tpImplicitTriangle * t, double x, double y, double w[3],
                    double tol)
{
    const tpImplicitVertex * a = &t->v[0];
    const tpImplicitVertex * b = &t->v[1];
    const tpImplicitVertex * c = &t->v[2];
    double d = (b->x - a->x) * (c->y - a->y) - (b->y - a->y) * (c->x - a->x);
    if (d == 0.0)
        return 0;
    w[2] = ((b->x - a->x) * (y - a->y) - (b->y - a->y) * (x - a->x)) / d;
    w[1] = ((x - a->x) * (c->y - a->y) - (y - a->y) * (c->x - a->x)) / d;
    w[0] = 1.0 - w[1] - w[2];
    return w[0] >= -tol && w[1] >= -tol && w[2] >= -tol;
}

static double tri_field_F(const tpImplicitTriangle * t, const double w[3])
{
    double k = w[0] * t->v[0].k + w[1] * t->v[1].k + w[2] * t->v[2].k;
    double l = w[0] * t->v[0].l + w[1] * t->v[1].l + w[2] * t->v[2].l;
    double m = w[0] * t->v[0].m + w[1] * t->v[1].m + w[2] * t->v[2].m;
    if (t->kind == 2)
        return k * k - l;
    return k * k * k - l * m;
}

/* ================================================================== */
/* shared grid / random comparison                                     */
/* ================================================================== */

static int compare_mesh_oracle(const TiContour * contours, int nc,
                               const tpImplicitMesh * m, int ngrid,
                               double skip_frac, int * checked_out)
{
    double minx, miny, maxx, maxy, diag;
    double pad;
    int gx, gy, bad = 0, checked = 0;
    contours_bbox(contours, nc, &minx, &miny, &maxx, &maxy);
    diag = hypot(maxx - minx, maxy - miny);
    if (diag < 1e-9) diag = 1.0;
    pad = 0.2 * diag;

    for (gx = 0; gx <= ngrid; ++gx)
        for (gy = 0; gy <= ngrid; ++gy)
        {
            double qx = minx - pad + (maxx - minx + 2.0 * pad) * gx / ngrid;
            double qy = miny - pad + (maxy - miny + 2.0 * pad) * gy / ngrid;
            int wm, wo;
            if (skip_frac > 0.0 &&
                (oracle_min_distance(contours, nc, qx, qy) < skip_frac * diag ||
                 mesh_min_edge_distance(m, qx, qy) < skip_frac * diag))
                continue;
            wm = tpImplicitMeshWinding(m, qx, qy);
            wo = oracle_winding(contours, nc, qx, qy);
            ++checked;
            if (wm != wo)
            {
                if (bad < 12)
                    printf("    MISMATCH grid (%.4f,%.4f) mesh=%d oracle=%d\n", qx, qy, wm, wo);
                ++bad;
            }
        }

    /* deterministic random probes */
    {
        int r;
        for (r = 0; r < 400; ++r)
        {
            double qx = minx - pad + rnd() * (maxx - minx + 2.0 * pad);
            double qy = miny - pad + rnd() * (maxy - miny + 2.0 * pad);
            int wm, wo;
            if (oracle_min_distance(contours, nc, qx, qy) < skip_frac * diag ||
                mesh_min_edge_distance(m, qx, qy) < skip_frac * diag)
                continue;
            wm = tpImplicitMeshWinding(m, qx, qy);
            wo = oracle_winding(contours, nc, qx, qy);
            ++checked;
            if (wm != wo)
            {
                if (bad < 12)
                    printf("    MISMATCH rand (%.4f,%.4f) mesh=%d oracle=%d\n", qx, qy, wm, wo);
                ++bad;
            }
        }
    }
    if (checked_out)
        *checked_out = checked;
    return bad;
}

/* ================================================================== */
/* shape definitions                                                   */
/* ================================================================== */

static TiCurve g_baseline[1];
static TiCurve g_quad[1];
static TiCurve g_cusp_end[1];
static TiCurve g_cusp_mid[1];
static TiCurve g_sclassic[1];
static TiCurve g_loop[1];
static TiCurve g_rect_ccw[4];
static TiCurve g_hole_cw[4];
static TiCurve g_outer_big[4];
static TiCurve g_hole_big[4];
static TiCurve g_loop_small[1];

static void define_shapes(void)
{
    tc_set(&g_baseline[0], 2, 2, 2, 20, 28, 20, 28, 2);
    tc_set(&g_quad[0], 0, 0, 1, 2, 3, 2, 6, 0);
    tc_set(&g_cusp_end[0], 0, 0, 0, 0, 1.0 / 3.0, 0, 1, 1);
    tc_set(&g_cusp_mid[0],
           0.25, -0.125,
           -1.0 / 12.0, 1.0 / 24.0,
           -1.0 / 12.0, -7.0 / 24.0,
           0.25, -0.25);
    tc_set(&g_sclassic[0], 0, 0, 100, 100, -100, 100, 0, 200);
    tc_set(&g_loop[0], -54, 89, 80, -94, -95, 8, 88, -24);

    /* CCW rectangle BL->BR->TR->TL, all edges as degenerate cubics */
    tc_set(&g_rect_ccw[0], 0, 0, 0, 0, 100, 0, 100, 0);
    tc_set(&g_rect_ccw[1], 100, 0, 100, 0, 100, 100, 100, 100);
    tc_set(&g_rect_ccw[2], 100, 100, 100, 100, 0, 100, 0, 100);
    tc_set(&g_rect_ccw[3], 0, 100, 0, 100, 0, 0, 0, 0);

    /* CW hole: BL->TL->TR->BR */
    tc_set(&g_hole_cw[0], 200, 100, 200, 100, 200, 220, 200, 220);
    tc_set(&g_hole_cw[1], 200, 220, 200, 220, 220, 220, 220, 220);
    tc_set(&g_hole_cw[2], 220, 220, 220, 220, 220, 100, 220, 100);
    tc_set(&g_hole_cw[3], 220, 100, 220, 100, 200, 100, 200, 100);

    tc_set(&g_outer_big[0], 0, 0, 0, 0, 600, 0, 600, 0);
    tc_set(&g_outer_big[1], 600, 0, 600, 0, 600, 400, 600, 400);
    tc_set(&g_outer_big[2], 600, 400, 600, 400, 0, 400, 0, 400);
    tc_set(&g_outer_big[3], 0, 400, 0, 400, 0, 0, 0, 0);

    tc_set(&g_hole_big[0], 100, 100, 100, 100, 100, 220, 100, 220);
    tc_set(&g_hole_big[1], 100, 220, 100, 220, 220, 220, 220, 220);
    tc_set(&g_hole_big[2], 220, 220, 220, 220, 220, 100, 220, 100);
    tc_set(&g_hole_big[3], 220, 100, 220, 100, 100, 100, 100, 100);

    /* tiny version of the verified loop for the zoom / coarse-flatten test */
    tc_set(&g_loop_small[0],
           -54 * 0.01, 89 * 0.01, 80 * 0.01, -94 * 0.01,
           -95 * 0.01, 8 * 0.01, 88 * 0.01, -24 * 0.01);
}

static TiContour c_baseline = {g_baseline, 1};
static TiContour c_quad = {g_quad, 1};
static TiContour c_cusp_end = {g_cusp_end, 1};
static TiContour c_cusp_mid = {g_cusp_mid, 1};
static TiContour c_sclassic = {g_sclassic, 1};
static TiContour c_loop = {g_loop, 1};
static TiContour c_rect = {g_rect_ccw, 4};
static TiContour c_hole = {g_hole_cw, 4};
static TiContour c_outer_big = {g_outer_big, 4};
static TiContour c_hole_big = {g_hole_big, 4};
static TiContour c_loop_small = {g_loop_small, 1};

/* ================================================================== */
/* group algebra                                                       */
/* ================================================================== */

static int algebra_check_shape(const char * name, TiContour * c, int expect_kind)
{
    tpImplicitMesh m = {0};
    size_t i;
    int curved = 0, nonzero_attr = 0, res_checks = 0, side_flips = 0;
    double max_res = 0.0;
    const TiCurve * cv = &c->c[0];
    double scale;

    TASK_CHECK(build_mesh(c, 1, &m));
    TASK_CHECK(m.count > 0);

    for (i = 0; i < m.count; ++i)
    {
        const tpImplicitTriangle * t = &m.triangles[i];
        double attrsum;
        if (t->kind == 2 || t->kind == 3)
        {
            int vi;
            ++curved;
            attrsum = 0.0;
            for (vi = 0; vi < 3; ++vi)
                attrsum += fabs(t->v[vi].k) + fabs(t->v[vi].l) + fabs(t->v[vi].m);
            if (attrsum > 1e-12)
                ++nonzero_attr;
            if (expect_kind == 2)
                TASK_CHECK(t->kind == 2);
        }
        TASK_CHECK(t->kind == 0 || t->kind == 2 || t->kind == 3);
        TASK_CHECK(t->side == -1 || t->side == 1);
        TASK_CHECK(t->weight == -1 || t->weight == 1);
    }
    TASK_CHECK(curved > 0);
    TASK_CHECK(nonzero_attr == curved);

    scale = 1.0;
    {
        int q;
        for (q = 0; q < 4; ++q)
            scale = TARP_MAX(scale, fabs(cv->p[q][0]) + fabs(cv->p[q][1]));
    }

    /* zero set residual at independent Bernstein samples (interior of the
       arc, away from the endpoint triangle wedges) */
    {
        int s;
        for (s = 2; s <= 98; ++s)
        {
            double t = (double)s / 100.0;
            double px = tc_eval_x(cv, t), py = tc_eval_y(cv, t);
            size_t ti;
            int found = 0;
            for (ti = 0; ti < m.count; ++ti)
            {
                const tpImplicitTriangle * tr = &m.triangles[ti];
                double w[3], F, nrm, res;
                if (tr->kind == 0)
                    continue;
                if (!tri_bary(tr, px, py, w, 1e-7))
                    continue;
                F = tri_field_F(tr, w);
                {
                    double k = w[0] * tr->v[0].k + w[1] * tr->v[1].k + w[2] * tr->v[2].k;
                    double l = w[0] * tr->v[0].l + w[1] * tr->v[1].l + w[2] * tr->v[2].l;
                    double mm = w[0] * tr->v[0].m + w[1] * tr->v[1].m + w[2] * tr->v[2].m;
                    nrm = 1.0 + fabs(k) * fabs(k) * fabs(k) + fabs(l) * fabs(mm);
                    if (tr->kind == 2)
                        nrm = 1.0 + fabs(k) * fabs(k) + fabs(l);
                }
                res = fabs(F) / nrm;
                if (res > max_res)
                    max_res = res;
                ++res_checks;
                found = 1;
                break;
            }
            TASK_CHECK(found);
        }
    }
    TASK_CHECK(max_res < 1e-7);
    TASK_CHECK(res_checks >= 50);

    /* two sided sign change of the attribute zero set */
    {
        int tsamp[20] = {6, 12, 18, 24, 30, 36, 42, 47, 52, 57,
                         62, 67, 72, 77, 82, 87, 91, 94, 97, 99};
        int q;
        double cminx = 1e300, cminy = 1e300, cmaxx = -1e300, cmaxy = -1e300;
        double cdiag, delta;
        for (q = 0; q < 4; ++q)
        {
            cminx = TARP_MIN(cminx, cv->p[q][0]);
            cmaxx = TARP_MAX(cmaxx, cv->p[q][0]);
            cminy = TARP_MIN(cminy, cv->p[q][1]);
            cmaxy = TARP_MAX(cmaxy, cv->p[q][1]);
        }
        cdiag = hypot(cmaxx - cminx, cmaxy - cminy);
        if (cdiag < 1e-9) cdiag = 1.0;
        delta = 2e-3 * cdiag; /* small vs every algebraic piece */
        for (q = 0; q < 20; ++q)
        {
            double t = tsamp[q] / 100.0;
            double px = tc_eval_x(cv, t), py = tc_eval_y(cv, t);
            double dx = 0.0, dy = 0.0;
            /* tangent via Bernstein derivative (power form) */
            {
                double cx1 = -3 * cv->p[0][0] + 3 * cv->p[1][0];
                double cx2 = 3 * cv->p[0][0] - 6 * cv->p[1][0] + 3 * cv->p[2][0];
                double cx3 = -cv->p[0][0] + 3 * cv->p[1][0] - 3 * cv->p[2][0] + cv->p[3][0];
                double cy1 = -3 * cv->p[0][1] + 3 * cv->p[1][1];
                double cy2 = 3 * cv->p[0][1] - 6 * cv->p[1][1] + 3 * cv->p[2][1];
                double cy3 = -cv->p[0][1] + 3 * cv->p[1][1] - 3 * cv->p[2][1] + cv->p[3][1];
                dx = cx1 + 2 * cx2 * t + 3 * cx3 * t * t;
                dy = cy1 + 2 * cy2 * t + 3 * cy3 * t * t;
            }
            {
                double dl = hypot(dx, dy);
                double nx, ny, ppx, ppy, mpx, mpy;
                size_t ti;
                int got_plus = 0, got_minus = 0;
                double Fp = 0, Fm = 0;
                if (dl < 1e-9 * scale)
                    continue; /* cusp / stationary sample: skip */
                nx = -dy / dl;
                ny = dx / dl;
                ppx = px + nx * delta;
                ppy = py + ny * delta;
                mpx = px - nx * delta;
                mpy = py - ny * delta;
                for (ti = 0; ti < m.count; ++ti)
                {
                    const tpImplicitTriangle * tr = &m.triangles[ti];
                    double wp[3], wm[3];
                    if (tr->kind == 0)
                        continue;
                    if (!tri_bary(tr, ppx, ppy, wp, 1e-6) ||
                        !tri_bary(tr, mpx, mpy, wm, 1e-6))
                        continue;
                    Fp = tri_field_F(tr, wp);
                    Fm = tri_field_F(tr, wm);
                    got_plus = 1;
                    got_minus = 1;
                    break;
                }
                if (got_plus && got_minus && Fp * Fm < 0.0)
                    ++side_flips;
            }
        }
    }
    printf("    algebra %s: triangles=%zu curved=%d maxZeroRes=%.2e sideFlips=%d\n",
           name, m.count, curved, max_res, side_flips);
    TASK_CHECK(side_flips >= 4);

    tpImplicitMeshClear(&m);
    return 0;
}

static int case_algebra(void)
{
    define_shapes();
    algebra_check_shape("S_baseline_cap", &c_baseline, 3);
    algebra_check_shape("S_classic_inflections", &c_sclassic, 3);
    algebra_check_shape("loop_node", &c_loop, 3);
    algebra_check_shape("cusp_endpoint", &c_cusp_end, 3);
    algebra_check_shape("cusp_interior", &c_cusp_mid, 3);
    algebra_check_shape("true_quadratic", &c_quad, 2);

    /* straight line rectangle: only solid pieces, exact winding */
    {
        tpImplicitMesh m = {0};
        TASK_CHECK(build_mesh(&c_rect, 1, &m));
        TASK_CHECK(m.count >= 4);
        {
            size_t i;
            int curved = 0;
            for (i = 0; i < m.count; ++i)
                if (m.triangles[i].kind != 0)
                    ++curved;
            TASK_CHECK(curved == 0);
        }
        TASK_CHECK(tpImplicitMeshWinding(&m, 50, 49) == 1);
        TASK_CHECK(tpImplicitMeshWinding(&m, 12, 37) == 1);
        TASK_CHECK(tpImplicitMeshWinding(&m, -5, 50) == 0);
        TASK_CHECK(tpImplicitMeshWinding(&m, 50, 105) == 0);
        TASK_CHECK(tpImplicitMeshWinding(&m, 105, 50) == 0);
        tpImplicitMeshClear(&m);
    }
    return 0;
}

/* ================================================================== */
/* group winding                                                       */
/* ================================================================== */

static int case_winding(void)
{
    define_shapes();

    /* the oracle itself must know the orientation of a plain rectangle */
    TASK_CHECK(oracle_winding(&c_rect, 1, 50, 50) == 1);
    TASK_CHECK(oracle_winding(&c_rect, 1, -2, -2) == 0);
    TASK_CHECK(oracle_winding(&c_hole, 1, 210, 160) == -1);

    /* single shapes against the independent ray oracle */
    {
        struct { const char * name; TiContour * c; } cases[] = {
            {"baseline_cap", &c_baseline},
            {"s_classic", &c_sclassic},
            {"loop", &c_loop},
            {"cusp_end", &c_cusp_end},
            {"cusp_mid", &c_cusp_mid},
            {"quad", &c_quad},
            {"rect", &c_rect},
            {"hole_reversed", &c_hole},
        };
        unsigned i;
        for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i)
        {
            tpImplicitMesh m = {0};
            int checked = 0, bad;
            TASK_CHECK(build_mesh(cases[i].c, 1, &m));
            bad = compare_mesh_oracle(cases[i].c, 1, &m, 40, 1e-5, &checked);
            printf("    winding %-16s count=%zu checked=%d bad=%d\n",
                   cases[i].name, m.count, checked, bad);
            TASK_CHECK(bad == 0);
            TASK_CHECK(checked > 300);
            tpImplicitMeshClear(&m);
        }
    }

    /* nested hole in one path: outer CCW rect + inner CW hole */
    {
        TiContour cs[2] = {c_outer_big, c_hole_big};
        tpImplicitMesh m = {0};
        int checked = 0, bad;
        TASK_CHECK(build_mesh(cs, 2, &m));
        TASK_CHECK(tpImplicitMeshWinding(&m, 50, 50) == 1);    /* outer frame */
        TASK_CHECK(tpImplicitMeshWinding(&m, 160, 160) == 0);  /* hole cancels */
        TASK_CHECK(tpImplicitMeshWinding(&m, 350, 200) == 1);  /* frame only */
        bad = compare_mesh_oracle(cs, 2, &m, 48, 1e-5, &checked);
        printf("    winding nested_hole count=%zu checked=%d bad=%d\n", m.count, checked, bad);
        TASK_CHECK(bad == 0);
        TASK_CHECK(checked > 500);
        tpImplicitMeshClear(&m);
    }

    /* big combined example-like path: outer frame + hole + S + loop */
    {
        TiContour cs[4] = {c_outer_big, c_hole_big, c_sclassic, c_loop};
        tpImplicitMesh m = {0};
        int checked = 0, bad;
        TASK_CHECK(build_mesh(cs, 4, &m));
        bad = compare_mesh_oracle(cs, 4, &m, 56, 1e-5, &checked);
        printf("    winding combined count=%zu checked=%d bad=%d\n", m.count, checked, bad);
        TASK_CHECK(bad == 0);
        TASK_CHECK(checked > 800);
        tpImplicitMeshClear(&m);
    }

    /* targeted shared split edge probes around the loop node */
    {
        tpImplicitMesh m = {0};
        int k;
        TASK_CHECK(build_mesh(&c_loop, 1, &m));
        /* node parameters reported by the algebra are near 0.396 / 0.691;
           probe points offset from the curve at several parameters */
        for (k = 0; k < 24; ++k)
        {
            double t = 0.05 + 0.9 * (k + 0.5) / 24.0;
            double px = tc_eval_x(&g_loop[0], t), py = tc_eval_y(&g_loop[0], t);
            double cx1 = -3 * g_loop[0].p[0][0] + 3 * g_loop[0].p[1][0];
            double cx2 = 3 * g_loop[0].p[0][0] - 6 * g_loop[0].p[1][0] + 3 * g_loop[0].p[2][0];
            double cx3 = -g_loop[0].p[0][0] + 3 * g_loop[0].p[1][0] - 3 * g_loop[0].p[2][0] + g_loop[0].p[3][0];
            double cy1 = -3 * g_loop[0].p[0][1] + 3 * g_loop[0].p[1][1];
            double cy2 = 3 * g_loop[0].p[0][1] - 6 * g_loop[0].p[1][1] + 3 * g_loop[0].p[2][1];
            double cy3 = -g_loop[0].p[0][1] + 3 * g_loop[0].p[1][1] - 3 * g_loop[0].p[2][1] + g_loop[0].p[3][1];
            double dx = cx1 + 2 * cx2 * t + 3 * cx3 * t * t;
            double dy = cy1 + 2 * cy2 * t + 3 * cy3 * t * t;
            double dl = hypot(dx, dy);
            int side;
            for (side = -1; side <= 1; side += 2)
            {
                double d = 2.0; /* well inside the 1e-7*diag safe band */
                double qx = px + (-dy / dl) * d * side;
                double qy = py + (dx / dl) * d * side;
                int wm = tpImplicitMeshWinding(&m, qx, qy);
                int wo = oracle_winding(&c_loop, 1, qx, qy);
                TASK_CHECK(wm == wo);
            }
        }
        tpImplicitMeshClear(&m);
    }
    return 0;
}

/* ================================================================== */
/* group reuse                                                         */
/* ================================================================== */

static int case_reuse(void)
{
    define_shapes();

    /* source lifetime: destroy path, old mesh stays readable */
    {
        tpPath p = new_path_from_contours(&c_sclassic, 1);
        tpImplicitMesh m = {0};
        int w_before;
        TASK_CHECK(tpPathBuildImplicitMesh(p, &m) == tpFalse);
        TASK_CHECK(m.count > 0);
        w_before = tpImplicitMeshWinding(&m, 0, 100);
        tpPathDestroy(p);
        TASK_CHECK(tpImplicitMeshWinding(&m, 0, 100) == w_before);
        TASK_CHECK(tpImplicitMeshWinding(&m, 30, 150) ==
                   oracle_winding(&c_sclassic, 1, 30, 150));
        tpImplicitMeshClear(&m);
        TASK_CHECK(m.triangles == NULL && m.count == 0);
        tpImplicitMeshClear(&m); /* idempotent */
        tpImplicitMeshClear(NULL);
    }

    /* clear / edit / rebuild into the same out and interleaved meshes */
    {
        tpImplicitMesh m1 = {0}, m2 = {0};
        tpPath p1 = tpPathCreate();
        tpPath p2 = tpPathCreate();
        TASK_CHECK(!tpPathMoveTo(p1, 0, 0));
        TASK_CHECK(!tpPathCubicCurveTo(p1, 2, 20, 28, 20, 28, 2));
        TASK_CHECK(!tpPathClose(p1));
        TASK_CHECK(!tpPathAddRect(p2, 0, 0, 120, 90));
        TASK_CHECK(tpPathBuildImplicitMesh(p1, &m1) == tpFalse);
        TASK_CHECK(tpPathBuildImplicitMesh(p2, &m2) == tpFalse);
        TASK_CHECK(m1.count > 0 && m2.count >= 4);
        TASK_CHECK(tpImplicitMeshWinding(&m2, 60, 44) == 1);
        /* rebuild m1 from p2 (same out replaces old storage) */
        TASK_CHECK(tpPathBuildImplicitMesh(p1, &m1) == tpFalse);
        TASK_CHECK(m1.count > 0);
        TASK_CHECK(tpPathBuildImplicitMesh(p2, &m1) == tpFalse);
        TASK_CHECK(tpImplicitMeshWinding(&m1, 60, 44) == 1);
        /* rebuild repeatedly */
        {
            int r;
            for (r = 0; r < 5; ++r)
                TASK_CHECK(tpPathBuildImplicitMesh(p1, &m1) == tpFalse);
            TASK_CHECK(m1.count > 0);
        }
        /* edit source after a mesh exists: new build reads new path */
        TASK_CHECK(!tpPathClear(p1));
        TASK_CHECK(!tpPathMoveTo(p1, 0, 0));
        TASK_CHECK(!tpPathLineTo(p1, 10, 0));
        TASK_CHECK(!tpPathLineTo(p1, 10, 10));
        TASK_CHECK(!tpPathLineTo(p1, 0, 10));
        TASK_CHECK(!tpPathClose(p1));
        TASK_CHECK(tpPathBuildImplicitMesh(p1, &m1) == tpFalse);
        TASK_CHECK(tpImplicitMeshWinding(&m1, 5, 4) == 1);
        tpPathDestroy(p1);
        tpPathDestroy(p2);
        tpImplicitMeshClear(&m1);
        tpImplicitMeshClear(&m2);
    }

    /* failure preservation */
    {
        tpImplicitMesh m = {0};
        size_t count_before;
        const tpImplicitTriangle * ptr_before;
        int probe_before;
        tpPath bad;
        TASK_CHECK(build_mesh(&c_loop, 1, &m));
        count_before = m.count;
        ptr_before = m.triangles;
        probe_before = tpImplicitMeshWinding(&m, -10, 0);
        TASK_CHECK(count_before > 0);

        TASK_CHECK(tpPathBuildImplicitMesh((tpPath){0}, NULL) == tpTrue);
        TASK_CHECK(tpPathBuildImplicitMesh(tpPathInvalidHandle(), &m) == tpTrue);
        TASK_CHECK(m.count == count_before);
        TASK_CHECK(m.triangles == ptr_before);
        TASK_CHECK(tpImplicitMeshWinding(&m, -10, 0) == probe_before);

        bad = tpPathCreate();
        TASK_CHECK(bad.pointer != NULL);
        TASK_CHECK(!tpPathMoveTo(bad, 0, 0));
        TASK_CHECK(!tpPathCubicCurveTo(bad, 5000.0f, 0, 1, 1, 10, 10));
        TASK_CHECK(!tpPathClose(bad));
        TASK_CHECK(tpPathBuildImplicitMesh(bad, &m) == tpTrue);
        TASK_CHECK(m.count == count_before);
        TASK_CHECK(m.triangles == ptr_before);
        TASK_CHECK(tpImplicitMeshWinding(&m, -10, 0) == probe_before);
        tpPathDestroy(bad);

        bad = tpPathCreate();
        TASK_CHECK(!tpPathMoveTo(bad, 0, 0));
        TASK_CHECK(!tpPathCubicCurveTo(bad, (tpFloat)NAN, 0, 1, 1, 10, 10));
        TASK_CHECK(!tpPathClose(bad));
        TASK_CHECK(tpPathBuildImplicitMesh(bad, &m) == tpTrue);
        TASK_CHECK(m.count == count_before);
        TASK_CHECK(tpImplicitMeshWinding(&m, -10, 0) == probe_before);
        tpPathDestroy(bad);

        tpImplicitMeshClear(&m);
    }

    /* affine transform of mesh vertices: non uniform scale + shear +
       reflection; KLM / kind / side / weight stay untouched and the query
       follows the transformed curve with the reflection sign flipped */
    {
        tpImplicitMesh m = {0};
        TiContour cs = c_loop;
        size_t i, j;
        /* snapshot immutable fields */
        int * kind_snap = malloc(sizeof(int) * (m.count ? m.count : 1));
        int * side_snap = malloc(sizeof(int) * (m.count ? m.count : 1));
        int * weight_snap = malloc(sizeof(int) * (m.count ? m.count : 1));
        double * attr_snap = malloc(sizeof(double) * 15 * (m.count ? m.count : 1));
        TASK_CHECK(build_mesh(&cs, 1, &m));
        free(kind_snap); free(side_snap); free(weight_snap); free(attr_snap);
        kind_snap = malloc(sizeof(int) * m.count);
        side_snap = malloc(sizeof(int) * m.count);
        weight_snap = malloc(sizeof(int) * m.count);
        attr_snap = malloc(sizeof(double) * 15 * m.count);
        TASK_CHECK(kind_snap && attr_snap);
        for (i = 0; i < m.count; ++i)
        {
            kind_snap[i] = m.triangles[i].kind;
            side_snap[i] = m.triangles[i].side;
            weight_snap[i] = m.triangles[i].weight;
            for (j = 0; j < 3; ++j)
            {
                attr_snap[15 * i + 5 * j + 0] = m.triangles[i].v[j].k;
                attr_snap[15 * i + 5 * j + 1] = m.triangles[i].v[j].l;
                attr_snap[15 * i + 5 * j + 2] = m.triangles[i].v[j].m;
                attr_snap[15 * i + 5 * j + 3] = m.triangles[i].v[j].x;
                attr_snap[15 * i + 5 * j + 4] = m.triangles[i].v[j].y;
            }
        }
        /* M: x' = -2x + 0.3y + 100 ; y' = 0.5y + 20  (det = -1 -> reflection) */
        for (i = 0; i < m.count; ++i)
            for (j = 0; j < 3; ++j)
            {
                double x = m.triangles[i].v[j].x;
                double y = m.triangles[i].v[j].y;
                m.triangles[i].v[j].x = -2.0 * x + 0.3 * y + 100.0;
                m.triangles[i].v[j].y = 0.5 * y + 20.0;
            }
        for (i = 0; i < m.count; ++i)
        {
            TASK_CHECK(m.triangles[i].kind == kind_snap[i]);
            TASK_CHECK(m.triangles[i].side == side_snap[i]);
            TASK_CHECK(m.triangles[i].weight == weight_snap[i]);
            for (j = 0; j < 3; ++j)
            {
                TASK_CHECK(m.triangles[i].v[j].k == attr_snap[15 * i + 5 * j + 0]);
                TASK_CHECK(m.triangles[i].v[j].l == attr_snap[15 * i + 5 * j + 1]);
                TASK_CHECK(m.triangles[i].v[j].m == attr_snap[15 * i + 5 * j + 2]);
            }
        }
        /* transformed oracle controls */
        {
            TiCurve tc = g_loop[0];
            int q;
            TiContour tcs = {&tc, 1};
            for (q = 0; q < 4; ++q)
            {
                double x = tc.p[q][0], y = tc.p[q][1];
                tc.p[q][0] = -2.0 * x + 0.3 * y + 100.0;
                tc.p[q][1] = 0.5 * y + 20.0;
            }
            {
                int gx, gy, bad = 0, checked = 0;
                double minx = 1e300, miny = 1e300, maxx = -1e300, maxy = -1e300;
                for (q = 0; q < 4; ++q)
                {
                    minx = TARP_MIN(minx, tc.p[q][0]); maxx = TARP_MAX(maxx, tc.p[q][0]);
                    miny = TARP_MIN(miny, tc.p[q][1]); maxy = TARP_MAX(maxy, tc.p[q][1]);
                }
                for (gx = 0; gx <= 40; ++gx)
                    for (gy = 0; gy <= 40; ++gy)
                    {
                        double qx = minx - 40 + (maxx - minx + 80) * gx / 40.0;
                        double qy = miny - 40 + (maxy - miny + 80) * gy / 40.0;
                        int wm = tpImplicitMeshWinding(&m, qx, qy);
                        int wo = oracle_winding(&tcs, 1, qx, qy);
                        ++checked;
                        if (wm != wo)
                        {
                            if (bad < 10)
                                printf("    TRANSFORM MISMATCH (%.2f,%.2f) mesh=%d oracle=%d\n",
                                       qx, qy, wm, wo);
                            ++bad;
                        }
                    }
                printf("    reuse affine_reflection checked=%d bad=%d\n", checked, bad);
                TASK_CHECK(bad == 0);
            }
        }
        free(kind_snap); free(side_snap); free(weight_snap); free(attr_snap);
        tpImplicitMeshClear(&m);
    }

    /* zoom scenario: exact mesh stays right where a coarse fixed polyline
       flatten is wrong after scaling */
    {
        tpImplicitMesh m = {0};
        TiContour cs = c_loop_small;
        int found_bad_coarse = 0;
        TASK_CHECK(build_mesh(&cs, 1, &m));
        /* zoom the mesh vertices by 1000 */
        {
            size_t i, j;
            for (i = 0; i < m.count; ++i)
                for (j = 0; j < 3; ++j)
                {
                    m.triangles[i].v[j].x *= 1000.0;
                    m.triangles[i].v[j].y *= 1000.0;
                }
        }
        /* true scaled oracle */
        {
            TiCurve tc = g_loop_small[0];
            TiContour tcs = {&tc, 1};
            int q;
            for (q = 0; q < 4; ++q)
            {
                tc.p[q][0] *= 1000.0;
                tc.p[q][1] *= 1000.0;
            }
            /* coarse flatten: 6 fixed segments per cubic, scaled by 1000 */
            {
                double poly[64][2];
                int np = 0, s;
                for (s = 0; s <= 6; ++s)
                {
                    double t = s / 6.0;
                    poly[np][0] = tc_eval_x(&g_loop_small[0], t) * 1000.0;
                    poly[np][1] = tc_eval_y(&g_loop_small[0], t) * 1000.0;
                    ++np;
                }
                /* ray winding on the coarse closed polyline (last->first) */
                /* search a fine grid in the zoomed bbox for a point where the
                   coarse polyline and the exact curve disagree while the
                   implicit mesh matches the exact oracle */
                double minx = 1e300, miny = 1e300, maxx = -1e300, maxy = -1e300;
                int gx, gy;
                for (q = 0; q < 4; ++q)
                {
                    minx = TARP_MIN(minx, tc.p[q][0]); maxx = TARP_MAX(maxx, tc.p[q][0]);
                    miny = TARP_MIN(miny, tc.p[q][1]); maxy = TARP_MAX(maxy, tc.p[q][1]);
                }
                for (gx = 0; gx <= 160 && !found_bad_coarse; ++gx)
                    for (gy = 0; gy <= 160; ++gy)
                    {
                        double qx = minx - 200 + (maxx - minx + 400) * gx / 160.0;
                        double qy = miny - 200 + (maxy - miny + 400) * gy / 160.0;
                        int wm = tpImplicitMeshWinding(&m, qx, qy);
                        int wo = oracle_winding(&tcs, 1, qx, qy);
                        int wc = 0, e;
                        /* ray cast against coarse polyline edges */
                        for (e = 0; e < np; ++e)
                        {
                            double ax = poly[e][0], ay = poly[e][1];
                            double bx = poly[(e + 1) % np][0], by = poly[(e + 1) % np][1];
                            if ((ay <= qy && by > qy) || (by <= qy && ay > qy))
                            {
                                double t = (qy - ay) / (by - ay);
                                double x = ax + (bx - ax) * t;
                                if (x > qx + 1e-9)
                                    wc += (by > ay) ? 1 : -1;
                            }
                        }
                        if (wm == wo && wc != wo)
                        {
                            found_bad_coarse = 1;
                            printf("    reuse zoom coarse-flatten wrong at (%.1f,%.1f): "
                                   "mesh=%d exact=%d coarse=%d\n", qx, qy, wm, wo, wc);
                            break;
                        }
                    }
            }
        }
        TASK_CHECK(found_bad_coarse);
        tpImplicitMeshClear(&m);
    }

    return 0;
}

/* ================================================================== */
/* case registry                                                       */
/* ================================================================== */

const struct task_case task_cases[] = {
    {"algebra", "berstein_zero_sets_and_sides", case_algebra},
    {"winding", "ray_oracle_holes_selfintersections_shared_edges", case_winding},
    {"reuse", "lifetime_failure_rebuild_transform_zoom", case_reuse},
};
const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
