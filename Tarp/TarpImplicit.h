/*
TarpImplicit.h - resolution independent implicit curve triangle output
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
This header implements the optional Tarp implicit mesh API declared in
Tarp/Tarp.h (tpPathBuildImplicitMesh / tpImplicitMeshClear /
tpImplicitMeshWinding). It is a C99, standard library only implementation unit
that is included exactly once by task_support/tarp.c after Tarp.h with
TARP_IMPLEMENTATION_OPENGL and TARP_ENABLE_IMPLICIT. It never calls GL, never
creates a context and never touches the flatten/render cache.

Construction outline (see task_support/contract.md for the exact contract):

  * Every adjacent anchor pair of every contour is read as the cubic control
    quadruple (previous.position, previous.handleOut, current.handleIn,
    current.position), including the closed last segment.
  * A cubic is split at its exact algebraic branch parameters: inflection
    roots of cross(C',C''), interior cusp roots of C'=0 and the two parameters
    of a loop self intersection (the node pair is obtained from the linear
    relation of the cubic power coefficients). Loop intervals are bisected so
    every emitted arc has two distinct endpoints. The number of pieces is
    therefore driven by algebra, never by pixel size or flatness.
  * Each simple arc is implicitized to the KLM form used by the contract:
      kind=2: F = k*k - l            (affine k,l)
      kind=3: F = k*k*k - l*m       (affine k,l,m)
    The affine fields are recovered from the exact implicit polynomial of the
    arc and their values are stored per triangle vertex; barycentric
    interpolation reconstructs the field on the triangle. The zero set is the
    original curve, not an interpolated parameter t.
  * The signed winding is assembled from a chord fan over the refined polygon
    (all split endpoints) plus, per curved arc, one gated curved triangle and
    one solid filler triangle. By oriented 2-chain additivity the summed
    per triangle indicator equals the signed winding of the original path;
    holes, self intersections and reversed contours are handled by the same
    rule because every cell keeps its chain orientation sign.
*/

#ifndef TARP_TARP_IMPLICIT_H
#define TARP_TARP_IMPLICIT_H

#include <math.h>
#include <stdlib.h>
#include <string.h>

#ifndef TARP_TI_PI
#define TARP_TI_PI 3.14159265358979323846264338327950288
#endif

typedef struct
{
    double x, y;
} tiP2;

typedef struct
{
    tpImplicitTriangle * a;
    size_t n;
    size_t cap;
} tiTriBuf;

/* ------------------------------------------------------------------ */
/* small numeric helpers                                               */
/* ------------------------------------------------------------------ */

static int ti_ok(double v)
{
    return isfinite(v);
}

static double ti_cross2(double ax, double ay, double bx, double by)
{
    return ax * by - ay * bx;
}

static double ti_lerp(double a, double b, double t)
{
    return a + (b - a) * t;
}

/* polynomial multiplication, coefficients low degree first */
static void ti_poly_mul(const double * a, int na, const double * b, int nb, double * out)
{
    double tmp[16];
    int i, j;
    memset(tmp, 0, sizeof(tmp));
    for (i = 0; i < na; ++i)
        for (j = 0; j < nb; ++j)
            tmp[i + j] += a[i] * b[j];
    memcpy(out, tmp, (size_t)(na + nb - 1) * sizeof(double));
}

/* out = base^p (p >= 0); base has len coefficients. Returns result length. */
static int ti_poly_pow(const double * base, int len, int p, double * out)
{
    double cur[16], nxt[16];
    int clen = 1, i;
    cur[0] = 1.0;
    for (i = 0; i < p; ++i)
    {
        ti_poly_mul(cur, clen, base, len, nxt);
        clen += len - 1;
        memcpy(cur, nxt, (size_t)clen * sizeof(double));
    }
    memcpy(out, cur, (size_t)clen * sizeof(double));
    return clen;
}

/* real roots of a quadratic a*t^2 + b*t + c = 0, returned in arbitrary
   order; only finite roots are reported */
static int ti_roots_quad(double a, double b, double c, double * roots, int maxr)
{
    int nr = 0;
    if (!ti_ok(a) || !ti_ok(b) || !ti_ok(c))
        return 0;
    if (fabs(a) < 1e-18)
    {
        if (fabs(b) < 1e-18)
            return 0;
        if (nr < maxr)
            roots[nr++] = -c / b;
        return nr;
    }
    {
        double disc = b * b - 4.0 * a * c;
        double scale = fabs(b * b) + fabs(4.0 * a * c) + 1.0;
        if (disc < -1e-12 * scale)
            return 0;
        if (disc < 0.0)
            disc = 0.0;
        {
            double s = sqrt(disc);
            double r1 = (-b + s) / (2.0 * a);
            double r2 = (-b - s) / (2.0 * a);
            if (nr < maxr)
                roots[nr++] = r1;
            if (fabs(r2 - r1) > 1e-14 * (1.0 + fabs(r1) + fabs(r2)) && nr < maxr)
                roots[nr++] = r2;
        }
    }
    return nr;
}

/* real roots of a cubic c3*t^3+c2*t^2+c1*t+c0 = 0 inside [0,1].
   The derivative extrema partition the interval into monotone pieces so the
   bisection brackets are complete (including double roots at extrema). */
static int ti_roots_cubic01(double c3, double c2, double c1, double c0,
                             double * roots, int maxr)
{
    double pts[8];
    int npts = 0;
    double qr[2];
    int nq, i, nr = 0;

    if (!ti_ok(c3) || !ti_ok(c2) || !ti_ok(c1) || !ti_ok(c0))
        return 0;

    if (fabs(c3) < 1e-18)
    {
        double q[2];
        int n = ti_roots_quad(c2, c1, c0, q, 2);
        for (i = 0; i < n && nr < maxr; ++i)
            if (q[i] >= -1e-9 && q[i] <= 1.0 + 1e-9)
                roots[nr++] = TARP_CLAMP(q[i], 0.0, 1.0);
        return nr;
    }

    pts[npts++] = 0.0;
    pts[npts++] = 1.0;
    nq = ti_roots_quad(3.0 * c3, 2.0 * c2, c1, qr, 2);
    for (i = 0; i < nq; ++i)
        if (qr[i] >= -0.25 && qr[i] <= 1.25 && npts < 8)
            pts[npts++] = qr[i];

    /* sort bracket points */
    for (i = 0; i < npts; ++i)
    {
        int j;
        for (j = i + 1; j < npts; ++j)
            if (pts[j] < pts[i])
            {
                double tmp = pts[i];
                pts[i] = pts[j];
                pts[j] = tmp;
            }
    }

    {
        double fscale = fabs(c3) + fabs(c2) + fabs(c1) + fabs(c0) + 1.0;
        for (i = 0; i + 1 < npts; ++i)
        {
            double lo = pts[i], hi = pts[i + 1];
            double flo, fhi, l, h, fl, m, fm;
            int it;
            if (hi - lo < 1e-15)
                continue;
            flo = ((c3 * lo + c2) * lo + c1) * lo + c0;
            fhi = ((c3 * hi + c2) * hi + c1) * hi + c0;
            if (fabs(flo) <= 1e-11 * fscale && nr < maxr)
                roots[nr++] = TARP_CLAMP(lo, 0.0, 1.0);
            if (fabs(fhi) <= 1e-11 * fscale && nr < maxr)
                roots[nr++] = TARP_CLAMP(hi, 0.0, 1.0);
            if (flo * fhi > 0.0)
                continue;
            l = lo;
            h = hi;
            fl = flo;
            for (it = 0; it < 70; ++it)
            {
                m = 0.5 * (l + h);
                fm = ((c3 * m + c2) * m + c1) * m + c0;
                if (fl * fm <= 0.0)
                {
                    h = m;
                }
                else
                {
                    l = m;
                    fl = fm;
                }
            }
            m = 0.5 * (l + h);
            if (m >= -1e-9 && m <= 1.0 + 1e-9 && nr < maxr)
                roots[nr++] = TARP_CLAMP(m, 0.0, 1.0);
        }
    }

    /* dedupe */
    {
        int w = 0;
        for (i = 0; i < nr; ++i)
        {
            int j;
            for (j = 0; j < w; ++j)
                if (fabs(roots[i] - roots[j]) < 1e-9)
                    break;
            if (j == w)
                roots[w++] = roots[i];
        }
        nr = w;
    }
    return nr;
}

