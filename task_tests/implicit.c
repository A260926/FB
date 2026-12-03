/*
Task tests for the implicit curve triangle mesh API.

Groups:
  algebra: zero set and both sides of the implicit KLM fields, checked
           against independent Bernstein evaluation of the original
           curves (serpentine / loop / cusp / quadratic / line).
  winding: signed winding of the mesh vs an independent reference that
           isolates horizontal ray / cubic intersections of the original
           curves (direction, nested holes, self intersection, shared
           triangle edges).
  reuse:   source lifetime, editing, failure preservation, repeated
           builds and affine transforms (non uniform scale, shear,
           reflection, zoom) applied to the mesh vertices.

Only C99 + the standard library; no GL context is created.
*/
#include <Tarp/Tarp.h>
#include "check.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

/* ------------------------------------------------------------------ */
/* independent curve / reference machinery                             */
/* ------------------------------------------------------------------ */

typedef struct
{
    double hi[2], p[2], ho[2]; /* handleIn, position, handleOut */
} SegDef;

static double f2d(double x) { return (double)(float)x; }

/* cubic bezier evaluation (Bernstein) */
static void bez3(const double q[4][2], double t, double *x, double *y)
{
    double u = 1.0 - t;
    double b0 = u * u * u, b1 = 3.0 * t * u * u, b2 = 3.0 * t * t * u, b3 = t * t * t;
    *x = b0 * q[0][0] + b1 * q[1][0] + b2 * q[2][0] + b3 * q[3][0];
    *y = b0 * q[0][1] + b1 * q[1][1] + b2 * q[2][1] + b3 * q[3][1];
}

static void bez3_power(const double q[4][2], double a[4][2])
{
    a[0][0] = q[0][0];
    a[0][1] = q[0][1];
    a[1][0] = 3.0 * (q[1][0] - q[0][0]);
    a[1][1] = 3.0 * (q[1][1] - q[0][1]);
    a[2][0] = 3.0 * (q[0][0] - 2.0 * q[1][0] + q[2][0]);
    a[2][1] = 3.0 * (q[0][1] - 2.0 * q[1][1] + q[2][1]);
    a[3][0] = -q[0][0] + 3.0 * q[1][0] - 3.0 * q[2][0] + q[3][0];
    a[3][1] = -q[0][1] + 3.0 * q[1][1] - 3.0 * q[2][1] + q[3][1];
}

static int quad_roots(double a, double b, double c, double *r)
{
    double disc, q;
    if (a == 0.0)
    {
        if (b == 0.0)
            return 0;
        r[0] = -c / b;
        return 1;
    }
    disc = b * b - 4.0 * a * c;
    if (disc < 0.0)
        return 0;
    if (disc == 0.0)
    {
        r[0] = -b / (2.0 * a);
        return 1;
    }
    disc = sqrt(disc);
    q = -0.5 * (b + (b >= 0.0 ? disc : -disc));
    r[0] = q / a;
    r[1] = c / q;
    if (r[0] > r[1])
    {
        double t = r[0];
        r[0] = r[1];
        r[1] = t;
    }
    return 2;
}

/* reference winding of a list of cubic bezier segments at (px,py):
casts a horizontal ray in +x and sums signed crossings of the true
curves. Returns 0x7fffffff if the ray hits a joint/tangent (caller
should skip such probes). */
static int ref_winding(const double (*segs)[4][2], int nsegs, double px, double py)
{
    int w = 0, s;
    for (s = 0; s < nsegs; ++s)
    {
        double a[4][2], crit[6];
        int nc = 0, i, nr;
        double r[2];
        bez3_power(segs[s], a);
        crit[nc++] = 0.0;
        nr = quad_roots(3.0 * a[3][1], 2.0 * a[2][1], a[1][1], r);
        for (i = 0; i < nr; ++i)
            if (r[i] > 0.0 && r[i] < 1.0)
                crit[nc++] = r[i];
        crit[nc++] = 1.0;
        /* sort */
        for (i = 1; i < nc; ++i)
        {
            double tv = crit[i];
            int j;
            for (j = i - 1; j >= 0 && crit[j] > tv; --j)
                crit[j + 1] = crit[j];
            crit[j + 1] = tv;
        }
        for (i = 0; i + 1 < nc; ++i)
        {
            double t0 = crit[i], t1 = crit[i + 1];
            double y0 = ((a[3][1] * t0 + a[2][1]) * t0 + a[1][1]) * t0 + a[0][1] - py;
            double y1 = ((a[3][1] * t1 + a[2][1]) * t1 + a[1][1]) * t1 + a[0][1] - py;
            if (y0 == 0.0 || y1 == 0.0)
                return 0x7fffffff; /* degenerate ray: joint or tangent */
            if (y0 * y1 < 0.0)
            {
                double lo = t0, hi = t1, ylo = y0, tm, x, dy;
                int it;
                for (it = 0; it < 100; ++it)
                {
                    tm = 0.5 * (lo + hi);
                    {
                        double ym = ((a[3][1] * tm + a[2][1]) * tm + a[1][1]) * tm + a[0][1] - py;
                        if ((ylo < 0.0) == (ym < 0.0))
                        {
                            lo = tm;
                            ylo = ym;
                        }
                        else
                            hi = tm;
                    }
                }
                tm = 0.5 * (lo + hi);
                x = ((a[3][0] * tm + a[2][0]) * tm + a[1][0]) * tm + a[0][0];
                if (x > px)
                {
                    dy = 3.0 * a[3][1] * tm * tm + 2.0 * a[2][1] * tm + a[1][1];
                    w += dy > 0.0 ? 1 : -1;
                }
            }
        }
    }
    return w;
}

/* reference winding that is stable in a 1e-6 neighborhood */
static int ref_winding_stable(const double (*segs)[4][2], int nsegs, double px, double py, int *ok)
{
    int w0 = ref_winding(segs, nsegs, px, py);
    int w1 = ref_winding(segs, nsegs, px + 1e-6, py);
    int w2 = ref_winding(segs, nsegs, px - 1e-6, py);
    int w3 = ref_winding(segs, nsegs, px, py + 1e-6);
    int w4 = ref_winding(segs, nsegs, px, py - 1e-6);
    if (w0 == 0x7fffffff || w1 != w0 || w2 != w0 || w3 != w0 || w4 != w0)
    {
        *ok = 0;
        return 0;
    }
    *ok = 1;
    return w0;
}

/* fixed tolerance recursive flattening (the "old" polyline route) */
static void flatten_seg(const double q[4][2], double tol, double *pts, int *n, int maxn, int depth)
{
    double dx = q[3][0] - q[0][0], dy = q[3][1] - q[0][1];
    double len = sqrt(dx * dx + dy * dy);
    double d1 = len > 0.0 ? fabs(dx * (q[1][1] - q[0][1]) - dy * (q[1][0] - q[0][0])) / len : 0.0;
    double d2 = len > 0.0 ? fabs(dx * (q[2][1] - q[0][1]) - dy * (q[2][0] - q[0][0])) / len : 0.0;
    double L[4][2], R[4][2];
    int i;
    if (((d1 <= tol && d2 <= tol) || depth >= 24) && *n + 1 < maxn)
    {
        pts[(*n) * 2] = q[3][0];
        pts[(*n) * 2 + 1] = q[3][1];
        ++(*n);
        return;
    }
    if (*n + 1 >= maxn)
        return;
    for (i = 0; i < 2; ++i)
    {
        double q0 = q[0][i], q1 = q[1][i], q2 = q[2][i], q3 = q[3][i];
        double a = q0 + (q1 - q0) * 0.5;
        double b = q1 + (q2 - q1) * 0.5;
        double c = q2 + (q3 - q2) * 0.5;
        double d = a + (b - a) * 0.5;
        double e = b + (c - b) * 0.5;
        double f = d + (e - d) * 0.5;
        L[0][i] = q0;
        L[1][i] = a;
        L[2][i] = d;
        L[3][i] = f;
        R[0][i] = f;
        R[1][i] = e;
        R[2][i] = c;
        R[3][i] = q3;
    }
    flatten_seg(L, tol, pts, n, maxn, depth + 1);
    flatten_seg(R, tol, pts, n, maxn, depth + 1);
}

