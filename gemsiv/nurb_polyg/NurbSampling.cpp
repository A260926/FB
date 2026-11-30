/*
 * NurbSampling.cpp - Direct area-weighted sampling on a trimmed NURBS
 * surface (Graphics Gems IV "Tessellation of NURB Surfaces" data model).
 *
 * The proposal distribution is fully traceable:
 *
 *   1. The closed UV parameter rectangle is cut into grid rectangles by
 *      every (non-uniform, clamped) knot line and every trimming ring
 *      vertex coordinate.  Ring edges therefore meet a grid rectangle
 *      only on its boundary; each rectangle is split recursively with
 *      half-plane clips along the ring-edge lines that cross it, and the
 *      leaves on the retained side are triangulated.  No triangle crosses
 *      an interior knot line, slivers are never discarded on area
 *      grounds, and the triangles partition the retained region.
 *
 *   2. Rigorous Jacobian bounds come from rational Bezier control hulls.
 *      Every knot cell is converted to an equivalent tensor-product
 *      rational Bezier patch by Boehm knot insertion (homogeneous,
 *      premultiplied control points).  The Bernstein convex-hull property
 *      bounds the surface and its original-parameter derivative control
 *      nets component-wise; the quotient rule projects to Euclidean
 *      tangents Su, Sv and J = |Su x Sv| is bounded from their component
 *      boxes.  These are continuous range bounds derived from the control
 *      net and knot vectors, never extrema of a finite point probe.  Each
 *      box is inflated outward to absorb round-off.  When a hull is not
 *      provably positive or is looser than relative_spread, the patch is
 *      de Casteljau-subdivided at the rectangle midpoint (and any
 *      triangle crossing the cut is clipped), so bounds tighten
 *      quadratically; constant-Jacobian regions carry exact (degenerate)
 *      hulls at the first level.  The initial trimmed triangles are
 *      depth 0.  Exhausting max_depth or max_cells first is a hard
 *      failure: the constructor throws and no partial distribution is
 *      published.
 *
 *   3. Cell mass m = UVArea * (jmin+jmax)/2.  sample() picks a cell from
 *      the mass CDF with the first supplied uniform and maps the
 *      conditional within-cell remainder together with the second
 *      uniform to an area-uniform UV point of the triangle.  No extra
 *      random numbers and no rejection are used.
 *
 * Surface point/tangent evaluation reuses the existing Graphics Gems
 * CalcPoint() on a private snapshot of the surface, so the caller may
 * release the original NurbSurface and trimming rings after construction.
 */

#include "task_support/sampling.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <queue>
#include <stdexcept>
#include <string>
#include <vector>

namespace nurb_sampling {

namespace {

constexpr double kEps = 1.0e-12;
/* Outward rounding margin applied to each bounding-box step.  Degree is
 * at most 3, so evaluation chains are short; a handful of ulps per step
 * covers the accumulated round-off of double arithmetic. */
constexpr double kGuard = 8.0 * std::numeric_limits<double>::epsilon();

bool finiteUV(UV q) { return std::isfinite(q.u) && std::isfinite(q.v); }

double cross2(UV a, UV b, UV c) {
    return (b.u - a.u) * (c.v - a.v) - (b.v - a.v) * (c.u - a.u);
}

double triArea(const std::array<UV, 3>& t) {
    return 0.5 * std::fabs(cross2(t[0], t[1], t[2]));
}

/* ------------------------------------------------------------------ */
/* Scalar interval helpers with explicit outward inflation.           */
/* ------------------------------------------------------------------ */

struct Interval {
    double lo, hi;
    Interval() : lo(0.0), hi(0.0) {}
    Interval(double a, double b) : lo(a), hi(b) {}
};

Interval inflate(Interval in) {
    double d = kGuard *
               std::max(1.0, std::max(std::fabs(in.lo), std::fabs(in.hi)));
    return Interval(in.lo - d, in.hi + d);
}
Interval iadd(Interval a, Interval b) {
    return inflate(Interval(a.lo + b.lo, a.hi + b.hi));
}
Interval isub(Interval a, Interval b) {
    return inflate(Interval(a.lo - b.hi, a.hi - b.lo));
}
Interval imul(Interval a, Interval b) {
    double v0 = a.lo * b.lo, v1 = a.lo * b.hi;
    double v2 = a.hi * b.lo, v3 = a.hi * b.hi;
    return inflate(Interval(std::min(std::min(v0, v1), std::min(v2, v3)),
                            std::max(std::max(v0, v1), std::max(v2, v3))));
}
Interval idiv(Interval a, Interval b) {
    if (!(b.lo > 0.0))
        return Interval(-std::numeric_limits<double>::infinity(),
                        std::numeric_limits<double>::infinity());
    double v0 = a.lo / b.lo, v1 = a.lo / b.hi;
    double v2 = a.hi / b.lo, v3 = a.hi / b.hi;
    return inflate(Interval(std::min(std::min(v0, v1), std::min(v2, v3)),
                            std::max(std::max(v0, v1), std::max(v2, v3))));
}
Interval isq(Interval a) {
    double hi = std::max(a.lo * a.lo, a.hi * a.hi);
    double lo = (a.lo <= 0.0 && a.hi >= 0.0) ? 0.0
                                             : std::min(a.lo * a.lo, a.hi * a.hi);
    return inflate(Interval(lo, hi));
}
bool ifinite(const Interval& a) {
    return std::isfinite(a.lo) && std::isfinite(a.hi);
}

Point4 p4add(Point4 a, const Point4& b) {
    a.x += b.x;
    a.y += b.y;
    a.z += b.z;
    a.w += b.w;
    return a;
}
Point4 p4scale(double s, Point4 a) {
    a.x *= s;
    a.y *= s;
    a.z *= s;
    a.w *= s;
    return a;
}

/* ------------------------------------------------------------------ */
/* Private snapshot of the surface and its trimming rings.            */
/* ------------------------------------------------------------------ */

struct SurfData {
    long numU = 0, numV = 0, orderU = 0, orderV = 0;
    std::vector<double> ku, kv;
    std::vector<Point4> ctrl;           /* row major [v][u] */
    std::vector<Point4*> rows;
    double umin = 0, umax = 0, vmin = 0, vmax = 0;
    double wmin = 0.0, wmax = 0.0;

    Point4 cp(long j, long i) const { return ctrl[j * numU + i]; }
};

struct Ring {
    std::vector<UV> p;
};

/* Tensor-product homogeneous Bezier control grid, row major [j][i],
 * dimensions (degU+1) x (degV+1), defined over the local parameter
 * rectangle [u0,u1] x [v0,v1] of the ORIGINAL knot parameterization. */
struct BezierGrid {
    long degU = 0, degV = 0;
    double u0 = 0, u1 = 0, v0 = 0, v1 = 0;
    std::vector<Point4> p;

