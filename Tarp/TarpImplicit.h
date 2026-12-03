/*
TarpImplicit.h
~~~~~~~~~~~~~~
Resolution independent implicit-curve triangle meshes for Tarp.

This header implements tpPathBuildImplicitMesh / tpImplicitMeshClear /
tpImplicitMeshWinding (declared in Tarp.h). It is included by Tarp.h at
the end of its implementation section when TARP_ENABLE_IMPLICIT is
defined and may also be included directly after Tarp.h (include guards
make the second inclusion a no-op). Everything here is pure C99 + the
standard library: no GL context, window or GPU is involved.

Purpose of the patch data
~~~~~~~~~~~~~~~~~~~~~~~~~
Each emitted triangle carries, next to its object space vertex positions
x/y, three implicit attributes k/l/m. The attributes are an *affine*
field over the triangle (they interpolate linearly with position, they
are NOT curve parameter "t" texture coordinates) and describe the true
implicit curve of the source segment:

    kind == 0 (solid):     no curve, the triangle always passes
    kind == 2 (quadratic): implicit F(p) = k(p)^2 - l(p)
    kind == 3 (cubic):     implicit F(p) = k(p)^3 - l(p) * m(p)

A query point inside the triangle (barycentric interpolation of the
attributes) passes the curve test if side * F(p) <= 0 and then
contributes weight * sign(cross(v1-v0, v2-v0)) to the winding sum. The
chord polygon of every contour is covered by solid fan triangles while
every curve piece contributes the signed region between its arc and its
chord through one or two curved triangles; the two telescope into the
exact signed winding of the original path. nonzero / evenodd fill rules
are applied by the consumer to the summed winding only.

Geometry source and algebraic splitting
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
Segments are read from the path anchors and their in/out handles (the
same cubic control points the OpenGL flattener uses: previous.position,
previous.handleOut, current.handleIn, current.position; the closing
segment of a closed contour follows the same upstream rule and is only
emitted when first/last anchor differ by more than FLT_EPSILON). Every
cubic segment is classified (line / quadratic / cubic) and implicitized
exactly in a normalized per-segment frame (10x10 cubic, 7x6 quadratic
and 4x3 line moving-plane null spaces, the nullity classifying the
curve). Cubics are split at their exact algebraic branch
parameters: inflection points, the loop double point (or cusp) and the
x/y extrema - all roots of closed form quadratics/cubics, never a
flatness or pixel-size driven refinement. The number of triangles is
therefore fixed by the curve's algebraic structure and independent of
any later display size. Every resulting piece is x/y monotone and free
of inflections, so its arc stays on one side of its chord and inside the
convex hull of its control points; that hull (fan triangulated) carries
the shared KLM field of the segment.

Numerical scope
~~~~~~~~~~~~~~~
* input coordinates must be finite and within +/-4096 (checked, error
  otherwise); computation happens in double precision in a per-segment
  normalized frame.
* the implicit zero set of the KLM fields matches the source curve with
  a term-normalized residual well below 1e-8; KLM fields are never
  identically zero on curved patches.
* point queries should keep a distance of at least
  1e-7 * max(1, bounding box diagonal) from the true curve and from
  triangle edges; points exactly on the curve zero set are attributed by
  the <= in the pass test, shared triangle edges by a consistent
  top-left half open rule.
* zero area triangles are never emitted; zero area curved regions are
  ignored. Open contours with two or more anchors, invalid handles,
  NULL outputs and non-finite or oversized coordinates are reported
  through tpErrorMessage. Severely ill conditioned curves (beyond what
  double precision can classify) fail explicitly instead of silently
  returning wrong geometry.
* after construction the mesh owns its storage: clearing, editing or
  destroying the source path does not affect it, and applying any
  invertible affine transform to the vertex positions (k/l/m, kind,
  side, weight untouched) yields the winding of the transformed fill
  (reflection flips the sign).
*/

#ifndef TARP_TARPIPLICIT_H
#define TARP_TARPIPLICIT_H

#if defined(TARP_IMPLEMENTATION) && defined(TARP_ENABLE_IMPLICIT)

/* ------------------------------------------------------------------ */
/* small double precision 2d vector                                    */
/* ------------------------------------------------------------------ */
typedef struct TARP_LOCAL
{
    double x, y;
} _tpImpVec2;

TARP_LOCAL _tpImpVec2 _tpImpVec(double _x, double _y)
{
    _tpImpVec2 v;
    v.x = _x;
    v.y = _y;
    return v;
}

TARP_LOCAL _tpImpVec2 _tpImpAdd(_tpImpVec2 _a, _tpImpVec2 _b)
{
    return _tpImpVec(_a.x + _b.x, _a.y + _b.y);
}

TARP_LOCAL _tpImpVec2 _tpImpSub(_tpImpVec2 _a, _tpImpVec2 _b)
{
    return _tpImpVec(_a.x - _b.x, _a.y - _b.y);
}

TARP_LOCAL _tpImpVec2 _tpImpScl(_tpImpVec2 _a, double _s)
{
    return _tpImpVec(_a.x * _s, _a.y * _s);
}

TARP_LOCAL double _tpImpCross(_tpImpVec2 _a, _tpImpVec2 _b)
{
    return _a.x * _b.y - _a.y * _b.x;
}

TARP_LOCAL double _tpImpLen(_tpImpVec2 _a)
{
    return sqrt(_a.x * _a.x + _a.y * _a.y);
}

TARP_LOCAL _tpImpVec2 _tpImpLerp(_tpImpVec2 _a, _tpImpVec2 _b, double _t)
{
    return _tpImpVec(_a.x + (_b.x - _a.x) * _t, _a.y + (_b.y - _a.y) * _t);
}

/* ------------------------------------------------------------------ */
/* dynamic buffers                                                     */
/* ------------------------------------------------------------------ */
typedef struct TARP_LOCAL
{
    tpImplicitTriangle * data;
    size_t count, cap;
} _tpImpTriBuf;

TARP_LOCAL tpBool _tpImpTriPush(_tpImpTriBuf * _b, const tpImplicitTriangle * _t)
{
    if (_b->count == _b->cap)
    {
        size_t nc = _b->cap ? _b->cap * 2 : 64;
        tpImplicitTriangle * nd =
            (tpImplicitTriangle *)TARP_REALLOC(_b->data, nc * sizeof(tpImplicitTriangle));
        if (!nd)
            return tpTrue;
        _b->data = nd;
        _b->cap = nc;
    }
    _b->data[_b->count++] = *_t;
    return tpFalse;
}

typedef struct TARP_LOCAL
{
    _tpImpVec2 * data;
    size_t count, cap;
} _tpImpPtBuf;

TARP_LOCAL tpBool _tpImpPtPush(_tpImpPtBuf * _b, _tpImpVec2 _p)
{
    if (_b->count == _b->cap)
    {
        size_t nc = _b->cap ? _b->cap * 2 : 64;
        _tpImpVec2 * nd = (_tpImpVec2 *)TARP_REALLOC(_b->data, nc * sizeof(_tpImpVec2));
        if (!nd)
            return tpTrue;
        _b->data = nd;
        _b->cap = nc;
    }
    _b->data[_b->count++] = _p;
    return tpFalse;
}

/* ------------------------------------------------------------------ */
/* polynomial helpers                                                  */
/* ------------------------------------------------------------------ */

/* real roots of a t^2 + b t + c = 0, sorted ascending. returns the
number of roots. */
TARP_LOCAL int _tpImpRoots2(double _a, double _b, double _c, double * _r)
{
    double disc, q;
    if (_a == 0.0)
    {
        if (_b == 0.0)
            return 0;
        _r[0] = -_c / _b;
        return 1;
    }
    disc = _b * _b - 4.0 * _a * _c;
    if (disc < 0.0)
        return 0;
    if (disc == 0.0)
    {
        _r[0] = -_b / (2.0 * _a);
        return 1;
    }
    disc = sqrt(disc);
    q = -0.5 * (_b + (_b >= 0.0 ? disc : -disc));
    _r[0] = q / _a;
    _r[1] = _c / q;
    if (_r[0] > _r[1])
    {
        double tmp = _r[0];
        _r[0] = _r[1];
        _r[1] = tmp;
    }
    return 2;
}