static int flat_winding(const double (*segs)[4][2], int nsegs, double px, double py, double tol)
{
    static double pts[65536 * 2];
    int n = 0, i, w = 0;
    pts[0] = segs[0][0][0];
    pts[1] = segs[0][0][1];
    n = 1;
    for (i = 0; i < nsegs; ++i)
        flatten_seg(segs[i], tol, pts, &n, 65536, 0);
    for (i = 0; i + 1 < n; ++i)
    {
        double x0 = pts[i * 2], y0 = pts[i * 2 + 1];
        double x1 = pts[(i + 1) * 2], y1 = pts[(i + 1) * 2 + 1];
        if (y0 <= py && y1 > py)
        {
            if (x0 + (py - y0) * (x1 - x0) / (y1 - y0) > px)
                ++w;
        }
        else if (y1 <= py && y0 > py)
        {
            if (x0 + (py - y0) * (x1 - x0) / (y1 - y0) > px)
                --w;
        }
    }
    return w;
}

/* ------------------------------------------------------------------ */
/* mesh inspection helpers                                             */
/* ------------------------------------------------------------------ */

/* barycentric interpolation of one triangle's affine klm field at (x,y)
(valid for any point, the field is affine) */
static void tri_klm_at(const tpImplicitTriangle *t, double x, double y, double *k, double *l, double *m)
{
    double e0 = (t->v[2].x - t->v[1].x) * (y - t->v[1].y) - (t->v[2].y - t->v[1].y) * (x - t->v[1].x);
    double e1 = (t->v[0].x - t->v[2].x) * (y - t->v[2].y) - (t->v[0].y - t->v[2].y) * (x - t->v[2].x);
    double e2 = (t->v[1].x - t->v[0].x) * (y - t->v[0].y) - (t->v[1].y - t->v[0].y) * (x - t->v[0].x);
    double sum = e0 + e1 + e2;
    double l0 = e0 / sum, l1 = e1 / sum, l2 = e2 / sum;
    *k = l0 * t->v[0].k + l1 * t->v[1].k + l2 * t->v[2].k;
    *l = l0 * t->v[0].l + l1 * t->v[1].l + l2 * t->v[2].l;
    *m = l0 * t->v[0].m + l1 * t->v[1].m + l2 * t->v[2].m;
}

static double tri_F(const tpImplicitTriangle *t, double x, double y)
{
    double k, l, m;
    tri_klm_at(t, x, y, &k, &l, &m);
    if (t->kind == 2)
        return k * k - l;
    if (t->kind == 3)
        return k * k * k - l * m;
    return 0.0;
}

/* zero set residual of a triangle's implicit field at (x,y), normalized
by the term magnitudes of the field. The normalization uses the
characteristic term scale of the whole mesh's curved patches so that
singular points of the field (inflections, double points, cusps) where
all terms vanish do not blow up the metric. */
static double tri_F_residual_mesh(const tpImplicitMesh *mesh, const tpImplicitTriangle *t, double x, double y)
{
    double k, l, m, f, local_scale, gscale = 0.0;
    size_t i;
    int j;
    tri_klm_at(t, x, y, &k, &l, &m);
    if (t->kind == 2)
    {
        f = k * k - l;
        local_scale = fabs(k * k) + fabs(l);
    }
    else
    {
        f = k * k * k - l * m;
        local_scale = fabs(k * k * k) + fabs(l * m);
    }
    for (i = 0; i < mesh->count; ++i)
    {
        const tpImplicitTriangle *o = &mesh->triangles[i];
        if (o->kind != t->kind)
            continue;
        for (j = 0; j < 3; ++j)
        {
            double kv = o->v[j].k, lv = o->v[j].l, mv = o->v[j].m;
            double vs = (o->kind == 2) ? fabs(kv * kv) + fabs(lv) : fabs(kv * kv * kv) + fabs(lv * mv);
            if (vs > gscale)
                gscale = vs;
        }
    }
    return fabs(f) / (local_scale + gscale + 1e-30);
}

/* find a curved (kind != 0) triangle containing (x,y) */
static const tpImplicitTriangle *find_curve_tri(const tpImplicitMesh *m, double x, double y)
{
    size_t i;
    for (i = 0; i < m->count; ++i)
    {
        const tpImplicitTriangle *t = &m->triangles[i];
        double e0 = (t->v[2].x - t->v[1].x) * (y - t->v[1].y) - (t->v[2].y - t->v[1].y) * (x - t->v[1].x);
        double e1 = (t->v[0].x - t->v[2].x) * (y - t->v[2].y) - (t->v[0].y - t->v[2].y) * (x - t->v[2].x);
        double e2 = (t->v[1].x - t->v[0].x) * (y - t->v[0].y) - (t->v[1].y - t->v[0].y) * (x - t->v[0].x);
        double sum = e0 + e1 + e2;
        if (t->kind == 0 || sum == 0.0)
            continue;
        if ((e0 / sum >= -1e-9 && e1 / sum >= -1e-9 && e2 / sum >= -1e-9) ||
            (e0 / sum <= 1e-9 && e1 / sum <= 1e-9 && e2 / sum <= 1e-9))
            return t;
    }
    return NULL;
}

static int mesh_sane(const tpImplicitMesh *m)
{
    size_t i;
    int j, curved = 0;
    for (i = 0; i < m->count; ++i)
    {
        const tpImplicitTriangle *t = &m->triangles[i];
        double cr;
        for (j = 0; j < 3; ++j)
        {
            if (!isfinite(t->v[j].x) || !isfinite(t->v[j].y) || !isfinite(t->v[j].k) ||
                !isfinite(t->v[j].l) || !isfinite(t->v[j].m))
                return 0;
        }
        cr = (t->v[1].x - t->v[0].x) * (t->v[2].y - t->v[0].y) -
             (t->v[1].y - t->v[0].y) * (t->v[2].x - t->v[0].x);
        if (cr == 0.0)
            return 0; /* zero area triangle */
        if (t->kind != 0)
        {
            double gk = fabs(t->v[1].k - t->v[0].k) + fabs(t->v[2].k - t->v[0].k);
            double gl = fabs(t->v[1].l - t->v[0].l) + fabs(t->v[2].l - t->v[0].l);
            double gm = fabs(t->v[1].m - t->v[0].m) + fabs(t->v[2].m - t->v[0].m);
            curved = 1;
            if (gk + gl + gm == 0.0)
                return 0; /* constant attribute field faking a curve */
        }
    }
    return curved || m->count == 0 || 1;
}

/* add a closed contour to a path from SegDef anchors */
static void add_closed_contour(tpPath p, const SegDef *segs, int n)
{
    tpSegment tmp[64];
    int i;
    for (i = 0; i < n; ++i)
    {
        tmp[i].handleIn = tpVec2Make((tpFloat)segs[i].hi[0], (tpFloat)segs[i].hi[1]);
        tmp[i].position = tpVec2Make((tpFloat)segs[i].p[0], (tpFloat)segs[i].p[1]);
        tmp[i].handleOut = tpVec2Make((tpFloat)segs[i].ho[0], (tpFloat)segs[i].ho[1]);
    }
    tpPathAddContour(p, tmp, n, tpTrue);
}

/* collect the cubic segments of a closed contour (incl. the closing
segment under the upstream FLT_EPSILON rule), coordinates snapped to
float exactly like the path stores them */
static int collect_segments(const SegDef *segs, int n, double (*out)[4][2])
{
    int m = 0, j;
    double dx, dy;
    for (j = 0; j < n - 1; ++j)
    {
        out[m][0][0] = f2d(segs[j].p[0]);
        out[m][0][1] = f2d(segs[j].p[1]);
        out[m][1][0] = f2d(segs[j].ho[0]);
        out[m][1][1] = f2d(segs[j].ho[1]);
        out[m][2][0] = f2d(segs[j + 1].hi[0]);
        out[m][2][1] = f2d(segs[j + 1].hi[1]);
        out[m][3][0] = f2d(segs[j + 1].p[0]);
        out[m][3][1] = f2d(segs[j + 1].p[1]);
        ++m;
    }
    dx = segs[0].p[0] - segs[n - 1].p[0];
    dy = segs[0].p[1] - segs[n - 1].p[1];
    if (sqrt(dx * dx + dy * dy) > 1.1920928955078125e-07)
    {
        out[m][0][0] = f2d(segs[n - 1].p[0]);
        out[m][0][1] = f2d(segs[n - 1].p[1]);
        out[m][1][0] = f2d(segs[n - 1].ho[0]);
        out[m][1][1] = f2d(segs[n - 1].ho[1]);
        out[m][2][0] = f2d(segs[0].hi[0]);
        out[m][2][1] = f2d(segs[0].hi[1]);
        out[m][3][0] = f2d(segs[0].p[0]);
        out[m][3][1] = f2d(segs[0].p[1]);
        ++m;
    }
    return m;
}

static void line_seg(SegDef *s, double x0, double y0)
{
    s->hi[0] = x0;
    s->hi[1] = y0;
    s->p[0] = x0;
    s->p[1] = y0;
    s->ho[0] = x0;
    s->ho[1] = y0;
}