    long nu() const { return degU + 1; }
    long nv() const { return degV + 1; }
    Point4 at(long j, long i) const { return p[j * nu() + i]; }
};

/* Boehm knot insertion on one homogeneous control polygon.  The knot
 * vector is read-only: it must describe the polygon passed in, so callers
 * hand each curve a copy matching its current point count. */
void insertKnotCurve(std::vector<Point4>& P, const std::vector<double>& T,
                     long deg, double u) {
    long n = static_cast<long>(P.size());
    long k = n - 1;
    while (k > 0 && T[k] > u) --k;      /* T[k] <= u < T[k+1] */
    std::vector<Point4> Q(n + 1);
    for (long i = 0; i <= n; ++i) {
        if (i <= k - deg) {
            Q[i] = P[i];
        } else if (i > k) {
            Q[i] = P[i - 1];
        } else {
            double den = T[i + deg] - T[i];
            double alpha = den > 0.0 ? (u - T[i]) / den : 0.0;
            /* Boehm: Q_i = alpha * P_i + (1-alpha) * P_{i-1}. */
            Q[i] = p4add(p4scale(1.0 - alpha, P[i - 1]),
                         p4scale(alpha, P[i]));
        }
    }
    P.swap(Q);
}

/* Knot vector after one insertion of u (shared bookkeeping, kept in sync
 * with the grown point counts). */
std::vector<double> knotsAfterInsertion(const std::vector<double>& T,
                                        double u) {
    std::vector<double> out;
    out.reserve(T.size() + 1);
    bool inserted = false;
    for (double x : T) {
        if (!inserted && x > u) {
            out.push_back(u);
            inserted = true;
        }
        out.push_back(x);
    }
    if (!inserted) out.push_back(u);
    return out;
}

long knotMultiplicity(const std::vector<double>& T, double u) {
    long m = 0;
    for (double x : T)
        if (x == u) ++m;
    return m;
}

/* Extract the rational Bezier representation of one knot cell
 * [ku[a],ku[a+1]] x [kv[b],kv[b+1]] by inserting each cell boundary to
 * full degree multiplicity in both directions. */
BezierGrid extractBezier(const SurfData& s, long a, long b) {
    long p = s.orderU - 1, q = s.orderV - 1;
    std::vector<double> Tu = s.ku, Tv = s.kv;
    long nU = s.numU, nV = s.numV;
    std::vector<Point4> grid = s.ctrl;     /* nV rows x nU cols */

    /* U direction: every V row.  The shared knot vector Tu is advanced
     * once per insertion; each row is inserted against a private copy so
     * its point count always matches its knot vector. */
    double uL = s.ku[a], uR = s.ku[a + 1];
    long needL = p - knotMultiplicity(Tu, uL);
    long needR = p - knotMultiplicity(Tu, uR);
    long nUcur = nU;
    auto growU = [&](double knot) {
        std::vector<double> localT = Tu;
        std::vector<Point4> grown(nV * (nUcur + 1));
        for (long j = 0; j < nV; ++j) {
            std::vector<Point4> row(grid.begin() + j * nUcur,
                                    grid.begin() + (j + 1) * nUcur);
            insertKnotCurve(row, localT, p, knot);
            std::copy(row.begin(), row.end(),
                      grown.begin() + j * (nUcur + 1));
        }
        grid.swap(grown);
        Tu = knotsAfterInsertion(Tu, knot);
        ++nUcur;
    };
    for (long it = 0; it < needL; ++it) growU(uL);
    for (long it = 0; it < needR; ++it) growU(uR);
    long nU3 = nUcur;
    long spanU = 0;
    while (!(Tu[spanU] == uL && Tu[spanU + 1] == uR)) ++spanU;

    /* V direction: every U column, with the same per-insertion discipline. */
    double vL = s.kv[b], vR = s.kv[b + 1];
    long needVL = q - knotMultiplicity(Tv, vL);
    long needVR = q - knotMultiplicity(Tv, vR);
    long nVcur = nV;
    auto growV = [&](double knot) {
        std::vector<double> localT = Tv;
        std::vector<Point4> grown((nVcur + 1) * nU3);
        for (long i = 0; i < nU3; ++i) {
            std::vector<Point4> col(nVcur);
            for (long j = 0; j < nVcur; ++j) col[j] = grid[j * nU3 + i];
            insertKnotCurve(col, localT, q, knot);
            for (long j = 0; j <= nVcur; ++j) grown[j * nU3 + i] = col[j];
        }
        grid.swap(grown);
        Tv = knotsAfterInsertion(Tv, knot);
        ++nVcur;
    };
    for (long it = 0; it < needVL; ++it) growV(vL);
    for (long it = 0; it < needVR; ++it) growV(vR);
    long spanV = 0;
    while (!(Tv[spanV] == vL && Tv[spanV + 1] == vR)) ++spanV;

    BezierGrid g;
    g.degU = p;
    g.degV = q;
    g.u0 = uL;
    g.u1 = uR;
    g.v0 = vL;
    g.v1 = vR;
    g.p.resize(g.nu() * g.nv());
    for (long j = 0; j < g.nv(); ++j)
        for (long i = 0; i < g.nu(); ++i)
            g.p[j * g.nu() + i] =
                grid[(spanV - q + j) * nU3 + (spanU - p + i)];
    return g;
}

/* de Casteljau split of a homogeneous Bezier polygon at local t. */
void splitCurve(const std::vector<Point4>& P, double t,
                std::vector<Point4>& left, std::vector<Point4>& right) {
    std::vector<Point4> b = P;
    left.clear();
    right.clear();
    left.push_back(b.front());
    right.push_back(b.back());
    while (b.size() > 1) {
        for (size_t i = 0; i + 1 < b.size(); ++i)
            b[i] = p4add(p4scale(1.0 - t, b[i]), p4scale(t, b[i + 1]));
        b.pop_back();
        left.push_back(b.front());
        right.push_back(b.back());
    }
    std::reverse(right.begin(), right.end());
}

/* Split a tensor Bezier grid at the midpoint of one parameter axis. */
void splitGridU(const BezierGrid& g, BezierGrid& lo, BezierGrid& hi) {
    lo = g;
    hi = g;
    lo.p.clear();
    hi.p.clear();
    lo.p.reserve(g.nu() * g.nv());
    hi.p.reserve(g.nu() * g.nv());
    double mid = 0.5 * (g.u0 + g.u1);
    lo.u1 = mid;
    hi.u0 = mid;
    for (long j = 0; j < g.nv(); ++j) {
        std::vector<Point4> row(g.p.begin() + j * g.nu(),
                                g.p.begin() + (j + 1) * g.nu());
        std::vector<Point4> l, r;
        splitCurve(row, 0.5, l, r);
        lo.p.insert(lo.p.end(), l.begin(), l.end());
        hi.p.insert(hi.p.end(), r.begin(), r.end());
    }
}

void splitGridV(const BezierGrid& g, BezierGrid& lo, BezierGrid& hi) {
    lo = g;
    hi = g;
    lo.p.assign(g.nu() * g.nv(), Point4{});
    hi.p.assign(g.nu() * g.nv(), Point4{});
    double mid = 0.5 * (g.v0 + g.v1);
    lo.v1 = mid;
    hi.v0 = mid;
    for (long i = 0; i < g.nu(); ++i) {
        std::vector<Point4> col(g.nv());
        for (long j = 0; j < g.nv(); ++j) col[j] = g.at(j, i);
        std::vector<Point4> l, r;
        splitCurve(col, 0.5, l, r);
        for (long j = 0; j < g.nv(); ++j) {
            lo.p[j * g.nu() + i] = l[j];
            hi.p[j * g.nu() + i] = r[j];
        }
    }
}

struct Box4 {
    Interval c[4];
};

struct JacBounds {
    double jmin = 0, jmax = 0;
    bool ok = false;
};

Box4 hullBox(const std::vector<Point4>& P) {
    Box4 b;
    for (int k = 0; k < 4; ++k) {
        b.c[k].lo = std::numeric_limits<double>::infinity();
        b.c[k].hi = -std::numeric_limits<double>::infinity();
    }
    for (const Point4& q : P) {
        const double v[4] = {q.x, q.y, q.z, q.w};
        for (int k = 0; k < 4; ++k) {
            b.c[k].lo = std::min(b.c[k].lo, v[k]);
            b.c[k].hi = std::max(b.c[k].hi, v[k]);
        }
    }
    for (int k = 0; k < 4; ++k) b.c[k] = inflate(b.c[k]);
    return b;
}

/*
 * Conservative J = |Su x Sv| bounds over the whole rectangle of a
 * rational Bezier grid.  Derivative control nets carry the original
 * parameter chain rule (p/(u1-u0)); the Bernstein convex hull gives
 * component boxes for the homogeneous surface and tangents, the
 * quotient rule gives Euclidean tangent boxes and the cross-product
 * identity gives the Jacobian box.  Every box is inflated outward, so
 * the result brackets the true Jacobian of the rectangle, hence of any
 * triangle it contains.
 */
JacBounds hullJacobian(const SurfData& s, const BezierGrid& g) {
    JacBounds out;
    long p = g.degU, q = g.degV;
    double dU = g.u1 - g.u0, dV = g.v1 - g.v0;
    if (!(dU > 0.0 && dV > 0.0)) return out;

    Box4 R = hullBox(g.p);

    /* Homogeneous u-tangent control net, degree (p-1) x q. */
    std::vector<Point4> tu;
    tu.reserve(p * g.nv());
    double ku = static_cast<double>(p) / dU;
    for (long j = 0; j < g.nv(); ++j)
        for (long i = 0; i < p; ++i) {
            Point4 d = g.at(j, i + 1);
            const Point4& e = g.at(j, i);
            tu.push_back(Point4{ku * (d.x - e.x), ku * (d.y - e.y),
                                ku * (d.z - e.z), ku * (d.w - e.w)});
        }
    std::vector<Point4> tv;
    tv.reserve(g.nu() * q);
    double kv = static_cast<double>(q) / dV;
    for (long j = 0; j < q; ++j)
        for (long i = 0; i < g.nu(); ++i) {
            Point4 d = g.at(j + 1, i);
            const Point4& e = g.at(j, i);
            tv.push_back(Point4{kv * (d.x - e.x), kv * (d.y - e.y),
                                kv * (d.z - e.z), kv * (d.w - e.w)});
        }
    Box4 Rt = hullBox(tu), Rs = hullBox(tv);

    /* W is a convex combination of the positive control weights. */
    Interval W = R.c[3];
    W.lo = std::max(W.lo, s.wmin);
    W.hi = std::min(W.hi, s.wmax);
    if (!ifinite(W) || !(W.lo > 0.0)) return out;
    Interval Wt = Rt.c[3], Wv = Rs.c[3];

    Interval Su[3], Sv[3];
    for (int k = 0; k < 3; ++k) {
        Interval Sk = idiv(R.c[k], W);                 /* surface point box */
        Interval nU = isub(Rt.c[k], imul(Wt, Sk));     /* quotient rule */
        Interval nV = isub(Rs.c[k], imul(Wv, Sk));
        Su[k] = idiv(nU, W);
        Sv[k] = idiv(nV, W);
        if (!ifinite(Su[k]) || !ifinite(Sv[k])) return out;
    }
    Interval Cx = isub(imul(Su[1], Sv[2]), imul(Su[2], Sv[1]));
    Interval Cy = isub(imul(Su[2], Sv[0]), imul(Su[0], Sv[2]));
    Interval Cz = isub(imul(Su[0], Sv[1]), imul(Su[1], Sv[0]));
    Interval norm2 = iadd(iadd(isq(Cx), isq(Cy)), isq(Cz));
    if (!ifinite(norm2) || norm2.hi <= 0.0) return out;

    out.jmax = std::sqrt(norm2.hi);
    out.jmin = (norm2.lo > 0.0) ? std::sqrt(norm2.lo) : 0.0;
    if (!(std::isfinite(out.jmin) && std::isfinite(out.jmax) &&
          out.jmax >= out.jmin && out.jmin > 0.0))
        return out;
    out.ok = true;
    return out;
}

/* Exact surface evaluation through the original Graphics Gems routine,
 * operating on the private snapshot so it stays valid after the caller
 * releases the source surface.  Derivatives are d/du and d/dv in the
 * original (unscaled) knot parameterization. */
struct SurfaceEval {
    Point3 point{}, su{}, sv{};
};

SurfaceEval evaluate(const SurfData& s, double u, double v) {
    /* Barycentric interpolation can round a boundary sample a hair past
     * the closed parameter domain; clamp before calling the Gems routine,
     * whose breakpoint lookup would otherwise index outside the net. */
    u = std::min(std::max(u, s.umin), s.umax);
    v = std::min(std::max(v, s.vmin), s.vmax);
    NurbSurface n{};
    n.numU = s.numU;
    n.numV = s.numV;
    n.orderU = s.orderU;
    n.orderV = s.orderV;
    n.kvU = const_cast<double*>(s.ku.data());
    n.kvV = const_cast<double*>(s.kv.data());
    n.points = const_cast<Point4**>(s.rows.data());
    SurfaceEval e;
    CalcPoint(u, v, &n, &e.point, &e.su, &e.sv);
    return e;
}

double jacobianAt(const SurfData& s, double u, double v) {
    SurfaceEval e = evaluate(s, u, v);
    double x = e.su.y * e.sv.z - e.su.z * e.sv.y;
    double y = e.su.z * e.sv.x - e.su.x * e.sv.z;
    double z = e.su.x * e.sv.y - e.su.y * e.sv.x;
    return std::sqrt(x * x + y * y + z * z);
}

/* ------------------------------------------------------------------ */
/* Polygon predicates.                                                 */
/* ------------------------------------------------------------------ */

double polygonSignedArea(const std::vector<UV>& poly) {
    double a = 0.0;
    for (size_t i = 0; i < poly.size(); ++i) {
        UV q = poly[i], r = poly[(i + 1) % poly.size()];
        a += q.u * r.v - r.u * q.v;
    }
    return 0.5 * a;
}

bool onSegment(UV a, UV b, UV q) {
    return q.u >= std::min(a.u, b.u) - kEps &&
           q.u <= std::max(a.u, b.u) + kEps &&
           q.v >= std::min(a.v, b.v) - kEps &&
           q.v <= std::max(a.v, b.v) + kEps;
}

/* 0 = disjoint, 1 = intersect (proper or endpoint), 2 = collinear
 * overlap. */
int segmentRelation(UV a, UV b, UV c, UV d) {
    double r1 = cross2(a, b, c), r2 = cross2(a, b, d);
    double r3 = cross2(c, d, a), r4 = cross2(c, d, b);
    bool straddle1 = (r1 > kEps && r2 < -kEps) || (r1 < -kEps && r2 > kEps);
    bool straddle2 = (r3 > kEps && r4 < -kEps) || (r3 < -kEps && r4 > kEps);
    if (straddle1 && straddle2) return 1;   /* proper intersection */
    if (std::fabs(r1) <= kEps && onSegment(a, b, c)) return 1;
    if (std::fabs(r2) <= kEps && onSegment(a, b, d)) return 1;
    if (std::fabs(r3) <= kEps && onSegment(c, d, a)) return 1;
    if (std::fabs(r4) <= kEps && onSegment(c, d, b)) return 1;
    if (std::fabs(r1) <= kEps && std::fabs(r2) <= kEps &&
        std::fabs(r3) <= kEps && std::fabs(r4) <= kEps &&
        (onSegment(a, b, c) || onSegment(a, b, d) || onSegment(c, d, a) ||
         onSegment(c, d, b)))
        return 2;
    return 0;
}

/* Ray-cast parity test; boundary points count as inside. */
bool pointInPolygon(UV q, const std::vector<UV>& poly) {
    bool inside = false;
    for (size_t i = 0, j = poly.size() - 1; i < poly.size(); j = i++) {
        UV a = poly[j], b = poly[i];
        if (std::fabs(cross2(a, b, q)) <= kEps && onSegment(a, b, q))
            return true;
        if ((a.v > q.v) != (b.v > q.v)) {
            double u = a.u + (q.v - a.v) * (b.u - a.u) / (b.v - a.v);
            if (u > q.u) inside = !inside;
        }
    }
    return inside;
}

bool pointStrictlyInPolygon(UV q, const std::vector<UV>& poly) {
    for (size_t i = 0, j = poly.size() - 1; i < poly.size(); j = i++) {
        UV a = poly[j], b = poly[i];
        if (std::fabs(cross2(a, b, q)) <= kEps && onSegment(a, b, q))
            return false;
    }
    return pointInPolygon(q, poly);
}

bool ringIsSimple(const std::vector<UV>& p) {
    size_t n = p.size();
    for (size_t i = 0; i < n; ++i)
        for (size_t k = i + 1; k < n; ++k)
            if (std::fabs(p[i].u - p[k].u) <= kEps &&
                std::fabs(p[i].v - p[k].v) <= kEps)
                return false;
    for (size_t i = 0; i < n; ++i) {
        UV a = p[i], b = p[(i + 1) % n];
        for (size_t j = i + 1; j < n; ++j) {
            if (j == i + 1) continue;            /* adjacent edge */
            if (i == 0 && j == n - 1) continue;  /* wrap adjacency */
            if (segmentRelation(a, b, p[j], p[(j + 1) % n]) != 0)
                return false;
        }
    }
    return std::fabs(polygonSignedArea(p)) > kEps;
}

/* Retained region: inside the outer ring and outside the open interior
 * of every hole.  All ring boundaries belong to the retained side. */
bool retained(UV q, const std::vector<Ring>& rings) {
    if (!pointInPolygon(q, rings[0].p)) return false;
    for (size_t k = 1; k < rings.size(); ++k)
        if (pointStrictlyInPolygon(q, rings[k].p)) return false;
    return true;
}

/* ------------------------------------------------------------------ */
/* Half-plane clipping of a convex polygon.                            */
/* ------------------------------------------------------------------ */

std::vector<UV> clipHalfPlane(const std::vector<UV>& poly, UV a, UV b,
                              bool keepPositive) {
    std::vector<UV> out;
    size_t n = poly.size();
    for (size_t i = 0; i < n; ++i) {
        UV s = poly[i], e = poly[(i + 1) % n];
        double ds = cross2(a, b, s);
        double de = cross2(a, b, e);
        bool sin = keepPositive ? ds >= -kEps : ds <= kEps;
        bool ein = keepPositive ? de >= -kEps : de <= kEps;
        if (sin) out.push_back(s);
        if (sin != ein) {
            double denom = ds - de;
            if (std::fabs(denom) > kEps) {
                double t = ds / denom;
                out.push_back(UV{s.u + t * (e.u - s.u),
                                 s.v + t * (e.v - s.v)});
            }
        }
    }
    std::vector<UV> clean;
    for (UV q : out) {
        if (!clean.empty() &&
            std::fabs(clean.back().u - q.u) <= kEps &&
            std::fabs(clean.back().v - q.v) <= kEps)
            continue;
        clean.push_back(q);
    }
    if (clean.size() >= 2 &&
        std::fabs(clean.front().u - clean.back().u) <= kEps &&
        std::fabs(clean.front().v - clean.back().v) <= kEps)
        clean.pop_back();
    return clean;
}

/* Recursively cut a convex polygon with every trimming ring-edge line
 * crossing its interior, then keep the leaves on the retained side. */
void fragmentPolygon(std::vector<UV> poly, const std::vector<Ring>& rings,
                     std::vector<std::vector<UV>>& leaves) {
    if (poly.size() < 3 || polygonSignedArea(poly) <= kEps) return;
    for (const Ring& ring : rings) {
        size_t n = ring.p.size();
        for (size_t k = 0; k < n; ++k) {
            UV a = ring.p[k], b = ring.p[(k + 1) % n];
            bool hasPos = false, hasNeg = false;
            for (UV q : poly) {
                double d = cross2(a, b, q);
                if (d > kEps) hasPos = true;
                if (d < -kEps) hasNeg = true;
            }
            if (!hasPos || !hasNeg) continue;
            std::vector<UV> plus = clipHalfPlane(poly, a, b, true);
            std::vector<UV> minus = clipHalfPlane(poly, a, b, false);
            if (plus.size() >= 3 && polygonSignedArea(plus) > kEps)
                fragmentPolygon(std::move(plus), rings, leaves);
            if (minus.size() >= 3 && polygonSignedArea(minus) > kEps)
                fragmentPolygon(std::move(minus), rings, leaves);
            return;
        }
    }
    UV center{0.0, 0.0};
    for (UV q : poly) {
        center.u += q.u;
        center.v += q.v;
    }
    center.u /= static_cast<double>(poly.size());
    center.v /= static_cast<double>(poly.size());
    if (retained(center, rings)) leaves.push_back(std::move(poly));
}

/* Ear clipping for simple polygons. */
std::vector<std::array<UV, 3>> triangulate(std::vector<UV> poly) {
    std::vector<std::array<UV, 3>> tris;
    if (polygonSignedArea(poly) < 0.0) std::reverse(poly.begin(), poly.end());
    std::vector<size_t> idx(poly.size());
    for (size_t i = 0; i < idx.size(); ++i) idx[i] = i;
    size_t guard = 0;
    size_t limit = poly.size() * poly.size() + 8;
    while (idx.size() > 2 && guard++ < limit) {
        bool clipped = false;
        for (size_t k = 0; k < idx.size(); ++k) {
            size_t ia = idx[(k + idx.size() - 1) % idx.size()];
            size_t ib = idx[k];
            size_t ic = idx[(k + 1) % idx.size()];
            UV a = poly[ia], b = poly[ib], c = poly[ic];
            if (cross2(a, b, c) <= kEps) continue;
            bool empty = true;
            for (size_t m = 0; m < idx.size(); ++m) {
                size_t im = idx[m];
                if (im == ia || im == ib || im == ic) continue;
                UV q = poly[im];
                if (cross2(a, b, q) >= -kEps && cross2(b, c, q) >= -kEps &&
                    cross2(c, a, q) >= -kEps) {
                    empty = false;
                    break;
                }
            }
            if (!empty) continue;
            tris.push_back({a, b, c});
            idx.erase(idx.begin() + static_cast<ptrdiff_t>(k));
            clipped = true;
            break;
        }
        if (!clipped) break;
    }
    return tris;
}

/* Clip one triangle against an axis line; returns positive-area pieces
 * fully on the requested side (the along-u or along-v coordinate is <= x
 * when lowSide, >= x otherwise).  Explicit coordinate predicates avoid
 * any ambiguity in the orientation of a directed half-plane. */
std::vector<std::array<UV, 3>> clipTriangleAxis(
    const std::array<UV, 3>& t, bool alongU, double x, bool lowSide) {
    auto coord = [alongU](UV q) { return alongU ? q.u : q.v; };
    auto inside = [&](UV q) {
        double c = coord(q);
        return lowSide ? c <= x + kEps : c >= x - kEps;
    };
    auto intersect = [&](UV s, UV e) {
        double cs = coord(s), ce = coord(e);
        double f = (x - cs) / (ce - cs);
        return UV{s.u + f * (e.u - s.u), s.v + f * (e.v - s.v)};
    };
    std::vector<UV> in(t.begin(), t.end());
    std::vector<UV> out;
    size_t n = in.size();
    for (size_t i = 0; i < n; ++i) {
        UV s = in[i], e = in[(i + 1) % n];
        bool sin = inside(s), ein = inside(e);
        if (sin) {
            out.push_back(s);
            if (!ein) out.push_back(intersect(s, e));
        } else if (ein) {
            out.push_back(intersect(s, e));
        }
    }
    /* A vertex sitting on the cut line is retained by both sides and can
     * appear twice in the Sutherland-Hodgman output; collapse consecutive
     * (including wrap-around) duplicates so triangulation stays valid. */
    std::vector<UV> clean;
    for (UV q : out) {
        if (!clean.empty() &&
            std::fabs(clean.back().u - q.u) <= kEps &&
            std::fabs(clean.back().v - q.v) <= kEps)
            continue;
        clean.push_back(q);
    }
    if (clean.size() >= 2 &&
        std::fabs(clean.front().u - clean.back().u) <= kEps &&
        std::fabs(clean.front().v - clean.back().v) <= kEps)
        clean.pop_back();
    std::vector<std::array<UV, 3>> tris;
    if (clean.size() >= 3)
        for (auto& tr : triangulate(clean))
            if (triArea(tr) > 0.0) tris.push_back(tr);
    return tris;
}

/* ------------------------------------------------------------------ */
/* Sampler implementation.                                             */
/* ------------------------------------------------------------------ */

struct WorkNode {
    BezierGrid grid;
    std::vector<std::array<UV, 3>> tris;
    unsigned depth = 0;
};

}  // namespace

struct Sampler::Impl {
    SurfData surf;
    std::vector<Ring> rings;
    Options opt;
    std::vector<Cell> cells;
    double totalMass = 0.0;
    std::vector<double> cumulative;