/* real roots of x^3 + a x^2 + b x + c = 0, sorted ascending. returns
the number of real roots (1 or 3). */
TARP_LOCAL int _tpImpRoots3(double _a, double _b, double _c, double * _r)
{
    double p = _b - _a * _a / 3.0;
    double q = 2.0 * _a * _a * _a / 27.0 - _a * _b / 3.0 + _c;
    double D = q * q / 4.0 + p * p * p / 27.0;
    double off = _a / 3.0;
    if (D > 0.0)
    {
        double sq = sqrt(D);
        _r[0] = cbrt(-q / 2.0 + sq) + cbrt(-q / 2.0 - sq) - off;
        return 1;
    }
    else
    {
        /* three real roots (D <= 0 implies p <= 0), trigonometric solution */
        double m = 2.0 * sqrt(-p / 3.0);
        double arg, phi, tmp;
        if (p == 0.0)
        {
            _r[0] = -off;
            return 1;
        }
        arg = (3.0 * q / (2.0 * p)) * sqrt(-3.0 / p);
        if (arg > 1.0)
            arg = 1.0;
        else if (arg < -1.0)
            arg = -1.0;
        phi = acos(arg) / 3.0;
        _r[0] = m * cos(phi) - off;
        _r[1] = m * cos(phi - 2.0943951023931953) - off;
        _r[2] = m * cos(phi - 4.1887902047863905) - off;
        if (_r[0] > _r[1])
        {
            tmp = _r[0];
            _r[0] = _r[1];
            _r[1] = tmp;
        }
        if (_r[1] > _r[2])
        {
            tmp = _r[1];
            _r[1] = _r[2];
            _r[2] = tmp;
        }
        if (_r[0] > _r[1])
        {
            tmp = _r[0];
            _r[0] = _r[1];
            _r[1] = tmp;
        }
        return 3;
    }
}

/* real roots of e4 x^4 + e3 x^3 + e2 x^2 + e1 x + e0 = 0 (coefficients in
_e, ascending order). Roots are isolated through the critical points and
refined by bisection + Newton steps. Returns the number of roots in _r
(sorted, at most 4). */
TARP_LOCAL int _tpImpRoots4(const double * _e, double * _r)
{
    double a, b, c, d, B, pts[8], vals[8];
    double crit[3];
    int ncrit = 0, npts = 0, nroots = 0, i, j;
    double emax = fabs(_e[4]) + fabs(_e[3]) + fabs(_e[2]) + fabs(_e[1]) + fabs(_e[0]);
    if (emax == 0.0)
        return 0;
    if (fabs(_e[4]) <= 1e-13 * emax)
    {
        /* degenerate: cubic or below */
        if (fabs(_e[3]) > 1e-13 * emax)
            return _tpImpRoots3(_e[2] / _e[3], _e[1] / _e[3], _e[0] / _e[3], _r);
        return _tpImpRoots2(_e[2], _e[1], _e[0], _r);
    }
    /* normalize to x^4 + a x^3 + b x^2 + c x + d */
    a = _e[3] / _e[4];
    b = _e[2] / _e[4];
    c = _e[1] / _e[4];
    d = _e[0] / _e[4];
    /* critical points of the quartic: 4 x^3 + 3 a x^2 + 2 b x + c = 0 */
    ncrit = _tpImpRoots3(3.0 * a / 4.0, b / 2.0, c / 4.0, crit);
    /* Cauchy bound on the root magnitudes */
    B = 1.0 + TARP_MAX(TARP_MAX(fabs(a), fabs(b)), TARP_MAX(fabs(c), fabs(d)));
    pts[npts] = -B;
    ++npts;
    for (i = 0; i < ncrit; ++i)
        pts[npts++] = crit[i];
    pts[npts++] = B;
    for (i = 0; i < npts; ++i)
    {
        double x = pts[i];
        vals[i] = (((x + a) * x + b) * x + c) * x + d;
    }
    for (i = 0; i + 1 < npts; ++i)
    {
        double lo = pts[i], hi = pts[i + 1];
        double vlo = vals[i], vhi = vals[i + 1];
        if (vlo == 0.0)
            continue; /* recorded when handling the previous interval */
        if (vlo * vhi > 0.0)
            continue;
        /* bisection */
        for (j = 0; j < 80; ++j)
        {
            double mid = 0.5 * (lo + hi);
            double vmid = (((mid + a) * mid + b) * mid + c) * mid + d;
            if (vmid == 0.0 || (vlo < 0.0) == (vmid < 0.0))
            {
                lo = mid;
                vlo = vmid;
            }
            else
            {
                hi = mid;
                vhi = vmid;
            }
        }
        _r[nroots++] = 0.5 * (lo + hi);
    }
    /* double roots sit exactly at critical points */
    for (i = 0; i < ncrit && nroots < 4; ++i)
    {
        double x = crit[i];
        double v = (((x + a) * x + b) * x + c) * x + d;
        double scale = (((1.0 + fabs(a)) * fabs(x) + fabs(b)) * fabs(x) + fabs(c)) * fabs(x) + fabs(d);
        if (fabs(v) <= 1e-9 * (scale + 1e-30))
            _r[nroots++] = x;
    }
    /* Newton polish + dedupe + sort */
    for (i = 0; i < nroots; ++i)
    {
        double x = _r[i];
        for (j = 0; j < 6; ++j)
        {
            double v = (((x + a) * x + b) * x + c) * x + d;
            double dv = ((4.0 * x + 3.0 * a) * x + 2.0 * b) * x + c;
            if (dv == 0.0)
                break;
            x -= v / dv;
        }
        _r[i] = x;
    }
    for (i = 1; i < nroots; ++i)
    {
        double tv = _r[i];
        for (j = i - 1; j >= 0 && _r[j] > tv; --j)
            _r[j + 1] = _r[j];
        _r[j + 1] = tv;
    }
    {
        int w = 0;
        for (i = 0; i < nroots; ++i)
        {
            if (w == 0 || fabs(_r[i] - _r[w - 1]) > 1e-9 * (fabs(_r[i]) + 1.0))
                _r[w++] = _r[i];
        }
        nroots = w;
    }
    return nroots;
}

/* convolution of coefficient arrays a (na) and b (nb) into out (na+nb-1) */
TARP_LOCAL void _tpImpConv(const double * _a, int _na, const double * _b, int _nb, double * _out)
{
    int i, j;
    for (i = 0; i < _na + _nb - 1; ++i)
        _out[i] = 0.0;
    for (i = 0; i < _na; ++i)
        for (j = 0; j < _nb; ++j)
            _out[i + j] += _a[i] * _b[j];
}

/* Solve A x = 0 for the m x n matrix A (row major, destroyed). Returns
the nullity (number of free columns); when the nullity is exactly one,
_x is filled with a unit norm null vector. Returns -1 if the matrix is
entirely zero. */
TARP_LOCAL int _tpImpNullVector(double * _A, int _m, int _n, double * _x)
{
    double tol, maxv = 0.0, nrm;
    int i, j, c, pr = 0, freecol = -1, nfree = 0;
    int pcol[16];
    char ispivot[16];
    for (i = 0; i < _m * _n; ++i)
    {
        double av = fabs(_A[i]);
        if (av > maxv)
            maxv = av;
    }
    if (maxv == 0.0)
        return -1;
    tol = 1e-13 * maxv;
    for (j = 0; j < _n; ++j)
        ispivot[j] = 0;
    for (j = 0; j < _n && pr < _m; ++j)
    {
        int best = -1;
        double bv = tol;
        for (i = pr; i < _m; ++i)
        {
            double av = fabs(_A[i * _n + j]);
            if (av > bv)
            {
                bv = av;
                best = i;
            }
        }
        if (best < 0)
            continue; /* free column */
        /* swap rows best <-> pr */
        if (best != pr)
        {
            for (c = 0; c < _n; ++c)
            {
                double tmp = _A[best * _n + c];
                _A[best * _n + c] = _A[pr * _n + c];
                _A[pr * _n + c] = tmp;
            }
        }
        pcol[pr] = j;
        ispivot[j] = 1;
        for (i = pr + 1; i < _m; ++i)
        {
            double f = _A[i * _n + j] / _A[pr * _n + j];
            if (f != 0.0)
                for (c = j; c < _n; ++c)
                    _A[i * _n + c] -= f * _A[pr * _n + c];
        }
        ++pr;
    }
    for (j = 0; j < _n; ++j)
    {
        if (!ispivot[j])
        {
            if (freecol < 0)
                freecol = j;
            ++nfree;
        }
    }
    if (nfree != 1)
        return nfree;
    for (j = 0; j < _n; ++j)
        _x[j] = 0.0;
    _x[freecol] = 1.0;
    for (i = pr - 1; i >= 0; --i)
    {
        double s = 0.0;
        j = pcol[i];
        for (c = j + 1; c < _n; ++c)
            s += _A[i * _n + c] * _x[c];
        _x[j] = -s / _A[i * _n + j];
    }
    nrm = 0.0;
    for (j = 0; j < _n; ++j)
        nrm += _x[j] * _x[j];
    nrm = sqrt(nrm);
    if (nrm == 0.0)
        return -1;
    for (j = 0; j < _n; ++j)
        _x[j] /= nrm;
    return 1;
}