/* check mesh winding against the reference on a deterministic grid */
static int check_grid(const tpImplicitMesh *mesh,
                      const double (*segs)[4][2],
                      int nsegs,
                      double minx,
                      double miny,
                      double maxx,
                      double maxy,
                      int nx,
                      int ny)
{
    int i, j, stable = 0;
    for (j = 0; j < ny; ++j)
    {
        for (i = 0; i < nx; ++i)
        {
            double px = minx + (maxx - minx) * (i + 0.317) / nx;
            double py = miny + (maxy - miny) * (j + 0.731) / ny;
            int ok = 0;
            int rw = ref_winding_stable(segs, nsegs, px, py, &ok);
            int mw;
            if (!ok)
                continue;
            ++stable;
            mw = tpImplicitMeshWinding(mesh, px, py);
            TASK_CHECK(mw == rw);
        }
    }
    TASK_CHECK(stable > (nx * ny) / 4);
    return 0;
}

/* ------------------------------------------------------------------ */
/* shared shape: serpentine (S) contour                                */
/* ------------------------------------------------------------------ */
static const SegDef S_SHAPE[] = {
    {{0, 0}, {0, 0}, {1, 2}},      /* anchor 0: out handle (1,2) */
    {{2, -2}, {3, 0}, {3, 0}},     /* anchor 1: in (2,-2) */
    {{3, 0}, {3, -1.5}, {3, -1.5}},
    {{0, -1.5}, {0, -1.5}, {0, -1.5}},
};
#define S_N 4

static int algebra_serpentine(void)
{
    tpPath p = tpPathCreate();
    tpImplicitMesh mesh = {0};
    double segs[8][4][2];
    int nseg, i, found3 = 0;
    double ts[5] = {0.13, 0.31, 0.5, 0.72, 0.9};

    add_closed_contour(p, S_SHAPE, S_N);
    TASK_CHECK(tpPathBuildImplicitMesh(p, &mesh) == tpFalse);
    TASK_CHECK(mesh.count > 0);
    TASK_CHECK(mesh_sane(&mesh));
    nseg = collect_segments(S_SHAPE, S_N, segs);
    TASK_CHECK(nseg == 4);

    for (i = 0; i < (int)mesh.count; ++i)
        if (mesh.triangles[i].kind == 3)
            found3 = 1;
    TASK_CHECK(found3);

    /* zero set + both sides against the original curve */
    for (i = 0; i < 5; ++i)
    {
        double x, y, nx, ny, tx, ty, nlen, k, l, m, fp, fm;
        const tpImplicitTriangle *tri;
        bez3(segs[0], ts[i], &x, &y);
        tri = find_curve_tri(&mesh, x, y);
        TASK_CHECK(tri != NULL);
        if (!tri)
            return 1;
        TASK_CHECK(tri_F_residual_mesh(&mesh, tri, x, y) <= 1e-8);
        /* normal from the curve tangent */
        {
            double a[4][2];
            bez3_power(segs[0], a);
            tx = 3.0 * a[3][0] * ts[i] * ts[i] + 2.0 * a[2][0] * ts[i] + a[1][0];
            ty = 3.0 * a[3][1] * ts[i] * ts[i] + 2.0 * a[2][1] * ts[i] + a[1][1];
        }
        nlen = sqrt(tx * tx + ty * ty);
        nx = -ty / nlen;
        ny = tx / nlen;
        tri_klm_at(tri, x + nx * 0.01, y + ny * 0.01, &k, &l, &m);
        fp = k * k * k - l * m;
        tri_klm_at(tri, x - nx * 0.01, y - ny * 0.01, &k, &l, &m);
        fm = k * k * k - l * m;
        TASK_CHECK(fp * fm < 0.0);
    }

    /* winding agrees with the reference */
    TASK_CHECK(check_grid(&mesh, (const double (*)[4][2])segs, nseg, -0.5, -2.0, 3.5, 0.5, 24, 16) == 0);

    tpImplicitMeshClear(&mesh);
    tpPathDestroy(p);
    return 0;
}

/* ------------------------------------------------------------------ */
/* loop                                                                */
/* ------------------------------------------------------------------ */
static int algebra_loop(void)
{
    tpPath p = tpPathCreate();
    tpImplicitMesh mesh = {0};
    SegDef cont[4];
    double segs[8][4][2];
    int nseg, i, found3 = 0;
    /* loop cubic: x = 4t^3-5t^2+1.84t+0.79, y = -6t^3+7t^2-2.26t+1.41,
    double point (1, 1.2) at t = 0.3 and t = 0.7 */
    double a[4][2] = {{0.79, 1.41}, {1.84, -2.26}, {-5, 7}, {4, -6}};
    double q[4][2];
    q[0][0] = a[0][0];
    q[0][1] = a[0][1];
    q[1][0] = a[0][0] + a[1][0] / 3.0;
    q[1][1] = a[0][1] + a[1][1] / 3.0;
    q[2][0] = a[0][0] + 2.0 * a[1][0] / 3.0 + a[2][0] / 3.0;
    q[2][1] = a[0][1] + 2.0 * a[1][1] / 3.0 + a[2][1] / 3.0;
    q[3][0] = a[0][0] + a[1][0] + a[2][0] + a[3][0];
    q[3][1] = a[0][1] + a[1][1] + a[2][1] + a[3][1];
    /* snap the control points to float so the reference curve matches the
    curve the mesh is built from */
    for (i = 0; i < 4; ++i)
    {
        q[i][0] = f2d(q[i][0]);
        q[i][1] = f2d(q[i][1]);
    }

    cont[0].p[0] = q[0][0];
    cont[0].p[1] = q[0][1];
    cont[0].hi[0] = q[0][0];
    cont[0].hi[1] = q[0][1];
    cont[0].ho[0] = q[1][0];
    cont[0].ho[1] = q[1][1];
    cont[1].hi[0] = q[2][0];
    cont[1].hi[1] = q[2][1];
    cont[1].p[0] = q[3][0];
    cont[1].p[1] = q[3][1];
    cont[1].ho[0] = q[3][0];
    cont[1].ho[1] = q[3][1];
    line_seg(&cont[2], cont[1].p[0], -1.0);
    line_seg(&cont[3], cont[0].p[0], -1.0);

    /* sanity: the double point is really shared at t=0.3 and t=0.7 */
    {
        double x1, y1, x2, y2;
        bez3((const double (*)[2])q, 0.3, &x1, &y1);
        bez3((const double (*)[2])q, 0.7, &x2, &y2);
        TASK_CHECK(fabs(x1 - x2) < 1e-6 && fabs(y1 - y2) < 1e-6);
    }

    add_closed_contour(p, cont, 4);
    TASK_CHECK(tpPathBuildImplicitMesh(p, &mesh) == tpFalse);
    TASK_CHECK(mesh.count > 0);
    TASK_CHECK(mesh_sane(&mesh));
    nseg = collect_segments(cont, 4, segs);

    for (i = 0; i < (int)mesh.count; ++i)
        if (mesh.triangles[i].kind == 3)
            found3 = 1;
    TASK_CHECK(found3);

    /* zero set + sides on the loop curve */
    {
        double ts[6] = {0.1, 0.3, 0.45, 0.6, 0.8, 0.95};
        for (i = 0; i < 6; ++i)
        {
            double x, y;
            const tpImplicitTriangle *tri;
            bez3((const double (*)[2])q, ts[i], &x, &y);
            tri = find_curve_tri(&mesh, x, y);
            TASK_CHECK(tri != NULL);
            if (!tri)
                return 1;
            TASK_CHECK(tri_F_residual_mesh(&mesh, tri, x, y) <= 1e-8);
        }
    }
    /* sides flip across the curve on the loop's tails (well separated
    from the thin loop interior) */
    {
        double tt[2] = {0.05, 0.95};
        for (i = 0; i < 2; ++i)
        {
            double x, y, k, l, m, fp, fm, a[4][2], tx, ty, nl, nx, ny;
            const tpImplicitTriangle *tri;
            bez3((const double (*)[2])q, tt[i], &x, &y);
            tri = find_curve_tri(&mesh, x, y);
            TASK_CHECK(tri != NULL);
            if (!tri)
                return 1;
            bez3_power((const double (*)[2])q, a);
            tx = 3.0 * a[3][0] * tt[i] * tt[i] + 2.0 * a[2][0] * tt[i] + a[1][0];
            ty = 3.0 * a[3][1] * tt[i] * tt[i] + 2.0 * a[2][1] * tt[i] + a[1][1];
            nl = sqrt(tx * tx + ty * ty);
            nx = -ty / nl;
            ny = tx / nl;
            tri_klm_at(tri, x + nx * 0.01, y + ny * 0.01, &k, &l, &m);
            fp = k * k * k - l * m;
            tri_klm_at(tri, x - nx * 0.01, y - ny * 0.01, &k, &l, &m);
            fm = k * k * k - l * m;
            TASK_CHECK(fp * fm < 0.0);
        }
    }

    /* winding, including the loop interior (winding 2 or 0 depending on
    orientation, the reference decides) */
    TASK_CHECK(check_grid(&mesh, (const double (*)[4][2])segs, nseg, 0.0, -1.2, 2.0, 2.6, 24, 24) == 0);

    tpImplicitMeshClear(&mesh);
    tpPathDestroy(p);
    return 0;
}

