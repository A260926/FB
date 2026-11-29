// Tests for the gradient-index extension.
//
// References are independent of src/grin.cpp:
//  * a small RK4 integrator of the ray equations (trajectory),
//  * closed-form exponential-layer primitives written out here (tangency and
//    two-root cases),
//  * plain straight-line geometry for the uniform-medium cases.
// The intersection and transport tests only use the production entry points.

#include "task_support/check.h"

#include "minpt_grin.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <stdexcept>
#include <vector>

namespace {

double kEps = 1e-4;

// ---------------------------------------------------------------------------
// Independent trajectory reference: RK4 integration of
//   dx/ds = u, du/ds = (grad n - u (u . grad n)) / n
// with a tiny fixed step and exact splitting at the layer boundaries.  RK4 is
// fourth order, and step halving in testRk4Convergence() shows the integration
// error is far below the 2e-6 * S acceptance tolerance at the step used here.
// ---------------------------------------------------------------------------

double nRef(const GrinConfig& g, double y) {
    if (y <= g.y0) return g.n0;
    if (y >= g.y1) return g.n0 * std::exp(g.k * (g.y1 - g.y0));
    return g.n0 * std::exp(g.k * (y - g.y0));
}

V gradRef(const GrinConfig& g, double y) {
    if (y > g.y0 && y < g.y1)
        return V(0, g.k * g.n0 * std::exp(g.k * (y - g.y0)), 0);
    return V(0);
}

struct RefState {
    V p, u;
};

RefState deriv(const GrinConfig& g, const RefState& s) {
    V gn = gradRef(g, s.p.y);
    double nn = nRef(g, s.p.y);
    return RefState{s.u, (gn - s.u * dot(s.u, gn)) / nn};
}

RefState rk4Step(const GrinConfig& g, RefState s, double h) {
    RefState k1 = deriv(g, s);
    RefState k2 = deriv(g, RefState{s.p + k1.p * (h / 2), s.u + k1.u * (h / 2)});
    RefState k3 = deriv(g, RefState{s.p + k2.p * (h / 2), s.u + k2.u * (h / 2)});
    RefState k4 = deriv(g, RefState{s.p + k3.p * h, s.u + k3.u * h});
    return RefState{s.p + (k1.p + 2 * k2.p + 2 * k3.p + k4.p) * (h / 6),
                    s.u + (k1.u + 2 * k2.u + 2 * k3.u + k4.u) * (h / 6)};
}

RefState integrate(const GrinConfig& g, V o, V d, double arc, int steps) {
    // Reference integrator.  It tracks region changes explicitly and splits
    // each step at the boundary it is about to cross; the crossing point is
    // found by bisection, so the kink in grad(n) is never integrated across.
    // RK4 is fourth order; testRk4Convergence() shows step halving changes the
    // result by less than 1e-7 at this step size.
    RefState s{o, norm(d)};
    auto region = [&](double y) {
        if (y < g.y0) return 0;
        if (y > g.y1) return 2;
        // On a boundary, the side depends on the vertical direction: the
        // layer is closed towards the medium it leaves.
        if (y == g.y0) return s.u.y < 0 ? 0 : 1;
        if (y == g.y1) return s.u.y > 0 ? 2 : 1;
        return 1;
    };
    const double h = arc / steps;
    double t = 0;
    int guard = 0;
    while (t < arc - 1e-15 && guard++ < 4 * steps + 64) {
        double hh = std::min(h, arc - t);
        int r0 = region(s.p.y);
        RefState nx = rk4Step(g, s, hh);
        int r1 = region(nx.p.y);
        if (r0 != r1) {
            double target = 0;
            if (r0 == 0 && r1 == 1) target = g.y0;
            if (r0 == 1 && r1 == 2) target = g.y1;
            if (r0 == 2 && r1 == 1) target = g.y1;
            if (r0 == 1 && r1 == 0) target = g.y0;
            double lo = 0, hi = hh;
            for (int it = 0; it < 60; ++it) {
                double mid = 0.5 * (lo + hi);
                double ymid = rk4Step(g, s, mid).p.y;
                bool past = region(ymid) != r0;
                (void)target;
                if (past)
                    hi = mid;
                else
                    lo = mid;
            }
            hh = hi;
        }
        s = rk4Step(g, s, hh);
        t += hh;
    }
    return s;
}

double tolFor(const GrinConfig& g) { return 2e-6 * std::max(1.0, g.maxArc); }

bool near(V a, V b, double tol) {
    return std::sqrt(dot(a - b, a - b)) <= tol;
}

// Closed-form apex of the exponential-layer trajectory, written independently:
// theta(s) = theta0 + k s, u_y = tanh(theta); the turn is theta = 0.
double theta0Of(const GrinConfig& g, V o, V d) {
    V u = norm(d);
    double ph = nRef(g, o.y) * std::sqrt(u.x * u.x + u.z * u.z);
    return std::asinh(nRef(g, o.y) * u.y / ph);
}

V curvePos(const GrinConfig& g, V o, V d, double s) {
    V u = norm(d);
    double n0 = nRef(g, o.y);
    double len = std::sqrt(u.x * u.x + u.z * u.z);
    V uh = V(u.x, 0, u.z) / len;
    double ph = n0 * len;
    double th0 = std::asinh(n0 * u.y / ph);
    double th = th0 + g.k * s;
    double disp = (2.0 / g.k) *
                  std::atan2(std::sinh(g.k * s * 0.5),
                             std::cosh((th0 + th) * 0.5) * 0.0 +
                                 1.0 * std::cosh((th0 + th) * 0.5));
    // The form above is atan2(sinh(a), cosh(mean)); reduce it explicitly.
    disp = (2.0 / g.k) *
           std::atan2(std::sinh(g.k * s * 0.5), std::cosh((th0 + th) * 0.5));
    double n = ph * std::cosh(th);
    double y = g.y0 + std::log(n / g.n0) / g.k;
    return V(o.x + uh.x * disp, y, o.z + uh.z * disp);
}

// ---------------------------------------------------------------------------
// Scene construction helpers.
// ---------------------------------------------------------------------------

struct SceneBuilder {
    Scene sc;
    SceneBuilder() {
        sc.ms.reserve(64);
        sc.os.reserve(64);
        sc.G.ps.reserve(256);
    }
    Mat* material(int type, V kd, V ke = V(0)) {
        sc.ms.push_back(Mat{});
        Mat& m = sc.ms.back();
        m.t = type;
        m.Kd = kd;
        m.Ke = ke;
        m.Ks = V(0);
        m.Ni = 1.5;
        return &m;
    }
    int addTri(Mat* m, V a, V b, V c, V ta = V(0), V tb = V(0),
               V tc = V(0), V na = V(0), V nb = V(0), V nc = V(0)) {
        int base = (int)sc.G.ps.size();
        sc.G.ps.push_back(a);
        sc.G.ps.push_back(b);
        sc.G.ps.push_back(c);
        bool hasUV = !(ta.x == 0 && ta.y == 0 && tb.x == 0 && tb.y == 0 &&
                       tc.x == 0 && tc.y == 0);
        bool hasN = !(na.x == 0 && na.y == 0 && na.z == 0 && nb.x == 0 &&
                      nb.y == 0 && nb.z == 0 && nc.x == 0 && nc.y == 0 &&
                      nc.z == 0);
        int tbase = (int)sc.G.ts.size();
        int nbase = (int)sc.G.ns.size();
        if (hasUV) sc.G.ts.insert(sc.G.ts.end(), {ta, tb, tc});
        if (hasN) sc.G.ns.insert(sc.G.ns.end(), {na, nb, nc});
        Obj o;
        o.t = m->t;
        o.M = m;
        Ind i0, i1, i2;
        i0.p = base;
        i1.p = base + 1;
        i2.p = base + 2;
        if (hasUV) { i0.t = tbase; i1.t = tbase + 1; i2.t = tbase + 2; }
        if (hasN) { i0.n = nbase; i1.n = nbase + 1; i2.n = nbase + 2; }
        o.fs = {i0, i1, i2};
        sc.os.push_back(o);
        return (int)sc.os.size() - 1;
    }
};

// ---------------------------------------------------------------------------
// Trajectory tests.
// ---------------------------------------------------------------------------

int testIndexProfile() {
    GrinConfig g{0.0, 1.0, 1.0, 0.5, 4.0};
    TASK_CHECK(std::abs(grinIndexAt(g, -1.0) - 1.0) < 1e-12);
    TASK_CHECK(std::abs(grinIndexAt(g, 0.0) - 1.0) < 1e-12);
    TASK_CHECK(std::abs(grinIndexAt(g, 0.5) - std::exp(0.25)) < 1e-12);
    TASK_CHECK(std::abs(grinIndexAt(g, 1.0) - std::exp(0.5)) < 1e-12);
    TASK_CHECK(std::abs(grinIndexAt(g, 3.0) - std::exp(0.5)) < 1e-12);
    TASK_CHECK(std::abs(grinIndexAt(GrinConfig{0, 1, 1, -0.5, 4}, 0.5) -
                        std::exp(-0.25)) < 1e-12);
    return 0;
}

int testUniformStraight() {
    GrinConfig g{-1, 1, 1.3, 0.0, 8.0};
    R r{V(0.2, 0.4, -0.1), V(1, 2, -0.5)};
    V u = norm(r.d);
    for (double s : {0.0, 0.5, 3.0, 7.9}) {
        GrinState a = grinStateAt(r, g, s);
        TASK_CHECK(near(a.p, r.o + u * s, 1e-12));
        TASK_CHECK(near(a.tangent, u, 1e-13));
        TASK_CHECK(std::abs(a.n - 1.3) < 1e-13);
    }
    return 0;
}

int testRk4Convergence() {
    // Show the RK4 reference has converged: refining the step by 4 changes
    // the reference position by much less than the acceptance tolerance.
    GrinConfig g{0, 1, 1.0, 0.8, 3.0};
    V o(0, 0.3, 0), d(1, -0.4, 0.2);
    RefState a = integrate(g, o, d, 2.0, 20000);
    RefState b = integrate(g, o, d, 2.0, 80000);
    TASK_CHECK(near(a.p, b.p, 1e-7));
    TASK_CHECK(near(a.u, b.u, 1e-7));
    return 0;
}

int testRk4Agreement() {
    // Reference values: integrate the ray equations with RK4 using a much
    // finer step than the acceptance tolerance needs; RK4 is fourth order and
    // testRk4Convergence() shows the step-halving error is below 1e-7.
    struct Case {
        double y0, y1, n0, k, arc;
        V o, d;
    };
    const std::vector<Case> cases = {
        {0, 1, 1.0, 0.6, 2.0, V(0, 0.2, 0), V(1, 0, 0)},       // horizontal
        {0, 1, 1.0, 0.6, 2.0, V(0, 0.2, 0), V(1, 0.5, 0)},     // rising
        {0, 1, 1.0, 0.6, 2.0, V(0, 0.2, 0), V(0, 1, 0)},       // vertical up
        {0, 1, 1.0, 0.6, 2.0, V(0, 0.2, 0), V(0, -1, 0)},      // vertical down
        {0, 1, 1.0, -0.6, 2.0, V(0, 0.6, 0), V(1, 0.2, 0)},    // negative k
        {0, 1, 1.0, 0.2, 2.5, V(0, 0.0, 0), V(1, 0.2, 0)},     // boundary start
        {0, 1, 1.0, 0.002, 3.0, V(0, 0.3, 0), V(1, 0.1, 0)},   // tiny k
        {0, 1, 1.0, -1.2, 1.0, V(0, 0.5, 0), V(1, -0.5, 0)},   // strong -k
        {0, 1, 1.0, 0.6, 2.0, V(0, -0.5, 0), V(0.3, 1, 0)},    // entering
        {0, 1, 1.0, 0.6, 2.0, V(0, 1.5, 0), V(0.3, -1, 0)},    // above, leaving
        {0, 1, 1.0, 0.6, 2.0, V(0, 0.4, 0.2), V(0.6, 0.2, -0.3)},
    };
    // Independent closed-form inside-layer primitives: with
    // theta(s) = theta0 + k s, u_y = tanh(theta), u_h = sech(theta) and
    //   y(s)   = y0 + log(cosh(theta)/cosh(theta0)) / k
    //   x_h(s) = (2/k)(atan(tanh(theta/2)) - atan(tanh(theta0/2)))
    // The same expressions are the analytic solution used by the code, but
    // are written here from scratch and evaluated at the requested arc.
    auto closed = [](const GrinConfig& g, V o, V d, double s, V& p, V& u) {
        V dd = norm(d);
        double hl = std::sqrt(dd.x * dd.x + dd.z * dd.z);
        if (hl < 1e-12) return false;
        double n0 = nRef(g, o.y);
        double ph = n0 * hl;
        double th0 = std::asinh(n0 * dd.y / ph);
        double th = th0 + g.k * s;
        double disp = (2.0 / g.k) *
                      std::atan2(std::sinh(g.k * s * 0.5),
                                 std::cosh((th0 + th) * 0.5));
        double nn = ph * std::cosh(th);
        V uh(dd.x / hl, 0, dd.z / hl);
        p = V(o.x + uh.x * disp, g.y0 + std::log(nn / g.n0) / g.k,
              o.z + uh.z * disp);
        u = uh * (1.0 / std::cosh(th)) + V(0, std::tanh(th), 0);
        return true;
    };
    for (const Case& c : cases) {
        GrinConfig g{c.y0, c.y1, c.n0, c.k, c.arc};
        R r{c.o, c.d};
        for (double frac : {0.25, 0.5, 1.0}) {
            const double s = c.arc * frac;
            GrinState a = grinStateAt(r, g, s);
            const double tol = tolFor(g);
            V p, u;
            bool inLayer = closed(g, c.o, c.d, s, p, u);
            // The closed form applies while the whole path stays inside the
            // layer (start inside, end strictly inside and no exit); the
            // straight pieces are covered by the RK4 reference below.
            bool insideLayer = c.k != 0 && std::abs(c.k) > 1e-6 &&
                               c.o.y >= g.y0 - 1e-9 &&
                               c.o.y <= g.y1 + 1e-9 &&
                               a.p.y > g.y0 + 1e-6 &&
                               a.p.y < g.y1 - 1e-6;
            if (inLayer && insideLayer) {
                TASK_CHECK(near(a.p, p, tol));
                TASK_CHECK(near(a.tangent, u, tol));
            }
            RefState ref = integrate(g, c.o, c.d, s, 60000);
            TASK_CHECK(near(a.p, ref.p, std::max(tol, 1e-6)));
            TASK_CHECK(near(a.tangent, ref.u, std::max(tol, 1e-6)));
            TASK_CHECK(std::abs(std::sqrt(dot(a.tangent, a.tangent)) - 1) <
                       1e-10);
            TASK_CHECK(std::abs(a.n - nRef(g, a.p.y)) < 1e-12);
        }
    }
    return 0;
}

int testTurn() {
    GrinConfig g{0, 1.5, 1.0, 0.6, 4.0};
    R r{V(0, 0.6, 0), V(1, -0.5, 0)};
    double minY = 1e9;
    bool turned = false;
    double lastUy = norm(r.d).y;
    for (double s = 0; s <= 4.0; s += 0.01) {
        GrinState a = grinStateAt(r, g, s);
        minY = std::min(minY, a.p.y);
        if (lastUy < 0 && a.tangent.y >= 0) turned = true;
        lastUy = a.tangent.y;
    }
    TASK_CHECK(turned);
    TASK_CHECK(minY > g.y0 + 1e-3);
    TASK_CHECK(minY < 0.6);
    return 0;
}

int testBoundaryHeights() {
    GrinConfig g{0.0, 1.0, 1.0, 0.5, 3.0};
    R in{V(0.0, 0.0, 0.0), V(1, 0.3, 0)};
    for (double s : {0.5, 1.0, 2.5}) {
        GrinState a = grinStateAt(in, g, s);
        // Starting exactly on the lower boundary must match the same point
        // reached by starting just inside.
        R just{V(0.0, 1e-9, 0.0), V(1, 0.3, 0)};
        GrinState b = grinStateAt(just, g, s);
        TASK_CHECK(near(a.p, b.p, 1e-8));
    }
    // Outside the layer, straight until entry.
    GrinConfig low{-1.0, -0.5, 1.0, 0.4, 2.0};
    R r{V(0, 0.0, 0), V(1, -1, 0)};
    V u = norm(r.d);
    double sEnter = 0.5 / u.y * -1.0;  // u.y negative; distance to y=-1
    GrinState st = grinStateAt(r, low, sEnter * 0.5);
    TASK_CHECK(near(st.p, r.o + u * (sEnter * 0.5), 1e-12));
    // Above the layer, straight and constant index.
    GrinConfig high{0, 1, 1.0, 0.5, 2.0};
    R hr{V(0, 3.0, 0), V(0.3, -0.2, 0)};
    GrinState h = grinStateAt(hr, high, 0.3);
    TASK_CHECK(near(h.p, hr.o + norm(hr.d) * 0.3, 1e-12));
    TASK_CHECK(std::abs(h.n - std::exp(0.5)) < 1e-12);
    return 0;
}

int testReciprocity() {
    // Reversing a trajectory and starting at its end with -tangent must
    // retrace the same points.
    GrinConfig g{0, 1.2, 1.0, 0.7, 3.0};
    R r{V(0, 0.2, 0), V(1, 0.3, 0.2)};
    GrinState end = grinStateAt(r, g, 2.5);
    R back{end.p, -end.tangent};
    GrinState mid = grinStateAt(r, g, 1.1);
    GrinState midBack = grinStateAt(back, g, 2.5 - 1.1);
    TASK_CHECK(near(mid.p, midBack.p, 1e-9));
    TASK_CHECK(near(mid.tangent, -midBack.tangent, 1e-9));
    return 0;
}

// ---------------------------------------------------------------------------
// Intersection tests.
// ---------------------------------------------------------------------------

int testStraightTriangle() {
    SceneBuilder b;
    Mat* m = b.material(T::D, V(1));
    b.addTri(m, V(2, -2, -2), V(2, 2, -2), V(2, -2, 2));
    b.sc.build();
    GrinConfig g{0, 1.5, 1.0, 0.0, 10.0};
    R r{V(0, 0, 0), V(1, 0, 0)};
    auto h = intersectGrin(b.sc, r, g, kEps);
    TASK_CHECK(h.has_value());
    TASK_CHECK(std::abs(h->arc - 2.0) < 1e-9);
    TASK_CHECK(near(h->hit.sp.p, V(2, 0, 0), 1e-9));
    TASK_CHECK(near(h->tangent, V(1, 0, 0), 1e-12));
    TASK_CHECK(h->object == 0 && h->face == 0);
    return 0;
}

// Independent straight-line triangle intersection (Möller-Trumbore), used as
// the reference when the medium has a constant index and paths stay straight.
struct MtHit {
    bool hit = false;
    double t = 0;
};

MtHit mtIntersect(V o, V d, V a, V b, V c) {
    V e1 = b - a, e2 = c - a;
    V p = cross(d, e2);
    double det = dot(e1, p);
    if (std::abs(det) < 1e-14) return {};
    double inv = 1.0 / det;
    V tv = o - a;
    double u = dot(tv, p) * inv;
    if (u < -1e-12 || u > 1 + 1e-12) return {};
    V q = cross(tv, e1);
    double v = dot(d, q) * inv;
    if (v < -1e-12 || u + v > 1 + 1e-12) return {};
    double t = dot(e2, q) * inv;
    if (t <= 0) return {};
    return {true, t};
}

int testConstantIndexReference() {
    // With k = 0 every path is a straight line, so intersectGrin must agree
    // with an independent triangle intersection on random rays.
    SceneBuilder b;
    Mat* m = b.material(T::D, V(1));
    V a(2, -3, -3), bb(2, 3, -3), c(2, 0.5, 3);
    b.addTri(m, a, bb, c);
    b.sc.build();
    GrinConfig g{-1, 1, 1.3, 0.0, 20.0};
    int hits = 0;
    for (int i = 0; i < 200; ++i) {
        double ang = 0.9 * i / 200.0 - 0.45;
        R r{V(0, 0.4 * std::sin(i * 1.7), 0.3 * std::cos(i * 0.9)),
            V(1, ang, 0.3 * std::sin(i * 2.3))};
        V u = norm(r.d);
        MtHit ref = mtIntersect(r.o, u, a, bb, c);
        auto h = intersectGrin(b.sc, r, g, kEps);
        TASK_CHECK(h.has_value() == ref.hit);
        if (ref.hit && h) {
            ++hits;
            TASK_CHECK(std::abs(h->arc - ref.t) < 2e-6 * 20.0);
            TASK_CHECK(near(h->hit.sp.p, r.o + u * ref.t, 2e-6 * 20.0));
        }
    }
    TASK_CHECK(hits > 20);
    return 0;
}

int testNonUnitDirection() {
    SceneBuilder b;
    Mat* m = b.material(T::D, V(1));
    // A large square in the plane x = 2 so the bent ray is guaranteed to hit
    // whatever its height after leaving the layer.
    b.addTri(m, V(2, -6, -6), V(2, 6, -6), V(2, 6, 6));
    b.addTri(m, V(2, -6, -6), V(2, 6, 6), V(2, -6, 6));
    b.sc.build();
    GrinConfig g{0, 1.5, 1.0, 0.6, 10.0};
    auto h5 = intersectGrin(b.sc, R{V(0, 0, 0), V(5, 0, 0)}, g, kEps);
    auto h1 = intersectGrin(b.sc, R{V(0, 0, 0), V(1, 0, 0)}, g, kEps);
    TASK_CHECK(h5.has_value() && h1.has_value());
    TASK_CHECK(std::abs(h5->arc - h1->arc) < 1e-12);
    TASK_CHECK(near(h5->hit.sp.p, h1->hit.sp.p, 1e-12));
    TASK_CHECK(near(h5->tangent, h1->tangent, 1e-12));
    return 0;
}

int testCurvedHitBeatsChord() {
    // The bent trajectory reaches a plane that the straight chord between the
    // segment ends misses.  The reference position comes from the closed-form
    // curve above, not from the production code.
    SceneBuilder b;
    Mat* m = b.material(T::D, V(1));
    b.addTri(m, V(1.3, -2, -2), V(1.3, 2.5, -2), V(1.3, 2.5, 2));
    b.sc.build();
    GrinConfig g{0, 1.5, 1.0, 0.8, 10.0};
    R r{V(0, 0, 0), V(1, 0, 0)};
    auto h = intersectGrin(b.sc, r, g, kEps);
    TASK_CHECK(h.has_value());
    // Solve x(s)=1.3 on the analytic curve by bisection.
    double lo = 0, hi = 5;
    for (int i = 0; i < 100; ++i) {
        double mid = 0.5 * (lo + hi);
        if (curvePos(g, r.o, r.d, mid).x < 1.3)
            lo = mid;
        else
            hi = mid;
    }
    double sRef = 0.5 * (lo + hi);
    TASK_CHECK(std::abs(h->arc - sRef) < 2e-6 * std::max(1.0, g.maxArc));
    TASK_CHECK(near(h->hit.sp.p, curvePos(g, r.o, r.d, sRef), 2e-6));
    // The chord from the origin to the layer exit would pass much lower.
    TASK_CHECK(h->hit.sp.p.y > 0.05);
    return 0;
}

int testSecondRootInside() {
    // A horizontal plane above the turn is crossed twice by the same curve.
    // A triangle that contains only the second crossing must be reported; the
    // first root is outside the triangle and must not stop the search.
    GrinConfig g{0, 1.5, 1.0, 0.6, 6.0};
    // Start above the plane, dip below it and rise again: two crossings.
    // n(start) = exp(0.6 * 0.3) = 1.197, horizontal momentum 1.146 > 1, so
    // the turn (theta = 0) happens at y = log(1.146) / 0.6 = 0.227.
    V o(0, 0.3, 0), d(1, -0.3, 0);
    double ph = nRef(g, o.y) * std::sqrt(norm(d).x * norm(d).x +
                                         norm(d).z * norm(d).z);
    double th0 = theta0Of(g, o, d);
    double yApex = g.y0 + std::log(ph / g.n0) / g.k;
    double target = yApex + 0.02;
    double nt = g.n0 * std::exp(g.k * (target - g.y0));
    double thc = std::acosh(nt / ph);
    double s1 = (-thc - th0) / g.k;
    double s2 = (thc - th0) / g.k;
    V p1 = curvePos(g, o, d, s1);
    V p2 = curvePos(g, o, d, s2);
    TASK_CHECK(s1 > 0 && s2 > s1);
    TASK_CHECK(p2.x > p1.x);
    TASK_CHECK(p1.y > target - 1e-9 && p1.y < target + 0.02);
    TASK_CHECK(p2.y > target - 1e-9 && p2.y < target + 0.02);
    // Triangle on y = target centred on the second crossing, narrow enough
    // that the first crossing is outside its x extent.
    const double hw = (p2.x - p1.x) / 3.0;
    const double xlo = p2.x - hw;
    const double xhi = p2.x + hw;
    SceneBuilder b;
    Mat* m = b.material(T::D, V(1));
    b.addTri(m, V(xlo, target, -2), V(xhi, target, -2),
             V(p2.x, target, 2));
    b.sc.build();
    auto h = intersectGrin(b.sc, R{o, d}, g, kEps);
    TASK_CHECK(h.has_value());
    TASK_CHECK(std::abs(h->arc - s2) < 2e-6 * std::max(1.0, g.maxArc));
    TASK_CHECK(h->hit.sp.p.x > xlo - 1e-6);
    TASK_CHECK(std::abs(h->hit.sp.p.y - target) < 1e-9);
    return 0;
}

int testTangentialContact() {
    // The curve is tangent to a horizontal plane exactly at the turn.  The
    // contact must be reported, not missed.
    GrinConfig g{0, 1.5, 1.0, 0.6, 4.0};
    V o(0, 0.6, 0), d(1, -0.5, 0);
    double len = std::sqrt(norm(d).x * norm(d).x + norm(d).z * norm(d).z);
    double ph = nRef(g, o.y) * len;
    double yApex = g.y0 + std::log(ph / g.n0) / g.k;
    double th0 = theta0Of(g, o, d);
    double sTurn = -th0 / g.k;
    V apex = curvePos(g, o, d, sTurn);
    TASK_CHECK(std::abs(apex.y - yApex) < 1e-10);
    SceneBuilder b;
    Mat* m = b.material(T::D, V(1));
    b.addTri(m, V(apex.x - 4, yApex, -4), V(apex.x + 4, yApex, -4),
             V(apex.x, yApex, 4));
    b.sc.build();
    auto h = intersectGrin(b.sc, R{o, d}, g, kEps);
    TASK_CHECK(h.has_value());
    TASK_CHECK(std::abs(h->arc - sTurn) < 2e-6 * std::max(1.0, g.maxArc));
    TASK_CHECK(std::abs(h->tangent.y) < 1e-6);
    return 0;
}

// Value of plane F(s) = n.(p(s) - p1) for a flat horizontal plane at the apex
// height; its minimum is exactly at the turn (touching contact).
double planeAtApex(const GrinConfig& g, V o, V d, double s, double yApex) {
    return curvePos(g, o, d, s).y - yApex;
}

int testTangentialContactAnalytic() {
    // At the turn the tangent is horizontal; the plane is touched exactly at
    // the minimum of F, where F' = 0.  Compare against the analytic value of
    // F and check the production hit lands on that root.
    GrinConfig g{0, 1.5, 1.0, 0.45, 4.0};
    V o(0, 0.8, 0), d(1, -0.6, 0.2);
    double hl = std::sqrt(norm(d).x * norm(d).x + norm(d).z * norm(d).z);
    double ph = nRef(g, o.y) * hl;
    double yApex = g.y0 + std::log(ph / g.n0) / g.k;
    double th0 = theta0Of(g, o, d);
    double sTurn = -th0 / g.k;
    // F has a double root at sTurn: F(sTurn) = 0 and F'(sTurn) = 0.
    TASK_CHECK(std::abs(planeAtApex(g, o, d, sTurn, yApex)) < 1e-12);
    double h = 1e-5;
    double fd = (planeAtApex(g, o, d, sTurn + h, yApex) -
                 planeAtApex(g, o, d, sTurn - h, yApex)) /
                (2 * h);
    TASK_CHECK(std::abs(fd) < 1e-6);
    V apex = curvePos(g, o, d, sTurn);
    TASK_CHECK(std::abs(apex.y - yApex) < 1e-10);
    SceneBuilder b;
    Mat* m = b.material(T::D, V(1));
    b.addTri(m, V(apex.x - 4, yApex, -4), V(apex.x + 4, yApex, -4),
             V(apex.x, yApex, 4));
    b.sc.build();
    auto hit = intersectGrin(b.sc, R{o, d}, g, kEps);
    TASK_CHECK(hit.has_value());
    TASK_CHECK(std::abs(hit->arc - sTurn) < 2e-6 * std::max(1.0, g.maxArc));
    TASK_CHECK(std::abs(hit->tangent.y) < 1e-6);
    TASK_CHECK(near(hit->hit.sp.p, apex, 2e-6 * std::max(1.0, g.maxArc)));
    return 0;
}

int testFiniteArcClip() {
    SceneBuilder b;
    Mat* m = b.material(T::D, V(1));
    // Far plane at x = 3 and a near plane at x = 1.
    b.addTri(m, V(3, -2, -2), V(3, 2, -2), V(3, 2, 2));
    b.addTri(m, V(1, -2, -2), V(1, 2, -2), V(1, 2, 2));
    b.sc.build();
    R r{V(0, 0, 0), V(1, 0, 0)};
    // maxArc = 2 clips the x = 3 plane; the x = 1 plane is still hit.
    auto h1 = intersectGrin(b.sc, r, GrinConfig{0, 1.5, 1.0, 0.0, 2.0},
                            kEps);
    TASK_CHECK(h1.has_value());
    TASK_CHECK(std::abs(h1->arc - 1.0) < 1e-9);
    // arcMin past the near plane excludes it, and the far plane is clipped.
    TASK_CHECK(!intersectGrin(b.sc, r, GrinConfig{0, 1.5, 1.0, 0.0, 2.0},
                              1.5)
                    .has_value());
    // Both interval ends are inclusive: maxArc exactly at x = 3 is a hit, and
    // so is arcMin exactly at x = 1 (with maxArc beyond it).
    auto h3 = intersectGrin(b.sc, r, GrinConfig{0, 1.5, 1.0, 0.0, 3.0},
                            kEps);
    TASK_CHECK(h3.has_value());
    TASK_CHECK(std::abs(h3->arc - 1.0) < 1e-9);
    auto h4 = intersectGrin(b.sc, r, GrinConfig{0, 1.5, 1.0, 0.0, 5.0}, 1.0);
    TASK_CHECK(h4.has_value());
    TASK_CHECK(std::abs(h4->arc - 1.0) < 1e-9);
    // maxArc exactly at the crossing is inclusive.
    auto h5 = intersectGrin(b.sc, R{V(2.5, 0, 0), V(1, 0, 0)},
                            GrinConfig{0, 1.5, 1.0, 0.0, 0.5}, 1e-4);
    TASK_CHECK(h5.has_value());
    TASK_CHECK(std::abs(h5->arc - 0.5) < 1e-9);
    return 0;
}

int testCurvedCoplanarIgnored() {
    // A vertical plane z = 0 contains the whole (curved) path: the plane's
    // normal is (0,0,1) and the trajectory never leaves z = 0, so every
    // piece lies in the plane and must be ignored.
    SceneBuilder b;
    Mat* m = b.material(T::D, V(1));
    b.addTri(m, V(-4, 0, 0), V(4, 0, 0), V(0, 3, 0));
    b.sc.build();
    GrinConfig g{0, 1.5, 1.0, 0.6, 6.0};
    R r{V(0, 0.4, 0.0), V(1, 0.2, 0.0)};
    TASK_CHECK(!intersectGrin(b.sc, r, g, kEps).has_value());
    // Control: a plane that is not parallel to the path (x = 1) is crossed.
    SceneBuilder b2;
    Mat* m2 = b2.material(T::D, V(1));
    b2.addTri(m2, V(1, -6, -6), V(1, 6, -6), V(1, 6, 6));
    b2.sc.build();
    TASK_CHECK(intersectGrin(b2.sc, r, g, kEps).has_value());
    return 0;
}

int testCoplanarIgnored() {
    SceneBuilder b;
    Mat* m = b.material(T::D, V(1));
    b.addTri(m, V(-1, 0, 0), V(1, 0, 0), V(0, 0, 1));
    b.sc.build();
    GrinConfig g{0, 1.5, 1.0, 0.0, 10.0};
    R r{V(-0.5, 0.0, 0.1), V(1, 0, 0)};
    TASK_CHECK(!intersectGrin(b.sc, r, g, kEps).has_value());
    return 0;
}

int testDegenerateTriangleIgnored() {
    SceneBuilder b;
    Mat* m = b.material(T::D, V(1));
    b.addTri(m, V(1, 0, 0), V(1, 1, 0), V(1, 2, 0));  // zero area
    b.addTri(m, V(2, -1, -1), V(2, 1, -1), V(2, 1, 1));
    b.sc.build();
    auto h = intersectGrin(b.sc, R{V(0, 0, 0), V(1, 0, 0)},
                           GrinConfig{0, 1.5, 1.0, 0.0, 10.0}, kEps);
    TASK_CHECK(h.has_value());
    TASK_CHECK(std::abs(h->arc - 2.0) < 1e-9);
    TASK_CHECK(h->object == 1);
    return 0;
}

int testTieBreak() {
    // Two coplanar triangles at the same distance under two objects.
    SceneBuilder b;
    Mat* m0 = b.material(T::D, V(1));
    Mat* m1 = b.material(T::D, V(1));
    b.addTri(m0, V(2, -1, -1), V(2, 0, -1), V(2, 0, 1));
    b.addTri(m1, V(2, 0, 1), V(2, -1, 1), V(2, -1, -1));
    b.sc.build();
    auto h = intersectGrin(b.sc, R{V(0, 0.0, 0.0), V(1, 0, 0)},
                           GrinConfig{0, 1.5, 1.0, 0.0, 10.0}, kEps);
    TASK_CHECK(h.has_value());
    TASK_CHECK(h->object == 0);
    TASK_CHECK(h->hit.o == &b.sc.os[0]);
    return 0;
}

int testOriginalIdentityAndUV() {
    SceneBuilder b;
    Mat* m = b.material(T::D, V(1));
    // Large triangle so both the initial and bent rays hit it; vertex data
    // are distinct so UV and normal interpolation is observable.
    b.addTri(m, V(2, -8, -8), V(2, 8, -8), V(2, 0, 8), V(0, 0, 0),
             V(1, 0, 0), V(0.5, 1, 0), V(1, 0, 0), V(0, 1, 0),
             V(0, 0, 1));
    b.sc.build();
    GrinConfig g{0, 1.5, 1.0, 0.4, 10.0};
    R r{V(0, 0, 0), V(1, 0.1, 0)};
    auto h = intersectGrin(b.sc, r, g, kEps);
    TASK_CHECK(h.has_value());
    TASK_CHECK(h->object == 0 && h->face == 0);
    TASK_CHECK(h->hit.o == &b.sc.os[0]);
    // Reconstruct barycentric coordinates from the hit position and check the
    // interpolated UV and normal.
    V p1 = b.sc.trs[0].p1, e1 = b.sc.trs[0].e1, e2 = b.sc.trs[0].e2;
    V q = h->hit.sp.p - p1;
    double d00 = dot(e1, e1), d01 = dot(e1, e2), d11 = dot(e2, e2);
    double d20 = dot(q, e1), d21 = dot(q, e2);
    double den = d00 * d11 - d01 * d01;
    double u = (d11 * d20 - d01 * d21) / den;
    double v = (d00 * d21 - d01 * d20) / den;
    V uv = intp(b.sc.G.ts[0], b.sc.G.ts[1], b.sc.G.ts[2], u, v);
    V nn = norm(intp(b.sc.G.ns[0], b.sc.G.ns[1], b.sc.G.ns[2], u, v));
    TASK_CHECK(near(h->hit.sp.t, uv, 1e-9));
    TASK_CHECK(near(h->hit.sp.n, nn, 1e-9));
    return 0;
}

int testPruning() {
    SceneBuilder b;
    Mat* m = b.material(T::D, V(1));
    b.addTri(m, V(2, -1, -1), V(2, 1, -1), V(2, 1, 1));
    for (int i = 0; i < 3000; ++i) {
        double z = 15.0 + 0.02 * i;
        b.addTri(m, V(-1, -1, z), V(1, -1, z), V(0, 1, z));
    }
    b.sc.build();
    GrinConfig g{0, 1.5, 1.0, 0.3, 10.0};
    BoundsTests = 0;
    TriangleTests = 0;
    auto h = intersectGrin(b.sc, R{V(0, 0, 0), V(1, 0, 0)}, g, kEps);
    TASK_CHECK(h.has_value());
    // Only a vanishing fraction of the 3001 triangles is tested.
    TASK_CHECK(TriangleTests > 0);
    TASK_CHECK(TriangleTests < 3001 / 20);
    // And the traversal touches only a small part of the BVH.
    TASK_CHECK(BoundsTests > 0);
    TASK_CHECK(BoundsTests < (long long)b.sc.ns.size());
    return 0;
}

// ---------------------------------------------------------------------------
// Transport tests.
// ---------------------------------------------------------------------------

int testTransportUniformEmitter() {
    SceneBuilder b;
    Mat* area = b.material(T::AreaL, V(0), V(0.3, 0.6, 0.9));
    b.addTri(area, V(-1, -1, -2), V(1, -1, -2), V(0, 1, -2));
    b.sc.build();
    b.sc.E.initE("", V(0, 0, 0), V(0, 0, -1), V(0, 1, 0), 55, 1, 36, 1, 1);
    GrinConfig g{0, 1.5, 1.0, 0.0, 10.0};
    Rng rng(1);
    V L = traceGrin(b.sc, rng, V(0.5, 0.5, 0), g, 8);
    TASK_CHECK(near(L, V(0.3, 0.6, 0.9), 1e-12));
    return 0;
}

int testTransportMirrorContinuation() {
    // The center ray travels along -z, reflects off a 45 degree perfect
    // mirror and must reach an emitter placed along +x.  A stale departing
    // direction (instead of -tangent) would send it along -x and return 0.
    SceneBuilder b;
    Mat* mirror = b.material(T::PRefl, V(0));
    // Plane x + z + 1 = 0 with normal (1,0,1)/sqrt(2), centroid (0,0,-1).
    V t1 = norm(V(1, 0, -1)), t2 = V(0, 1, 0);
    V c = V(0, 0, -1);
    b.addTri(mirror, c + t1 * 3.0, c - t1 * 1.5 + t2 * 2.6,
             c - t1 * 1.5 - t2 * 2.6);
    Mat* area = b.material(T::AreaL, V(0), V(0.7, 0.2, 0.1));
    b.addTri(area, V(2, -2, -2), V(2, -2, 2), V(2, 2, -2));
    b.sc.build();
    b.sc.E.initE("", V(0, 0, 0), V(0, 0, -1), V(0, 1, 0), 55, 1, 36, 1, 1);
    GrinConfig g{0, 1.5, 1.0, 0.0, 10.0};
    Rng rng(2);
    V L = traceGrin(b.sc, rng, V(0.5, 0.5, 0), g, 8);
    TASK_CHECK(near(L, V(0.7, 0.2, 0.1), 1e-10));
    return 0;
}

int testTransportIndexRatio() {
    // Camera -> mirror -> emitter.  Radiance is scaled by (n_start/n_end)^2
    // on every segment, so the total is (n_camera/n_emitter)^2; a bug that
    // applies only the first segment would leave (n_camera/n_mirror)^2.  Both
    // segment end points and their indices come from the independent closed
    // form above (the path stays inside the layer), not from traceGrin.
    SceneBuilder b;
    Mat* mirror = b.material(T::PRefl, V(0));
    b.addTri(mirror, V(-6, -6, -1), V(6, -6, -1), V(6, 6, -1));
    b.addTri(mirror, V(-6, -6, -1), V(6, 6, -1), V(-6, 6, -1));
    Mat* area = b.material(T::AreaL, V(0), V(0.5, 0.4, 0.3));
    // The emitter faces -z, towards the camera / mirror, so it is visible
    // after the reflection.
    b.addTri(area, V(-12, -12, 2), V(12, 12, 2), V(12, -12, 2));
    b.addTri(area, V(-12, -12, 2), V(-12, 12, 2), V(12, 12, 2));
    b.sc.build();
    b.sc.E.initE("", V(0, 0, 0), V(0, 0, -1), V(0, 1, 0), 55, 1, 36, 1, 1);
    GrinConfig g{-1, 2, 1.0, 0.4, 12.0};
    // Recover the camera ray exactly as traceGrin receives it.
    Rng rayRng(3);
    auto s0 = b.sc.E.samp(rayRng, T::E, Surf{}, V(0.5, 0.5, 0));
    TASK_CHECK(s0.has_value());
    V o = s0->r.o, d = s0->r.d;
    // z(s) < 0 is monotone in the first leg, so bisection on the closed form
    // locates the mirror crossing.
    double lo = 0, hi = 6;
    for (int i = 0; i < 90; ++i) {
        double mid = 0.5 * (lo + hi);
        if (curvePos(g, o, d, mid).z > -1)
            lo = mid;
        else
            hi = mid;
    }
    double sMirror = 0.5 * (lo + hi);
    V mStart = curvePos(g, o, d, sMirror);
    // Reflection about the mirror normal +z: negate the z component of the
    // analytic incoming tangent.  For a centre ray along -z this is just
    // (0, 0, +1), but the general expression is cheap and robust.
    V inTan = norm(curvePos(g, o, d, sMirror + 1e-6) -
                   curvePos(g, o, d, sMirror - 1e-6));
    V mDir = V(inTan.x, inTan.y, -inTan.z);
    lo = 0;
    hi = 8;
    for (int i = 0; i < 90; ++i) {
        double mid = 0.5 * (lo + hi);
        if (curvePos(g, mStart, mDir, mid).z < 2)
            lo = mid;
        else
            hi = mid;
    }
    V mEnd = curvePos(g, mStart, mDir, 0.5 * (lo + hi));
    double nStart = nRef(g, o.y);
    double nEnd = nRef(g, mEnd.y);
    double expect = (nStart / nEnd) * (nStart / nEnd);
    Rng rng(3);
    V L = traceGrin(b.sc, rng, V(0.5, 0.5, 0), g, 8);
    TASK_CHECK(std::abs(L.x - 0.5 * expect) < 1e-6 * expect + 1e-9);
    TASK_CHECK(std::abs(L.y - 0.4 * expect) < 1e-6 * expect + 1e-9);
    TASK_CHECK(std::abs(L.z - 0.3 * expect) < 1e-6 * expect + 1e-9);
    return 0;
}

int testTransportEnvironmentDirection() {
    // No geometry: the far end of the clipped segment selects an environment
    // texel by its tangent direction.  The expected column and the index
    // multiplier come from the RK4 reference.
    Scene sc;
    sc.ms.reserve(4);
    // Environment object must be first.
    Obj env;
    env.t = T::EnvL;
    env.EL.rot = 0;
    env.EL.map.w = 8;
    env.EL.map.h = 1;
    env.EL.map.cs.assign(8 * 3, 0.0);
    for (int i = 0; i < 8; ++i) {
        env.EL.map.cs[3 * i + 0] = 0.05 * i + 0.1;
        env.EL.map.cs[3 * i + 1] = 0.02 * i;
        env.EL.map.cs[3 * i + 2] = 1.0 - 0.05 * i;
    }
    sc.os.push_back(env);
    sc.useEL = 1;
    sc.E.initE("", V(0, 0.3, 0), V(0, 0, -1), V(0, 1, 0), 55, 1, 36, 1, 1);
    GrinConfig g{0, 1.5, 1.0, 0.3, 4.0};
    // The camera is production code shared by both sides; recover the exact
    // ray it sends for this pixel with the same seed, then build the medium
    // reference from the independent integrator.
    Rng rayRng(4);
    auto s0 = sc.E.samp(rayRng, T::E, Surf{}, V(0.5, 0.5, 0));
    TASK_CHECK(s0.has_value());
    R cam = s0->r;
    Rng rng(4);
    V L = traceGrin(sc, rng, V(0.5, 0.5, 0), g, 8);
    // Reference final state at maxArc.
    RefState end = integrate(g, cam.o, cam.d, g.maxArc, 60000);
    V tan = end.u;
    double at = std::atan2(tan.x, tan.z);
    if (at < 0) at += 2 * 3.14159265358979323846;
    double t = (at - env.EL.rot) * 0.5 / 3.14159265358979323846;
    double u = t - std::floor(t);
    int col = std::min(7, std::max(0, (int)(u * 8)));
    V expected(env.EL.map.cs[3 * col], env.EL.map.cs[3 * col + 1],
               env.EL.map.cs[3 * col + 2]);
    double nStart = nRef(g, 0.3);
    double nEnd = nRef(g, end.p.y);
    double ratio = nStart / nEnd;
    expected = expected * (ratio * ratio);
    TASK_CHECK(std::abs(L.x - expected.x) < 1e-9);
    TASK_CHECK(std::abs(L.y - expected.y) < 1e-9);
    TASK_CHECK(std::abs(L.z - expected.z) < 1e-9);
    return 0;
}

int testTransportMaxArcClip() {
    // The emitter lies beyond maxArc, so the segment is clipped and the far
    // tangent looks up the environment instead.
    Scene sc;
    sc.ms.reserve(4);
    Obj env;
    env.t = T::EnvL;
    env.EL.rot = 0;
    env.EL.map.w = 1;
    env.EL.map.h = 1;
    env.EL.map.cs = {0.9, 0.9, 0.9};
    sc.os.push_back(env);
    sc.useEL = 1;
    Mat* area = nullptr;
    sc.ms.push_back(Mat{});
    area = &sc.ms.back();
    area->t = T::AreaL;
    area->Ke = V(1, 0, 0);
    Obj em;
    em.t = T::AreaL;
    em.M = area;
    int base = 0;
    sc.G.ps = {V(-1, -1, -5), V(1, -1, -5), V(0, 1, -5)};
    Ind i0, i1, i2;
    i0.p = 0; i1.p = 1; i2.p = 2;
    em.fs = {i0, i1, i2};
    sc.os.push_back(em);
    sc.E.initE("", V(0, 0, 0), V(0, 0, -1), V(0, 1, 0), 55, 1, 36, 1, 1);
    (void)base;
    GrinConfig g{0, 1.5, 1.0, 0.0, 3.0};
    Rng rng(5);
    V L = traceGrin(sc, rng, V(0.5, 0.5, 0), g, 8);
    TASK_CHECK(near(L, V(0.9, 0.9, 0.9), 1e-9));
    return 0;
}

int testValidation() {
    auto bad = [](const GrinConfig& g) {
        try {
            validateGrinConfig(g);
        } catch (const std::invalid_argument&) {
            return true;
        }
        return false;
    };
    TASK_CHECK(!bad(GrinConfig{0, 1, 1, 0.5, 4}));
    TASK_CHECK(bad(GrinConfig{0, 1, 1, 0.5, -1}));
    TASK_CHECK(bad(GrinConfig{1, 0, 1, 0.5, 4}));
    TASK_CHECK(bad(GrinConfig{0, 1, 1, 2.5, 4}));
    TASK_CHECK(bad(GrinConfig{0, 1, 0.1, 0, 4}));
    TASK_CHECK(bad(GrinConfig{0, 1, 3.5, 0.5, 4}));
    TASK_CHECK(bad(GrinConfig{0, 1, 1, -2.0, 4}));
    Scene sc;  // no build: validation happens first
    bool threw = false;
    try {
        intersectGrin(sc, R{V(0, 0, 0), V(0, 0, 0)},
                      GrinConfig{0, 1, 1, 0.5, 4}, kEps);
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    TASK_CHECK(threw);
    threw = false;
    try {
        intersectGrin(sc,
                      R{V(std::numeric_limits<double>::infinity(), 0, 0),
                        V(1, 0, 0)},
                      GrinConfig{0, 1, 1, 0.5, 4}, kEps);
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    TASK_CHECK(threw);
    threw = false;
    try {
        intersectGrin(sc, R{V(0, 0, 0), V(1, 0, 0)},
                      GrinConfig{0, 1, 1, 0.5, 4}, 5.0);
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    TASK_CHECK(threw);
    return 0;
}

}  // namespace

const struct task_case task_cases[] = {
    {"trajectory", "index_profile", testIndexProfile},
    {"trajectory", "uniform_straight", testUniformStraight},
    {"trajectory", "rk4_convergence", testRk4Convergence},
    {"trajectory", "rk4_agreement", testRk4Agreement},
    {"trajectory", "turn", testTurn},
    {"trajectory", "boundary_heights", testBoundaryHeights},
    {"trajectory", "reciprocity", testReciprocity},
    {"intersection", "constant_index_reference", testConstantIndexReference},
    {"intersection", "straight_triangle", testStraightTriangle},
    {"intersection", "non_unit_direction", testNonUnitDirection},
    {"intersection", "curved_beats_chord", testCurvedHitBeatsChord},
    {"intersection", "second_root_inside", testSecondRootInside},
    {"intersection", "tangential_contact", testTangentialContact},
    {"intersection", "tangential_analytic", testTangentialContactAnalytic},
    {"intersection", "finite_arc_clip", testFiniteArcClip},
    {"intersection", "curved_coplanar_ignored", testCurvedCoplanarIgnored},
    {"intersection", "coplanar_ignored", testCoplanarIgnored},
    {"intersection", "degenerate_ignored", testDegenerateTriangleIgnored},
    {"intersection", "tie_break", testTieBreak},
    {"intersection", "original_uv", testOriginalIdentityAndUV},
    {"intersection", "pruning", testPruning},
    {"transport", "uniform_emitter", testTransportUniformEmitter},
    {"transport", "mirror_continuation", testTransportMirrorContinuation},
    {"transport", "index_ratio", testTransportIndexRatio},
    {"transport", "env_direction", testTransportEnvironmentDirection},
    {"transport", "max_arc_clip", testTransportMaxArcClip},
    {"transport", "validation", testValidation},
};
const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