/* ------------------------------------------------------------------ */
/* implicitization                                                     */
/* ------------------------------------------------------------------ */

/* Implicitize the cubic P(t) = a0 + a1 t + a2 t^2 + a3 t^3 (vector
coefficients) into f[10] (unit norm) with f(P(t)) == 0. Returns the
nullity of the system: 1 for a genuine cubic (f filled), more for
degenerate curves (quadratic / line in disguise).
Monomial order: 0:1 1:x 2:y 3:x^2 4:xy 5:y^2 6:x^3 7:x^2y 8:xy^2 9:y^3 */
TARP_LOCAL int _tpImpImplicitCubic(const _tpImpVec2 * _a, double * _f)
{
    double X[4], Y[4], xx[7], xy[7], yy[7], xxx[10], xxy[10], xyy[10], yyy[10];
    double A[100];
    int i;
    for (i = 0; i < 4; ++i)
    {
        X[i] = _a[i].x;
        Y[i] = _a[i].y;
    }
    _tpImpConv(X, 4, X, 4, xx);
    _tpImpConv(X, 4, Y, 4, xy);
    _tpImpConv(Y, 4, Y, 4, yy);
    _tpImpConv(xx, 7, X, 4, xxx);
    _tpImpConv(xx, 7, Y, 4, xxy);
    _tpImpConv(xy, 7, Y, 4, xyy);
    _tpImpConv(yy, 7, Y, 4, yyy);
    for (i = 0; i < 10; ++i)
    {
        A[i * 10 + 0] = (i == 0) ? 1.0 : 0.0;
        A[i * 10 + 1] = i < 4 ? X[i] : 0.0;
        A[i * 10 + 2] = i < 4 ? Y[i] : 0.0;
        A[i * 10 + 3] = i < 7 ? xx[i] : 0.0;
        A[i * 10 + 4] = i < 7 ? xy[i] : 0.0;
        A[i * 10 + 5] = i < 7 ? yy[i] : 0.0;
        A[i * 10 + 6] = xxx[i];
        A[i * 10 + 7] = xxy[i];
        A[i * 10 + 8] = xyy[i];
        A[i * 10 + 9] = yyy[i];
    }
    return _tpImpNullVector(A, 10, 10, _f);
}

/* Implicitize the curve P(t) = a0 + a1 t + a2 t^2 + a3 t^3 into a
quadratic f[6] with f(P(t)) == 0 (the composition has degree 6 in t, so
there are 7 equations). Returns the nullity: 1 for a genuine conic.
Monomial order: 0:1 1:x 2:y 3:x^2 4:xy 5:y^2 */
TARP_LOCAL int _tpImpImplicitQuadratic(const _tpImpVec2 * _a, double * _f)
{
    double X[4], Y[4], xx[7], xy[7], yy[7], A[42];
    int i;
    for (i = 0; i < 4; ++i)
    {
        X[i] = _a[i].x;
        Y[i] = _a[i].y;
    }
    _tpImpConv(X, 4, X, 4, xx);
    _tpImpConv(X, 4, Y, 4, xy);
    _tpImpConv(Y, 4, Y, 4, yy);
    for (i = 0; i < 7; ++i)
    {
        A[i * 6 + 0] = (i == 0) ? 1.0 : 0.0;
        A[i * 6 + 1] = i < 4 ? X[i] : 0.0;
        A[i * 6 + 2] = i < 4 ? Y[i] : 0.0;
        A[i * 6 + 3] = xx[i];
        A[i * 6 + 4] = xy[i];
        A[i * 6 + 5] = yy[i];
    }
    return _tpImpNullVector(A, 7, 6, _f);
}

/* Implicitize the curve into a linear form f[3] with f(P(t)) == 0 (the
curve is a straight line). Returns the nullity (>= 1 for a line). */
TARP_LOCAL int _tpImpImplicitLine(const _tpImpVec2 * _a, double * _f)
{
    double A[12];
    int i;
    for (i = 0; i < 4; ++i)
    {
        A[i * 3 + 0] = (i == 0) ? 1.0 : 0.0;
        A[i * 3 + 1] = _a[i].x;
        A[i * 3 + 2] = _a[i].y;
    }
    return _tpImpNullVector(A, 4, 3, _f);
}

/* ------------------------------------------------------------------ */
/* KLM extraction                                                      */
/* ------------------------------------------------------------------ */

/* linear forms k, l, m stored as (cx, cy, c0): value = cx*x + cy*y + c0 */
typedef struct TARP_LOCAL
{
    double k[3], l[3], m[3];
} _tpImpKlm;

TARP_LOCAL double _tpImpKlmEval(const _tpImpKlm * _K, int _kind, double _x, double _y)
{
    double k = _K->k[0] * _x + _K->k[1] * _y + _K->k[2];
    double l = _K->l[0] * _x + _K->l[1] * _y + _K->l[2];
    if (_kind == 2)
        return k * k - l;
    return k * k * k - l * (_K->m[0] * _x + _K->m[1] * _y + _K->m[2]);
}

/* determinant of the conic matrix of Q = (kx x + ky y + k0)^3 - F as a
function of k0 */
TARP_LOCAL double _tpImpDetM(double _k0, double _kx, double _ky, const double * _f)
{
    double qx2 = 3.0 * _k0 * _kx * _kx - _f[3];
    double qxy = 6.0 * _k0 * _kx * _ky - _f[4];
    double qy2 = 3.0 * _k0 * _ky * _ky - _f[5];
    double qx = 3.0 * _k0 * _k0 * _kx - _f[1];
    double qy = 3.0 * _k0 * _k0 * _ky - _f[2];
    double q1 = _k0 * _k0 * _k0 - _f[0];
    return qx2 * (qy2 * q1 - qy * qy * 0.25) -
           0.5 * qxy * (0.5 * qxy * q1 - 0.25 * qx * qy) +
           0.5 * qx * (0.25 * qxy * qy - 0.5 * qy2 * qx);
}