    /* Spatial lookup grid for pdf queries. */
    std::vector<std::vector<size_t>> bins;
    size_t binCount = 1;
    double invDU = 1, invDV = 1;

    static void validateOptions(const Options& o) {
        if (!std::isfinite(o.relative_spread) ||
            !(o.relative_spread > 0.0) || o.relative_spread > 1.0)
            throw std::invalid_argument("relative_spread must be in (0,1]");
        if (o.max_cells == 0)
            throw std::invalid_argument("max_cells must be positive");
    }

    void snapshotSurface(const NurbSurface& n) {
        if (n.numU < 2 || n.numV < 2 || n.orderU < 2 || n.orderV < 2 ||
            n.orderU > 4 || n.orderV > 4 || n.numU < n.orderU ||
            n.numV < n.orderV || n.kvU == nullptr || n.kvV == nullptr ||
            n.points == nullptr)
            throw std::invalid_argument("unsupported NURBS order/size");
        surf.numU = n.numU;
        surf.numV = n.numV;
        surf.orderU = n.orderU;
        surf.orderV = n.orderV;
        surf.ku.assign(n.kvU, n.kvU + n.numU + n.orderU);
        surf.kv.assign(n.kvV, n.kvV + n.numV + n.orderV);
        auto checkKnots = [](const std::vector<double>& t, long num,
                             long order, const char* what) {
            long deg = order - 1;
            for (double x : t)
                if (!std::isfinite(x))
                    throw std::invalid_argument("non-finite knot");
            for (long i = 1; i < num + order; ++i)
                if (t[i] < t[i - 1])
                    throw std::invalid_argument("knot vector not monotone");
            for (long i = 1; i < deg; ++i) {
                if (t[i] != t[0] ||
                    t[num + order - 1 - i] != t[num + order - 1])
                    throw std::invalid_argument("knot vector not clamped");
            }
            for (long i = 0; i < num + order;) {
                long j = i + 1;
                while (j < num + order && t[j] == t[i]) ++j;
                long mult = j - i;
                bool interior = (i > 0 && j < num + order);
                if (interior && mult > deg)
                    throw std::invalid_argument(
                        "interior knot multiplicity exceeds degree");
                if (j < num + order && !(t[j] > t[i]))
                    throw std::invalid_argument("degenerate knot interval");
                i = j;
            }
            if (!(t[num] > t[order - 1]))
                throw std::invalid_argument(std::string("zero ") + what +
                                            " domain width");
        };
        checkKnots(surf.ku, surf.numU, surf.orderU, "u");
        checkKnots(surf.kv, surf.numV, surf.orderV, "v");
        surf.umin = surf.ku[surf.orderU - 1];
        surf.umax = surf.ku[surf.numU];
        surf.vmin = surf.kv[surf.orderV - 1];
        surf.vmax = surf.kv[surf.numV];

        surf.ctrl.resize(static_cast<size_t>(n.numV) * n.numU);
        surf.wmin = std::numeric_limits<double>::infinity();
        surf.wmax = 0.0;
        for (long j = 0; j < n.numV; ++j) {
            if (n.points[j] == nullptr)
                throw std::invalid_argument("missing control point row");
            for (long i = 0; i < n.numU; ++i) {
                Point4 q = n.points[j][i];
                if (!std::isfinite(q.x) || !std::isfinite(q.y) ||
                    !std::isfinite(q.z) || !std::isfinite(q.w) ||
                    !(q.w > 0.0))
                    throw std::invalid_argument(
                        "control point non-finite or weight not positive");
                surf.ctrl[j * n.numU + i] = q;
                surf.wmin = std::min(surf.wmin, q.w);
                surf.wmax = std::max(surf.wmax, q.w);
            }
        }
        surf.rows.resize(n.numV);
        for (long j = 0; j < n.numV; ++j)
            surf.rows[j] = surf.ctrl.data() +
                           static_cast<ptrdiff_t>(j) * n.numU;
    }