/* Durand-Kerner real roots of a degree n polynomial given by low->high
   coefficients (n == 4 used by the KLM factorization). Complex roots are
   discarded. */
static int ti_roots_poly_real(const double * c, int n, double * roots, int maxr)
{
    double zre[6], zim[6];
    int k, it, nr = 0;
    double lead = c[n];

    if (n < 1 || fabs(lead) < 1e-18)
        return 0;
    for (k = 0; k < n; ++k)
    {
        double ang = 2.0 * TARP_TI_PI * k / n + 0.7;
        zre[k] = 0.4 * cos(ang);
        zim[k] = 0.4 * sin(ang);
    }
    for (it = 0; it < 400; ++it)
    {
        double maxdelta = 0.0;
        for (k = 0; k < n; ++k)
        {
            /* evaluate normalized monic polynomial at z[k] via Horner */
            double pr = 1.0, pi = 0.0;
            int d;
            for (d = n - 1; d >= 0; --d)
            {
                double nr2 = pr * zre[k] - pi * zim[k] + c[d] / lead;
                double ni2 = pr * zim[k] + pi * zre[k];
                pr = nr2;
                pi = ni2;
            }
            {
                double dr = 1.0, di = 0.0;
                int j;
                for (j = 0; j < n; ++j)
                    if (j != k)
                    {
                        double rr = zre[k] - zre[j];
                        double ri = zim[k] - zim[j];
                        double ndr = dr * rr - di * ri;
                        double ndi = dr * ri + di * rr;
                        dr = ndr;
                        di = ndi;
                    }
                if (fabs(dr) + fabs(di) < 1e-30)
                    continue;
                {
                    double inv = 1.0 / (dr * dr + di * di);
                    double corr_r = (pr * dr + pi * di) * inv;
                    double corr_i = (pi * dr - pr * di) * inv;
                    zre[k] -= corr_r;
                    zim[k] -= corr_i;
                    maxdelta = TARP_MAX(maxdelta, fabs(corr_r) + fabs(corr_i));
                }
            }
        }
        if (maxdelta < 1e-13)
            break;
    }
    for (k = 0; k < n && nr < maxr; ++k)
    {
        double scale = 1.0 + fabs(zre[k]);
        if (fabs(zim[k]) <= 1e-7 * scale)
        {
            int j;
            double r = zre[k];
            for (j = 0; j < nr; ++j)
                if (fabs(roots[j] - r) < 1e-8 * (1.0 + fabs(r)))
                    break;
            if (j == nr)
                roots[nr++] = r;
        }
    }
    return nr;
}

/* --------------------------------------------------------------- */
/* implicit polynomial recovery via the null space of G(C(t)) == 0  */
/* --------------------------------------------------------------- */

/* RREF null vector of an rows x cols matrix stored row major in m.
   On success g[cols] is the unique null vector with the free coordinate 1. */
static int ti_nullspace(double * m, int rows, int cols, double * g)
{
    double a[12][12];
    double scale = 0.0;
    int r = 0, c, i, j, piv[12], npiv = 0, freecol = -1;
    for (i = 0; i < rows; ++i)
        for (j = 0; j < cols; ++j)
        {
            a[i][j] = m[i * cols + j];
            scale = TARP_MAX(scale, fabs(a[i][j]));
        }
    if (scale <= 0.0 || !ti_ok(scale))
        return -1;
    for (c = 0; c < cols && r < rows; ++c)
    {
        int pr = r;
        double best = fabs(a[r][c]);
        for (i = r + 1; i < rows; ++i)
            if (fabs(a[i][c]) > best)
            {
                best = fabs(a[i][c]);
                pr = i;
            }
        if (best <= 1e-12 * scale)
            continue;
        if (pr != r)
            for (j = 0; j < cols; ++j)
            {
                double tmp = a[r][j];
                a[r][j] = a[pr][j];
                a[pr][j] = tmp;
            }
        {
            double pv = a[r][c];
            for (j = 0; j < cols; ++j)
                a[r][j] /= pv;
        }
        for (i = 0; i < rows; ++i)
            if (i != r && fabs(a[i][c]) > 0.0)
            {
                double f = a[i][c];
                for (j = 0; j < cols; ++j)
                    a[i][j] -= f * a[r][j];
            }
        piv[npiv++] = c;
        ++r;
    }
    for (c = 0; c < cols; ++c)
    {
        int ispiv = 0;
        for (i = 0; i < npiv; ++i)
            if (piv[i] == c)
            {
                ispiv = 1;
                break;
            }
        if (!ispiv)
        {
            if (freecol != -1)
                return -2; /* more than one free dimension */
            freecol = c;
        }
    }
    if (freecol < 0)
        return -3;
    for (j = 0; j < cols; ++j)
        g[j] = 0.0;
    g[freecol] = 1.0;
    for (i = 0; i < npiv; ++i)
    {
        int pc = piv[i];
        g[pc] = -a[i][freecol];
    }
    return 0;
}

/* power coefficients (low degree first) of a cubic Bernstein segment */
static void ti_cubic_power(const tiP2 P[4], double cx[4], double cy[4])
{
    cx[0] = P[0].x;
    cx[1] = -3.0 * P[0].x + 3.0 * P[1].x;
    cx[2] = 3.0 * P[0].x - 6.0 * P[1].x + 3.0 * P[2].x;
    cx[3] = -P[0].x + 3.0 * P[1].x - 3.0 * P[2].x + P[3].x;
    cy[0] = P[0].y;
    cy[1] = -3.0 * P[0].y + 3.0 * P[1].y;
    cy[2] = 3.0 * P[0].y - 6.0 * P[1].y + 3.0 * P[2].y;
    cy[3] = -P[0].y + 3.0 * P[1].y - 3.0 * P[2].y + P[3].y;
}

static void ti_quad_power(const tiP2 Q[3], double cx[3], double cy[3])
{
    cx[0] = Q[0].x;
    cx[1] = -2.0 * Q[0].x + 2.0 * Q[1].x;
    cx[2] = Q[0].x - 2.0 * Q[1].x + Q[2].x;
    cy[0] = Q[0].y;
    cy[1] = -2.0 * Q[0].y + 2.0 * Q[1].y;
    cy[2] = Q[0].y - 2.0 * Q[1].y + Q[2].y;
}

/* Builds the 10 coefficient implicit polynomial of a cubic in its own
   normalized coordinate frame. Coefficients follow the monomial order
   (0,0),(0,1),(0,2),(0,3),(1,0),(1,1),(1,2),(2,0),(2,1),(3,0). */
static int ti_cubic_implicit(const tiP2 P[4], double G[10])
{
    static const int mons[10][2] = {
        {0, 0}, {0, 1}, {0, 2}, {0, 3}, {1, 0}, {1, 1},
        {1, 2}, {2, 0}, {2, 1}, {3, 0}};
    double cx[4], cy[4], m[10 * 10], g[10], gmax;
    int dt, col, rc;
    ti_cubic_power(P, cx, cy);
    memset(m, 0, sizeof(m));
    for (dt = 0; dt < 10; ++dt)
    {
        for (col = 0; col < 10; ++col)
        {
            int p = mons[col][0], q = mons[col][1];
            double xp[16], yq[16], prod[16];
            int xlen = ti_poly_pow(cx, 4, p, xp);
            int ylen = ti_poly_pow(cy, 4, q, yq);
            int plen;
            ti_poly_mul(xp, xlen, yq, ylen, prod);
            plen = xlen + ylen - 1;
            m[dt * 10 + col] = (dt < plen) ? prod[dt] : 0.0;
        }
    }
    rc = ti_nullspace(m, 10, 10, g);
    if (rc != 0)
        return rc;
    gmax = 0.0;
    for (col = 0; col < 10; ++col)
        gmax = TARP_MAX(gmax, fabs(g[col]));
    if (gmax <= 0.0 || !ti_ok(gmax))
        return -4;
    for (col = 0; col < 10; ++col)
        G[col] = g[col] / gmax;
    return 0;
}