/* Factor the conic q (coeffs [1,x,y,x^2,xy,y^2]) into l * m with linear
l, m (each cx, cy, c0). Returns tpFalse on success. */
TARP_LOCAL tpBool _tpImpFactorConic(const double * _q, double * _l, double * _m)
{
    double cxx = _q[3], cxy = _q[4], cyy = _q[5], cx = _q[1], cy = _q[2], c0 = _q[0];
    double L1x, L1y, L2x, L2y, c1, c2, det, disc, scale;
    scale = fabs(cxx) + fabs(cxy) + fabs(cyy) + fabs(cx) + fabs(cy) + fabs(c0) + 1e-30;
    if (fabs(cxx) >= fabs(cyy) && fabs(cxx) > 1e-13 * scale)
    {
        double r1, r2;
        disc = cxy * cxy - 4.0 * cxx * cyy;
        if (disc < -1e-9 * scale * scale)
            return tpTrue; /* complex factors */
        disc = disc > 0.0 ? sqrt(disc) : 0.0;
        r1 = (-cxy + disc) / (2.0 * cxx);
        r2 = (-cxy - disc) / (2.0 * cxx);
        /* quadratic part = cxx (x - r1 y)(x - r2 y) */
        L1x = cxx;
        L1y = -cxx * r1;
        L2x = 1.0;
        L2y = -r2;
    }
    else if (fabs(cyy) > 1e-13 * scale)
    {
        double s1, s2;
        disc = cxy * cxy - 4.0 * cxx * cyy;
        if (disc < -1e-9 * scale * scale)
            return tpTrue;
        disc = disc > 0.0 ? sqrt(disc) : 0.0;
        s1 = (-cxy + disc) / (2.0 * cyy);
        s2 = (-cxy - disc) / (2.0 * cyy);
        /* quadratic part = cyy (y - s1 x)(y - s2 x) */
        L1x = -cyy * s1;
        L1y = cyy;
        L2x = -s2;
        L2y = 1.0;
    }
    else if (fabs(cxy) > 1e-13 * scale)
    {
        /* quadratic part = cxy * x * y */
        L1x = 1.0;
        L1y = 0.0;
        L2x = 0.0;
        L2y = cxy;
    }
    else
    {
        /* no quadratic part: Q is a single line, so the second factor is
        a constant (the serpentine-with-constant-m case) */
        if (fabs(cx) + fabs(cy) <= 1e-13 * scale)
            return tpTrue; /* pure constant or zero: degenerate */
        _l[0] = cx;
        _l[1] = cy;
        _l[2] = c0;
        _m[0] = 0.0;
        _m[1] = 0.0;
        _m[2] = 1.0;
        return tpFalse;
    }

    /* constants: c2 * L1 + c1 * L2 == (cx, cy) */
    det = L1x * L2y - L1y * L2x;
    if (fabs(det) > 1e-9 * (fabs(L1x * L2y) + fabs(L1y * L2x) + 1e-30))
    {
        c2 = (cx * L2y - cy * L2x) / det;
        c1 = (L1x * cy - L1y * cx) / det;
    }
    else
    {
        /* parallel lines: L2 = lambda L1; (c2 + lambda c1) L1 == linear part */
        double lambda, mu, dd;
        if (fabs(L1x) >= fabs(L1y) && fabs(L1x) > 1e-13 * scale)
        {
            lambda = L2x / L1x;
            mu = cx / L1x;
            if (fabs(mu * L1y - cy) > 1e-6 * (fabs(cy) + fabs(mu * L1y) + 1e-30))
                return tpTrue; /* linear part not parallel: inconsistent */
        }
        else if (fabs(L1y) > 1e-13 * scale)
        {
            lambda = L2y / L1y;
            mu = cy / L1y;
            if (fabs(mu * L1x - cx) > 1e-6 * (fabs(cx) + fabs(mu * L1x) + 1e-30))
                return tpTrue;
        }
        else
            return tpTrue;
        /* c2 + lambda c1 = mu, c1 * c2 = c0 */
        dd = mu * mu - 4.0 * lambda * c0;
        if (dd < 0.0)
        {
            if (dd < -1e-9 * (mu * mu + fabs(lambda * c0) + 1e-30))
                return tpTrue;
            dd = 0.0;
        }
        dd = sqrt(dd);
        if (lambda != 0.0)
        {
            c1 = (mu + dd) / (2.0 * lambda);
            c2 = mu - lambda * c1;
        }
        else
        {
            /* L2 has no linear part: c2 = mu, c1 = c0 / c2 */
            c2 = mu;
            c1 = (c2 != 0.0) ? c0 / c2 : 0.0;
        }
    }
    _l[0] = L1x;
    _l[1] = L1y;
    _l[2] = c1;
    _m[0] = L2x;
    _m[1] = L2y;
    _m[2] = c2;

    /* verify l * m == q (tolerance relative to the coefficient scale of
    q, not to each individual coefficient which may be near zero) */
    {
        double v[6];
        v[0] = c1 * c2;
        v[1] = L1x * c2 + c1 * L2x;
        v[2] = L1y * c2 + c1 * L2y;
        v[3] = L1x * L2x;
        v[4] = L1x * L2y + L1y * L2x;
        v[5] = L1y * L2y;
        if (fabs(v[0] - c0) > 1e-7 * scale || fabs(v[1] - cx) > 1e-7 * scale ||
            fabs(v[2] - cy) > 1e-7 * scale || fabs(v[3] - cxx) > 1e-7 * scale ||
            fabs(v[4] - cxy) > 1e-7 * scale || fabs(v[5] - cyy) > 1e-7 * scale)
            return tpTrue;
    }
    return tpFalse;
}

/* Extract k, l, m with k^3 - l m == f (f: cubic, 10 coeffs, unit norm).
Returns tpFalse on success. */
TARP_LOCAL tpBool _tpImpKlmCubic(const double * _f, _tpImpKlm * _out)
{
    double kx, ky, cand[16];
    int ncand = 0, i, j;
    /* linear part of k from the cubic part of f (which is a perfect cube) */
    if (fabs(_f[6]) >= fabs(_f[9]) && fabs(_f[6]) > 1e-13)
    {
        kx = cbrt(_f[6]);
        ky = _f[7] / (3.0 * kx * kx);
    }
    else if (fabs(_f[9]) > 1e-13)
    {
        ky = cbrt(_f[9]);
        kx = _f[8] / (3.0 * ky * ky);
    }
    else
        return tpTrue; /* no cubic part: not a genuine cubic */
    /* verify the cubic part is a perfect cube (tolerance relative to the
    cubic part's magnitude, not to each individual coefficient which may
    be near zero) */
    {
        double cscale = fabs(_f[6]) + fabs(_f[7]) + fabs(_f[8]) + fabs(_f[9]) + 1e-30;
        if (fabs(3.0 * kx * kx * ky - _f[7]) > 1e-6 * cscale ||
            fabs(3.0 * kx * ky * ky - _f[8]) > 1e-6 * cscale ||
            fabs(kx * kx * kx - _f[6]) > 1e-6 * cscale ||
            fabs(ky * ky * ky - _f[9]) > 1e-6 * cscale)
            return tpTrue;
    }

    /* detM(k0) is a quartic polynomial in k0 (the k0^5 terms cancel);
    recover its coefficients through 5 point evaluation and a 5x5 solve */
    {
        double d[5], V[25], e[5];
        int ri, rj;
        for (ri = 0; ri < 5; ++ri)
        {
            double xp = 1.0;
            d[ri] = _tpImpDetM((double)ri, kx, ky, _f);
            for (rj = 0; rj < 5; ++rj)
            {
                V[ri * 5 + rj] = xp;
                xp *= (double)ri;
            }
        }
        /* solve V e = d (Vandermonde) by Gaussian elimination */
        for (rj = 0; rj < 5; ++rj)
        {
            int best = rj;
            double bv = fabs(V[rj * 5 + rj]), piv;
            for (ri = rj + 1; ri < 5; ++ri)
            {
                double av = fabs(V[ri * 5 + rj]);
                if (av > bv)
                {
                    bv = av;
                    best = ri;
                }
            }
            if (best != rj)
            {
                for (ri = 0; ri < 5; ++ri)
                {
                    double tmp = V[best * 5 + ri];
                    V[best * 5 + ri] = V[rj * 5 + ri];
                    V[rj * 5 + ri] = tmp;
                }
                {
                    double tmp = d[best];
                    d[best] = d[rj];
                    d[rj] = tmp;
                }
            }
            piv = V[rj * 5 + rj];
            for (ri = rj + 1; ri < 5; ++ri)
            {
                double fct = V[ri * 5 + rj] / piv;
                int ci;
                for (ci = rj; ci < 5; ++ci)
                    V[ri * 5 + ci] -= fct * V[rj * 5 + ci];
                d[ri] -= fct * d[rj];
            }
        }
        for (rj = 4; rj >= 0; --rj)
        {
            double s = d[rj];
            int ci;
            for (ci = rj + 1; ci < 5; ++ci)
                s -= V[rj * 5 + ci] * e[ci];
            e[rj] = s / V[rj * 5 + rj];
        }
        /* candidates: roots of detM (polished on detM) and of detM'
        (multiple roots, polished on detM' where they are simple roots) */
        ncand = 0;
        {
            double r[4];
            int nr = _tpImpRoots4(e, r), ri2, it;
            for (ri2 = 0; ri2 < nr; ++ri2)
            {
                double k0 = r[ri2];
                for (it = 0; it < 8; ++it)
                {
                    double h = 1e-6 * (fabs(k0) + 1.0);
                    double pv = _tpImpDetM(k0, kx, ky, _f);
                    double dv =
                        (_tpImpDetM(k0 + h, kx, ky, _f) - _tpImpDetM(k0 - h, kx, ky, _f)) / (2.0 * h);
                    if (dv == 0.0)
                        break;
                    k0 -= pv / dv;
                }
                cand[ncand++] = k0;
            }
        }
        {
            double r[3], de[4];
            int nr, i2, it;
            de[3] = 4.0 * e[4];
            de[2] = 3.0 * e[3];
            de[1] = 2.0 * e[2];
            de[0] = e[1];
            if (fabs(de[3]) > 1e-13 * (fabs(de[0]) + fabs(de[1]) + fabs(de[2]) + fabs(de[3])))
                nr = _tpImpRoots3(de[2] / de[3], de[1] / de[3], de[0] / de[3], r);
            else
                nr = _tpImpRoots2(de[2], de[1], de[0], r);
            for (i2 = 0; i2 < nr; ++i2)
            {
                double k0 = r[i2];
                /* polish on detM' (multiple roots of detM are simple
                roots of detM') using a finite difference detM'' */
                for (it = 0; it < 8; ++it)
                {
                    double h = 1e-5 * (fabs(k0) + 1.0);
                    double dv = (_tpImpDetM(k0 + h, kx, ky, _f) - _tpImpDetM(k0 - h, kx, ky, _f)) /
                                (2.0 * h);
                    double ddv = (_tpImpDetM(k0 + h, kx, ky, _f) -
                                  2.0 * _tpImpDetM(k0, kx, ky, _f) + _tpImpDetM(k0 - h, kx, ky, _f)) /
                                 (h * h);
                    if (ddv == 0.0)
                        break;
                    k0 -= dv / ddv;
                }
                cand[ncand++] = k0;
            }
        }
    }

    /* try all candidates, keep the best verifying one */
    {
        double bestErr = 1e300, bestK[3], bestL[3], bestM[3], fmax = 0.0;
        int haveBest = 0;
        for (j = 0; j < 10; ++j)
        {
            double fv = fabs(_f[j]);
            if (fv > fmax)
                fmax = fv;
        }
        for (i = 0; i < ncand; ++i)
        {
            double k0 = cand[i], q[6], l[3], m[3], err = 0.0, e;
            /* skip duplicates */
            for (j = 0; j < i; ++j)
                if (fabs(cand[j] - k0) <= 1e-9 * (fabs(k0) + 1.0))
                    break;
            if (j < i)
                continue;
            q[0] = k0 * k0 * k0 - _f[0];
            q[1] = 3.0 * k0 * k0 * kx - _f[1];
            q[2] = 3.0 * k0 * k0 * ky - _f[2];
            q[3] = 3.0 * k0 * kx * kx - _f[3];
            q[4] = 6.0 * k0 * kx * ky - _f[4];
            q[5] = 3.0 * k0 * ky * ky - _f[5];
            if (_tpImpFactorConic(q, l, m))
                continue;
            /* verify k^3 - l m == f coefficient wise */
            {
                double v[10];
                v[0] = k0 * k0 * k0 - l[2] * m[2];
                v[1] = 3.0 * kx * k0 * k0 - (l[0] * m[2] + l[2] * m[0]);
                v[2] = 3.0 * ky * k0 * k0 - (l[1] * m[2] + l[2] * m[1]);
                v[3] = 3.0 * kx * kx * k0 - l[0] * m[0];
                v[4] = 6.0 * kx * ky * k0 - (l[0] * m[1] + l[1] * m[0]);
                v[5] = 3.0 * ky * ky * k0 - l[1] * m[1];
                v[6] = kx * kx * kx;
                v[7] = 3.0 * kx * kx * ky;
                v[8] = 3.0 * kx * ky * ky;
                v[9] = ky * ky * ky;
                for (j = 0; j < 10; ++j)
                {
                    e = fabs(v[j] - _f[j]);
                    if (e > err)
                        err = e;
                }
            }
            if (err < bestErr)
            {
                bestErr = err;
                bestK[0] = kx;
                bestK[1] = ky;
                bestK[2] = k0;
                bestL[0] = l[0];
                bestL[1] = l[1];
                bestL[2] = l[2];
                bestM[0] = m[0];
                bestM[1] = m[1];
                bestM[2] = m[2];
                haveBest = 1;
            }
        }
        if (haveBest && bestErr <= 1e-7 * (1.0 + fmax))
        {
            _out->k[0] = bestK[0];
            _out->k[1] = bestK[1];
            _out->k[2] = bestK[2];
            _out->l[0] = bestL[0];
            _out->l[1] = bestL[1];
            _out->l[2] = bestL[2];
            _out->m[0] = bestM[0];
            _out->m[1] = bestM[1];
            _out->m[2] = bestM[2];
            return tpFalse;
        }
    }
    return tpTrue;
}