    void snapshotRings(const std::vector<std::vector<UV>>& source) {
        if (source.empty())
            throw std::invalid_argument("outer ring is required");
        rings.resize(source.size());
        for (size_t k = 0; k < source.size(); ++k) {
            const auto& src = source[k];
            if (src.size() < 3)
                throw std::invalid_argument("ring needs >= 3 vertices");
            rings[k].p = src;
            for (UV q : rings[k].p) {
                if (!finiteUV(q))
                    throw std::invalid_argument("non-finite ring vertex");
                if (q.u < surf.umin - kEps || q.u > surf.umax + kEps ||
                    q.v < surf.vmin - kEps || q.v > surf.vmax + kEps)
                    throw std::invalid_argument(
                        "ring vertex outside parameter domain");
            }
            if (!ringIsSimple(rings[k].p))
                throw std::invalid_argument("ring is not simple");
        }
        size_t n0 = rings[0].p.size();
        for (size_t i = 0; i < n0; ++i) {
            UV a = rings[0].p[i], b = rings[0].p[(i + 1) % n0];
            UV m{(a.u + b.u) * 0.5, (a.v + b.v) * 0.5};
            if (m.u < surf.umin - kEps || m.u > surf.umax + kEps ||
                m.v < surf.vmin - kEps || m.v > surf.vmax + kEps)
                throw std::invalid_argument("outer ring leaves domain");
        }
        for (size_t k = 1; k < rings.size(); ++k) {
            for (UV q : rings[k].p)
                if (!pointStrictlyInPolygon(q, rings[0].p))
                    throw std::invalid_argument(
                        "hole not strictly inside outer ring");
            size_t nh = rings[k].p.size();
            for (size_t i = 0; i < nh; ++i)
                for (size_t j = 0; j < n0; ++j)
                    if (segmentRelation(rings[k].p[i],
                                        rings[k].p[(i + 1) % nh],
                                        rings[0].p[j],
                                        rings[0].p[(j + 1) % n0]) != 0)
                        throw std::invalid_argument(
                            "hole touches outer ring");
            for (size_t m = k + 1; m < rings.size(); ++m) {
                size_t nm = rings[m].p.size();
                for (UV q : rings[m].p)
                    if (pointInPolygon(q, rings[k].p))
                        throw std::invalid_argument("holes intersect");
                for (size_t i = 0; i < nh; ++i)
                    for (size_t j = 0; j < nm; ++j)
                        if (segmentRelation(rings[k].p[i],
                                            rings[k].p[(i + 1) % nh],
                                            rings[m].p[j],
                                            rings[m].p[(j + 1) % nm]) != 0)
                            throw std::invalid_argument(
                                "holes touch or cross");
            }
        }
    }