/* 6 coefficient implicit of a quadratic:
   order (0,0),(0,1),(0,2),(1,0),(1,1),(2,0) */
static int ti_quad_implicit(const tiP2 Q[3], double G[6])
{
    static const int mons[6][2] = {{0, 0}, {0, 1}, {0, 2}, {1, 0}, {1, 1}, {2, 0}};
    double cx[3], cy[3], m[5 * 6], g[6], gmax;
    int dt, col, rc;
    ti_quad_power(Q, cx, cy);
    memset(m, 0, sizeof(m));
    for (dt = 0; dt < 5; ++dt)
    {
        for (col = 0; col < 6; ++col)
        {
            int p = mons[col][0], q = mons[col][1];
            double xp[16], yq[16], prod[16];
            int xlen = ti_poly_pow(cx, 3, p, xp);
            int ylen = ti_poly_pow(cy, 3, q, yq);
            int plen;
            ti_poly_mul(xp, xlen, yq, ylen, prod);
            plen = xlen + ylen - 1;
            m[dt * 6 + col] = (dt < plen) ? prod[dt] : 0.0;
        }
    }
    rc = ti_nullspace(m, 5, 6, g);
    if (rc != 0)
        return rc;
    gmax = 0.0;
    for (col = 0; col < 6; ++col)
        gmax = TARP_MAX(gmax, fabs(g[col]));
    if (gmax <= 0.0 || !ti_ok(gmax))
        return -4;
    for (col = 0; col < 6; ++col)
        G[col] = g[col] / gmax;
    return 0;
}

/* Affine KLM field in the normalized frame of one arc. The frame maps
   object point V to (u,v) = ((V.x-no.x)/ns, (V.y-no.y)/ns). */
typedef struct
{
    double nox, noy, ns;
    double kx, ky, kc;
    double lx, ly, lc;
    double mx, my, mc;
    int kind; /* 2 or 3 */
} tiKlmField;

static void ti_field_eval(const tiKlmField * f, double x, double y,
                          double * k, double * l, double * m)
{
    double u = (x - f->nox) / f->ns;
    double v = (y - f->noy) / f->ns;
    *k = f->kx * u + f->ky * v + f->kc;
    *l = f->lx * u + f->ly * v + f->lc;
    *m = f->mx * u + f->my * v + f->mc;
}

/* Recover k^3-l*m = G (G in cubic monomial order) by solving the
   degenerate-conic condition for the constant of k and factoring H. */
static int ti_cubic_klm_from_G(const double G[10], tiKlmField * f)
{
    /* named coefficients */
    double g00 = G[0], g01 = G[1], g02 = G[2], g03 = G[3];
    double g10 = G[4], g11 = G[5], g12 = G[6];
    double g20 = G[7], g21 = G[8], g30 = G[9];
    double gmax = 1.0;
    double kx, ky;
    double D[8];
    double roots[6];
    int nr, ri, best = -1;
    double bestscore = 1e300;
    double bestres = 1e300;

    /* recover the cube root linear form of the cubic homogeneous part */
    if (fabs(g30) >= fabs(g03) && fabs(g30) > 1e-14 * gmax)
    {
        kx = cbrt(g30);
        ky = (fabs(kx) > 1e-12) ? g21 / (3.0 * kx * kx) : 0.0;
        if (fabs(ky) < 1e-12 && fabs(g03) > 1e-14)
            ky = cbrt(g03);
    }
    else
    {
        ky = cbrt(g03);
        kx = (fabs(ky) > 1e-12) ? g12 / (3.0 * ky * ky) : 0.0;
        if (fabs(kx) < 1e-12 && fabs(g30) > 1e-14)
            kx = cbrt(g30);
    }
    if (!ti_ok(kx) || !ti_ok(ky) || (fabs(kx) + fabs(ky) < 1e-12))
        return -10;
    if (getenv("TARP_TI_DEBUG"))
        fprintf(stderr, "[ti-klm] G=%.6g %.6g %.6g %.6g | %.6g %.6g %.6g | %.6g %.6g %.6g kx=%.6g ky=%.6g\n",
                G[0],G[1],G[2],G[3],G[4],G[5],G[6],G[7],G[8],G[9],kx,ky);

    /* D4(z) = det condition polynomial for the degenerate conic
       H = (k_lin + z)^3 - G, coefficients in z low->high:
       4 H20 H02 H00 + H11 H01 H10 - H20 H01^2 - H02 H10^2 - H00 H11^2 */
    {
        double H20[2] = {-g20, 3.0 * kx * kx};
        double H11[2] = {-g11, 6.0 * kx * ky};
        double H02[2] = {-g02, 3.0 * ky * ky};
        double H10[3] = {-g10, 0.0, 3.0 * kx};
        double H01[3] = {-g01, 0.0, 3.0 * ky};
        double H00[4] = {-g00, 0.0, 0.0, 1.0};
        double P1[16], P2[16];
        int i;
        memset(D, 0, sizeof(D));
        /* term A = 4 H20 H02 H00 */
        ti_poly_mul(H20, 2, H02, 2, P1);
        ti_poly_mul(P1, 3, H00, 4, P2);
        for (i = 0; i < 6; ++i)
            D[i] += 4.0 * P2[i];
        /* term B = H11 H01 H10 */
        ti_poly_mul(H11, 2, H01, 3, P1);
        ti_poly_mul(P1, 4, H10, 3, P2);
        for (i = 0; i < 6; ++i)
            D[i] += P2[i];
        /* term C = - H20 H01^2 */
        ti_poly_mul(H01, 3, H01, 3, P1);
        ti_poly_mul(H20, 2, P1, 5, P2);
        for (i = 0; i < 6; ++i)
            D[i] -= P2[i];
        /* term Dd = - H02 H10^2 */
        ti_poly_mul(H10, 3, H10, 3, P1);
        ti_poly_mul(H02, 2, P1, 5, P2);
        for (i = 0; i < 6; ++i)
            D[i] -= P2[i];
        /* term E = - H00 H11^2 */
        ti_poly_mul(H11, 2, H11, 2, P1);
        ti_poly_mul(H00, 4, P1, 3, P2);
        for (i = 0; i < 6; ++i)
            D[i] -= P2[i];
    }

    /* trim trailing zeros and find roots */
    {
        int deg = 5;
        while (deg > 0 && fabs(D[deg]) < 1e-15)
            --deg;
        if (deg >= 3)
            nr = ti_roots_poly_real(D, deg, roots, 6);
        else if (deg == 2)
            nr = ti_roots_quad(D[2], D[1], D[0], roots, 6);
        else if (deg == 1)
        {
            nr = (fabs(D[1]) > 1e-18) ? 1 : 0;
            if (nr)
                roots[0] = -D[0] / D[1];
        }
        else
            nr = 0;
    }

    if (getenv("TARP_TI_DEBUG"))
    {
        int di;
        fprintf(stderr, "[ti-klm] D roots nr=%d D=", nr);
        for (di = 0; di < 6; ++di) fprintf(stderr, "%.5g ", D[di]);
        fprintf(stderr, "\n");
    }

    for (ri = 0; ri < nr; ++ri)
    {
        double z = roots[ri];
        double h20 = 3.0 * z * kx * kx - g20;
        double h11 = 6.0 * z * kx * ky - g11;
        double h02 = 3.0 * z * ky * ky - g02;
        double h10 = 3.0 * z * z * kx - g10;
        double h01 = 3.0 * z * z * ky - g01;
        double h00 = z * z * z - g00;
        double disc = h11 * h11 - 4.0 * h20 * h02;
        double dscale = fabs(h11 * h11) + fabs(4.0 * h20 * h02) + 1.0;
        int sgn;
        if (!ti_ok(z) || !ti_ok(disc) || fabs(z) > 1e5)
            continue;
        if (getenv("TARP_TI_DEBUG"))
            fprintf(stderr, "[ti-klm] z=%.8g disc=%.6g (tol %.3g) H=(%.4g,%.4g,%.4g,%.4g,%.4g,%.4g)\n",
                    z, disc, 1e-10 * dscale, h20, h11, h02, h10, h01, h00);
        if (disc < -1e-10 * dscale)
            continue;
        if (disc < 0.0)
            disc = 0.0;

        /* Degenerate factorization: the quadratic homogeneous part of H
           vanishes (a valid kc root can make k^3-G affine). Then H factors
           as H * 1 with a constant affine KLM factor. */
        if (fabs(h20) + fabs(h11) + fabs(h02) <=
            1e-11 * (1.0 + fabs(h10) + fabs(h01) + fabs(h00)))
        {
            double p = h10, q = h01, r = h00; /* l = H */
            double s = 0.0, t = 0.0, w = 1.0; /* m = 1 */
            double rerr = fabs(p * s - h20) + fabs(p * t + q * s - h11) +
                           fabs(q * t - h02) + fabs(p * w + r * s - h10) +
                           fabs(q * w + r * t - h01) + fabs(r * w - h00);
            rerr /= 1.0 + fabs(h20) + fabs(h11) + fabs(h02) +
                     fabs(h10) + fabs(h01) + fabs(h00);
            if (rerr < 1e-7)
            {
                double score = fabs(p) + fabs(q) + fabs(r) + fabs(kx) +
                               fabs(ky) + fabs(z);
                if (rerr < bestres ||
                    (fabs(rerr - bestres) < 1e-12 && score < bestscore))
                {
                    bestres = rerr;
                    bestscore = score;
                    best = ri;
                    f->kind = 3;
                    f->kx = kx;
                    f->ky = ky;
                    f->kc = z;
                    f->lx = p;
                    f->ly = q;
                    f->lc = r;
                    f->mx = s;
                    f->my = t;
                    f->mc = w;
                }
            }
            continue;
        }

        for (sgn = 1; sgn >= -1; sgn -= 2)
        {
            double sq = sqrt(disc) * (double)sgn;
            double p, q, s, t, r, w;
            double rerr, score;
            if (fabs(h20) > 1e-12 * (fabs(h11) + fabs(h02) + 1.0))
            {
                p = 1.0;
                s = h20;
                t = 0.5 * (h11 + sq);
                q = (h11 - sq) / (2.0 * h20);
            }
            else if (fabs(h02) > 1e-12 * (fabs(h11) + fabs(h20) + 1.0))
            {
                q = 1.0;
                t = h02;
                {
                    double pt = 0.5 * (h11 + sq);
                    s = 0.5 * (h11 - sq);
                    p = pt / h02;
                }
            }
            else
                continue;
            /* Solve for the affine constants r (of l) and w (of m):
               s*r + p*w = h10 ; t*r + q*w = h01.
               l = p*u + q*v + r, m = s*u + t*v + w. */
            {
                double det = s * q - p * t;
                if (fabs(det) < 1e-14 * (fabs(s * q) + fabs(p * t) + 1.0))
                    continue;
                r = (h10 * q - p * h01) / det;
                w = (s * h01 - t * h10) / det;
            }
            /* verify l*m == H */
            rerr = fabs(p * s - h20) + fabs(p * t + q * s - h11) +
                   fabs(q * t - h02) + fabs(p * w + r * s - h10) +
                   fabs(q * w + r * t - h01) + fabs(r * w - h00);
            rerr /= 1.0 + fabs(h20) + fabs(h11) + fabs(h02) + fabs(h10) +
                     fabs(h01) + fabs(h00);
            if (rerr > 1e-7)
            {
                if (getenv("TARP_TI_DEBUG"))
                    fprintf(stderr, "[ti-klm] factor reject z=%.6g sgn=%d rerr=%.3g\n",
                            z, sgn, rerr);
                continue;
            }
            score = fabs(p) + fabs(q) + fabs(r) + fabs(s) + fabs(t) + fabs(w) +
                    fabs(kx) + fabs(ky) + fabs(z);
            if (rerr < bestres || (fabs(rerr - bestres) < 1e-12 && score < bestscore))
            {
                bestres = rerr;
                bestscore = score;
                best = ri * 2 + (sgn > 0 ? 0 : 1);
                f->kind = 3;
                f->kx = kx;
                f->ky = ky;
                f->kc = z;
                f->lx = p;
                f->ly = q;
                f->lc = r;
                f->mx = s;
                f->my = t;
                f->mc = w;
            }
        }
    }
    if (best < 0)
        return -11;
    return 0;
}