/* Extract k, l with k^2 - l == +/-f (f: quadratic, 6 coeffs). m is zeroed.
Returns tpFalse on success. */
TARP_LOCAL tpBool _tpImpKlmQuadratic(const double * _f, _tpImpKlm * _out)
{
    double g[6], kx, ky, qmax;
    int i;
    for (i = 0; i < 6; ++i)
        g[i] = _f[i];
    /* the quadratic part must be a perfect square; make it positive
    semidefinite first (the sign flip is absorbed by the per patch side) */
    if (g[3] < 0.0 || g[5] < 0.0)
        for (i = 0; i < 6; ++i)
            g[i] = -g[i];
    qmax = fabs(g[3]) + fabs(g[4]) + fabs(g[5]) + 1e-30;
    if (g[3] < -1e-9 * qmax || g[5] < -1e-9 * qmax)
        return tpTrue; /* indefinite: not a parabola */
    if (fabs(g[4] * g[4] - 4.0 * g[3] * g[5]) > 1e-6 * qmax * qmax)
        return tpTrue; /* quadratic part is not a perfect square */
    if (g[3] >= g[5] && g[3] > 1e-13 * qmax)
    {
        kx = sqrt(g[3]);
        ky = g[4] / (2.0 * kx);
    }
    else if (g[5] > 1e-13 * qmax)
    {
        ky = sqrt(g[5]);
        kx = g[4] / (2.0 * ky);
    }
    else
        return tpTrue; /* no quadratic part */
    _out->k[0] = kx;
    _out->k[1] = ky;
    _out->k[2] = 0.0;
    /* l = k^2 - g (linear by construction) */
    _out->l[0] = -g[1];
    _out->l[1] = -g[2];
    _out->l[2] = -g[0];
    _out->m[0] = _out->m[1] = _out->m[2] = 0.0;
    return tpFalse;
}

/* evaluate the klm attributes of a normalized-frame field at an original
frame point (the frame maps p -> (p - c) / s) */
TARP_LOCAL void _tpImpKlmAt(const _tpImpKlm * _K,
                            _tpImpVec2 _c,
                            double _s,
                            int _kind,
                            _tpImpVec2 _p,
                            double * _k,
                            double * _l,
                            double * _m)
{
    double nx = (_p.x - _c.x) / _s;
    double ny = (_p.y - _c.y) / _s;
    *_k = _K->k[0] * nx + _K->k[1] * ny + _K->k[2];
    *_l = _K->l[0] * nx + _K->l[1] * ny + _K->l[2];
    *_m = (_kind == 3) ? _K->m[0] * nx + _K->m[1] * ny + _K->m[2] : 0.0;
}

/* ------------------------------------------------------------------ */
/* curve piece emission                                                */
/* ------------------------------------------------------------------ */

/* evaluate cubic bezier at t */
TARP_LOCAL _tpImpVec2 _tpImpCubicAt(const _tpImpVec2 * _q, double _t)
{
    double u = 1.0 - _t;
    double b0 = u * u * u, b1 = 3.0 * _t * u * u, b2 = 3.0 * _t * _t * u, b3 = _t * _t * _t;
    return _tpImpVec(b0 * _q[0].x + b1 * _q[1].x + b2 * _q[2].x + b3 * _q[3].x,
                     b0 * _q[0].y + b1 * _q[1].y + b2 * _q[2].y + b3 * _q[3].y);
}

/* split cubic bezier _q at _t into _l and _r (de Casteljau) */
TARP_LOCAL void _tpImpSplitCubic(const _tpImpVec2 * _q, double _t, _tpImpVec2 * _l, _tpImpVec2 * _r)
{
    _tpImpVec2 a = _tpImpLerp(_q[0], _q[1], _t);
    _tpImpVec2 b = _tpImpLerp(_q[1], _q[2], _t);
    _tpImpVec2 c = _tpImpLerp(_q[2], _q[3], _t);
    _tpImpVec2 d = _tpImpLerp(a, b, _t);
    _tpImpVec2 e = _tpImpLerp(b, c, _t);
    _tpImpVec2 f = _tpImpLerp(d, e, _t);
    _l[0] = _q[0];
    _l[1] = a;
    _l[2] = d;
    _l[3] = f;
    _r[0] = f;
    _r[1] = e;
    _r[2] = c;
    _r[3] = _q[3];
}

/* push one triangle with curve attributes evaluated at its (original
frame) vertices; vertices are reordered counterclockwise */
TARP_LOCAL tpBool _tpImpEmitCurveTri(_tpImpTriBuf * _buf,
                                     _tpImpVec2 _a,
                                     _tpImpVec2 _b,
                                     _tpImpVec2 _c,
                                     const _tpImpKlm * _K,
                                     _tpImpVec2 _cc,
                                     double _s,
                                     int _kind,
                                     int _side,
                                     int _weight)
{
    tpImplicitTriangle t;
    _tpImpVec2 v0 = _a, v1 = _b, v2 = _c, tmp;
    double cr = _tpImpCross(_tpImpSub(v1, v0), _tpImpSub(v2, v0));
    if (cr < 0.0)
    {
        tmp = v1;
        v1 = v2;
        v2 = tmp;
    }
    t.v[0].x = v0.x;
    t.v[0].y = v0.y;
    t.v[1].x = v1.x;
    t.v[1].y = v1.y;
    t.v[2].x = v2.x;
    t.v[2].y = v2.y;
    _tpImpKlmAt(_K, _cc, _s, _kind, v0, &t.v[0].k, &t.v[0].l, &t.v[0].m);
    _tpImpKlmAt(_K, _cc, _s, _kind, v1, &t.v[1].k, &t.v[1].l, &t.v[1].m);
    _tpImpKlmAt(_K, _cc, _s, _kind, v2, &t.v[2].k, &t.v[2].l, &t.v[2].m);
    t.kind = _kind;
    t.side = _side;
    t.weight = _weight;
    return _tpImpTriPush(_buf, &t);
}