    long knotIndex(const std::vector<double>& t, long num, long order,
                   double x) const {
        if (x >= t[num] - kEps) return num - 1;
        long i = order - 1;
        while (i < num - 1 && x > t[i + 1]) ++i;
        return i;
    }

    /* Initial trimmed triangles grouped by knot cell (a,b). */
    std::vector<WorkNode> initialNodes() {
        std::vector<double> us = surf.ku, vs = surf.kv;
        for (const Ring& r : rings)
            for (UV q : r.p) {
                us.push_back(q.u);
                vs.push_back(q.v);
            }
        auto clean = [](std::vector<double>& v) {
            std::sort(v.begin(), v.end());
            v.erase(std::unique(v.begin(), v.end(),
                                [](double a, double b) {
                                    return std::fabs(a - b) <= kEps;
                                }),
                    v.end());
        };
        clean(us);
        clean(vs);
        /* Group triangles by knot cell key (a,b). */
        struct Key {
            long a, b;
            bool operator<(const Key& o) const {
                return a != o.a ? a < o.a : b < o.b;
            }
        };
        std::vector<std::pair<Key, std::array<UV, 3>>> bag;
        for (size_t iu = 0; iu + 1 < us.size(); ++iu) {
            for (size_t iv = 0; iv + 1 < vs.size(); ++iv) {
                double u0 = us[iu], u1 = us[iu + 1];
                double v0 = vs[iv], v1 = vs[iv + 1];
                if (!(u1 > u0) || !(v1 > v0)) continue;
                std::vector<UV> rect{
                    UV{u0, v0}, UV{u1, v0}, UV{u1, v1}, UV{u0, v1}};
                std::vector<std::vector<UV>> leaves;
                fragmentPolygon(rect, rings, leaves);
                long ca = knotIndex(surf.ku, surf.numU, surf.orderU,
                                    0.5 * (u0 + u1));
                long cb = knotIndex(surf.kv, surf.numV, surf.orderV,
                                    0.5 * (v0 + v1));
                for (auto& leaf : leaves)
                    for (auto& tri : triangulate(leaf))
                        if (triArea(tri) > 0.0)
                            bag.push_back({{ca, cb}, tri});
            }
        }
        if (bag.empty())
            throw std::runtime_error(
                "trimming removed the whole parameter domain");
        std::sort(bag.begin(), bag.end(),
                  [](const auto& x, const auto& y) { return x.first < y.first; });
        std::vector<WorkNode> nodes;
        for (size_t k = 0; k < bag.size();) {
            Key key = bag[k].first;
            WorkNode node;
            node.grid = extractBezier(surf, key.a, key.b);
            node.depth = 0;
            while (k < bag.size() && !(key < bag[k].first) &&
                   !(bag[k].first < key)) {
                node.tris.push_back(bag[k].second);
                ++k;
            }
            nodes.push_back(std::move(node));
        }
        return nodes;
    }