/* Quadratic KLM: G = k*k - l with k affine (no constant) and l affine. */
static int ti_quad_klm_from_G(const double G[6], tiKlmField * f)
{
    double g00 = G[0], g01 = G[1], g02 = G[2];
    double g10 = G[3], g11 = G[4], g20 = G[5];
    double flip = 1.0;
    double kx, ky;
    if (fabs(g20) >= fabs(g02))
    {
        if (g20 < 0.0)
            flip = -1.0;
    }
    else
    {
        if (g02 < 0.0)
            flip = -1.0;
    }
    g00 *= flip; g01 *= flip; g02 *= flip; g10 *= flip; g11 *= flip; g20 *= flip;
    if (fabs(g20) >= fabs(g02) && fabs(g20) > 1e-14)
    {
        kx = sqrt(fmax(0.0, g20));
        ky = (fabs(kx) > 1e-12) ? g11 / (2.0 * kx) : 0.0;
    }
    else
    {
        ky = sqrt(fmax(0.0, g02));
        kx = (fabs(ky) > 1e-12) ? g11 / (2.0 * ky) : 0.0;
    }
    if (!ti_ok(kx) || !ti_ok(ky) || (fabs(kx) + fabs(ky) < 1e-12))
        return -12;
    f->kind = 2;
    f->kx = kx;
    f->ky = ky;
    f->kc = 0.0;
    /* l = k^2 - G; quadratic parts cancel */
    f->lx = -g10;
    f->ly = -g01;
    f->lc = -g00;
    f->mx = 0.0;
    f->my = 0.0;
    f->mc = 0.0;
    return 0;
}

/* --------------------------------------------------------------- */
/* algebraic branch splitting and de Casteljau subdivision           */
/* --------------------------------------------------------------- */

static void ti_casteljau_range(const tiP2 P[4], double a, double b, tiP2 Q[4])
{
    tiP2 L[4], R[4], A[4], B[3], C[2], D[1];
    int i;
    memcpy(A, P, sizeof(tiP2) * 4);
    for (i = 0; i < 3; ++i)
    {
        B[i].x = ti_lerp(A[i].x, A[i + 1].x, a);
        B[i].y = ti_lerp(A[i].y, A[i + 1].y, a);
    }
    for (i = 0; i < 2; ++i)
    {
        C[i].x = ti_lerp(B[i].x, B[i + 1].x, a);
        C[i].y = ti_lerp(B[i].y, B[i + 1].y, a);
    }
    D[0].x = ti_lerp(C[0].x, C[1].x, a);
    D[0].y = ti_lerp(C[0].y, C[1].y, a);
    L[0] = A[0]; L[1] = B[0]; L[2] = C[0]; L[3] = D[0];
    R[0] = D[0]; R[1] = C[1]; R[2] = B[2]; R[3] = A[3];
    if (a >= 1.0 - 1e-15)
    {
        memcpy(Q, R, sizeof(tiP2) * 4);
        return;
    }
    {
        double u = (b - a) / (1.0 - a);
        tiP2 RA[4], RB[3], RC[2], RD[1], QL[4];
        memcpy(RA, R, sizeof(tiP2) * 4);
        for (i = 0; i < 3; ++i)
        {
            RB[i].x = ti_lerp(RA[i].x, RA[i + 1].x, u);
            RB[i].y = ti_lerp(RA[i].y, RA[i + 1].y, u);
        }
        for (i = 0; i < 2; ++i)
        {
            RC[i].x = ti_lerp(RB[i].x, RB[i + 1].x, u);
            RC[i].y = ti_lerp(RB[i].y, RB[i + 1].y, u);
        }
        RD[0].x = ti_lerp(RC[0].x, RC[1].x, u);
        RD[0].y = ti_lerp(RC[0].y, RC[1].y, u);
        QL[0] = RA[0]; QL[1] = RB[0]; QL[2] = RC[0]; QL[3] = RD[0];
        memcpy(Q, QL, sizeof(tiP2) * 4);
    }
}