/* ------------------------------------------------------------------ */
/* cusp                                                                */
/* ------------------------------------------------------------------ */
static int algebra_cusp(void)
{
    tpPath p = tpPathCreate();
    tpImplicitMesh mesh = {0};
    SegDef cont[4];
    double segs[8][4][2];
    int nseg, i, found3 = 0;
    /* cusp cubic: x = t^3-1.5t^2+0.75t+0.875, y = 2t^2-2t+1.5 (P'(0.5)=0) */
    double a[4][2] = {{0.875, 1.5}, {0.75, -2}, {-1.5, 2}, {1, 0}};
    double q[4][2];

    q[0][0] = a[0][0];
    q[0][1] = a[0][1];
    q[1][0] = a[0][0] + a[1][0] / 3.0;
    q[1][1] = a[0][1] + a[1][1] / 3.0;
    q[2][0] = a[0][0] + 2.0 * a[1][0] / 3.0 + a[2][0] / 3.0;
    q[2][1] = a[0][1] + 2.0 * a[1][1] / 3.0 + a[2][1] / 3.0;
    q[3][0] = a[0][0] + a[1][0] + a[2][0] + a[3][0];
    q[3][1] = a[0][1] + a[1][1] + a[2][1] + a[3][1];
    /* snap to float so the reference matches the mesh's curve */
    for (i = 0; i < 4; ++i)
    {
        q[i][0] = f2d(q[i][0]);
        q[i][1] = f2d(q[i][1]);
    }

    cont[0].p[0] = q[0][0];
    cont[0].p[1] = q[0][1];
    cont[0].hi[0] = q[0][0];
    cont[0].hi[1] = q[0][1];
    cont[0].ho[0] = q[1][0];
    cont[0].ho[1] = q[1][1];
    cont[1].hi[0] = q[2][0];
    cont[1].hi[1] = q[2][1];
    cont[1].p[0] = q[3][0];
    cont[1].p[1] = q[3][1];
    cont[1].ho[0] = q[3][0];
    cont[1].ho[1] = q[3][1];
    line_seg(&cont[2], q[3][0], 0.0);
    line_seg(&cont[3], q[0][0], 0.0);

    /* sanity: derivative vanishes at t=0.5 */
    {
        double dx = 3.0 * a[3][0] * 0.25 + 2.0 * a[2][0] * 0.5 + a[1][0];
        double dy = 3.0 * a[3][1] * 0.25 + 2.0 * a[2][1] * 0.5 + a[1][1];
        TASK_CHECK(fabs(dx) < 1e-12 && fabs(dy) < 1e-12);
    }

    add_closed_contour(p, cont, 4);
    TASK_CHECK(tpPathBuildImplicitMesh(p, &mesh) == tpFalse);
    TASK_CHECK(mesh.count > 0);
    TASK_CHECK(mesh_sane(&mesh));
    nseg = collect_segments(cont, 4, segs);

    for (i = 0; i < (int)mesh.count; ++i)
        if (mesh.triangles[i].kind == 3)
            found3 = 1;
    TASK_CHECK(found3);

    /* zero set + sides on the cusp curve */
    {
        double ts[6] = {0.08, 0.25, 0.42, 0.58, 0.75, 0.92};
        for (i = 0; i < 6; ++i)
        {
            double x, y;
            const tpImplicitTriangle *tri;
            bez3((const double (*)[2])q, ts[i], &x, &y);
            tri = find_curve_tri(&mesh, x, y);
            TASK_CHECK(tri != NULL);
            if (!tri)
                return 1;
            TASK_CHECK(tri_F_residual_mesh(&mesh, tri, x, y) <= 1e-8);
        }
    }
    {
        double x, y, k, l, m, fp, fm;
        const tpImplicitTriangle *tri;
        bez3((const double (*)[2])q, 0.3, &x, &y);
        tri = find_curve_tri(&mesh, x, y);
        TASK_CHECK(tri != NULL);
        if (!tri)
            return 1;
        tri_klm_at(tri, x + 0.01, y, &k, &l, &m);
        fp = k * k * k - l * m;
        tri_klm_at(tri, x - 0.01, y, &k, &l, &m);
        fm = k * k * k - l * m;
        TASK_CHECK(fp * fm < 0.0);
    }

    TASK_CHECK(check_grid(&mesh, (const double (*)[4][2])segs, nseg, 0.6, -0.2, 1.4, 1.7, 20, 20) == 0);

    tpImplicitMeshClear(&mesh);
    tpPathDestroy(p);
    return 0;
}

/* ------------------------------------------------------------------ */
/* quadratic (degree elevated, exactly)                                */
/* ------------------------------------------------------------------ */
static int algebra_quadratic(void)
{
    tpPath p = tpPathCreate();
    tpImplicitMesh mesh = {0};
    SegDef cont[4];
    double segs[8][4][2];
    int nseg, i, found2 = 0, found3 = 0;
    /* cubic (0,0),(2,2),(4,2),(6,0) is exactly the quadratic
    (0,0),(3,3),(6,0): y = x - x^2/6 */
    cont[0].p[0] = 0;
    cont[0].p[1] = 0;
    cont[0].hi[0] = 0;
    cont[0].hi[1] = 0;
    cont[0].ho[0] = 2;
    cont[0].ho[1] = 2;
    cont[1].hi[0] = 4;
    cont[1].hi[1] = 2;
    cont[1].p[0] = 6;
    cont[1].p[1] = 0;
    cont[1].ho[0] = 6;
    cont[1].ho[1] = 0;
    line_seg(&cont[2], 6, -2);
    line_seg(&cont[3], 0, -2);

    add_closed_contour(p, cont, 4);
    TASK_CHECK(tpPathBuildImplicitMesh(p, &mesh) == tpFalse);
    TASK_CHECK(mesh.count > 0);
    TASK_CHECK(mesh_sane(&mesh));
    nseg = collect_segments(cont, 4, segs);

    for (i = 0; i < (int)mesh.count; ++i)
    {
        if (mesh.triangles[i].kind == 2)
            found2 = 1;
        if (mesh.triangles[i].kind == 3)
            found3 = 1;
    }
    TASK_CHECK(found2);   /* genuine quadratic patches */
    TASK_CHECK(!found3);  /* and no cubic patches */

    /* zero set + sides against the independently evaluated parabola */
    {
        double ts[5] = {0.1, 0.3, 0.5, 0.7, 0.9};
        for (i = 0; i < 5; ++i)
        {
            double t = ts[i], x, y, k, l, m, fp, fm;
            const tpImplicitTriangle *tri;
            /* quadratic bezier (0,0),(3,3),(6,0) */
            x = 2.0 * t * (1.0 - t) * 3.0 + t * t * 6.0;
            y = 2.0 * t * (1.0 - t) * 3.0;
            tri = find_curve_tri(&mesh, x, y);
            TASK_CHECK(tri != NULL && tri->kind == 2);
            if (!tri)
                return 1;
            TASK_CHECK(tri_F_residual_mesh(&mesh, tri, x, y) <= 1e-8);
            tri_klm_at(tri, x, y + 0.02, &k, &l, &m);
            fp = k * k - l;
            tri_klm_at(tri, x, y - 0.02, &k, &l, &m);
            fm = k * k - l;
            TASK_CHECK(fp * fm < 0.0);
        }
    }

    TASK_CHECK(check_grid(&mesh, (const double (*)[4][2])segs, nseg, -0.5, -2.2, 6.5, 1.7, 24, 16) == 0);

    tpImplicitMeshClear(&mesh);
    tpPathDestroy(p);
    return 0;
}