/* convex hull of up to 4 points (Andrew monotone chain); returns the
number of hull vertices in _h (counterclockwise) */
TARP_LOCAL int _tpImpHull4(const _tpImpVec2 * _p, int _n, _tpImpVec2 * _h)
{
    _tpImpVec2 pts[4], tmp, chain[8];
    int i, j, nh = 0, nout;
    for (i = 0; i < _n; ++i)
        pts[i] = _p[i];
    /* sort by x then y (insertion sort) */
    for (i = 1; i < _n; ++i)
    {
        tmp = pts[i];
        for (j = i - 1; j >= 0 && (pts[j].x > tmp.x || (pts[j].x == tmp.x && pts[j].y > tmp.y));
             --j)
            pts[j + 1] = pts[j];
        pts[j + 1] = tmp;
    }
    /* dedupe exact duplicates */
    {
        _tpImpVec2 u[4];
        int nu = 0;
        for (i = 0; i < _n; ++i)
        {
            if (nu == 0 || pts[i].x != u[nu - 1].x || pts[i].y != u[nu - 1].y)
                u[nu++] = pts[i];
        }
        _n = nu;
        for (i = 0; i < _n; ++i)
            pts[i] = u[i];
    }
    if (_n <= 2)
    {
        for (i = 0; i < _n; ++i)
            _h[i] = pts[i];
        return _n;
    }
    /* lower then upper chain (intermediate storage needs 2n) */
    for (i = 0; i < _n; ++i)
    {
        while (nh >= 2 &&
               _tpImpCross(_tpImpSub(chain[nh - 1], chain[nh - 2]), _tpImpSub(pts[i], chain[nh - 1])) <= 0.0)
            --nh;
        chain[nh++] = pts[i];
    }
    {
        int lower = nh + 1;
        for (i = _n - 2; i >= 0; --i)
        {
            while (nh >= lower &&
                   _tpImpCross(_tpImpSub(chain[nh - 1], chain[nh - 2]), _tpImpSub(pts[i], chain[nh - 1])) <= 0.0)
                --nh;
            chain[nh++] = pts[i];
        }
    }
    --nh; /* last point repeats the first */
    nout = nh > 4 ? 4 : nh;
    for (i = 0; i < nout; ++i)
        _h[i] = chain[i];
    return nout;
}

/* Emit the curved triangle(s) for one x/y monotone, inflection free
bezier piece (normalized frame control points _q, shared implicit field
_K of kind _kind, frame offset _cc and scale _s). The region between the
arc and its chord is covered by a fan over the convex hull of the
control points; the implicit test carves the exact curve boundary. */
TARP_LOCAL tpBool _tpImpEmitCurvePiece(_tpImpTriBuf * _buf,
                                       const _tpImpVec2 * _q,
                                       const _tpImpKlm * _K,
                                       _tpImpVec2 _cc,
                                       double _s,
                                       int _kind)
{
    _tpImpVec2 A = _q[0], B = _q[3], M, S, h[4];
    _tpImpVec2 pts[4];
    double cbm, len, f;
    int i, nh, side, weight;
    M = _tpImpCubicAt(_q, 0.5);
    cbm = _tpImpCross(_tpImpSub(B, A), _tpImpSub(M, A));
    len = _tpImpLen(_tpImpSub(B, A));
    if (len <= 1e-11)
        return tpFalse; /* degenerate chord: no lobe */
    if (fabs(cbm) <= 1e-9 * len)
        return tpFalse; /* zero area curved region: ignored */
    /* sample point inside the lobe for the side test */
    S = _tpImpScl(_tpImpAdd(M, _tpImpScl(_tpImpAdd(A, B), 0.5)), 0.5);
    f = _tpImpKlmEval(_K, _kind, S.x, S.y);
    if (fabs(f) <= 1e-11)
        return tpFalse; /* degenerate lobe */
    side = f > 0.0 ? -1 : 1;
    weight = cbm > 0.0 ? -1 : 1;
    /* fan over the convex hull of the control points (all on the arc's
    side of the chord after the algebraic splitting) */
    pts[0] = A;
    pts[1] = _q[1];
    pts[2] = _q[2];
    pts[3] = B;
    nh = _tpImpHull4(pts, 4, h);
    if (nh < 3)
        return tpFalse; /* degenerate hull: no area */
    for (i = 1; i + 1 < nh; ++i)
    {
        _tpImpVec2 v0 = _tpImpAdd(_cc, _tpImpScl(h[0], _s));
        _tpImpVec2 v1 = _tpImpAdd(_cc, _tpImpScl(h[i], _s));
        _tpImpVec2 v2 = _tpImpAdd(_cc, _tpImpScl(h[i + 1], _s));
        double cr = _tpImpCross(_tpImpSub(v1, v0), _tpImpSub(v2, v0));
        double l1 = _tpImpLen(_tpImpSub(v1, v0));
        double l2 = _tpImpLen(_tpImpSub(v2, v0));
        if (fabs(cr) <= 1e-12 * (l1 * l2 + 1e-24))
            continue; /* skip zero area slivers */
        if (_tpImpEmitCurveTri(_buf, v0, v1, v2, _K, _cc, _s, _kind, side, weight))
            return tpTrue;
    }
    return tpFalse;
}

/* ------------------------------------------------------------------ */
/* segment processing                                                  */
/* ------------------------------------------------------------------ */