    bool boundsAcceptable(const JacBounds& b) const {
        if (!b.ok || !(b.jmin > 0.0)) return false;
        return b.jmax <= b.jmin * (1.0 + opt.relative_spread) +
                          kEps * (1.0 + b.jmax);
    }

    void emitCell(const std::array<UV, 3>& t, const JacBounds& b) {
        double area = triArea(t);
        if (!(area > 0.0) || !std::isfinite(area))
            throw std::runtime_error("degenerate trimmed triangle");
        Cell c;
        c.uv = t;
        /* Guarantee counter-clockwise winding in the published cells. */
        if (cross2(c.uv[0], c.uv[1], c.uv[2]) < 0.0)
            std::swap(c.uv[1], c.uv[2]);
        c.jmin = b.jmin;
        c.jmax = b.jmax;
        c.mass = area * 0.5 * (b.jmin + b.jmax);
        if (!std::isfinite(c.mass) || !(c.mass > 0.0))
            throw std::runtime_error("non-finite cell mass");
        cells.push_back(c);
    }

    void build() {
        std::vector<WorkNode> roots = initialNodes();
        std::queue<WorkNode> q;
        for (auto& n : roots) q.push(std::move(n));
        size_t leafCount = 0;
        for (const auto& n : roots) leafCount += n.tris.size();
        if (leafCount > opt.max_cells)
            throw std::runtime_error(
                "max_cells smaller than the initial trimmed triangle count");

        while (!q.empty()) {
            WorkNode cur = std::move(q.front());
            q.pop();
            JacBounds b = hullJacobian(surf, cur.grid);
            if (boundsAcceptable(b)) {
                for (const auto& t : cur.tris) emitCell(t, b);
                continue;
            }
            if (cur.depth >= opt.max_depth)
                throw std::runtime_error(
                    "max_depth reached without positive tight Jacobian bounds");
            bool alongU = (cur.grid.u1 - cur.grid.u0) >=
                          (cur.grid.v1 - cur.grid.v0);
            double cut = alongU ? 0.5 * (cur.grid.u0 + cur.grid.u1)
                                : 0.5 * (cur.grid.v0 + cur.grid.v1);
            /* Floating point must still be able to resolve the split. */
            if (alongU && (!(cut > cur.grid.u0) || !(cut < cur.grid.u1)))
                throw std::runtime_error(
                    "patch refinement made no numerical progress");
            if (!alongU && (!(cut > cur.grid.v0) || !(cut < cur.grid.v1)))
                throw std::runtime_error(
                    "patch refinement made no numerical progress");

            BezierGrid gLo, gHi;
            if (alongU)
                splitGridU(cur.grid, gLo, gHi);
            else
                splitGridV(cur.grid, gLo, gHi);

            WorkNode lo, hi;
            lo.grid = gLo;
            hi.grid = gHi;
            lo.depth = hi.depth = cur.depth + 1;
            for (const auto& t : cur.tris) {
                for (auto& piece : clipTriangleAxis(t, alongU, cut, true))
                    lo.tris.push_back(piece);
                for (auto& piece : clipTriangleAxis(t, alongU, cut, false))
                    hi.tris.push_back(piece);
            }
            size_t newLeaves = lo.tris.size() + hi.tris.size();
            if (newLeaves == 0)
                throw std::runtime_error(
                    "patch refinement produced no retained triangles");
            leafCount += newLeaves - cur.tris.size();
            if (leafCount > opt.max_cells)
                throw std::runtime_error(
                    "max_cells reached before bounds converged");
            if (!lo.tris.empty()) q.push(std::move(lo));
            if (!hi.tris.empty()) q.push(std::move(hi));
        }
        if (cells.empty())
            throw std::runtime_error("empty sampling distribution");

        totalMass = 0.0;
        cumulative.resize(cells.size());
        for (size_t i = 0; i < cells.size(); ++i) {
            totalMass += cells[i].mass;
            cumulative[i] = totalMass;
        }
        if (!std::isfinite(totalMass) || !(totalMass > 0.0))
            throw std::runtime_error("non-finite total mass");

        size_t n = cells.size();
        binCount = std::max<size_t>(
            1, static_cast<size_t>(std::sqrt(static_cast<double>(n))));
        bins.assign(binCount * binCount, {});
        invDU = binCount / std::max(1.0e-30, surf.umax - surf.umin);
        invDV = binCount / std::max(1.0e-30, surf.vmax - surf.vmin);
        for (size_t id = 0; id < n; ++id) {
            double loU = std::min({cells[id].uv[0].u, cells[id].uv[1].u,
                                   cells[id].uv[2].u});
            double hiU = std::max({cells[id].uv[0].u, cells[id].uv[1].u,
                                   cells[id].uv[2].u});
            double loV = std::min({cells[id].uv[0].v, cells[id].uv[1].v,
                                   cells[id].uv[2].v});
            double hiV = std::max({cells[id].uv[0].v, cells[id].uv[1].v,
                                   cells[id].uv[2].v});
            size_t i0 = binIndexU(loU), i1 = binIndexU(hiU);
            size_t j0 = binIndexV(loV), j1 = binIndexV(hiV);
            for (size_t i = i0; i <= i1; ++i)
                for (size_t j = j0; j <= j1; ++j)
                    bins[i * binCount + j].push_back(id);
        }
    }