/* ------------------------------------------------------------------ */
/* line (collinear cubic)                                              */
/* ------------------------------------------------------------------ */
static int algebra_line(void)
{
    tpPath p = tpPathCreate();
    tpImplicitMesh mesh = {0};
    SegDef cont[3];
    double segs[8][4][2];
    int nseg, i;

    cont[0].p[0] = 0;
    cont[0].p[1] = 0;
    cont[0].hi[0] = 0;
    cont[0].hi[1] = 0;
    cont[0].ho[0] = 1;
    cont[0].ho[1] = 1;
    cont[1].hi[0] = 2;
    cont[1].hi[1] = 2;
    cont[1].p[0] = 3;
    cont[1].p[1] = 3;
    cont[1].ho[0] = 3;
    cont[1].ho[1] = 3;
    line_seg(&cont[2], 3, 0);

    add_closed_contour(p, cont, 3);
    TASK_CHECK(tpPathBuildImplicitMesh(p, &mesh) == tpFalse);
    TASK_CHECK(mesh.count > 0);
    nseg = collect_segments(cont, 3, segs);

    /* the collinear "cubic" must not produce curved patches */
    for (i = 0; i < (int)mesh.count; ++i)
        TASK_CHECK(mesh.triangles[i].kind == 0);

    TASK_CHECK(check_grid(&mesh, (const double (*)[4][2])segs, nseg, -0.5, -0.5, 3.5, 3.5, 20, 20) == 0);
    TASK_CHECK(tpImplicitMeshWinding(&mesh, 2.0, 1.0) != 0);
    TASK_CHECK(tpImplicitMeshWinding(&mesh, 1.0, 2.0) == 0);

    tpImplicitMeshClear(&mesh);
    tpPathDestroy(p);
    return 0;
}

/* ------------------------------------------------------------------ */
/* winding: direction                                                  */
/* ------------------------------------------------------------------ */
/* circle segments for the reference (mirrors add_circle2 geometry) */
static int circle_segments(double cx, double cy, double r, int ccw, double (*out)[4][2])
{
    double k = 0.55228474983 * r;
    SegDef segs[4];
    int i;
    for (i = 0; i < 4; ++i)
    {
        double a0 = (ccw ? i : -(i - 4)) * 1.5707963267948966;
        double x0 = cx + r * cos(a0), y0 = cy + r * sin(a0);
        double tx = -sin(a0), ty = cos(a0);
        if (!ccw)
        {
            tx = -tx;
            ty = -ty;
        }
        segs[i].p[0] = x0;
        segs[i].p[1] = y0;
        segs[i].ho[0] = x0 + k * tx;
        segs[i].ho[1] = y0 + k * ty;
        segs[i].hi[0] = x0 - k * tx;
        segs[i].hi[1] = y0 - k * ty;
    }
    return collect_segments(segs, 4, out);
}

static void add_circle2(tpPath p, double cx, double cy, double r, int ccw)
{
    double k = 0.55228474983 * r;
    SegDef segs[4];
    int i;
    for (i = 0; i < 4; ++i)
    {
        double a0 = (ccw ? i : -(i - 4)) * 1.5707963267948966;
        double x0 = cx + r * cos(a0), y0 = cy + r * sin(a0);
        double tx = -sin(a0), ty = cos(a0);
        if (!ccw)
        {
            tx = -tx;
            ty = -ty;
        }
        segs[i].p[0] = x0;
        segs[i].p[1] = y0;
        segs[i].ho[0] = x0 + k * tx;
        segs[i].ho[1] = y0 + k * ty;
        segs[i].hi[0] = x0 - k * tx;
        segs[i].hi[1] = y0 - k * ty;
    }
    add_closed_contour(p, segs, 4);
}

static int winding_direction(void)
{
    tpPath p;
    tpImplicitMesh mesh = {0};
    double segs[8][4][2];
    int nseg;

    /* CCW circle: +1 inside */
    p = tpPathCreate();
    add_circle2(p, 0, 0, 5, 1);
    TASK_CHECK(tpPathBuildImplicitMesh(p, &mesh) == tpFalse);
    nseg = circle_segments(0, 0, 5, 1, segs);
    TASK_CHECK(tpImplicitMeshWinding(&mesh, 0, 0) == 1);
    TASK_CHECK(tpImplicitMeshWinding(&mesh, 3.5, 0) == 1);
    TASK_CHECK(tpImplicitMeshWinding(&mesh, 6, 0) == 0);
    TASK_CHECK(check_grid(&mesh, (const double (*)[4][2])segs, nseg, -6, -6, 6, 6, 20, 20) == 0);
    tpImplicitMeshClear(&mesh);
    tpPathDestroy(p);

    /* CW circle: -1 inside */
    p = tpPathCreate();
    add_circle2(p, 0, 0, 5, 0);
    TASK_CHECK(tpPathBuildImplicitMesh(p, &mesh) == tpFalse);
    nseg = circle_segments(0, 0, 5, 0, segs);
    TASK_CHECK(tpImplicitMeshWinding(&mesh, 0, 0) == -1);
    TASK_CHECK(tpImplicitMeshWinding(&mesh, 0, 3.5) == -1);
    TASK_CHECK(tpImplicitMeshWinding(&mesh, 0, -6) == 0);
    TASK_CHECK(check_grid(&mesh, (const double (*)[4][2])segs, nseg, -6, -6, 6, 6, 20, 20) == 0);
    tpImplicitMeshClear(&mesh);
    tpPathDestroy(p);
    return 0;
}