TARP_LOCAL tpBool _tpImpProcessSegment(_tpImpVec2 _Q0,
                                       _tpImpVec2 _Q1,
                                       _tpImpVec2 _Q2,
                                       _tpImpVec2 _Q3,
                                       _tpImpTriBuf * _tris,
                                       _tpImpPtBuf * _poly)
{
    _tpImpVec2 q[4], c, a[4], dref;
    double minx, maxx, miny, maxy, s, a3m, a2m;
    double f[10];
    _tpImpKlm K;
    int i;

    if (_poly->count == 0 && _tpImpPtPush(_poly, _Q0))
        goto oom;

    minx = TARP_MIN(TARP_MIN(_Q0.x, _Q1.x), TARP_MIN(_Q2.x, _Q3.x));
    maxx = TARP_MAX(TARP_MAX(_Q0.x, _Q1.x), TARP_MAX(_Q2.x, _Q3.x));
    miny = TARP_MIN(TARP_MIN(_Q0.y, _Q1.y), TARP_MIN(_Q2.y, _Q3.y));
    maxy = TARP_MAX(TARP_MAX(_Q0.y, _Q1.y), TARP_MAX(_Q2.y, _Q3.y));
    c = _tpImpVec((minx + maxx) * 0.5, (miny + maxy) * 0.5);
    s = TARP_MAX(maxx - minx, maxy - miny);
    if (s == 0.0)
    {
        /* point segment: no area */
        if (_tpImpPtPush(_poly, _Q3))
            goto oom;
        return tpFalse;
    }
    q[0] = _tpImpScl(_tpImpSub(_Q0, c), 1.0 / s);
    q[1] = _tpImpScl(_tpImpSub(_Q1, c), 1.0 / s);
    q[2] = _tpImpScl(_tpImpSub(_Q2, c), 1.0 / s);
    q[3] = _tpImpScl(_tpImpSub(_Q3, c), 1.0 / s);

    /* collinearity against the longest control polygon leg */
    dref = _tpImpSub(q[1], q[0]);
    if (_tpImpLen(_tpImpSub(q[2], q[0])) > _tpImpLen(dref))
        dref = _tpImpSub(q[2], q[0]);
    if (_tpImpLen(_tpImpSub(q[3], q[0])) > _tpImpLen(dref))
        dref = _tpImpSub(q[3], q[0]);
    if (fabs(_tpImpCross(_tpImpSub(q[1], q[0]), dref)) <= 1e-12 * _tpImpLen(dref) &&
        fabs(_tpImpCross(_tpImpSub(q[2], q[0]), dref)) <= 1e-12 * _tpImpLen(dref) &&
        fabs(_tpImpCross(_tpImpSub(q[3], q[0]), dref)) <= 1e-12 * _tpImpLen(dref))
    {
        /* line: the chord fan covers it, no curved patch */
        if (_tpImpPtPush(_poly, _Q3))
            goto oom;
        return tpFalse;
    }

    /* power basis */
    a[0] = q[0];
    a[1] = _tpImpScl(_tpImpSub(q[1], q[0]), 3.0);
    a[2] = _tpImpAdd(_tpImpScl(q[0], 3.0), _tpImpAdd(_tpImpScl(q[1], -6.0), _tpImpScl(q[2], 3.0)));
    a[3] = _tpImpAdd(_tpImpScl(q[0], -1.0),
                     _tpImpAdd(_tpImpScl(q[1], 3.0), _tpImpAdd(_tpImpScl(q[2], -3.0), q[3])));

    a3m = TARP_MAX(fabs(a[3].x), fabs(a[3].y));
    a2m = TARP_MAX(fabs(a[2].x), fabs(a[2].y));

    /* classification cascade: a genuine cubic has a one dimensional
    implicit null space; degenerate cubics (conic or line in disguise)
    fall through to the quadratic and line systems */
    if (a3m > 1e-9 && _tpImpImplicitCubic(a, f) == 1)
    {
        /* genuine cubic */
        if (_tpImpKlmCubic(f, &K))
            goto numfail;
        goto cubic;
    }
    if (a2m > 1e-9 && _tpImpImplicitQuadratic(a, f) == 1)
    {
        /* genuine quadratic (possibly a degenerate cubic) */
        if (_tpImpKlmQuadratic(f, &K))
            goto numfail;
        /* the normalized control points q already are the cubic form of
        this quadratic segment */
        if (_tpImpEmitCurvePiece(_tris, q, &K, c, s, 2))
            goto oom;
        if (_tpImpPtPush(_poly, _Q3))
            goto oom;
        return tpFalse;
    }
    {
        /* line (possibly in disguise): the chord fan covers it */
        double lf[3];
        if (_tpImpImplicitLine(a, lf) < 1 && a2m > 1e-7)
            goto numfail; /* neither cubic, conic nor line: pathological */
        if (_tpImpPtPush(_poly, _Q3))
            goto oom;
        return tpFalse;
    }

cubic:

    /* exact algebraic split parameters */
    {
        double ts[16], r[3];
        int nts = 0, nr, i2;
        /* inflection points: (a3 x a2) t^2 + (a3 x a1) t - (a1 x a2)/3 = 0 */
        nr = _tpImpRoots2(_tpImpCross(a[3], a[2]),
                          _tpImpCross(a[3], a[1]),
                          -_tpImpCross(a[1], a[2]) / 3.0,
                          r);
        for (i2 = 0; i2 < nr; ++i2)
            if (r[i2] > 1e-9 && r[i2] < 1.0 - 1e-9)
                ts[nts++] = r[i2];
        /* loop double point / cusp: solve a3 u + a2 s = -a1 for
        u = s^2 - p, s = t1 + t2; disc = 4u - 3s^2 */
        {
            double det = _tpImpCross(a[3], a[2]);
            double tol = 1e-11 * (_tpImpLen(a[3]) * _tpImpLen(a[2]) + 1e-30);
            if (fabs(det) > tol)
            {
                double u = _tpImpCross(a[2], a[1]) / det;
                double s2 = -_tpImpCross(a[3], a[1]) / det;
                double disc = 4.0 * u - 3.0 * s2 * s2;
                double dtol = 1e-10 * (fabs(u) + s2 * s2 + 1e-30);
                if (disc > dtol)
                {
                    double sq = sqrt(disc);
                    double t1 = (s2 - sq) * 0.5;
                    double t2 = (s2 + sq) * 0.5;
                    if (t1 > 1e-9 && t1 < 1.0 - 1e-9)
                        ts[nts++] = t1;
                    if (t2 > 1e-9 && t2 < 1.0 - 1e-9)
                        ts[nts++] = t2;
                }
                else if (disc > -dtol)
                {
                    double tau = s2 * 0.5;
                    if (tau > 1e-9 && tau < 1.0 - 1e-9)
                        ts[nts++] = tau;
                }
            }
        }
        /* x and y extrema */
        nr = _tpImpRoots2(3.0 * a[3].x, 2.0 * a[2].x, a[1].x, r);
        for (i2 = 0; i2 < nr; ++i2)
            if (r[i2] > 1e-9 && r[i2] < 1.0 - 1e-9)
                ts[nts++] = r[i2];
        nr = _tpImpRoots2(3.0 * a[3].y, 2.0 * a[2].y, a[1].y, r);
        for (i2 = 0; i2 < nr; ++i2)
            if (r[i2] > 1e-9 && r[i2] < 1.0 - 1e-9)
                ts[nts++] = r[i2];

        /* sort (insertion) + dedupe */
        for (i = 1; i < nts; ++i)
        {
            double tv = ts[i];
            int j;
            for (j = i - 1; j >= 0 && ts[j] > tv; --j)
                ts[j + 1] = ts[j];
            ts[j + 1] = tv;
        }
        {
            int w = 0;
            for (i = 0; i < nts; ++i)
            {
                if (w == 0 || ts[i] - ts[w - 1] > 1e-9)
                    ts[w++] = ts[i];
            }
            nts = w;
        }

        /* split and emit the pieces */
        {
            _tpImpVec2 cur[4], L[4], R[4];
            double tprev = 0.0, tloc;
            cur[0] = q[0];
            cur[1] = q[1];
            cur[2] = q[2];
            cur[3] = q[3];
            for (i = 0; i < nts; ++i)
            {
                tloc = (ts[i] - tprev) / (1.0 - tprev);
                _tpImpSplitCubic(cur, tloc, L, R);
                if (_tpImpEmitCurvePiece(_tris, L, &K, c, s, 3))
                    goto oom;
                if (_tpImpPtPush(_poly, _tpImpAdd(c, _tpImpScl(L[3], s))))
                    goto oom;
                cur[0] = R[0];
                cur[1] = R[1];
                cur[2] = R[2];
                cur[3] = R[3];
                tprev = ts[i];
            }
            if (_tpImpEmitCurvePiece(_tris, cur, &K, c, s, 3))
                goto oom;
            if (_tpImpPtPush(_poly, _tpImpAdd(c, _tpImpScl(cur[3], s))))
                goto oom;
        }
    }
    return tpFalse;

oom:
    _tpGLSetErrorMessage("tpPathBuildImplicitMesh: out of memory.");
    return tpTrue;
numfail:
    _tpGLSetErrorMessage(
        "tpPathBuildImplicitMesh: curve is too ill conditioned to implicitize.");
    return tpTrue;
}

/* ------------------------------------------------------------------ */
/* public API                                                          */
/* ------------------------------------------------------------------ */