    size_t binIndexU(double u) const {
        long i = static_cast<long>((u - surf.umin) * invDU);
        if (i < 0) i = 0;
        if (i >= static_cast<long>(binCount))
            i = static_cast<long>(binCount) - 1;
        return static_cast<size_t>(i);
    }
    size_t binIndexV(double v) const {
        long j = static_cast<long>((v - surf.vmin) * invDV);
        if (j < 0) j = 0;
        if (j >= static_cast<long>(binCount))
            j = static_cast<long>(binCount) - 1;
        return static_cast<size_t>(j);
    }

    bool inTriangle(UV q, const std::array<UV, 3>& t, double tol) const {
        double c0 = cross2(t[0], t[1], q);
        double c1 = cross2(t[1], t[2], q);
        double c2 = cross2(t[2], t[0], q);
        return c0 >= -tol && c1 >= -tol && c2 >= -tol;
    }

    /* Smallest-index cell containing q, or -1 when q is outside the
     * retained region.  Shared edges resolve to the lowest cell id. */
    long locateCell(UV q) const {
        if (q.u < surf.umin - kEps || q.u > surf.umax + kEps ||
            q.v < surf.vmin - kEps || q.v > surf.vmax + kEps)
            return -1;
        size_t bi = binIndexU(q.u), bj = binIndexV(q.v);
        long found = -1;
        double scale = std::max(1.0, std::max(surf.umax - surf.umin,
                                              surf.vmax - surf.vmin));
        double tol = kEps * scale * 16.0;
        for (size_t id : bins[bi * binCount + bj]) {
            if (inTriangle(q, cells[id].uv, tol) &&
                (found < 0 || id < static_cast<size_t>(found)))
                found = static_cast<long>(id);
        }
        return found;
    }