/* Collect exact algebraic split parameters of a cubic in [0,1]. */
static int ti_cubic_split_params(const tiP2 P[4], double sp[24])
{
    double cx[4], cy[4];
    double dx[3], dy[3], ddx[2], ddy[2];
    double cross[4];
    double roots[8];
    int nsp = 0, nr, i, j;

    ti_cubic_power(P, cx, cy);
    dx[0] = cx[1]; dx[1] = 2.0 * cx[2]; dx[2] = 3.0 * cx[3];
    dy[0] = cy[1]; dy[1] = 2.0 * cy[2]; dy[2] = 3.0 * cy[3];
    ddx[0] = 2.0 * cx[2]; ddx[1] = 6.0 * cx[3];
    ddy[0] = 2.0 * cy[2]; ddy[1] = 6.0 * cy[3];

    sp[nsp++] = 0.0;
    sp[nsp++] = 1.0;

    /* inflection: cross(C',C'') */
    {
        double a[6], b[6];
        ti_poly_mul(dx, 3, ddy, 2, a);
        ti_poly_mul(dy, 3, ddx, 2, b);
        for (i = 0; i < 4; ++i)
            cross[i] = (i < 5 ? a[i] : 0.0) - (i < 5 ? b[i] : 0.0);
    }
    nr = ti_roots_cubic01(cross[3], cross[2], cross[1], cross[0], roots, 8);
    for (i = 0; i < nr; ++i)
        if (roots[i] > 1e-10 && roots[i] < 1.0 - 1e-10 && nsp < 24)
            sp[nsp++] = roots[i];

    /* interior cusp: common root of x' and y' */
    nr = ti_roots_quad(dx[2], dx[1], dx[0], roots, 8);
    for (i = 0; i < nr; ++i)
    {
        double t = roots[i];
        if (t > 1e-10 && t < 1.0 - 1e-10 &&
            fabs((dy[2] * t + dy[1]) * t + dy[0]) <=
                1e-7 * (fabs(dy[0]) + fabs(dy[1]) + fabs(dy[2]) + 1.0) &&
            nsp < 24)
            sp[nsp++] = t;
    }
    nr = ti_roots_quad(dy[2], dy[1], dy[0], roots, 8);
    for (i = 0; i < nr; ++i)
    {
        double t = roots[i];
        if (t > 1e-10 && t < 1.0 - 1e-10 &&
            fabs((dx[2] * t + dx[1]) * t + dx[0]) <=
                1e-7 * (fabs(dx[0]) + fabs(dx[1]) + fabs(dx[2]) + 1.0) &&
            nsp < 24)
            sp[nsp++] = t;
    }

    /* loop self intersection C(t)=C(u), t!=u.
       C(t)-C(u)=(t-u)(c1+c2(t+u)+c3(t^2+tu+u^2)); set s=t+u, p=tu.
       The vector equation forces c1+c2 s+c3(s^2-p) parallel to c3, which
       gives a linear equation for s and then p from the projection. */
    {
        double c1x = cx[1], c1y = cy[1];
        double c2x = cx[2], c2y = cy[2];
        double c3x = cx[3], c3y = cy[3];
        double den = ti_cross2(c3x, c3y, c2x, c2y);
        double cscale = hypot(c2x, c2y) + hypot(c3x, c3y) + 1.0;
        if (fabs(den) > 1e-11 * cscale * cscale)
        {
            double num = ti_cross2(c3x, c3y, c1x, c1y);
            double s = -num / den;
            double rx = c1x + c2x * s + c3x * s * s;
            double ry = c1y + c2y * s + c3y * s * s;
            double c3n2 = c3x * c3x + c3y * c3y;
            if (c3n2 > 1e-24)
            {
                double p = (rx * c3x + ry * c3y) / c3n2;
                double disc = s * s - 4.0 * p;
                double dscale = s * s + fabs(p) + 1.0;
                if (disc > 1e-10 * dscale)
                {
                    double sq = sqrt(disc);
                    double t1 = 0.5 * (s + sq), t2 = 0.5 * (s - sq);
                    if (fabs(t1 - t2) > 1e-7 && t1 >= -1e-8 && t1 <= 1.0 + 1e-8 &&
                        t2 >= -1e-8 && t2 <= 1.0 + 1e-8)
                    {
                        t1 = TARP_CLAMP(t1, 0.0, 1.0);
                        t2 = TARP_CLAMP(t2, 0.0, 1.0);
                        if (nsp < 24) sp[nsp++] = t1;
                        if (nsp < 24) sp[nsp++] = t2;
                        /* bisect the loop interval so the lobe has two
                           distinct endpoint arcs */
                        if (nsp < 24) sp[nsp++] = 0.5 * (t1 + t2);
                    }
                }
            }
        }
    }

    /* sort and dedupe */
    for (i = 0; i < nsp; ++i)
        for (j = i + 1; j < nsp; ++j)
            if (sp[j] < sp[i])
            {
                double tmp = sp[i];
                sp[i] = sp[j];
                sp[j] = tmp;
            }
    {
        int w = 0;
        for (i = 0; i < nsp; ++i)
        {
            for (j = 0; j < w; ++j)
                if (fabs(sp[i] - sp[j]) < 1e-8)
                    break;
            if (j == w)
                sp[w++] = sp[i];
        }
        nsp = w;
    }
    return nsp;
}

static int ti_curve_is_straight(const tiP2 P[4])
{
    double ax = P[0].x, ay = P[0].y;
    double bx = P[3].x, by = P[3].y;
    double chx = bx - ax, chy = by - ay;
    double L = hypot(chx, chy);
    double sc = 1.0;
    int i;
    for (i = 0; i < 4; ++i)
        sc = TARP_MAX(sc, fabs(P[i].x - ax) + fabs(P[i].y - ay));
    if (L < 1e-12 * sc)
        return 1;
    {
        double d1 = fabs(ti_cross2(chx, chy, P[1].x - ax, P[1].y - ay)) / L;
        double d2 = fabs(ti_cross2(chx, chy, P[2].x - ax, P[2].y - ay)) / L;
        return TARP_MAX(d1, d2) <= 1e-10 * sc;
    }
}

/* Sample the cubic arc P in its own [0,1] parameter. */
static tiP2 ti_cubic_eval(const tiP2 P[4], double t)
{
    tiP2 C;
    double mt = 1.0 - t;
    C.x = mt * mt * mt * P[0].x + 3.0 * mt * mt * t * P[1].x +
          3.0 * mt * t * t * P[2].x + t * t * t * P[3].x;
    C.y = mt * mt * mt * P[0].y + 3.0 * mt * mt * t * P[1].y +
          3.0 * mt * t * t * P[2].y + t * t * t * P[3].y;
    return C;
}

/* True when all dense arc samples lie inside triangle (A,B,D) with a tight
   half open tolerance. */
static int ti_apex_contains(const tiP2 P[4], const tiP2 A, const tiP2 B, const tiP2 D)
{
    double den = ti_cross2(B.x - A.x, B.y - A.y, D.x - A.x, D.y - A.y);
    int s;
    double worst = 1e9;
    if (!ti_ok(den) || fabs(den) < 1e-18)
        return 0;
    for (s = 1; s <= 48; ++s)
    {
        tiP2 C = ti_cubic_eval(P, (double)s / 49.0);
        double w2 = ti_cross2(B.x - A.x, B.y - A.y, C.x - A.x, C.y - A.y) / den;
        double w1 = ti_cross2(C.x - A.x, C.y - A.y, D.x - A.x, D.y - A.y) / den;
        double w0 = 1.0 - w1 - w2;
        worst = TARP_MIN(worst, TARP_MIN(w0, TARP_MIN(w1, w2)));
        if (w0 < -1e-9 || w1 < -1e-9 || w2 < -1e-9)
        {
            if (getenv("TARP_TI_DEBUG"))
                fprintf(stderr, "[ti-contain] reject s=%d t=%.4g C=(%.3g,%.3g) w=(%.4g,%.4g,%.4g) D=(%.3g,%.3g) den=%.3g worst=%.4g\n",
                        s, (double)s/49.0, C.x, C.y, w0, w1, w2, D.x, D.y, den, worst);
            return 0;
        }
    }
    return 1;
}