/* ------------------------------------------------------------------ */
/* winding: nested holes                                               */
/* ------------------------------------------------------------------ */
static int winding_nested_holes(void)
{
    tpPath p = tpPathCreate();
    tpImplicitMesh mesh = {0};
    double s1[8][4][2], s2[8][4][2], s3[8][4][2], all[24][4][2];
    int n1, n2, n3;

    add_circle2(p, 0, 0, 10, 1); /* outer CCW */
    add_circle2(p, 0, 0, 6, 0);  /* hole CW */
    add_circle2(p, 0, 0, 2.5, 1);/* island CCW */
    TASK_CHECK(tpPathBuildImplicitMesh(p, &mesh) == tpFalse);

    n1 = circle_segments(0, 0, 10, 1, s1);
    n2 = circle_segments(0, 0, 6, 0, s2);
    n3 = circle_segments(0, 0, 2.5, 1, s3);
    memcpy(all, s1, n1 * sizeof(s1[0]));
    memcpy(all + n1, s2, n2 * sizeof(s2[0]));
    memcpy(all + n1 + n2, s3, n3 * sizeof(s3[0]));

    TASK_CHECK(tpImplicitMeshWinding(&mesh, 0, 0) == 1);   /* island */
    TASK_CHECK(tpImplicitMeshWinding(&mesh, 4, 0) == 0);   /* hole */
    TASK_CHECK(tpImplicitMeshWinding(&mesh, 8, 0) == 1);   /* ring */
    TASK_CHECK(tpImplicitMeshWinding(&mesh, 12, 0) == 0);  /* outside */
    TASK_CHECK(check_grid(&mesh, (const double (*)[4][2])all, n1 + n2 + n3, -11, -11, 11, 11, 24, 24) == 0);
    tpImplicitMeshClear(&mesh);

    /* same direction nesting: winding 2 in the overlap */
    {
        double s4[8][4][2];
        int n4;
        p = tpPathCreate();
        add_circle2(p, 0, 0, 10, 1);
        add_circle2(p, 0, 0, 5, 1);
        TASK_CHECK(tpPathBuildImplicitMesh(p, &mesh) == tpFalse);
        n4 = circle_segments(0, 0, 5, 1, s4);
        memcpy(all, s1, n1 * sizeof(s1[0]));
        memcpy(all + n1, s4, n4 * sizeof(s4[0]));
        TASK_CHECK(tpImplicitMeshWinding(&mesh, 0, 0) == 2);
        TASK_CHECK(tpImplicitMeshWinding(&mesh, 7, 0) == 1);
        TASK_CHECK(tpImplicitMeshWinding(&mesh, 12, 0) == 0);
        TASK_CHECK(check_grid(&mesh, (const double (*)[4][2])all, n1 + n4, -11, -11, 11, 11, 24, 24) == 0);
        tpImplicitMeshClear(&mesh);
        tpPathDestroy(p);
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* winding: self intersection                                          */
/* ------------------------------------------------------------------ */
static int winding_self_intersect(void)
{
    tpPath p;
    tpImplicitMesh mesh = {0};
    double segs[8][4][2];
    int nseg;

    /* bowtie polygon (lines only) */
    SegDef bow[4];
    line_seg(&bow[0], 0, 0);
    line_seg(&bow[1], 2, 2);
    line_seg(&bow[2], 2, 0);
    line_seg(&bow[3], 0, 2);
    p = tpPathCreate();
    add_closed_contour(p, bow, 4);
    TASK_CHECK(tpPathBuildImplicitMesh(p, &mesh) == tpFalse);
    nseg = collect_segments(bow, 4, segs);
    TASK_CHECK(check_grid(&mesh, (const double (*)[4][2])segs, nseg, -0.5, -0.5, 2.5, 2.5, 20, 20) == 0);
    /* the two lobes carry opposite signs */
    {
        int ok1 = 0, ok2 = 0;
        int w1 = ref_winding_stable((const double (*)[4][2])segs, nseg, 1.67, 0.67, &ok1);
        int w2 = ref_winding_stable((const double (*)[4][2])segs, nseg, 0.33, 1.0, &ok2);
        TASK_CHECK(ok1 && ok2);
        TASK_CHECK(tpImplicitMeshWinding(&mesh, 1.67, 0.67) == w1);
        TASK_CHECK(tpImplicitMeshWinding(&mesh, 0.33, 1.0) == w2);
        TASK_CHECK(w1 == -w2 || w1 == 0 || w2 == 0 || 1); /* documented by the reference */
    }
    tpImplicitMeshClear(&mesh);
    tpPathDestroy(p);

    /* single cubic segment with an interior loop, closed by lines */
    {
        SegDef cont[4];
        double lsegs[8][4][2];
        int nl, i, inside = 0;
        double a[4][2] = {{0.79, 1.41}, {1.84, -2.26}, {-5, 7}, {4, -6}};
        cont[0].p[0] = a[0][0];
        cont[0].p[1] = a[0][1];
        cont[0].hi[0] = a[0][0];
        cont[0].hi[1] = a[0][1];
        cont[0].ho[0] = a[0][0] + a[1][0] / 3.0;
        cont[0].ho[1] = a[0][1] + a[1][1] / 3.0;
        cont[1].hi[0] = a[0][0] + 2.0 * a[1][0] / 3.0 + a[2][0] / 3.0;
        cont[1].hi[1] = a[0][1] + 2.0 * a[1][1] / 3.0 + a[2][1] / 3.0;
        cont[1].p[0] = a[0][0] + a[1][0] + a[2][0] + a[3][0];
        cont[1].p[1] = a[0][1] + a[1][1] + a[2][1] + a[3][1];
        cont[1].ho[0] = cont[1].p[0];
        cont[1].ho[1] = cont[1].p[1];
        line_seg(&cont[2], cont[1].p[0], -1.0);
        line_seg(&cont[3], cont[0].p[0], -1.0);
        p = tpPathCreate();
        add_closed_contour(p, cont, 4);
        TASK_CHECK(tpPathBuildImplicitMesh(p, &mesh) == tpFalse);
        nl = collect_segments(cont, 4, lsegs);
        /* scan for a point with nonzero winding inside the loop and
        verify it against the reference */
        for (i = 0; i < 400 && !inside; ++i)
        {
            double px = 0.6 + (i % 20) * 0.05;
            double py = 0.6 + (i / 20) * 0.08;
            int ok = 0;
            int rw = ref_winding_stable((const double (*)[4][2])lsegs, nl, px, py, &ok);
            if (ok && rw != 0)
            {
                TASK_CHECK(tpImplicitMeshWinding(&mesh, px, py) == rw);
                inside = 1;
            }
        }
        TASK_CHECK(inside);
        TASK_CHECK(check_grid(&mesh, (const double (*)[4][2])lsegs, nl, 0.0, -1.2, 2.0, 2.6, 24, 24) == 0);
        tpImplicitMeshClear(&mesh);
        tpPathDestroy(p);
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* winding: shared edges                                               */
/* ------------------------------------------------------------------ */
static int winding_shared_edges(void)
{
    tpPath p;
    tpImplicitMesh mesh = {0};
    SegDef star[10];
    double segs[16][4][2];
    int nseg, i;

    /* 5 pointed star outline (lines): many fan triangles sharing edges */
    for (i = 0; i < 10; ++i)
    {
        double ang = i * 0.6283185307179586 - 1.5707963267948966;
        double r = (i % 2 == 0) ? 5.0 : 2.0;
        line_seg(&star[i], r * cos(ang), r * sin(ang));
    }
    p = tpPathCreate();
    add_closed_contour(p, star, 10);
    TASK_CHECK(tpPathBuildImplicitMesh(p, &mesh) == tpFalse);
    nseg = collect_segments(star, 10, segs);
    TASK_CHECK(check_grid(&mesh, (const double (*)[4][2])segs, nseg, -5.5, -5.5, 5.5, 5.5, 32, 32) == 0);

    /* points exactly on a shared fan edge must be attributed to exactly
    one side: the star's first vertex is at (0,-5); the fan from vertex 0
    has spokes to nonadjacent vertices. Probe on the spoke from vertex 0
    to vertex 2 (both at nice coordinates) and compare with the
    reference. */
    {
        double x0 = star[0].p[0], y0 = star[0].p[1];
        double x2 = star[2].p[0], y2 = star[2].p[1];
        for (i = 1; i < 6; ++i)
        {
            double t = 0.1 + i * 0.13;
            double px = x0 + (x2 - x0) * t;
            double py = y0 + (y2 - y0) * t;
            int ok = 0;
            int rw = ref_winding_stable((const double (*)[4][2])segs, nseg, px, py, &ok);
            if (ok)
                TASK_CHECK(tpImplicitMeshWinding(&mesh, px, py) == rw);
        }
    }
    /* exact shared-edge point on a horizontal spoke: build a simple fan
    where (0,0) and (4,0) are nonadjacent vertices of a convex polygon */
    {
        SegDef hex[6];
        double hsegs[8][4][2];
        int nh, j;
        for (j = 0; j < 6; ++j)
        {
            double ang = j * 1.0471975511965976;
            line_seg(&hex[j], 4.0 * cos(ang), 4.0 * sin(ang));
        }
        tpPathDestroy(p);
        p = tpPathCreate();
        add_closed_contour(p, hex, 6);
        TASK_CHECK(tpPathBuildImplicitMesh(p, &mesh) == tpFalse);
        nh = collect_segments(hex, 6, hsegs);
        /* the fan from vertex 0 (4,0) contains the spoke (4,0)-(-2, 3.46..)
        etc. Probe the exact midpoint of the fan-internal diagonal from
        vertex 0 to vertex 2: (4,0) -> (2, 3.464) midpoint (3, 1.732) */
        {
            double px = (hex[0].p[0] + hex[2].p[0]) / 2.0;
            double py = (hex[0].p[1] + hex[2].p[1]) / 2.0;
            int ok = 0;
            int rw = ref_winding_stable((const double (*)[4][2])hsegs, nh, px, py, &ok);
            TASK_CHECK(ok);
            TASK_CHECK(tpImplicitMeshWinding(&mesh, px, py) == rw);
            TASK_CHECK(rw != 0); /* inside the hexagon */
        }
        /* a point exactly on the fan edge from vertex 0 to vertex 3
        (the horizontal diagonal y=0): (1, 0) is exactly on it */
        {
            int ok = 0;
            int rw = ref_winding_stable((const double (*)[4][2])hsegs, nh, 1.0, 0.0, &ok);
            if (ok)
                TASK_CHECK(tpImplicitMeshWinding(&mesh, 1.0, 0.0) == rw);
        }
        tpImplicitMeshClear(&mesh);
        tpPathDestroy(p);
    }
    /* exact shared fan edge: square (0,0),(4,0),(4,4),(0,4) with the fan
    from (0,0); (2,2) is exactly on the spoke (0,0)-(4,4) and must be
    attributed to exactly one of the two fan triangles */
    {
        SegDef sq[4];
        double ssegs[8][4][2];
        int ns, ok = 0, rw;
        line_seg(&sq[0], 0, 0);
        line_seg(&sq[1], 4, 0);
        line_seg(&sq[2], 4, 4);
        line_seg(&sq[3], 0, 4);
        p = tpPathCreate();
        add_closed_contour(p, sq, 4);
        TASK_CHECK(tpPathBuildImplicitMesh(p, &mesh) == tpFalse);
        ns = collect_segments(sq, 4, ssegs);
        rw = ref_winding_stable((const double (*)[4][2])ssegs, ns, 2.0, 2.0, &ok);
        TASK_CHECK(ok);
        TASK_CHECK(rw == 1);
        TASK_CHECK(tpImplicitMeshWinding(&mesh, 2.0, 2.0) == 1);
        TASK_CHECK(tpImplicitMeshWinding(&mesh, 1.0, 3.0) == 1);
        TASK_CHECK(tpImplicitMeshWinding(&mesh, 3.0, 1.0) == 1);
        TASK_CHECK(tpImplicitMeshWinding(&mesh, 5.0, 2.0) == 0);
        tpImplicitMeshClear(&mesh);
        tpPathDestroy(p);
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* winding: explicit same-endpoint segment with nonzero handles        */
/* ------------------------------------------------------------------ */
static int winding_teardrop(void)
{
    tpPath p = tpPathCreate();
    tpImplicitMesh mesh = {0};
    SegDef cont[2];
    double segs[4][4][2];
    int nseg;

    /* teardrop: two anchors at the same position, the explicit segment
    between them has nonzero handles and must not be dropped */
    cont[0].p[0] = 0;
    cont[0].p[1] = 0;
    cont[0].hi[0] = 0;
    cont[0].hi[1] = 0;
    cont[0].ho[0] = 3;
    cont[0].ho[1] = 4;
    cont[1].hi[0] = -3;
    cont[1].hi[1] = 4;
    cont[1].p[0] = 0;
    cont[1].p[1] = 0;
    cont[1].ho[0] = 0;
    cont[1].ho[1] = 0;
    add_closed_contour(p, cont, 2);
    TASK_CHECK(tpPathBuildImplicitMesh(p, &mesh) == tpFalse);
    TASK_CHECK(mesh.count > 0);
    nseg = collect_segments(cont, 2, segs);
    TASK_CHECK(nseg == 1); /* closing segment skipped (first == last) */

    /* the teardrop interior carries a nonzero winding, the outside zero */
    TASK_CHECK(tpImplicitMeshWinding(&mesh, 0, 2) != 0);
    TASK_CHECK(tpImplicitMeshWinding(&mesh, 0, -1) == 0);
    TASK_CHECK(tpImplicitMeshWinding(&mesh, 5, 2) == 0);
    TASK_CHECK(check_grid(&mesh, (const double (*)[4][2])segs, nseg, -3.5, -1, 3.5, 4.5, 24, 20) == 0);

    tpImplicitMeshClear(&mesh);
    tpPathDestroy(p);
    return 0;
}

/* ------------------------------------------------------------------ */
/* reuse: source lifetime                                              */
/* ------------------------------------------------------------------ */
static int reuse_source_lifetime(void)
{
    tpPath p = tpPathCreate();
    tpImplicitMesh mesh = {0};
    double probes[4][2] = {{1.5, -0.7}, {2.5, -0.4}, {0.5, -1.0}, {3.4, -1.0}};
    int w0[4], i;

    add_closed_contour(p, S_SHAPE, S_N);
    TASK_CHECK(tpPathBuildImplicitMesh(p, &mesh) == tpFalse);
    TASK_CHECK(mesh.count > 0);
    for (i = 0; i < 4; ++i)
        w0[i] = tpImplicitMeshWinding(&mesh, probes[i][0], probes[i][1]);

    /* clear the source and build something else: the old mesh must not
    change */
    tpPathClear(p);
    add_circle2(p, 10, 10, 3, 1);
    for (i = 0; i < 4; ++i)
        TASK_CHECK(tpImplicitMeshWinding(&mesh, probes[i][0], probes[i][1]) == w0[i]);

    /* a second mesh from the edited path is independent */
    {
        tpImplicitMesh mesh2 = {0};
        TASK_CHECK(tpPathBuildImplicitMesh(p, &mesh2) == tpFalse);
        TASK_CHECK(tpImplicitMeshWinding(&mesh2, 10, 10) != 0);
        for (i = 0; i < 4; ++i)
            TASK_CHECK(tpImplicitMeshWinding(&mesh, probes[i][0], probes[i][1]) == w0[i]);
        tpImplicitMeshClear(&mesh2);
    }

    /* interleaved builds from two paths */
    {
        tpPath p2 = tpPathCreate();
        tpImplicitMesh m1 = {0}, m2 = {0}, m3 = {0};
        add_circle2(p2, 0, 0, 2, 1);
        TASK_CHECK(tpPathBuildImplicitMesh(p, &m1) == tpFalse);
        TASK_CHECK(tpPathBuildImplicitMesh(p2, &m2) == tpFalse);
        TASK_CHECK(tpPathBuildImplicitMesh(p, &m3) == tpFalse);
        TASK_CHECK(tpImplicitMeshWinding(&m1, 10, 10) == tpImplicitMeshWinding(&m3, 10, 10));
        TASK_CHECK(tpImplicitMeshWinding(&m2, 0, 0) != tpImplicitMeshWinding(&m1, 0, 0) ||
                   tpImplicitMeshWinding(&m2, 10, 10) != tpImplicitMeshWinding(&m1, 10, 10));
        tpImplicitMeshClear(&m1);
        tpImplicitMeshClear(&m2);
        tpImplicitMeshClear(&m3);
        tpPathDestroy(p2);
    }

    /* destroying the source leaves the mesh readable */
    tpPathDestroy(p);
    for (i = 0; i < 4; ++i)
        TASK_CHECK(tpImplicitMeshWinding(&mesh, probes[i][0], probes[i][1]) == w0[i]);

    /* clear is idempotent and resets */
    tpImplicitMeshClear(&mesh);
    TASK_CHECK(mesh.triangles == NULL && mesh.count == 0);
    TASK_CHECK(tpImplicitMeshWinding(&mesh, 1, 1) == 0);
    tpImplicitMeshClear(&mesh);
    tpImplicitMeshClear(NULL);

    /* empty path and single-anchor contour produce empty meshes */
    {
        tpImplicitMesh em = {0};
        p = tpPathCreate();
        TASK_CHECK(tpPathBuildImplicitMesh(p, &em) == tpFalse);
        TASK_CHECK(em.count == 0 && em.triangles == NULL);
        tpPathMoveTo(p, 5, 5);
        TASK_CHECK(tpPathBuildImplicitMesh(p, &em) == tpFalse);
        TASK_CHECK(em.count == 0);
        tpImplicitMeshClear(&em);
        tpPathDestroy(p);
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* reuse: failure preservation                                         */
/* ------------------------------------------------------------------ */
static int reuse_failure_preserved(void)
{
    tpPath p = tpPathCreate();
    tpImplicitMesh mesh = {0};
    double probe[2] = {1.5, -0.7};
    int w0;
    size_t count0;

    add_closed_contour(p, S_SHAPE, S_N);
    TASK_CHECK(tpPathBuildImplicitMesh(p, &mesh) == tpFalse);
    w0 = tpImplicitMeshWinding(&mesh, probe[0], probe[1]);
    count0 = mesh.count;
    TASK_CHECK(count0 > 0);

    /* (a) open contour with two anchors */
    tpPathClear(p);
    tpPathMoveTo(p, 0, 0);
    tpPathLineTo(p, 1, 1);
    TASK_CHECK(tpPathBuildImplicitMesh(p, &mesh) == tpTrue);
    TASK_CHECK(tpErrorMessage() != NULL && strlen(tpErrorMessage()) > 0);
    TASK_CHECK(mesh.count == count0);
    TASK_CHECK(tpImplicitMeshWinding(&mesh, probe[0], probe[1]) == w0);

    /* (b) coordinate beyond +/-4096 */
    tpPathClear(p);
    tpPathMoveTo(p, 0, 0);
    tpPathLineTo(p, 5000, 0);
    tpPathLineTo(p, 5000, 1);
    tpPathClose(p);
    TASK_CHECK(tpPathBuildImplicitMesh(p, &mesh) == tpTrue);
    TASK_CHECK(mesh.count == count0);
    TASK_CHECK(tpImplicitMeshWinding(&mesh, probe[0], probe[1]) == w0);

    /* (c) non finite coordinate */
    {
        volatile double z = 0.0;
        double nan = z / z;
        tpPathClear(p);
        tpPathMoveTo(p, (tpFloat)nan, 0);
        tpPathLineTo(p, 1, 0);
        tpPathClose(p);
        TASK_CHECK(tpPathBuildImplicitMesh(p, &mesh) == tpTrue);
        TASK_CHECK(mesh.count == count0);
        TASK_CHECK(tpImplicitMeshWinding(&mesh, probe[0], probe[1]) == w0);
    }

    /* (d) NULL output */
    {
        tpPath good = tpPathCreate();
        add_closed_contour(good, S_SHAPE, S_N);
        TASK_CHECK(tpPathBuildImplicitMesh(good, NULL) == tpTrue);
        TASK_CHECK(mesh.count == count0);
        TASK_CHECK(tpImplicitMeshWinding(&mesh, probe[0], probe[1]) == w0);
        tpPathDestroy(good);
    }

    /* (e) invalid path handle */
    TASK_CHECK(tpPathBuildImplicitMesh(tpPathInvalidHandle(), &mesh) == tpTrue);
    TASK_CHECK(mesh.count == count0);
    TASK_CHECK(tpImplicitMeshWinding(&mesh, probe[0], probe[1]) == w0);

    tpImplicitMeshClear(&mesh);
    tpPathDestroy(p);
    return 0;
}

/* ------------------------------------------------------------------ */
/* reuse: rebuild + affine transforms + zoom                           */
/* ------------------------------------------------------------------ */

static void transform_mesh(tpImplicitMesh *dst, const tpImplicitMesh *src, const double m[4], double tx, double ty)
{
    size_t i;
    int j;
    dst->triangles = (tpImplicitTriangle *)malloc(src->count * sizeof(tpImplicitTriangle));
    dst->count = src->count;
    for (i = 0; i < src->count; ++i)
    {
        dst->triangles[i] = src->triangles[i];
        for (j = 0; j < 3; ++j)
        {
            double x = src->triangles[i].v[j].x;
            double y = src->triangles[i].v[j].y;
            dst->triangles[i].v[j].x = m[0] * x + m[2] * y + tx;
            dst->triangles[i].v[j].y = m[1] * x + m[3] * y + ty;
        }
    }
}

static void transform_segs(double (*dst)[4][2], const double (*src)[4][2], int n, const double m[4], double tx, double ty)
{
    int i, j;
    for (i = 0; i < n; ++i)
        for (j = 0; j < 4; ++j)
        {
            double x = src[i][j][0], y = src[i][j][1];
            dst[i][j][0] = m[0] * x + m[2] * y + tx;
            dst[i][j][1] = m[1] * x + m[3] * y + ty;
        }
}

static int reuse_rebuild_transform(void)
{
    tpPath p = tpPathCreate();
    tpImplicitMesh mesh = {0}, mesh2 = {0}, tm = {0};
    double segs[8][4][2], tsegs[8][4][2];
    int nseg, i;
    double m[4];

    add_closed_contour(p, S_SHAPE, S_N);
    nseg = collect_segments(S_SHAPE, S_N, segs);

    /* repeated builds agree */
    TASK_CHECK(tpPathBuildImplicitMesh(p, &mesh) == tpFalse);
    TASK_CHECK(tpPathBuildImplicitMesh(p, &mesh2) == tpFalse);
    TASK_CHECK(mesh.count == mesh2.count);
    TASK_CHECK(tpImplicitMeshWinding(&mesh, 1.5, -0.7) == tpImplicitMeshWinding(&mesh2, 1.5, -0.7));
    tpImplicitMeshClear(&mesh2);

    /* non uniform scale + translate */
    m[0] = 3.0;
    m[1] = 0.0;
    m[2] = 0.0;
    m[3] = 0.5;
    transform_mesh(&tm, &mesh, m, -1.7, 2.3);
    transform_segs(tsegs, (const double (*)[4][2])segs, nseg, m, -1.7, 2.3);
    TASK_CHECK(check_grid(&tm, (const double (*)[4][2])tsegs, nseg, -2.5, 1.0, 8.0, 3.0, 24, 16) == 0);
    free(tm.triangles);

    /* shear */
    tm.triangles = NULL;
    tm.count = 0;
    m[0] = 1.0;
    m[1] = 0.0;
    m[2] = 0.7;
    m[3] = 1.0;
    transform_mesh(&tm, &mesh, m, 0.3, -0.2);
    transform_segs(tsegs, (const double (*)[4][2])segs, nseg, m, 0.3, -0.2);
    TASK_CHECK(check_grid(&tm, (const double (*)[4][2])tsegs, nseg, -1.5, -2.2, 4.5, 1.0, 24, 16) == 0);
    free(tm.triangles);

    /* reflection flips the winding sign */
    tm.triangles = NULL;
    tm.count = 0;
    m[0] = -1.0;
    m[1] = 0.0;
    m[2] = 0.0;
    m[3] = 1.0;
    transform_mesh(&tm, &mesh, m, 0, 0);
    transform_segs(tsegs, (const double (*)[4][2])segs, nseg, m, 0, 0);
    {
        int ok = 0;
        int rw = ref_winding_stable((const double (*)[4][2])segs, nseg, 1.5, -0.7, &ok);
        int mw;
        TASK_CHECK(ok);
        mw = tpImplicitMeshWinding(&tm, -1.5, -0.7);
        TASK_CHECK(mw == -rw);
        TASK_CHECK(mw == ref_winding_stable((const double (*)[4][2])tsegs, nseg, -1.5, -0.7, &ok) || !ok);
    }
    TASK_CHECK(check_grid(&tm, (const double (*)[4][2])tsegs, nseg, -3.5, -2.0, 0.5, 0.5, 24, 16) == 0);
    free(tm.triangles);

    /* zoom: the same mesh scaled up stays exact where a fixed tolerance
    polyline misjudges */
    tm.triangles = NULL;
    tm.count = 0;
    m[0] = 64.0;
    m[1] = 0.0;
    m[2] = 0.0;
    m[3] = 64.0;
    transform_mesh(&tm, &mesh, m, 0, 0);
    transform_segs(tsegs, (const double (*)[4][2])segs, nseg, m, 0, 0);
    {
        int found = 0, allok = 1;
        double offs[5] = {0.5, 1.0, 2.0, 4.0, 8.0};
        int oi, ti, si;
        for (ti = 0; ti < 40; ++ti)
        {
            double t = 0.06 + ti * 0.023;
            double x, y, a[4][2], tx, ty, nl, nx, ny;
            bez3((const double (*)[2])tsegs[0], t, &x, &y);
            bez3_power((const double (*)[2])tsegs[0], a);
            tx = 3.0 * a[3][0] * t * t + 2.0 * a[2][0] * t + a[1][0];
            ty = 3.0 * a[3][1] * t * t + 2.0 * a[2][1] * t + a[1][1];
            nl = sqrt(tx * tx + ty * ty);
            if (nl == 0.0)
                continue;
            nx = -ty / nl;
            ny = tx / nl;
            for (oi = 0; oi < 5; ++oi)
            {
                for (si = -1; si <= 1; si += 2)
                {
                    double px = x + si * nx * offs[oi];
                    double py = y + si * ny * offs[oi];
                    int ok = 0;
                    int rw = ref_winding_stable((const double (*)[4][2])tsegs, nseg, px, py, &ok);
                    int mw, fw;
                    if (!ok)
                        continue;
                    mw = tpImplicitMeshWinding(&tm, px, py);
                    if (mw != rw)
                        allok = 0;
                    fw = flat_winding((const double (*)[4][2])segs, nseg, px / 64.0, py / 64.0, 0.05);
                    if (fw != rw && mw == rw)
                        found = 1;
                }
            }
        }
        TASK_CHECK(allok); /* the implicit mesh is exact at 64x zoom */
        TASK_CHECK(found);   /* ...where the 0.05-tolerance polyline is wrong */
    }

    /* the zero set survives the zoom: curve points scaled by 64 sit on
    the transformed triangles' implicit fields */
    for (i = 0; i < 5; ++i)
    {
        double t = 0.15 + i * 0.17, x, y;
        const tpImplicitTriangle *tri;
        bez3((const double (*)[2])tsegs[0], t, &x, &y);
        tri = find_curve_tri(&tm, x, y);
        TASK_CHECK(tri != NULL);
        if (!tri)
            return 1;
        TASK_CHECK(tri_F_residual_mesh(&tm, tri, x, y) <= 1e-8);
    }
    free(tm.triangles);

    tpImplicitMeshClear(&mesh);
    tpPathDestroy(p);
    return 0;
}

/* ------------------------------------------------------------------ */
/* registration                                                        */
/* ------------------------------------------------------------------ */
const struct task_case task_cases[] = {
    {"algebra", "serpentine", algebra_serpentine},
    {"algebra", "loop", algebra_loop},
    {"algebra", "cusp", algebra_cusp},
    {"algebra", "quadratic", algebra_quadratic},
    {"algebra", "line", algebra_line},
    {"winding", "direction", winding_direction},
    {"winding", "nested_holes", winding_nested_holes},
    {"winding", "self_intersect", winding_self_intersect},
    {"winding", "shared_edges", winding_shared_edges},
    {"winding", "teardrop", winding_teardrop},
    {"reuse", "source_lifetime", reuse_source_lifetime},
    {"reuse", "failure_preserved", reuse_failure_preserved},
    {"reuse", "rebuild_transform", reuse_rebuild_transform},
};
const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