    double pdfUv(UV q) const {
        if (!finiteUV(q))
            throw std::invalid_argument("non-finite pdf query point");
        long id = locateCell(q);
        if (id < 0) return 0.0;
        const Cell& c = cells[id];
        return c.mass / totalMass / triArea(c.uv);
    }

    Sample doSample(double x, double y) const {
        if (!std::isfinite(x) || !std::isfinite(y) || x < 0.0 || x >= 1.0 ||
            y < 0.0 || y >= 1.0)
            throw std::invalid_argument("sample uniforms must lie in [0,1)");
        double target = x * totalMass;
        auto it = std::upper_bound(cumulative.begin(), cumulative.end(),
                                   target);
        size_t id = static_cast<size_t>(
            it == cumulative.end() ? cumulative.size() - 1
                                   : it - cumulative.begin());
        double prev = (id == 0) ? 0.0 : cumulative[id - 1];
        double t = (target - prev) / cells[id].mass;
        /* Guard against round-off at the ends of the mass interval. */
        t = std::max(0.0, std::min(t, 1.0 - 1.0e-15));
        double r1 = std::sqrt(t);
        double b0 = 1.0 - r1;
        double b1 = r1 * (1.0 - y);
        double b2 = r1 * y;
        UV q;
        q.u = b0 * cells[id].uv[0].u + b1 * cells[id].uv[1].u +
              b2 * cells[id].uv[2].u;
        q.v = b0 * cells[id].uv[0].v + b1 * cells[id].uv[1].v +
              b2 * cells[id].uv[2].v;
        /* Keep the returned point inside the closed parameter domain. */
        q.u = std::min(std::max(q.u, surf.umin), surf.umax);
        q.v = std::min(std::max(q.v, surf.vmin), surf.vmax);

        /* Unify points landing on an internal shared edge. */
        long owner = locateCell(q);
        if (owner >= 0) id = static_cast<size_t>(owner);

        SurfaceEval e = evaluate(surf, q.u, q.v);
        double nx = e.su.y * e.sv.z - e.su.z * e.sv.y;
        double ny = e.su.z * e.sv.x - e.su.x * e.sv.z;
        double nz = e.su.x * e.sv.y - e.su.y * e.sv.x;
        double len = std::sqrt(nx * nx + ny * ny + nz * nz);
        if (!(len > 0.0) || !std::isfinite(len))
            throw std::runtime_error("singular point reached in sampling");
        Sample out;
        out.uv = q;
        out.point = e.point;
        out.normal = Point3{nx / len, ny / len, nz / len};
        out.cell = id;
        out.pdf_uv = cells[id].mass / totalMass / triArea(cells[id].uv);
        double j = jacobianAt(surf, q.u, q.v);
        if (!(j > 0.0) || !std::isfinite(j))
            throw std::runtime_error("non-positive Jacobian at sample point");
        out.pdf_area = out.pdf_uv / j;
        return out;
    }
};

Sampler::Sampler(const NurbSurface& surface,
                 const std::vector<std::vector<UV>>& rings,
                 const Options& options) {
    auto impl = std::make_shared<Impl>();
    impl->opt = options;
    Impl::validateOptions(options);
    impl->snapshotSurface(surface);
    impl->snapshotRings(rings);
    impl->build();
    data_ = std::move(impl);
}

Sample Sampler::sample(double x, double y) const {
    return data_->doSample(x, y);
}

double Sampler::pdf_uv(UV q) const { return data_->pdfUv(q); }

double Sampler::pdf_area(UV q) const {
    if (!finiteUV(q))
        throw std::invalid_argument("non-finite pdf query point");
    double puv = data_->pdfUv(q);
    if (puv <= 0.0) return 0.0;
    double j = jacobianAt(data_->surf, q.u, q.v);
    if (!(j > 0.0) || !std::isfinite(j)) return 0.0;
    return puv / j;
}

const std::vector<Cell>& Sampler::cells() const { return data_->cells; }

double Sampler::mass() const { return data_->totalMass; }

}  // namespace nurb_sampling