/* True when the KLM zero set does not cross the two D-edges (A-D and D-B)
   of the correction triangle. The intended arc only meets the cell at A and
   B; a sign change along a D-edge means another algebraic branch of the
   implicit cubic (e.g. the opposite branch of a cusp) enters the cell and the
   apex must be tightened or the arc split further. */
static int ti_cell_edges_clean(const tiKlmField * f, const tiP2 * A,
                               const tiP2 * B, const tiP2 * D)
{
    const int N = 64;
    int e, s;
    for (e = 0; e < 2; ++e)
    {
        tiP2 P0 = (e == 0) ? *A : *D;
        tiP2 P1 = (e == 0) ? *D : *B;
        double prevF = 0.0;
        int have = 0;
        for (s = 1; s < N; ++s)
        {
            double t = (double)s / N;
            double x = ti_lerp(P0.x, P1.x, t);
            double y = ti_lerp(P0.y, P1.y, t);
            double k, l, m, F;
            ti_field_eval(f, x, y, &k, &l, &m);
            if (f->kind == 2)
                F = k * k - l;
            else
                F = k * k * k - l * m;
            if (!ti_ok(F))
                return 0;
            if (have && prevF * F < 0.0)
                return 0;
            prevF = F;
            have = 1;
        }
    }
    return 1;
}

/* Choose a compact apex D for the correction triangle (A,B,D). The apex is
   preferably the intersection of the endpoint tangent lines (the canonical
   tangent triangle); otherwise an ordered search over chord projection and
   bulge height placements is verified against dense arc samples and the
   KLM edge cleanliness predicate. */
static int ti_pick_apex(const tiP2 P[4], const tiP2 A, const tiP2 B, tiP2 * D,
                        const tiKlmField * f)
{
    double chx = B.x - A.x, chy = B.y - A.y;
    double L = hypot(chx, chy);
    double ex, ey, nx, ny;
    double sMin = 0.0, sMax = 1.0, hPos = 0.0, hNeg = 0.0;
    double d0cand[10];
    int nd0 = 0;
    int i, k, mult;
    double sg, hNeed, Hbase;
    if (L < 1e-14)
        return -1;
    ex = chx / L;
    ey = chy / L;
    nx = -ey;
    ny = ex;

    for (i = 0; i <= 48; ++i)
    {
        tiP2 C = ti_cubic_eval(P, (double)i / 48.0);
        double vx = C.x - A.x, vy = C.y - A.y;
        double s = (vx * ex + vy * ey) / L;
        double h = vx * nx + vy * ny;
        sMin = TARP_MIN(sMin, s);
        sMax = TARP_MAX(sMax, s);
        if (h > hPos) hPos = h;
        if (h < hNeg) hNeg = h;
    }
    for (i = 0; i < 4; ++i)
    {
        double vx = P[i].x - A.x, vy = P[i].y - A.y;
        double s = (vx * ex + vy * ey) / L;
        double h = vx * nx + vy * ny;
        sMin = TARP_MIN(sMin, s);
        sMax = TARP_MAX(sMax, s);
        if (h > hPos) hPos = h;
        if (h < hNeg) hNeg = h;
    }

    if (hPos >= -hNeg)
    {
        sg = 1.0;
        hNeed = hPos;
    }
    else
    {
        sg = -1.0;
        hNeed = -hNeg;
    }
    Hbase = TARP_MAX(hNeed, 0.12 * L) * 1.3 + 0.05 * L;

    /* 1) canonical endpoint tangent intersection */
    {
        double dax = P[1].x - P[0].x, day = P[1].y - P[0].y;
        double dbx = P[2].x - P[3].x, dby = P[2].y - P[3].y; /* tangent at B */
        double det = ti_cross2(dax, day, dbx, dby);
        double tscale = hypot(dax, day) * hypot(dbx, dby);
        if (tscale > 1e-24 && fabs(det) > 1e-10 * tscale)
        {
            double rhsx = B.x - A.x, rhsy = B.y - A.y;
            double s = ti_cross2(rhsx, rhsy, dbx, dby) / det;
            tiP2 Dtan;
            Dtan.x = A.x + s * dax;
            Dtan.y = A.y + s * day;
            if (ti_ok(Dtan.x) && ti_ok(Dtan.y) &&
                ti_apex_contains(P, A, B, Dtan) &&
                (!f || ti_cell_edges_clean(f, &A, &B, &Dtan)))
            {
                *D = Dtan;
                if (getenv("TARP_TI_DEBUG"))
                    fprintf(stderr, "[ti-apex] tangent ok D=(%.4g,%.4g)\n", D->x, D->y);
                return 0;
            }
        }
    }

    /* 2) ordered candidate grid, smallest height first */
    d0cand[nd0++] = 0.5 * (sMin + sMax);
    d0cand[nd0++] = 0.0;
    d0cand[nd0++] = 1.0;
    d0cand[nd0++] = TARP_CLAMP(sMin - 0.05, -4.0, 4.0);
    d0cand[nd0++] = TARP_CLAMP(sMax + 0.05, -4.0, 4.0);
    d0cand[nd0++] = TARP_CLAMP(sMin, -4.0, 4.0);
    d0cand[nd0++] = TARP_CLAMP(sMax, -4.0, 4.0);
    d0cand[nd0++] = 0.25;
    d0cand[nd0++] = 0.75;

    for (mult = 1; mult <= 32; mult *= 2)
    {
        double hh = Hbase * (double)mult;
        for (k = 0; k < nd0; ++k)
        {
            double dbx = A.x + chx * d0cand[k];
            double dby = A.y + chy * d0cand[k];
            tiP2 cand;
            cand.x = dbx + nx * sg * hh;
            cand.y = dby + ny * sg * hh;
            if (fabs(ti_cross2(B.x - A.x, B.y - A.y, cand.x - A.x, cand.y - A.y)) <=
                1e-12 * L * hh)
                continue;
            if (ti_apex_contains(P, A, B, cand) &&
                (!f || ti_cell_edges_clean(f, &A, &B, &cand)))
            {
                *D = cand;
                if (getenv("TARP_TI_DEBUG"))
                    fprintf(stderr, "[ti-apex] grid ok d0=%.3g mult=%d D=(%.4g,%.4g)\n",
                            d0cand[k], mult, D->x, D->y);
                return 0;
            }
        }
    }
    if (getenv("TARP_TI_DEBUG"))
        fprintf(stderr, "[ti-apex] FAIL A=(%.4g,%.4g) B=(%.4g,%.4g) s=[%.3g,%.3g] h=[%.3g,%.3g]\n",
                A.x, A.y, B.x, B.y, sMin, sMax, hNeg, hPos);
    return -2;
}

/* --------------------------------------------------------------- */
/* mesh emission                                                    */
/* --------------------------------------------------------------- */

static int ti_buf_push(tiTriBuf * b, tpImplicitTriangle t)
{
    int i;
    double area;
    for (i = 0; i < 3; ++i)
    {
        if (!ti_ok(t.v[i].x) || !ti_ok(t.v[i].y) || !ti_ok(t.v[i].k) ||
            !ti_ok(t.v[i].l) || !ti_ok(t.v[i].m))
            return -2;
    }
    area = ti_cross2(t.v[1].x - t.v[0].x, t.v[1].y - t.v[0].y,
                     t.v[2].x - t.v[0].x, t.v[2].y - t.v[0].y);
    if (!ti_ok(area) || area == 0.0)
        return 0; /* zero area cell: ignore */
    if (b->n == b->cap)
    {
        size_t nc = b->cap ? b->cap * 2 : 64;
        tpImplicitTriangle * np = (tpImplicitTriangle *)TARP_REALLOC(b->a,
                                                                     nc * sizeof(tpImplicitTriangle));
        if (!np)
            return -1;
        b->a = np;
        b->cap = nc;
    }
    b->a[b->n++] = t;
    return 0;
}