TARP_API tpBool tpPathBuildImplicitMesh(tpPath path, tpImplicitMesh * out)
{
    _tpImpTriBuf tris;
    _tpImpPtBuf poly;
    _tpGLPath * p;
    int ci;

    tris.data = NULL;
    tris.count = 0;
    tris.cap = 0;
    poly.data = NULL;
    poly.count = 0;
    poly.cap = 0;

    if (!out)
    {
        _tpGLSetErrorMessage("tpPathBuildImplicitMesh: NULL output mesh.");
        return tpTrue;
    }
    if (!tpPathIsValidHandle(path))
    {
        _tpGLSetErrorMessage("tpPathBuildImplicitMesh: invalid path handle.");
        return tpTrue;
    }
    p = (_tpGLPath *)path.pointer;

    for (ci = 0; ci < p->contours.count; ++ci)
    {
        _tpGLContour * cont = _tpGLContourArrayAtPtr(&p->contours, ci);
        int n = cont->segments.count, j;
        size_t i;

        /* validate all coordinates first */
        for (j = 0; j < n; ++j)
        {
            tpSegment * seg = _tpSegmentArrayAtPtr(&cont->segments, j);
            tpFloat vals[6];
            int vi;
            vals[0] = seg->position.x;
            vals[1] = seg->position.y;
            vals[2] = seg->handleIn.x;
            vals[3] = seg->handleIn.y;
            vals[4] = seg->handleOut.x;
            vals[5] = seg->handleOut.y;
            for (vi = 0; vi < 6; ++vi)
            {
                double v = (double)vals[vi];
                if (!isfinite(v) || fabs(v) > 4096.0)
                {
                    _tpGLSetErrorMessage(
                        "tpPathBuildImplicitMesh: non finite or out of range (+/-4096) "
                        "coordinate.");
                    goto fail;
                }
            }
        }

        if (n <= 1)
            continue; /* empty or single anchor contours contribute no area */
        if (!cont->bIsClosed)
        {
            _tpGLSetErrorMessage(
                "tpPathBuildImplicitMesh: contour with two or more anchors is not closed.");
            goto fail;
        }

        poly.count = 0;
        for (j = 0; j < n - 1; ++j)
        {
            tpSegment * s0 = _tpSegmentArrayAtPtr(&cont->segments, j);
            tpSegment * s1 = _tpSegmentArrayAtPtr(&cont->segments, j + 1);
            if (_tpImpProcessSegment(
                    _tpImpVec(s0->position.x, s0->position.y),
                    _tpImpVec(s0->handleOut.x, s0->handleOut.y),
                    _tpImpVec(s1->handleIn.x, s1->handleIn.y),
                    _tpImpVec(s1->position.x, s1->position.y),
                    &tris,
                    &poly))
                goto fail;
        }
        /* closing segment: same upstream rule as the OpenGL flattener */
        if (tpVec2Distance(_tpSegmentArrayAtPtr(&cont->segments, 0)->position,
                           _tpSegmentArrayAtPtr(&cont->segments, n - 1)->position) > FLT_EPSILON)
        {
            tpSegment * s0 = _tpSegmentArrayAtPtr(&cont->segments, n - 1);
            tpSegment * s1 = _tpSegmentArrayAtPtr(&cont->segments, 0);
            if (_tpImpProcessSegment(
                    _tpImpVec(s0->position.x, s0->position.y),
                    _tpImpVec(s0->handleOut.x, s0->handleOut.y),
                    _tpImpVec(s1->handleIn.x, s1->handleIn.y),
                    _tpImpVec(s1->position.x, s1->position.y),
                    &tris,
                    &poly))
                goto fail;
        }

        /* chord polygon fan from the first polygon point */
        if (poly.count >= 3)
        {
            for (i = 1; i + 1 < poly.count; ++i)
            {
                _tpImpVec2 p0 = poly.data[0], p1 = poly.data[i], p2 = poly.data[i + 1];
                double cr = _tpImpCross(_tpImpSub(p1, p0), _tpImpSub(p2, p0));
                double l1 = _tpImpLen(_tpImpSub(p1, p0));
                double l2 = _tpImpLen(_tpImpSub(p2, p0));
                tpImplicitTriangle t;
                if (fabs(cr) <= 1e-12 * (l1 * l2 + 1e-24))
                    continue; /* zero area fan triangle */
                t.v[0].x = p0.x;
                t.v[0].y = p0.y;
                t.v[0].k = t.v[0].l = t.v[0].m = 0.0;
                t.v[1].x = p1.x;
                t.v[1].y = p1.y;
                t.v[1].k = t.v[1].l = t.v[1].m = 0.0;
                t.v[2].x = p2.x;
                t.v[2].y = p2.y;
                t.v[2].k = t.v[2].l = t.v[2].m = 0.0;
                t.kind = 0;
                t.side = 1;
                t.weight = 1;
                if (_tpImpTriPush(&tris, &t))
                {
                    _tpGLSetErrorMessage("tpPathBuildImplicitMesh: out of memory.");
                    goto fail;
                }
            }
        }
    }

    /* final sanity validation of the produced mesh */
    {
        size_t i;
        int j;
        for (i = 0; i < tris.count; ++i)
        {
            tpImplicitTriangle * t = &tris.data[i];
            double cr;
            for (j = 0; j < 3; ++j)
            {
                if (!isfinite(t->v[j].x) || !isfinite(t->v[j].y) || !isfinite(t->v[j].k) ||
                    !isfinite(t->v[j].l) || !isfinite(t->v[j].m))
                {
                    _tpGLSetErrorMessage(
                        "tpPathBuildImplicitMesh: internal error (non finite patch data).");
                    goto fail;
                }
            }
            cr = _tpImpCross(_tpImpSub(_tpImpVec(t->v[1].x, t->v[1].y), _tpImpVec(t->v[0].x, t->v[0].y)),
                             _tpImpSub(_tpImpVec(t->v[2].x, t->v[2].y), _tpImpVec(t->v[0].x, t->v[0].y)));
            if (cr == 0.0)
            {
                _tpGLSetErrorMessage(
                    "tpPathBuildImplicitMesh: internal error (zero area triangle).");
                goto fail;
            }
            if ((t->kind != 0 && t->kind != 2 && t->kind != 3) ||
                (t->side != -1 && t->side != 1) || (t->weight != -1 && t->weight != 1))
            {
                _tpGLSetErrorMessage("tpPathBuildImplicitMesh: internal error (bad patch).");
                goto fail;
            }
        }
    }

    /* success: release the old content and move the new mesh in */
    tpImplicitMeshClear(out);
    out->triangles = tris.data;
    out->count = tris.count;
    if (poly.data)
        TARP_FREE(poly.data);
    return tpFalse;

fail:
    if (tris.data)
        TARP_FREE(tris.data);
    if (poly.data)
        TARP_FREE(poly.data);
    return tpTrue;
}

TARP_API void tpImplicitMeshClear(tpImplicitMesh * mesh)
{
    if (!mesh)
        return;
    if (mesh->triangles)
        TARP_FREE(mesh->triangles);
    mesh->triangles = NULL;
    mesh->count = 0;
}

/* top-left half open rule for shared edges (orientation independent):
the edge a->b belongs to the triangle with third vertex c if, with the
interior on its left, it points up or horizontally left (y up). */
TARP_LOCAL int _tpImpEdgeTopLeft(
    double _ax, double _ay, double _bx, double _by, double _cx, double _cy)
{
    double cr = (_bx - _ax) * (_cy - _ay) - (_by - _ay) * (_cx - _ax);
    double dx, dy;
    if (cr > 0.0)
    {
        dx = _bx - _ax;
        dy = _by - _ay;
    }
    else
    {
        dx = _ax - _bx;
        dy = _ay - _by;
    }
    return (dy > 0.0) || (dy == 0.0 && dx < 0.0);
}

TARP_API int tpImplicitMeshWinding(const tpImplicitMesh * mesh, double x, double y)
{
    int winding = 0;
    size_t i;
    if (!mesh || !mesh->triangles)
        return 0;
    for (i = 0; i < mesh->count; ++i)
    {
        const tpImplicitTriangle * t = &mesh->triangles[i];
        double e0 = (t->v[2].x - t->v[1].x) * (y - t->v[1].y) -
                    (t->v[2].y - t->v[1].y) * (x - t->v[1].x);
        double e1 = (t->v[0].x - t->v[2].x) * (y - t->v[2].y) -
                    (t->v[0].y - t->v[2].y) * (x - t->v[2].x);
        double e2 = (t->v[1].x - t->v[0].x) * (y - t->v[0].y) -
                    (t->v[1].y - t->v[0].y) * (x - t->v[0].x);
        double sum = e0 + e1 + e2, s, l0, l1, l2, k, l, m, f, cr;
        int inside = 1;
        if (sum == 0.0)
            continue;
        s = sum > 0.0 ? 1.0 : -1.0;
        if (e0 * s < 0.0 ||
            (e0 == 0.0 &&
             !_tpImpEdgeTopLeft(t->v[1].x, t->v[1].y, t->v[2].x, t->v[2].y, t->v[0].x, t->v[0].y)))
            inside = 0;
        if (inside &&
            (e1 * s < 0.0 ||
             (e1 == 0.0 &&
              !_tpImpEdgeTopLeft(t->v[2].x, t->v[2].y, t->v[0].x, t->v[0].y, t->v[1].x, t->v[1].y))))
            inside = 0;
        if (inside &&
            (e2 * s < 0.0 ||
             (e2 == 0.0 &&
              !_tpImpEdgeTopLeft(t->v[0].x, t->v[0].y, t->v[1].x, t->v[1].y, t->v[2].x, t->v[2].y))))
            inside = 0;
        if (!inside)
            continue;
        l0 = e0 / sum;
        l1 = e1 / sum;
        l2 = e2 / sum;
        k = l0 * t->v[0].k + l1 * t->v[1].k + l2 * t->v[2].k;
        l = l0 * t->v[0].l + l1 * t->v[1].l + l2 * t->v[2].l;
        m = l0 * t->v[0].m + l1 * t->v[1].m + l2 * t->v[2].m;
        if (t->kind == 2)
        {
            f = k * k - l;
            if (t->side * f > 0.0)
                continue;
        }
        else if (t->kind == 3)
        {
            f = k * k * k - l * m;
            if (t->side * f > 0.0)
                continue;
        }
        /* else solid: always passes */
        cr = (t->v[1].x - t->v[0].x) * (t->v[2].y - t->v[0].y) -
             (t->v[1].y - t->v[0].y) * (t->v[2].x - t->v[0].x);
        winding += t->weight * (cr > 0.0 ? 1 : (cr < 0.0 ? -1 : 0));
    }
    return winding;
}

#endif /* TARP_IMPLEMENTATION && TARP_ENABLE_IMPLICIT */
#endif /* TARP_TARPIPLICIT_H */
