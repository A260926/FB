/*
 * surface_sampling.cpp - Contract tests for the direct NURBS area
 * proposal distribution.  Registered through task_support/check.h in the
 * three groups trim, measure and distribution; the test driver supplies
 * main().  All assertions go through TASK_CHECK.
 */

#include "task_support/sampling.hpp"
#include "task_support/check.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

using namespace nurb_sampling;

namespace {

constexpr double kPi = 3.14159265358979323846;

bool approx(double a, double b, double rel) {
    return std::fabs(a - b) <= rel * std::max(1.0, std::fabs(b));
}

double shoelace(const std::vector<UV>& p) {
    double a = 0.0;
    for (size_t i = 0; i < p.size(); ++i) {
        UV q = p[i], r = p[(i + 1) % p.size()];
        a += q.u * r.v - r.u * q.v;
    }
    return 0.5 * std::fabs(a);
}

/* Bilinear/planar degree-1 patch with controllable tangent scales and an
 * optional non-uniform, non-unit-width u knot vector. */
NurbSurface makePlane(double sx, double sy, bool nonUniform) {
    NurbSurface n{};
    n.numV = 2;
    n.orderV = 2;
    if (nonUniform) {
        n.numU = 4;
        n.orderU = 2;
        AllocNurb(&n, nullptr, nullptr);
        static const double ku[6] = {0.0, 0.0, 0.3, 1.7, 2.0, 2.0};
        for (int i = 0; i < 6; ++i) n.kvU[i] = ku[i];
    } else {
        n.numU = 2;
        n.orderU = 2;
        AllocNurb(&n, nullptr, nullptr);
        n.kvU[0] = n.kvU[1] = 0.0;
        n.kvU[2] = n.kvU[3] = 1.0;
    }
    n.kvV[0] = n.kvV[1] = 0.0;
    n.kvV[2] = n.kvV[3] = 1.0;
    for (long j = 0; j < n.numV; ++j)
        for (long i = 0; i < n.numU; ++i) {
            double u = n.kvU[i + 1];
            n.points[j][i] = Point4{sx * u, sy * j, 0.0, 1.0};
        }
    return n;
}

/* Rational quarter cylinder of radius r and height h, parameter u in
 * [0, pi/2], v in [0,1].  The standard rational quadratic circle with
 * weight cos(pi/4) traces the exact circular arc. */
NurbSurface makeCylinder(double r, double h) {
    NurbSurface n{};
    n.numU = 3;
    n.numV = 2;
    n.orderU = 3;
    n.orderV = 2;
    AllocNurb(&n, nullptr, nullptr);
    n.kvU[0] = n.kvU[1] = n.kvU[2] = 0.0;
    n.kvU[3] = n.kvU[4] = n.kvU[5] = kPi / 2.0;
    n.kvV[0] = n.kvV[1] = 0.0;
    n.kvV[2] = n.kvV[3] = 1.0;
    double w = std::cos(kPi / 4.0);
    double xs[3] = {r, r, 0.0}, ys[3] = {0.0, r, r}, ws[3] = {1.0, w, 1.0};
    for (long j = 0; j < 2; ++j)
        for (long i = 0; i < 3; ++i)
            n.points[j][i] = Point4{xs[i] * ws[i], ys[i] * ws[i],
                                    j * h * ws[i], ws[i]};
    return n;
}

/* Cubic (degree 3) in u times linear in v polynomial bump patch with
 * unit weights; exercises the highest supported order. */
NurbSurface makeCubic() {
    NurbSurface n{};
    n.numU = 4;
    n.numV = 2;
    n.orderU = 4;
    n.orderV = 2;
    AllocNurb(&n, nullptr, nullptr);
    for (int i = 0; i < 8; ++i) n.kvU[i] = (i < 4) ? 0.0 : 1.0;
    n.kvV[0] = n.kvV[1] = 0.0;
    n.kvV[2] = n.kvV[3] = 1.0;
    const double bump[4] = {0.0, 0.6, 0.9, 0.2};
    for (long j = 0; j < 2; ++j)
        for (long i = 0; i < 4; ++i)
            n.points[j][i] =
                Point4{i / 3.0, 2.0 * j, bump[i], 1.0};
    return n;
}

/* Cubic with an interior (multiplicity-one) knot in u: two knot cells,
 * so Bezier extraction and cross-knot-line handling are both exercised. */
NurbSurface makeCubicNonUniform() {
    NurbSurface n{};
    n.numU = 5;
    n.numV = 2;
    n.orderU = 4;
    n.orderV = 2;
    AllocNurb(&n, nullptr, nullptr);
    static const double ku[9] = {0.0, 0.0, 0.0, 0.0, 0.5,
                                 1.0, 1.0, 1.0, 1.0};
    for (int i = 0; i < 9; ++i) n.kvU[i] = ku[i];
    n.kvV[0] = n.kvV[1] = 0.0;
    n.kvV[2] = n.kvV[3] = 1.0;
    const double bump[5] = {0.0, 0.5, 0.9, 0.4, 0.1};
    for (long j = 0; j < 2; ++j)
        for (long i = 0; i < 5; ++i)
            n.points[j][i] =
                Point4{i / 4.0, 2.0 * j, bump[i], 1.0};
    return n;
}

/* Actual parameter Jacobian from central finite differences of the
 * evaluated surface points (no reuse of the sampler's own tangent code). */
double finiteDiffJacobian(const NurbSurface& n, double u, double v) {
    double uLo = n.kvU[n.orderU - 1], uHi = n.kvU[n.numU];
    double vLo = n.kvV[n.orderV - 1], vHi = n.kvV[n.numV];
    double du = 1.0e-6 * std::max(1.0, uHi - uLo);
    double dv = 1.0e-6 * std::max(1.0, vHi - vLo);
    auto P = [&](double uu, double vv) {
        uu = std::min(std::max(uu, uLo), uHi);
        vv = std::min(std::max(vv, vLo), vHi);
        Point3 p, t0, t1;
        CalcPoint(uu, vv, const_cast<NurbSurface*>(&n), &p, &t0, &t1);
        return p;
    };
    Point3 pu0 = P(u - du, v), pu1 = P(u + du, v);
    Point3 pv0 = P(u, v - dv), pv1 = P(u, v + dv);
    double sux = (pu1.x - pu0.x) / (2 * du), suy = (pu1.y - pu0.y) / (2 * du),
           suz = (pu1.z - pu0.z) / (2 * du);
    double svx = (pv1.x - pv0.x) / (2 * dv), svy = (pv1.y - pv0.y) / (2 * dv),
           svz = (pv1.z - pv0.z) / (2 * dv);
    double cx = suy * svz - suz * svy;
    double cy = suz * svx - sux * svz;
    double cz = sux * svy - suy * svx;
    return std::sqrt(cx * cx + cy * cy + cz * cz);
}

double totalUvArea(const Sampler& s) {
    double a = 0.0;
    for (const Cell& c : s.cells()) {
        double t =
            (c.uv[1].u - c.uv[0].u) * (c.uv[2].v - c.uv[0].v) -
            (c.uv[1].v - c.uv[0].v) * (c.uv[2].u - c.uv[0].u);
        a += 0.5 * std::fabs(t);
    }
    return a;
}

/* Deterministic Kronecker low-discrepancy sequence frac(k * alpha); a
 * single stream is reproducible and two streams with different irrational
 * bases give well-distributed, lattice-free (x, y) pairs. */
struct LdSeq {
    uint64_t k = 0;
    double alpha;
    explicit LdSeq(double a) : alpha(a) {}
    double next() {
        ++k;
        double z = static_cast<double>(k) * alpha;
        return z - std::floor(z);
    }
};

/* ================================================================== */
/* trim group                                                          */
/* ================================================================== */

int trim_hole_and_outside() {
    NurbSurface n = makePlane(1.0, 1.0, false);
    std::vector<UV> outer = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
    std::vector<UV> hole = {{.2, .2}, {.6, .2}, {.6, .6}, {.2, .6}};
    Sampler s(n, {outer, hole});
    double retained = shoelace(outer) - shoelace(hole);
    TASK_CHECK(approx(totalUvArea(s), retained, 1e-9));
    TASK_CHECK(approx(s.mass(), retained, 1e-9));  /* J == 1 planar */
    TASK_CHECK(s.pdf_uv(UV{.4, .4}) == 0.0);       /* hole interior */
    TASK_CHECK(s.pdf_uv(UV{.2, .4}) > 0.0);        /* hole boundary kept */
    TASK_CHECK(s.pdf_uv(UV{.1, .1}) > 0.0);        /* retained region */
    TASK_CHECK(s.pdf_uv(UV{1.5, .5}) == 0.0);      /* outside outer ring */
    TASK_CHECK(s.pdf_uv(UV{-.2, .5}) == 0.0);
    FreeNurb(&n);
    return 0;
}

int trim_concave_ring() {
    NurbSurface n = makePlane(1.0, 1.0, false);
    /* L-shaped concave outer ring (no repeated first point). */
    std::vector<UV> lshape = {{0, 0}, {1, 0}, {1, .4}, {.4, .4},
                              {.4, 1}, {0, 1}};
    Sampler s(n, {lshape});
    TASK_CHECK(approx(totalUvArea(s), shoelace(lshape), 1e-9));
    TASK_CHECK(s.pdf_uv(UV{.7, .7}) == 0.0);  /* concave notch */
    TASK_CHECK(s.pdf_uv(UV{.2, .2}) > 0.0);
    TASK_CHECK(s.pdf_uv(UV{.7, .2}) > 0.0);
    FreeNurb(&n);
    return 0;
}

int trim_orientation_independence() {
    NurbSurface n = makePlane(1.0, 1.0, false);
    std::vector<UV> ccw = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
    std::vector<UV> cw(ccw.rbegin(), ccw.rend());
    Sampler a(n, {ccw});
    Sampler b(n, {cw});
    TASK_CHECK(a.cells().size() == b.cells().size());
    TASK_CHECK(approx(a.mass(), b.mass(), 1e-12));
    FreeNurb(&n);
    return 0;
}

int trim_sliver_kept() {
    NurbSurface n = makePlane(1.0, 1.0, false);
    const double e = 1.0e-4;
    /* Thin full-width strip inside the unit domain (no area threshold). */
    std::vector<UV> strip = {{0, 0}, {1, 0}, {1, e}, {0, e}};
    Sampler s(n, {strip});
    double expect = shoelace(strip);
    TASK_CHECK(approx(totalUvArea(s), expect, 1e-7));
    for (const Cell& c : s.cells()) {
        TASK_CHECK(c.uv.size() == 3);
        double t = (c.uv[1].u - c.uv[0].u) * (c.uv[2].v - c.uv[0].v) -
                   (c.uv[1].v - c.uv[0].v) * (c.uv[2].u - c.uv[0].u);
        TASK_CHECK(0.5 * std::fabs(t) > 0.0);
    }
    FreeNurb(&n);
    return 0;
}

int trim_shared_edge_min_index() {
    NurbSurface n = makePlane(1.0, 1.0, false);
    Sampler s(n, {{{0, 0}, {1, 0}, {1, 1}, {0, 1}}});
    TASK_CHECK(s.cells().size() >= 2);
    /* Pick an interior vertex shared by multiple cells. */
    UV q{0.5, 0.5};
    double p = s.pdf_uv(q);
    TASK_CHECK(p > 0.0);
    size_t owner = s.cells().size();
    for (size_t i = 0; i < s.cells().size(); ++i) {
        const auto& t = s.cells()[i].uv;
        double c0 = (t[1].u - t[0].u) * (q.v - t[0].v) -
                    (t[1].v - t[0].v) * (q.u - t[0].u);
        double c1 = (t[2].u - t[1].u) * (q.v - t[1].v) -
                    (t[2].v - t[1].v) * (q.u - t[1].u);
        double c2 = (t[0].u - t[2].u) * (q.v - t[2].v) -
                    (t[0].v - t[2].v) * (q.u - t[2].u);
        if (c0 >= -1e-9 && c1 >= -1e-9 && c2 >= -1e-9) owner = std::min(owner, i);
    }
    TASK_CHECK(owner < s.cells().size());
    const Cell& c = s.cells()[owner];
    double area = 0.5 * std::fabs((c.uv[1].u - c.uv[0].u) *
                                      (c.uv[2].v - c.uv[0].v) -
                                  (c.uv[1].v - c.uv[0].v) *
                                      (c.uv[2].u - c.uv[0].u));
    TASK_CHECK(approx(p, c.mass / s.mass() / area, 1e-12));
    FreeNurb(&n);
    return 0;
}

int trim_multiple_holes() {
    NurbSurface n = makePlane(1.0, 1.0, false);
    std::vector<UV> outer = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
    std::vector<UV> h1 = {{.1, .1}, {.3, .1}, {.3, .3}, {.1, .3}};
    std::vector<UV> h2 = {{.6, .6}, {.85, .6}, {.85, .85}, {.6, .85}};
    Sampler s(n, {outer, h1, h2});
    double retained = shoelace(outer) - shoelace(h1) - shoelace(h2);
    TASK_CHECK(approx(totalUvArea(s), retained, 1e-9));
    TASK_CHECK(s.pdf_uv(UV{.2, .2}) == 0.0);  /* inside hole 1 */
    TASK_CHECK(s.pdf_uv(UV{.7, .7}) == 0.0);  /* inside hole 2 */
    TASK_CHECK(s.pdf_uv(UV{.45, .45}) > 0.0); /* between the holes */
    FreeNurb(&n);
    return 0;
}

int trim_invalid_inputs() {
    NurbSurface n = makePlane(1.0, 1.0, false);
    bool threw = false;
    /* Non-positive weight. */
    n.points[0][0].w = -1.0;
    try {
        Sampler bad(n, {{{0, 0}, {1, 0}, {1, 1}, {0, 1}}});
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    TASK_CHECK(threw);
    FreeNurb(&n);

    NurbSurface m = makePlane(1.0, 1.0, false);
    threw = false;
    try { /* ring vertex outside the domain */
        Sampler bad(m, {{{0, 0}, {2, 0}, {2, 1}, {0, 1}}});
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    TASK_CHECK(threw);

    threw = false;
    try { /* self-intersecting (figure-eight) ring */
        Sampler bad(m, {{{0, 0}, {1, 1}, {1, 0}, {0, 1}}});
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    TASK_CHECK(threw);

    threw = false;
    try { /* bad option */
        Options o;
        o.relative_spread = 0.0;
        Sampler bad(m, {{{0, 0}, {1, 0}, {1, 1}, {0, 1}}}, o);
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    TASK_CHECK(threw);
    FreeNurb(&m);

    Sampler s(makePlane(1, 1, false), {{{0, 0}, {1, 0}, {1, 1}, {0, 1}}});
    threw = false;
    try {
        s.pdf_uv(UV{std::nan(""), 0.0});
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    TASK_CHECK(threw);
    threw = false;
    try {
        s.sample(1.0, 0.5);
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    TASK_CHECK(threw);
    threw = false;
    try {
        s.sample(0.5, -0.1);
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    TASK_CHECK(threw);
    return 0;
}

/* ================================================================== */
/* measure group                                                       */
/* ================================================================== */

int measure_planar_mass_and_bounds() {
    struct Case {
        double sx, sy;
        bool nu;
        double uWidth;
    };
    Case cases[] = {{1, 1, false, 1}, {2, 3, false, 1}, {2, 3, true, 2}};
    for (const Case& tc : cases) {
        NurbSurface n = makePlane(tc.sx, tc.sy, tc.nu);
        double u0 = n.kvU[n.orderU - 1], u1 = n.kvU[n.numU];
        double v0 = n.kvV[n.orderV - 1], v1 = n.kvV[n.numV];
        Sampler s(n, {{{u0, v0}, {u1, v0}, {u1, v1}, {u0, v1}}});
        double exactArea = tc.sx * tc.sy * (u1 - u0) * (v1 - v0);
        TASK_CHECK(approx(s.mass(), exactArea, 1e-9));
        for (const Cell& c : s.cells()) {
            TASK_CHECK(c.jmin > 0.0 && c.jmax >= c.jmin);
            TASK_CHECK(c.jmax <=
                       c.jmin * (1.2 + 1e-9) + 1e-12 * (1 + c.jmax));
        }
        FreeNurb(&n);
    }
    return 0;
}

int measure_nonunit_tangent_scale() {
    NurbSurface n = makePlane(2.0, 3.0, true);
    double u0 = n.kvU[n.orderU - 1], u1 = n.kvU[n.numU];
    Sampler s(n, {{{u0, 0}, {u1, 0}, {u1, 1}, {u0, 1}}});
    Point3 p, su, sv;
    CalcPoint(1.0, 0.5, &n, &p, &su, &sv);
    TASK_CHECK(approx(su.x, 2.0, 1e-11));   /* original-parameter derivative */
    TASK_CHECK(approx(sv.y, 3.0, 1e-11));
    TASK_CHECK(approx(s.mass(), 12.0, 1e-9));
    FreeNurb(&n);
    return 0;
}

int measure_cylinder_analytic_and_brackets() {
    const double r = 2.0, h = 3.0;
    NurbSurface n = makeCylinder(r, h);
    Sampler s(n, {{{0, 0}, {kPi / 2, 0}, {kPi / 2, 1}, {0, 1}}});
    double analytic = r * h * (kPi / 2);
    /* Proposal mass is conservative but must track the true surface area. */
    TASK_CHECK(approx(s.mass(), analytic, 0.08));
    TASK_CHECK(s.mass() >= analytic * (1.0 - 1e-9));
    LdSeq lcg(0.6180339887498948);
    for (const Cell& c : s.cells()) {
        TASK_CHECK(c.jmin > 0.0);
        TASK_CHECK(c.jmax <= c.jmin * 1.2 + 1e-12 * (1 + c.jmax));
        for (int k = 0; k < 4; ++k) {
            /* Strict interior barycentric coordinates so the central
             * finite difference never straddles the domain boundary. */
            double l1 = 0.1 + 0.7 * lcg.next();
            double l2 = 0.1 + (0.8 - l1) * lcg.next();
            double l0 = 1 - l1 - l2;
            double u = l0 * c.uv[0].u + l1 * c.uv[1].u + l2 * c.uv[2].u;
            double v = l0 * c.uv[0].v + l1 * c.uv[1].v + l2 * c.uv[2].v;
            double jfd = finiteDiffJacobian(n, u, v);
            TASK_CHECK(jfd >= c.jmin * (1 - 1e-6));
            TASK_CHECK(jfd <= c.jmax * (1 + 1e-6));
        }
    }
    FreeNurb(&n);
    return 0;
}

int measure_pdf_relation() {
    NurbSurface n = makeCylinder(2.0, 3.0);
    Sampler s(n, {{{0, 0}, {kPi / 2, 0}, {kPi / 2, 1}, {0, 1}}});
    LdSeq rx(0.6180339887498948), ry(0.4142135623730951);
    for (int k = 0; k < 200; ++k) {
        Sample sm = s.sample(rx.next(), ry.next());
        double jfd = finiteDiffJacobian(n, sm.uv.u, sm.uv.v);
        TASK_CHECK(approx(sm.pdf_area, sm.pdf_uv / jfd, 1e-4));
        TASK_CHECK(approx(s.pdf_area(sm.uv), sm.pdf_area, 1e-12));
    }
    FreeNurb(&n);
    return 0;
}

int measure_cubic_patch_brackets() {
    NurbSurface n = makeCubic();
    Sampler s(n, {{{0, 0}, {1, 0}, {1, 1}, {0, 1}}});
    LdSeq rx(0.6180339887498948), ry(0.4142135623730951);
    TASK_CHECK(s.mass() > 0.0 && !s.cells().empty());
    for (const Cell& c : s.cells()) {
        TASK_CHECK(c.jmin > 0.0 && c.jmax >= c.jmin);
        TASK_CHECK(c.jmax <= c.jmin * 1.2 + 1e-12 * (1 + c.jmax));
        for (int k = 0; k < 3; ++k) {
            double l1 = 0.1 + 0.7 * rx.next();
            double l2 = 0.1 + (0.8 - l1) * ry.next();
            double l0 = 1 - l1 - l2;
            double u = l0 * c.uv[0].u + l1 * c.uv[1].u + l2 * c.uv[2].u;
            double v = l0 * c.uv[0].v + l1 * c.uv[1].v + l2 * c.uv[2].v;
            double jfd = finiteDiffJacobian(n, u, v);
            TASK_CHECK(jfd >= c.jmin * (1 - 1e-6));
            TASK_CHECK(jfd <= c.jmax * (1 + 1e-6));
        }
    }
    FreeNurb(&n);
    return 0;
}

int measure_cubic_nonuniform_brackets() {
    NurbSurface n = makeCubicNonUniform();
    Sampler s(n, {{{0, 0}, {1, 0}, {1, 1}, {0, 1}}});
    LdSeq rx(0.7548776662466927), ry(0.5698402909980532);
    TASK_CHECK(s.mass() > 0.0);
    bool leftKnotCellCovered = false, rightKnotCellCovered = false;
    for (const Cell& c : s.cells()) {
        double lo = std::min({c.uv[0].u, c.uv[1].u, c.uv[2].u});
        double hi = std::max({c.uv[0].u, c.uv[1].u, c.uv[2].u});
        /* No cell may straddle the interior knot line u = 0.5. */
        TASK_CHECK(!(lo < 0.5 - 1e-12 && hi > 0.5 + 1e-12));
        if (hi <= 0.5 + 1e-12) leftKnotCellCovered = true;
        if (lo >= 0.5 - 1e-12) rightKnotCellCovered = true;
        TASK_CHECK(c.jmin > 0.0);
        TASK_CHECK(c.jmax <= c.jmin * 1.2 + 1e-12 * (1 + c.jmax));
        double l1 = 0.2 + 0.5 * rx.next(), l2 = 0.2 * ry.next();
        double l0 = 1 - l1 - l2;
        double u = l0 * c.uv[0].u + l1 * c.uv[1].u + l2 * c.uv[2].u;
        double v = l0 * c.uv[0].v + l1 * c.uv[1].v + l2 * c.uv[2].v;
        double jfd = finiteDiffJacobian(n, u, v);
        TASK_CHECK(jfd >= c.jmin * (1 - 1e-6));
        TASK_CHECK(jfd <= c.jmax * (1 + 1e-6));
    }
    TASK_CHECK(leftKnotCellCovered && rightKnotCellCovered);
    FreeNurb(&n);
    return 0;
}

int measure_singular_surface_fails() {
    NurbSurface n{};
    n.numU = n.numV = n.orderU = n.orderV = 2;
    AllocNurb(&n, nullptr, nullptr);
    for (int i = 0; i < 4; ++i) n.kvU[i] = n.kvV[i] = i < 2 ? 0.0 : 1.0;
    /* Fully collapsed control net: Jacobian is zero everywhere. */
    for (long j = 0; j < 2; ++j)
        for (long i = 0; i < 2; ++i)
            n.points[j][i] = Point4{1.0, 1.0, 1.0, 1.0};
    bool threw = false;
    try {
        Sampler bad(n, {{{0, 0}, {1, 0}, {1, 1}, {0, 1}}});
    } catch (const std::runtime_error&) {
        threw = true;
    }
    TASK_CHECK(threw);
    FreeNurb(&n);
    return 0;
}

int measure_budget_exhaustion() {
    NurbSurface n = makeCylinder(2.0, 3.0);
    bool threw = false;
    Options tight;
    tight.relative_spread = 1.0e-6;
    tight.max_depth = 0;
    try {
        Sampler bad(n, {{{0, 0}, {kPi / 2, 0}, {kPi / 2, 1}, {0, 1}}}, tight);
    } catch (const std::runtime_error&) {
        threw = true;
    }
    TASK_CHECK(threw);

    threw = false;
    Options few;
    few.max_cells = 3;
    try {
        Sampler bad(n, {{{0, 0}, {kPi / 2, 0}, {kPi / 2, 1}, {0, 1}}}, few);
    } catch (const std::runtime_error&) {
        threw = true;
    }
    TASK_CHECK(threw);
    FreeNurb(&n);
    return 0;
}

int measure_spread_option_honored() {
    NurbSurface n = makeCylinder(2.0, 3.0);
    size_t prevCells = 0;
    double spreads[2] = {0.2, 0.05};
    for (double sp : spreads) {
        Options o;
        o.relative_spread = sp;
        o.max_cells = 200000;
        Sampler s(n, {{{0, 0}, {kPi / 2, 0}, {kPi / 2, 1}, {0, 1}}}, o);
        double worst = 0.0;
        for (const Cell& c : s.cells())
            worst = std::max(worst, c.jmax / c.jmin - 1.0);
        TASK_CHECK(worst <= sp + 1e-9);
        if (prevCells) TASK_CHECK(s.cells().size() > prevCells);
        prevCells = s.cells().size();
    }
    FreeNurb(&n);
    return 0;
}

int measure_input_release() {
    NurbSurface n = makeCylinder(1.5, 2.0);
    std::vector<std::vector<UV>> rings = {
        {{0, 0}, {kPi / 2, 0}, {kPi / 2, 1}, {0, 1}}};
    Sampler s(n, rings);
    FreeNurb(&n);
    rings.clear();
    /* All queries must keep working from the read-only snapshot. */
    Sample sm = s.sample(0.31, 0.62);
    TASK_CHECK(std::isfinite(sm.point.x) && std::isfinite(sm.normal.z));
    TASK_CHECK(s.pdf_uv(sm.uv) > 0.0);
    TASK_CHECK(s.pdf_area(sm.uv) > 0.0);
    TASK_CHECK(s.mass() > 0.0 && !s.cells().empty());
    return 0;
}

/* ================================================================== */
/* distribution group                                                  */
/* ================================================================== */

int distribution_deterministic_and_normalized() {
    NurbSurface n = makeCylinder(2.0, 3.0);
    Sampler s(n, {{{0, 0}, {kPi / 2, 0}, {kPi / 2, 1}, {0, 1}}});
    Sample a = s.sample(0.37, 0.61);
    Sample b = s.sample(0.37, 0.61);
    TASK_CHECK(a.uv.u == b.uv.u && a.uv.v == b.uv.v);
    TASK_CHECK(a.cell == b.cell);
    double nl = std::sqrt(a.normal.x * a.normal.x + a.normal.y * a.normal.y +
                          a.normal.z * a.normal.z);
    TASK_CHECK(approx(nl, 1.0, 1e-12));
    TASK_CHECK(a.pdf_uv > 0.0 && a.pdf_area > 0.0);
    FreeNurb(&n);
    return 0;
}

int distribution_pdf_integrates_to_one() {
    NurbSurface n = makePlane(1.0, 1.0, false);
    std::vector<UV> outer = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
    std::vector<UV> hole = {{.25, .25}, {.7, .25}, {.7, .7}, {.25, .7}};
    Sampler s(n, {outer, hole});
    const int G = 250;
    double step = 1.0 / G, integral = 0.0;
    for (int i = 0; i < G; ++i)
        for (int j = 0; j < G; ++j) {
            UV q{(i + 0.5) * step, (j + 0.5) * step};
            integral += s.pdf_uv(q);
        }
    integral *= step * step;
    TASK_CHECK(approx(integral, 1.0, 2e-2));
    FreeNurb(&n);
    return 0;
}

int distribution_cell_frequencies() {
    NurbSurface n = makeCylinder(2.0, 3.0);
    Sampler s(n, {{{0, 0}, {kPi / 2, 0}, {kPi / 2, 1}, {0, 1}}});
    const long N = 40000;
    std::vector<long> hits(s.cells().size(), 0);
    LdSeq rx(0.6180339887498948), ry(0.4142135623730951);
    for (long k = 0; k < N; ++k) {
        Sample sm = s.sample(rx.next(), ry.next());
        TASK_CHECK(sm.cell < s.cells().size());
        ++hits[sm.cell];
    }
    double chi = 0.0;
    size_t used = 0;
    for (size_t i = 0; i < hits.size(); ++i) {
        double p = s.cells()[i].mass / s.mass();
        if (p < 5.0e-4) continue;   /* retain only cells with ~20+ draws */
        ++used;
        double expected = N * p;
        chi += (hits[i] - expected) * (hits[i] - expected) / expected;
        TASK_CHECK(hits[i] > 0);
    }
    TASK_CHECK(used > 10);
    TASK_CHECK(chi < 1.6 * static_cast<double>(used));
    FreeNurb(&n);
    return 0;
}

int distribution_independent_area_estimate() {
    /* Importance-weighted area integral: E[1/pdf_area] over samples must
     * recover the independent geometric area reference. */
    NurbSurface cyl = makeCylinder(2.0, 3.0);
    Sampler sc(cyl, {{{0, 0}, {kPi / 2, 0}, {kPi / 2, 1}, {0, 1}}});
    const long N = 40000;
    double sumCyl = 0.0;
    LdSeq ax(0.6180339887498948), ay(0.4142135623730951);
    for (long k = 0; k < N; ++k)
        sumCyl += 1.0 / sc.sample(ax.next(), ay.next()).pdf_area;
    double areaCyl = sumCyl / N;
    TASK_CHECK(approx(areaCyl, 2.0 * 3.0 * kPi / 2, 5e-2));
    FreeNurb(&cyl);

    NurbSurface plane = makePlane(1.0, 1.0, false);
    std::vector<UV> outer = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
    std::vector<UV> hole = {{.2, .2}, {.6, .2}, {.6, .6}, {.2, .6}};
    Sampler sp(plane, {outer, hole});
    double retained = shoelace(outer) - shoelace(hole);
    double sumPlane = 0.0;
    LdSeq bx(0.7548776662466927), by(0.5698402909980532);
    for (long k = 0; k < N; ++k)
        sumPlane += 1.0 / sp.sample(bx.next(), by.next()).pdf_area;
    TASK_CHECK(approx(sumPlane / N, retained, 3e-2));
    FreeNurb(&plane);
    return 0;
}

int distribution_holes_excluded_from_samples() {
    NurbSurface n = makePlane(1.0, 1.0, false);
    std::vector<UV> outer = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
    std::vector<UV> hole = {{.3, .3}, {.7, .3}, {.7, .7}, {.3, .7}};
    Sampler s(n, {outer, hole});
    LdSeq rx(0.6180339887498948), ry(0.4142135623730951);
    for (long k = 0; k < 20000; ++k) {
        Sample sm = s.sample(rx.next(), ry.next());
        TASK_CHECK(s.pdf_uv(sm.uv) > 0.0);
        /* No sample may fall in the open hole interior. */
        bool inHole = sm.uv.u > .3 && sm.uv.u < .7 && sm.uv.v > .3 &&
                      sm.uv.v < .7;
        TASK_CHECK(!inHole);
    }
    FreeNurb(&n);
    return 0;
}

}  // namespace

const struct task_case task_cases[] = {
    {"trim", "hole_and_outside", trim_hole_and_outside},
    {"trim", "concave_ring", trim_concave_ring},
    {"trim", "orientation_independence", trim_orientation_independence},
    {"trim", "sliver_kept", trim_sliver_kept},
    {"trim", "multiple_holes", trim_multiple_holes},
    {"trim", "shared_edge_min_index", trim_shared_edge_min_index},
    {"trim", "invalid_inputs", trim_invalid_inputs},
    {"measure", "planar_mass_and_bounds", measure_planar_mass_and_bounds},
    {"measure", "nonunit_tangent_scale", measure_nonunit_tangent_scale},
    {"measure", "cylinder_analytic_and_brackets",
     measure_cylinder_analytic_and_brackets},
    {"measure", "cubic_patch_brackets", measure_cubic_patch_brackets},
    {"measure", "cubic_nonuniform_brackets",
     measure_cubic_nonuniform_brackets},
    {"measure", "pdf_relation", measure_pdf_relation},
    {"measure", "singular_surface_fails", measure_singular_surface_fails},
    {"measure", "spread_option_honored", measure_spread_option_honored},
    {"measure", "budget_exhaustion", measure_budget_exhaustion},
    {"measure", "input_release", measure_input_release},
    {"distribution", "deterministic_and_normalized",
     distribution_deterministic_and_normalized},
    {"distribution", "pdf_integrates_to_one", distribution_pdf_integrates_to_one},
    {"distribution", "cell_frequencies", distribution_cell_frequencies},
    {"distribution", "independent_area_estimate",
     distribution_independent_area_estimate},
    {"distribution", "holes_excluded_from_samples",
     distribution_holes_excluded_from_samples},
};
const size_t task_case_count =
    sizeof(task_cases) / sizeof(task_cases[0]);