static tpImplicitVertex ti_make_vertex(double x, double y, const tiKlmField * f)
{
    tpImplicitVertex v;
    ti_field_eval(f, x, y, &v.k, &v.l, &v.m);
    v.x = x;
    v.y = y;
    return v;
}

/* Emit the chord fan triangle (O,A,B) for one refined edge. The chain of
   fan triangles over all refined edges has the refined polygon as its
   boundary; radial edges cancel between consecutive edges. */
static int ti_emit_fan(const tiP2 A, const tiP2 B, const tiP2 O, tiTriBuf * buf)
{
    tpImplicitTriangle fan;
    memset(&fan, 0, sizeof(fan));
    fan.v[0].x = O.x; fan.v[0].y = O.y;
    fan.v[1].x = A.x; fan.v[1].y = A.y;
    fan.v[2].x = B.x; fan.v[2].y = B.y;
    fan.kind = 0;
    fan.side = 1; /* unused for kind=0 but kept in the contracted {-1,+1} domain */
    fan.weight = 1;
    return ti_buf_push(buf, fan);
}

/* Emit the gated curved triangle (A,B,D) and the solid filler (A,D,B) for a
   simple arc with an already built KLM field and chosen apex D. */
static int ti_emit_curved_pair(const tiP2 A, const tiP2 B, const tiP2 D,
                                const tiKlmField * f, tiTriBuf * buf)
{
    tpImplicitTriangle curved, filler;
    tpImplicitVertex va, vb, vd;
    double fdk, fdl, fdm, fD;
    int side, rc;

    va = ti_make_vertex(A.x, A.y, f);
    vb = ti_make_vertex(B.x, B.y, f);
    vd = ti_make_vertex(D.x, D.y, f);
    ti_field_eval(f, D.x, D.y, &fdk, &fdl, &fdm);
    if (f->kind == 2)
        fD = fdk * fdk - fdl;
    else
        fD = fdk * fdk * fdk - fdl * fdm;
    if (!ti_ok(fD) || fD == 0.0)
        return -4;
    /* gate passes on the D side of the zero set */
    side = (fD > 0.0) ? -1 : 1;

    memset(&curved, 0, sizeof(curved));
    curved.v[0] = va;
    curved.v[1] = vb;
    curved.v[2] = vd;
    curved.kind = f->kind;
    curved.side = side;
    curved.weight = 1;
    rc = ti_buf_push(buf, curved);
    if (rc)
        return rc;

    memset(&filler, 0, sizeof(filler));
    filler.v[0].x = A.x; filler.v[0].y = A.y;
    filler.v[1].x = D.x; filler.v[1].y = D.y;
    filler.v[2].x = B.x; filler.v[2].y = B.y;
    filler.kind = 0;
    filler.side = 1;
    filler.weight = 1;
    return ti_buf_push(buf, filler);
}

/* Process one source cubic curve (the four paired controls in object space)
   into refined edges. */
/* Build and emit the fan + gated curved pair for one simple cubic arc Q.
   If the algebraic KLM or the adapted apex cannot be constructed for a
   numerically awkward arc (e.g. a float perturbed cusp whose chord is tiny
   compared with its excursion), deterministically bisect the arc at its
   parameter midpoint and process the halves. This is a bounded construction
   fallback, never a pixel/flatness driven refinement. */
static int ti_emit_cubic_piece(const tiP2 Q[4], const tiP2 O, tiTriBuf * buf, int depth)
{
    tiP2 Qn[4], D;
    double Gn[10], ns;
    tiKlmField f;
    int rc, q;

    ns = 1.0;
    for (q = 0; q < 4; ++q)
        ns = TARP_MAX(ns, fabs(Q[q].x - Q[0].x) + fabs(Q[q].y - Q[0].y));
    for (q = 0; q < 4; ++q)
    {
        Qn[q].x = (Q[q].x - Q[0].x) / ns;
        Qn[q].y = (Q[q].y - Q[0].y) / ns;
    }
    rc = ti_cubic_implicit(Qn, Gn);
    if (rc)
        goto split_fallback;
    memset(&f, 0, sizeof(f));
    rc = ti_cubic_klm_from_G(Gn, &f);
    if (rc)
        goto split_fallback;
    f.nox = Q[0].x;
    f.noy = Q[0].y;
    f.ns = ns;

    if (ti_pick_apex(Q, Q[0], Q[3], &D, &f) != 0)
        goto split_fallback;
    rc = ti_emit_fan(Q[0], Q[3], O, buf);
    if (rc)
        return rc;
    rc = ti_emit_curved_pair(Q[0], Q[3], D, &f, buf);
    if (rc)
        goto split_fallback;
    return 0;

split_fallback:
    if (depth >= 3)
        return rc != 0 ? rc : -3;
    {
        tiP2 L[4], R[4];
        int rc1, rc2;
        ti_casteljau_range(Q, 0.0, 0.5, L);
        ti_casteljau_range(Q, 0.5, 1.0, R);
        /* degenerate half (zero length) -> nothing to emit */
        if (hypot(L[3].x - L[0].x, L[3].y - L[0].y) < 1e-14 * ns)
            rc1 = 0;
        else
            rc1 = ti_emit_cubic_piece(L, O, buf, depth + 1);
        if (hypot(R[3].x - R[0].x, R[3].y - R[0].y) < 1e-14 * ns)
            rc2 = 0;
        else
            rc2 = ti_emit_cubic_piece(R, O, buf, depth + 1);
        if (rc1)
            return rc1;
        return rc2;
    }
}

static int ti_process_curve(const _tpImplicitCurve * cv, const tiP2 O, tiTriBuf * buf)
{
    tiP2 P[4] = {
        {cv->p0x, cv->p0y},
        {cv->c0x, cv->c0y},
        {cv->c1x, cv->c1y},
        {cv->p1x, cv->p1y}};
    double cx[4], cy[4];
    double sc = 1.0;
    int i;
    for (i = 0; i < 4; ++i)
        sc = TARP_MAX(sc, fabs(P[i].x) + fabs(P[i].y));
    ti_cubic_power(P, cx, cy);

    if (ti_curve_is_straight(P))
        return ti_emit_fan(P[0], P[3], O, buf);

    /* true degree reduction to a quadratic (cubic third coefficient vanishes
       at the scale of the stored float values) */
    if (hypot(cx[3], cy[3]) <= 1e-12 * sc)
    {
        tiP2 Q[3], Qn[3], D;
        double Gn[6], ns;
        tiKlmField f;
        int rc, q;
        Q[0] = P[0];
        Q[1].x = (3.0 * P[1].x - P[0].x) / 2.0;
        Q[1].y = (3.0 * P[1].y - P[0].y) / 2.0;
        Q[2] = P[3];
        ns = TARP_MAX(1.0, TARP_MAX(fabs(Q[1].x - Q[0].x) + fabs(Q[1].y - Q[0].y),
                                   fabs(Q[2].x - Q[0].x) + fabs(Q[2].y - Q[0].y)));
        for (q = 0; q < 3; ++q)
        {
            Qn[q].x = (Q[q].x - Q[0].x) / ns;
            Qn[q].y = (Q[q].y - Q[0].y) / ns;
        }
        rc = ti_quad_implicit(Qn, Gn);
        if (rc)
            return rc;
        memset(&f, 0, sizeof(f));
        rc = ti_quad_klm_from_G(Gn, &f);
        if (rc)
            return rc;
        f.nox = Q[0].x;
        f.noy = Q[0].y;
        f.ns = ns;
        /* P is the degree-elevated cubic form of the same parabola */
        if (ti_pick_apex(P, Q[0], Q[2], &D, &f) != 0)
            return -3;
        rc = ti_emit_fan(Q[0], Q[2], O, buf);
        if (rc)
            return rc;
        return ti_emit_curved_pair(Q[0], Q[2], D, &f, buf);
    }

    /* general cubic: exact algebraic splitting into simple arcs */
    {
        double sp[24];
        int nsp = ti_cubic_split_params(P, sp);
        int si;
        if (getenv("TARP_TI_DEBUG"))
        {
            fprintf(stderr, "[ti-split] nsp=%d:", nsp);
            for (si = 0; si < nsp; ++si) fprintf(stderr, " %.5g", sp[si]);
            fprintf(stderr, "\n");
        }
        for (si = 0; si + 1 < nsp; ++si)
        {
            double a = sp[si], b = sp[si + 1];
            tiP2 Q[4];
            int rc;
            if (b - a < 1e-12)
                continue;
            ti_casteljau_range(P, a, b, Q);
            rc = ti_emit_cubic_piece(Q, O, buf, 0);
            if (rc)
                return rc;
        }
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* public API                                                          */
/* ------------------------------------------------------------------ */

TARP_API tpBool tpPathBuildImplicitMesh(tpPath _path, tpImplicitMesh * _out)
{
    _tpImplicitContour * contours = NULL;
    int ncontours = 0, ci, k;
    tiTriBuf buf;
    double minx = 1e300, miny = 1e300, maxx = -1e300, maxy = -1e300;
    tiP2 O;
    int meaningful = 0;
    int rc;

    memset(&buf, 0, sizeof(buf));

    if (!_out)
    {
        _tpGLSetErrorMessage("tpPathBuildImplicitMesh: null mesh output.");
        return tpTrue;
    }

    if (_tpImplicitReadPath(_path, &contours, &ncontours) != tpFalse)
        return tpTrue;

    /* validation and bounding box */
    for (ci = 0; ci < ncontours; ++ci)
    {
        _tpImplicitContour * c = &contours[ci];
        if (c->segmentCount <= 1 || c->curveCount <= 0)
            continue; /* empty path / single anchor contributes no area */
        if (!c->closed)
        {
            _tpImplicitFreeContours(contours, ncontours);
            _tpGLSetErrorMessage(
                "tpPathBuildImplicitMesh: non-closed contour with two or more anchors.");
            return tpTrue;
        }
        for (k = 0; k < c->curveCount; ++k)
        {
            const _tpImplicitCurve * cv = &c->curves[k];
            double xs[4] = {cv->p0x, cv->c0x, cv->c1x, cv->p1x};
            double ys[4] = {cv->p0y, cv->c0y, cv->c1y, cv->p1y};
            int q;
            for (q = 0; q < 4; ++q)
            {
                if (!ti_ok(xs[q]) || !ti_ok(ys[q]))
                {
                    _tpImplicitFreeContours(contours, ncontours);
                    _tpGLSetErrorMessage("tpPathBuildImplicitMesh: non-finite path coordinate.");
                    return tpTrue;
                }
                if (fabs(xs[q]) > 4096.0 || fabs(ys[q]) > 4096.0)
                {
                    _tpImplicitFreeContours(contours, ncontours);
                    _tpGLSetErrorMessage(
                        "tpPathBuildImplicitMesh: path coordinate magnitude exceeds 4096.");
                    return tpTrue;
                }
                if (xs[q] < minx) minx = xs[q];
                if (xs[q] > maxx) maxx = xs[q];
                if (ys[q] < miny) miny = ys[q];
                if (ys[q] > maxy) maxy = ys[q];
            }
            meaningful = 1;
        }
    }

    if (!meaningful)
    {
        _tpImplicitFreeContours(contours, ncontours);
        tpImplicitMeshClear(_out);
        _out->triangles = NULL;
        _out->count = 0;
        return tpFalse;
    }

    O.x = 0.5 * (minx + maxx);
    O.y = 0.5 * (miny + maxy);

    for (ci = 0; ci < ncontours; ++ci)
    {
        _tpImplicitContour * c = &contours[ci];
        if (c->segmentCount <= 1 || c->curveCount <= 0 || !c->closed)
            continue;
        for (k = 0; k < c->curveCount; ++k)
        {
            rc = ti_process_curve(&c->curves[k], O, &buf);
            if (rc != 0)
            {
                if (getenv("TARP_TI_DEBUG"))
                    fprintf(stderr, "[ti] build fail rc=%d contour=%d curve=%d "
                            "p0=(%.6g,%.6g) c0=(%.6g,%.6g) c1=(%.6g,%.6g) p1=(%.6g,%.6g)\n",
                            rc, ci, k, c->curves[k].p0x, c->curves[k].p0y,
                            c->curves[k].c0x, c->curves[k].c0y,
                            c->curves[k].c1x, c->curves[k].c1y,
                            c->curves[k].p1x, c->curves[k].p1y);
                TARP_FREE(buf.a);
                _tpImplicitFreeContours(contours, ncontours);
                if (rc == -1)
                    _tpGLSetErrorMessage("tpPathBuildImplicitMesh: out of memory.");
                else
                    _tpGLSetErrorMessage(
                        "tpPathBuildImplicitMesh: severe numerical pathology in curve classification.");
                return tpTrue; /* _out untouched */
            }
        }
    }

    _tpImplicitFreeContours(contours, ncontours);

    /* commit only after the complete independent mesh is built */
    tpImplicitMeshClear(_out);
    _out->triangles = buf.a;
    _out->count = buf.n;
    return tpFalse;
}

TARP_API void tpImplicitMeshClear(tpImplicitMesh * _mesh)
{
    if (!_mesh)
        return;
    if (_mesh->triangles)
        TARP_FREE(_mesh->triangles);
    _mesh->triangles = NULL;
    _mesh->count = 0;
}

TARP_API int tpImplicitMeshWinding(const tpImplicitMesh * _mesh, double _x, double _y)
{
    int winding = 0;
    size_t i;
    if (!_mesh || !_mesh->triangles || _mesh->count == 0)
        return 0;
    if (!ti_ok(_x) || !ti_ok(_y))
        return 0;

    for (i = 0; i < _mesh->count; ++i)
    {
        const tpImplicitTriangle * tr = &_mesh->triangles[i];
        const tpImplicitVertex * a = &tr->v[0];
        const tpImplicitVertex * b = &tr->v[1];
        const tpImplicitVertex * c = &tr->v[2];
        double d = ti_cross2(b->x - a->x, b->y - a->y, c->x - a->x, c->y - a->y);
        double w1, w2, w0, k, l, m, field;
        int inside;
        int sg;

        if (!ti_ok(d) || d == 0.0)
            continue;

        /* barycentric weights with respect to the stored vertex order */
        w2 = ti_cross2(b->x - a->x, b->y - a->y, _x - a->x, _y - a->y) / d;
        w1 = ti_cross2(_x - a->x, _y - a->y, c->x - a->x, c->y - a->y) / d;
        w0 = 1.0 - w1 - w2;

        /* Half open containment: the tiny relative tolerance only absorbs
           rounding on shared boundaries; graded comparison points stay at
           least 1e-7*max(1,bbox diagonal) away from edges and curves. */
        {
            double eps = 1e-11 * (1.0 + fabs(w0) + fabs(w1) + fabs(w2));
            inside = (w0 >= -eps && w1 >= -eps && w2 >= -eps);
        }
        if (!inside)
            continue;

        k = w0 * a->k + w1 * b->k + w2 * c->k;
        l = w0 * a->l + w1 * b->l + w2 * c->l;
        m = w0 * a->m + w1 * b->m + w2 * c->m;

        if (tr->kind == 0)
        {
            field = 0.0;
            (void)field;
        }
        else if (tr->kind == 2)
        {
            field = (double)tr->side * (k * k - l);
            if (!(field <= 0.0))
                continue;
        }
        else if (tr->kind == 3)
        {
            field = (double)tr->side * (k * k * k - l * m);
            if (!(field <= 0.0))
                continue;
        }
        else
        {
            continue;
        }

        sg = (d > 0.0) ? 1 : -1;
        winding += tr->weight * sg;
    }
    return winding;
}

#endif /* TARP_TARP_IMPLICIT_H */
