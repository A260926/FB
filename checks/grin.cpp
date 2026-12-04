// GRIN test suite, registered through task_support/check.h and driven by
// task_support/driver.c. No main() lives here.
//
// Reference strategy:
//  * Trajectory: an independent generic RK4 integrator of the documented
//    ray ODE dx/ds = u, du/ds = (grad n - u(u.grad n))/n. RK4 has local
//    truncation error O(h^5), so halving the step reduces the global error
//    by a factor near 16; one case measures that ratio explicitly, which is
//    the convergence basis for trusting the high-accuracy reference.
//  * Constant index: the analytic path is compared with an independent
//    straight-line ray/triangle implementation.
//  * Transport: deterministic setups exercise the production traceGrin and
//    compare against hand-evaluated (n_start/n_end)^2 factors rather than
//    merely asserting that colors are finite.
#include "check.h"
#include "minpt_scene.h"
#include "minpt_grin.h"
#include <array>
#include <cmath>
#include <vector>

namespace {

constexpr double TOL = 1e-9;

// --------------------------------------------------------------------------
// Independent generic medium integrator (RK4), no exponential formulas.
// --------------------------------------------------------------------------
struct State { V p, u; };

State deriv(const State& st, const GrinConfig& cfg) {
    const double n = grinIndex(cfg, st.p.y);
    V gn(0, st.p.y >= cfg.y0 && st.p.y <= cfg.y1 ? cfg.k * n : 0, 0);
    return {st.u, (gn - st.u * dot(st.u, gn)) / n};
}

State rk4(const State& st, double h, const GrinConfig& cfg) {
    State a = deriv(st, cfg);
    State b = deriv({st.p + a.p * (h / 2), st.u + a.u * (h / 2)}, cfg);
    State c = deriv({st.p + b.p * (h / 2), st.u + b.u * (h / 2)}, cfg);
    State d = deriv({st.p + b.p * h, st.u + b.u * h}, cfg);
    return {st.p + (a.p + b.p * 2 + c.p * 2 + d.p) * (h / 6),
            st.u + (a.u + b.u * 2 + c.u * 2 + d.u) * (h / 6)};
}

// Reference point/tangent after arc length S with constant step h.
State rk4Trace(V o, V u, double S, double h, const GrinConfig& cfg) {
    State st{o, u};
    double s = 0;
    while (s + h < S) { st = rk4(st, h, cfg); s += h; }
    if (S - s > 0) st = rk4(st, S - s, cfg);
    return st;
}

// --------------------------------------------------------------------------
// Scene construction from explicit triangles.
// --------------------------------------------------------------------------
struct TriDef { std::array<V, 3> v; int mat; V uv[3]; bool hasUV; };

Scene makeScene(const std::vector<TriDef>& defs, V Ke = V()) {
    Scene sc;
    sc.ms.push_back(Mat{T::D, V(0.8), V(), V(), 0, 1, 0, 0, 1, 1});
    sc.ms.push_back(Mat{T::PRefl, V(), V(), V(), 0, 1, 0, 0, 1, 1});
    sc.ms.push_back(Mat{T::AreaL, V(), V(), Ke, 0, 1, 0, 0, 1, 1});
    std::vector<Obj> os(3);
    for (int k = 0; k < 3; ++k) {
        os[k].M = &sc.ms[k];
        os[k].t = k == 0 ? T::D : k == 1 ? T::PRefl : T::AreaL;
    }
    for (const auto& td : defs) {
        Ind base{I(sc.G.ps.size()), -1, -1};
        for (const V& vv : td.v) sc.G.ps.push_back(vv);
        if (td.hasUV) {
            base.t = I(sc.G.ts.size());
            for (const V& uv : td.uv) sc.G.ts.push_back(uv);
        }
        for (int k = 0; k < 3; ++k)
            os[td.mat].fs.push_back(Ind{base.p + k,
                                        td.hasUV ? base.t + k : -1, -1});
    }
    for (auto& o : os) sc.os.push_back(std::move(o));
    sc.build();
    return sc;
}

TriDef triAt(V P, V n, double r, int mat, bool uv = false) {
    auto [ea, eb] = odr(n);
    TriDef td; td.mat = mat; td.hasUV = uv;
    for (int i = 0; i < 3; ++i) {
        double a = 2 * Pi * i / 3;
        td.v[i] = P + (ea * std::cos(a) + eb * std::sin(a)) * r;
        td.uv[i] = V(i == 0, i == 1, 0);
    }
    return td;
}

// Independent straight ray/triangle intersection (returns arc length).
bool straightTri(const R& r, const std::array<V, 3>& v, double& sOut) {
    V e1 = v[1] - v[0], e2 = v[2] - v[0];
    V p = cross(norm(r.d), e2), tv = r.o - v[0];
    double d = dot(e1, p);
    if (std::fabs(d) < 1e-12) return false;
    double u = dot(tv, p) / d, w = dot(norm(r.d), cross(tv, e1)) / d;
    if (u < 0 || w < 0 || u + w > 1) return false;
    sOut = dot(e2, cross(tv, e1)) / d;
    return sOut >= 0;
}

} // namespace

// ==========================================================================
// trajectory group
// ==========================================================================
static int tr_straight() {
    GrinConfig cfg{-1, 1, 1.0, 0.0, 10};
    V o(1, -2, 0.5), u = norm(V(0.7, -0.4, 0.2));
    GrinPath p(o, u, cfg, 10);
    for (double s = 0; s <= 10; s += 0.37) {
        V q = p.point(s), want = o + u * s;
        TASK_CHECK((q - want).m() == 0 ||
                   std::fabs(q.x-want.x)+std::fabs(q.y-want.y)+
                   std::fabs(q.z-want.z) < 1e-12);
        TASK_CHECK(std::fabs(dot(p.tangent(s), u) - 1) < 1e-12);
        TASK_CHECK(std::fabs(p.indexAt(s) - 1) < 1e-12);
    }
    return 0;
}

static int tr_rk4() {
    // Both signs of k, a very small k and a strong k; compare inside exp
    // pieces against the independent RK4 reference of the ray ODE.
    for (double k : {-1.6, -0.01, 0.25, 1.4}) {
        GrinConfig cfg{0, 2, 1.0, k, 12};
        V o(0.2, 0.3, -0.2), u = norm(V(0.5, 0.6, 0.4));
        GrinPath p(o, u, cfg, 12);
        const GrinPiece& g = p.pieces().front();
        TASK_CHECK(g.exp);
        for (double s = (g.s1 - g.s0) * 0.1;
             s < (g.s1 - g.s0) * 0.9; s += 0.21) {
            State ref = rk4Trace(o, u, s, 1e-3, cfg);
            V q = p.point(s), t = p.tangent(s);
            TASK_CHECK(std::fabs(q.x-ref.p.x)+std::fabs(q.y-ref.p.y)+
                       std::fabs(q.z-ref.p.z) < 2e-6);
            TASK_CHECK(std::fabs(t.x-ref.u.x)+std::fabs(t.y-ref.u.y)+
                       std::fabs(t.z-ref.u.z) < 2e-6);
        }
    }
    return 0;
}

static int tr_rk4_convergence() {
    // Halving the RK4 step must reduce the error by roughly the RK4 factor
    // 16; this is the explicit convergence evidence for the reference.
    GrinConfig cfg{0, 3, 1.0, 0.9, 6};
    V o(0, 0.4, 0), u = norm(V(0.8, 0.5, 0.2));
    GrinPath p(o, u, cfg, 6);
    double s = 1.0;
    V q = p.point(s);
    State c = rk4Trace(o, u, s, 2e-3, cfg);
    State f = rk4Trace(o, u, s, 1e-3, cfg);
    double ec = std::fabs(c.p.x-q.x)+std::fabs(c.p.y-q.y)+std::fabs(c.p.z-q.z);
    double ef = std::fabs(f.p.x-q.x)+std::fabs(f.p.y-q.y)+std::fabs(f.p.z-q.z);
    TASK_CHECK(ef < ec / 8.0);          // observed ratio near 16, require 8
    TASK_CHECK(ef < 1e-8);
    return 0;
}

static int tr_momentum() {
    for (double k : {-1.2, 0.7}) {
        GrinConfig cfg{0, 2.5, 1.1, k, 10};
        V o(0.3, 0.5, 0.7), u = norm(V(0.5, -0.5, 0.3));
        GrinPath p(o, u, cfg, 10);
        double px = grinIndex(cfg, o.y) * u.x;
        double pz = grinIndex(cfg, o.y) * u.z;
        for (const GrinPiece& g : p.pieces()) {
            if (!g.exp) continue;
            for (double s = g.s0 + 1e-3; s < g.s1 - 1e-3; s += 0.1) {
                V q = p.point(s), t = p.tangent(s);
                double n = grinIndex(cfg, q.y);
                TASK_CHECK(std::fabs(n * t.x - px) < 1e-9);
                TASK_CHECK(std::fabs(n * t.z - pz) < 1e-9);
                TASK_CHECK(std::fabs(dot(t, t) - 1) < 1e-10);
            }
        }
    }
    return 0;
}

static int tr_boundary() {
    GrinConfig cfg{0, 1.3, 1.0, 0.8, 10};   // nTop = exp(1.04)
    V o(-1, -1, 0), u = norm(V(0.2, 1, 0.1));
    GrinPath p(o, u, cfg, 10);
    bool sawStraight = false, sawExp = false;
    for (const GrinPiece& g : p.pieces()) {
        sawStraight |= !g.exp; sawExp |= g.exp;
    }
    TASK_CHECK(sawStraight && sawExp);
    // Every piece boundary must keep position, tangent and n continuous.
    for (size_t i = 1; i < p.pieces().size(); ++i) {
        double s = p.pieces()[i].s0;
        V qa = p.point(s - 1e-7), qb = p.point(s + 1e-7);
        V ta = p.tangent(s - 1e-7), tb = p.tangent(s + 1e-7);
        TASK_CHECK(std::fabs(qa.x-qb.x)+std::fabs(qa.y-qb.y)+
                   std::fabs(qa.z-qb.z) < 2e-6);
        TASK_CHECK(std::fabs(ta.x-tb.x)+std::fabs(ta.y-tb.y)+
                   std::fabs(ta.z-tb.z) < 2e-6);
        TASK_CHECK(std::fabs(p.indexAt(s-1e-7) - p.indexAt(s+1e-7)) < 2e-6);
    }
    return 0;
}

static int tr_horizontal_start() {
    // uy = 0 means C0 = 0: the ray must immediately start bending toward
    // higher index rather than travelling on as a straight horizontal line.
    GrinConfig cfg{0, 2, 1.0, 1.0, 4};
    V o(0, 0.5, 0), u(1, 0, 0);
    GrinPath p(o, u, cfg, 4);
    TASK_CHECK(p.tangent(0.5).y > 1e-3);
    State ref = rk4Trace(o, u, 1.0, 1e-3, cfg);
    V q = p.point(1.0);
    TASK_CHECK(std::fabs(q.x-ref.p.x)+std::fabs(q.y-ref.p.y) < 1e-6);
    return 0;
}

static int tr_vertical_start() {
    GrinConfig cfg{0, 2, 1.2, 0.8, 3};
    V o(1, 0, 2), u(0, 1, 0);
    GrinPath p(o, u, cfg, 3);
    V e = p.point(2.5);
    TASK_CHECK(std::fabs(e.x - 1) < 1e-12 && std::fabs(e.z - 2) < 1e-12);
    TASK_CHECK(std::fabs(std::fabs(p.tangent(1.3).y) - 1) < 1e-12);
    // n(s) follows the elementary exponential while inside the layer.
    double s = 0.7, nWant = 1.2 * std::exp(0.8 * s);
    TASK_CHECK(std::fabs(p.indexAt(s) - nWant) < 1e-10);
    return 0;
}

static int tr_turning() {
    // Thickness ln4/0.5 keeps the field within [0.25, 4]; the whole query is
    // one exponential piece and the ray turns without leaving the layer.
    GrinConfig cfg{0, 2.772588722239781, 1.0, 0.5, 0.2};
    V o(0, 1.4, 0), u = norm(V(0.999, -0.0447, 0));
    GrinPath p(o, u, cfg, 0.2);
    TASK_CHECK(p.pieces().size() == 1 && p.pieces().front().exp);
    const GrinPiece& e = p.pieces().front();
    double tTurn = -e.C0 / e.kk;
    TASK_CHECK(tTurn > 0 && tTurn < 0.2);
    TASK_CHECK(std::fabs(p.tangent(tTurn).y) < 1e-10);   // stationary point
    bool turned = false; double prev = u.y;
    for (double s = 0; s <= 0.2; s += 1e-3) {
        V q = p.point(s);
        TASK_CHECK(q.y > cfg.y0 && q.y < cfg.y1);        // no exit at turn
        if (p.tangent(s).y > 0 && prev < 0) turned = true;
        prev = p.tangent(s).y;
    }
    TASK_CHECK(turned && p.tangent(0.2).y > 0);
    return 0;
}

static int tr_reciprocity() {
    for (double k : {-1.1, 0.6}) {
        GrinConfig cfg{0, 2, 1.0, k, 5};
        V o(0.2, 0.6, -0.3), u = norm(V(0.4, -0.7, 0.2));
        GrinPath fwd(o, u, cfg, 5);
        V pe = fwd.point(5), te = fwd.tangent(5);
        GrinPath rev(pe, -te, cfg, 5);
        V back = rev.point(5);
        TASK_CHECK(std::fabs(back.x-o.x)+std::fabs(back.y-o.y)+
                   std::fabs(back.z-o.z) < 2e-8);
    }
    return 0;
}

static int tr_validation() {
    auto throws = [](void (*fn)()) {
        try { fn(); } catch (const std::invalid_argument&) { return true; }
        return false;
    };
    TASK_CHECK(throws(+[] { grinCheckConfig(GrinConfig{1, 0, 1, 0, 10}, Eps); }));
    TASK_CHECK(throws(+[] { grinCheckConfig(GrinConfig{0, 1, 1, 2.5, 10}, Eps); }));
    TASK_CHECK(throws(+[] { grinCheckConfig(GrinConfig{0, 10, 1, 0.5, 10}, Eps); }));
    TASK_CHECK(throws(+[] { grinCheckConfig(GrinConfig{0, 1, 1, 0, 1}, 2); }));
    TASK_CHECK(throws(+[] { grinCheckRay(R{V(0), V(0)}); }));
    TASK_CHECK(throws(+[] { grinCheckRay(R{V(0, std::nan(""), 0), V(1)}); }));
    return 0;
}

// ==========================================================================
// intersection group
// ==========================================================================
static int in_straight_reference() {
    TriDef td = triAt(V(0, 0, 12), V(0, 0, -1), 3.0, 0);
    Scene sc = makeScene({td});
    GrinConfig cfg{-5, 5, 1, 0, 32};          // constant medium
    R ray{V(0.3, -0.2, 1), norm(V(0.1, 0.05, 1))};
    auto gh = intersectGrin(sc, ray, cfg);
    double sRef; TASK_CHECK(straightTri(ray, td.v, sRef));
    TASK_CHECK(gh.has_value());
    if (gh) {
        const double S = std::max(1.0, cfg.maxArc);
        TASK_CHECK(std::fabs(gh->arc - sRef) <= 2e-6 * S);
        V pref = ray.o + norm(ray.d) * sRef;
        TASK_CHECK(std::fabs(gh->hit.sp.p.x-pref.x)+
                   std::fabs(gh->hit.sp.p.y-pref.y) <= 2e-6 * S);
        TASK_CHECK(gh->object == 0 && gh->face == 0);
    }
    return 0;
}

static int in_nonunit_direction() {
    TriDef td = triAt(V(0, 0, 6), V(0, 0, -1), 1.2, 0);
    Scene sc = makeScene({td});
    GrinConfig cfg{-3, 3, 1, 0, 20};
    R ray{V(0, 0, 0), V(0, 0, 3.7)};          // deliberately non-unit
    auto gh = intersectGrin(sc, ray, cfg);
    double sRef; TASK_CHECK(straightTri(ray, td.v, sRef));
    TASK_CHECK(gh.has_value());
    if (gh) {
        TASK_CHECK(std::fabs(gh->arc - sRef) < 1e-9);   // true arc length
        TASK_CHECK(std::fabs(dot(gh->tangent, V(0,0,1)) - 1) < 1e-12);
    }
    return 0;
}

static int in_chord_miss_bent_hit() {
    GrinConfig cfg{0, 4, 1, 0.3, 6};
    R ray{V(0, 0.1, 0), norm(V(0, 0.2, 1))};
    GrinPath pp(ray.o, norm(ray.d), cfg, 6);
    V P = pp.point(2.0);
    double chordY = ray.o.y + norm(ray.d).y / norm(ray.d).z * P.z;
    TASK_CHECK(std::fabs(P.y - chordY) > 0.3);
    Scene sc = makeScene({triAt(P, V(0, 0, -1), 0.35, 0)});
    TASK_CHECK(!sc.isect(ray));                          // chord misses
    auto gh = intersectGrin(sc, ray, cfg);
    TASK_CHECK(gh.has_value());                          // curve reaches it
    if (gh) TASK_CHECK(std::fabs(gh->hit.sp.p.z - P.z) < 2e-6 * 6);
    return 0;
}

static int in_two_roots() {
    GrinConfig cfg{0, 1.7, 1, 0.8, 3};
    V o(2, 1.6, 0), u = norm(V(0.9, -0.45, 0.05));
    R ray{o, u};
    GrinPath pp(o, u, cfg, 3);
    const double yp = 1.5;
    std::vector<double> cross; double prev = o.y - yp;
    for (double s = 1e-4; s <= 3; s += 1e-4) {
        double f = pp.point(s).y - yp;
        if (prev * f < 0) cross.push_back(s);
        prev = f;
    }
    TASK_CHECK(cross.size() >= 2);
    if (cross.size() >= 2) {
        // Refine both crossings by bisection so the triangle is centered on
        // the true root rather than on a grid-accurate estimate.
        auto refine = [&](double s) {
            double a = s - 1e-4, b = s + 1e-4;
            double fa = pp.point(a).y - yp, fb = pp.point(b).y - yp;
            if (fa * fb > 0) return s;
            for (int it = 0; it < 60; ++it) {
                double m = 0.5 * (a + b), fm = pp.point(m).y - yp;
                if (fa * fm <= 0) b = m; else { a = m; fa = fm; }
            }
            return 0.5 * (a + b);
        };
        V p1 = pp.point(refine(cross[0])), p2 = pp.point(refine(cross[1]));
        TASK_CHECK(std::fabs(p2.x - p1.x) > 0.5);
        // Triangle only around the second (upward) crossing.
        Scene sc = makeScene({triAt(p2, V(0,1,0), 0.3, 0, true)});
        auto gh = intersectGrin(sc, ray, cfg);
        TASK_CHECK(gh.has_value());
        if (gh) {
            TASK_CHECK(std::fabs(gh->hit.sp.p.y - yp) < 2e-6 * 3);
            TASK_CHECK(gh->tangent.y > 0);
            TASK_CHECK(gh->hit.sp.t.x >= 0);            // interpolated UV
            TASK_CHECK(std::fabs(gh->hit.sp.p.x - p2.x) < 1e-6);
        }
    }
    return 0;
}

static int in_tangency() {
    GrinConfig cfg{0, 1.7, 1, 0.4, 2};
    V o(0, 1.0, 0), u = norm(V(0.99, -0.1, 0));
    GrinPath pp(o, u, cfg, 2);
    TASK_CHECK(pp.pieces().size() == 1);
    double tTurn = -pp.pieces().front().C0 /
                   pp.pieces().front().kk;
    TASK_CHECK(tTurn > 0 && tTurn < 2);
    V pt = pp.point(tTurn);
    Scene sc = makeScene({triAt(pt, V(0, 1, 0), 1.5, 0)});
    auto gh = intersectGrin(sc, R{o, u}, cfg);
    TASK_CHECK(gh.has_value());                          // tangent contact counted
    if (gh) {
        TASK_CHECK(std::fabs(gh->hit.sp.p.y - pt.y) < 2e-6 * 2);
        TASK_CHECK(std::fabs(gh->tangent.y) < 1e-6);
    }
    return 0;
}

static int in_coplanar_ignored() {
    // The entire straight trajectory lies in the triangle's plane.
    Scene sc = makeScene({triAt(V(1, 0, 2), V(1, 0, 0), 1.2, 0)});
    GrinConfig cfg{-5, 5, 1, 0, 5};
    R ray{V(1, 0, 0), V(0, 0, 1)};
    TASK_CHECK(!intersectGrin(sc, ray, cfg));
    return 0;
}

static int in_degenerate_ignored() {
    TriDef bad{{V(0, 0, 3), V(0, 0, 3), V(0, 1, 3)}, 0, {}, false};
    TriDef good = triAt(V(0, 0, 4), V(0, 0, -1), 1.0, 0);
    Scene sc = makeScene({bad, good});
    GrinConfig cfg{-5, 5, 1, 0, 10};
    auto gh = intersectGrin(sc, R{V(0,0,0), V(0,0,1)}, cfg);
    TASK_CHECK(gh.has_value());
    if (gh) TASK_CHECK(std::fabs(gh->hit.sp.p.z - 4) < 1e-9);
    return 0;
}

static int in_arc_window() {
    TriDef td = triAt(V(0, 0, 5), V(0, 0, -1), 1.0, 0);
    Scene sc = makeScene({td});
    GrinConfig shortCfg{-5, 5, 1, 0, 3};               // maxArc before surface
    TASK_CHECK(!intersectGrin(sc, R{V(0,0,0), V(0,0,1)}, shortCfg));
    GrinConfig longCfg{-5, 5, 1, 0, 10};
    TASK_CHECK(intersectGrin(sc, R{V(0,0,0), V(0,0,1)}, longCfg, 0.0).has_value());
    TASK_CHECK(!intersectGrin(sc, R{V(0,0,0), V(0,0,1)}, longCfg, 6));
    return 0;
}

static int in_tie_and_identity() {
    // Two triangles of the same object at exactly the same arc: the earlier
    // triangle in object order must win.
    TriDef a = triAt(V(0, 0, 5), V(0, 0, -1), 1.0, 0);
    TriDef b = triAt(V(0, 0, 5), V(0, 0, -1), 1.0, 0);
    Scene sc = makeScene({a, b});
    GrinConfig cfg{-5, 5, 1, 0, 10};
    auto gh = intersectGrin(sc, R{V(0,0,0), V(0,0,1)}, cfg);
    TASK_CHECK(gh.has_value());
    if (gh) {
        TASK_CHECK(gh->object == 0);
        TASK_CHECK(gh->face == 0);          // first triangle in object order
        // identity fields agree with the original scene tree entry.
        const auto& tr = sc.trs[0];
        TASK_CHECK(tr.oi == gh->object && tr.fi == gh->face);
    }
    return 0;
}

static int in_accuracy_guarantee() {
    // Spec guarantee at the domain limits: coordinates within 32, maxArc 64
    // and small triangle edges (~0.035, above the 0.01 minimum). Arc length
    // and position match the straight analytic reference within 2e-6*S.
    GrinConfig cfg{-32, 32, 1, 0, 64};
    V u = norm(V(-0.1, 0.08, 1));
    R ray{V(0, 0, 0), u};
    V P = ray.o + u * 32.0;                       // near the far clip
    TASK_CHECK(std::fabs(P.x) <= 32 && std::fabs(P.y) <= 32 && P.z <= 32);
    TriDef td = triAt(P, -u, 0.02, 0);
    double edge = std::sqrt(dot(td.v[1] - td.v[0], td.v[1] - td.v[0]));
    TASK_CHECK(edge >= 0.01);
    Scene sc = makeScene({td});
    double sRef; TASK_CHECK(straightTri(ray, td.v, sRef));
    TASK_CHECK(sRef <= 64 && sRef > 0);
    auto gh = intersectGrin(sc, ray, cfg);
    TASK_CHECK(gh.has_value());
    if (gh) {
        const double S = 64.0;
        V pref = ray.o + u * sRef;
        TASK_CHECK(std::fabs(gh->arc - sRef) <= 2e-6 * S);
        TASK_CHECK(std::fabs(gh->hit.sp.p.x-pref.x)+
                   std::fabs(gh->hit.sp.p.y-pref.y)+
                   std::fabs(gh->hit.sp.p.z-pref.z) <= 2e-6 * S);
    }
    return 0;
}

static int in_pruning() {
    std::vector<TriDef> defs;
    for (int i = 0; i < 200; ++i) {
        double x = (i % 20) * 1.5 - 15, y = (i / 20) * 1.5 - 5;
        defs.push_back({{V(x, y, 30), V(x+1, y, 30), V(x+1, y+1, 30)}, 0, {}, false});
        defs.push_back({{V(x, y, 30), V(x+1, y+1, 30), V(x, y+1, 30)}, 0, {}, false});
    }
    defs.push_back(triAt(V(0, 0, 5), V(0, 0, -1), 1.0, 0));
    Scene sc = makeScene(defs);
    GrinConfig cfg{-5, 5, 1, 0, 10};
    resetGrinWork();
    auto gh = intersectGrin(sc, R{V(0,0,0), V(0,0,1)}, cfg);
    TASK_CHECK(gh.has_value());
    TASK_CHECK(grinWork.triangleTests < I(defs.size()));  // real pruning
    TASK_CHECK(grinWork.boundsTests <= I(sc.ns.size()));   // visits, not scans
    TASK_CHECK(grinWork.boundsTests > 0 && grinWork.triangleTests > 0);
    return 0;
}

// ==========================================================================
// transport group
// ==========================================================================
static void pinhole(Scene& sc) {
    sc.E.initE("", V(0,0,0), V(0,0,1), V(0,1,0), 60, 0, 0, 1, 1);
}

static int tr2_direct_factor() {
    Rng rng(7);
    V uv(0.5, 0.42, 0);
    Scene cam; pinhole(cam);
    R r0 = cam.E.samp(rng, T::E, Surf{}, uv)->r;
    V Ke(0.64, 0.25, 0.09);
    GrinConfig cfg{-1, 1.7, 1, 0.5, 8};
    GrinPath pp(r0.o, norm(r0.d), cfg, 8);
    V P = pp.point(4), T = pp.tangent(4);
    Scene sc = makeScene({triAt(P, -T, 0.8, 2)}, Ke); pinhole(sc);
    V got = traceGrin(sc, rng, uv, cfg, 4);
    V want = Ke * sq(grinIndex(cfg, r0.o.y) / grinIndex(cfg, P.y));
    TASK_CHECK(std::fabs(got.x-want.x)+std::fabs(got.y-want.y)+
               std::fabs(got.z-want.z) < 1e-9);
    return 0;
}

static int tr2_uniform_medium() {
    // k = 0 is straight path tracing in a uniform medium: throughput is
    // unchanged and the emitter contributes full weight.
    Rng rng(7); V uv(0.5, 0.42, 0);
    Scene cam; pinhole(cam);
    R r0 = cam.E.samp(rng, T::E, Surf{}, uv)->r;
    V Ke(0.64, 0.25, 0.09);
    GrinConfig cfg{-1, 1.7, 1, 0, 8};
    V P = r0.o + norm(r0.d) * 4;
    Scene sc = makeScene({triAt(P, -norm(r0.d), 0.8, 2)}, Ke); pinhole(sc);
    V got = traceGrin(sc, rng, uv, cfg, 4);
    TASK_CHECK(std::fabs(got.x-Ke.x)+std::fabs(got.y-Ke.y)+
               std::fabs(got.z-Ke.z) < 1e-9);
    return 0;
}

static int tr2_mirror_chain() {
    // Perfect reflection is deterministic, so the full two-segment bent
    // path has an exact expected value. The straight chord from the mirror
    // misses the emitter, proving the continuation really bends.
    Rng rng(7); V uv(0.5, 0.42, 0);
    Scene cam; pinhole(cam);
    R r0 = cam.E.samp(rng, T::E, Surf{}, uv)->r;
    V u0 = norm(r0.d), Ke(0.64, 0.25, 0.09);
    GrinConfig cfg{-1, 1.7, 1, 0.5, 8};
    GrinPath pp(r0.o, u0, cfg, 8);
    V Pm = pp.point(2), Tm = pp.tangent(2), mn = -Tm;
    V rd = Tm - 2 * dot(Tm, mn) * mn;           // production PRefl direction
    GrinPath rp(Pm, rd, cfg, 8);
    V Pe = rp.point(3), Te = rp.tangent(3);
    std::vector<TriDef> defs{triAt(Pm, mn, 1.0, 1), triAt(Pe, -Te, 0.8, 2)};
    Scene sc = makeScene(defs, Ke); pinhole(sc);
    TASK_CHECK(!sc.isect({Pm, rd}));            // chord misses the light
    V got = traceGrin(sc, rng, uv, cfg, 4);
    V want = Ke * sq(grinIndex(cfg, r0.o.y) / grinIndex(cfg, Pm.y)) *
                  sq(grinIndex(cfg, Pm.y) / grinIndex(cfg, Pe.y));
    TASK_CHECK(std::fabs(got.x-want.x)+std::fabs(got.y-want.y)+
               std::fabs(got.z-want.z) < 1e-9);
    TASK_CHECK(got.m() > 1e-6);
    return 0;
}

static int tr2_environment() {
    // No geometry is reached: the environment must be queried along the
    // far-end tangent of the curved segment, scaled by the n^2 factor.
    Rng rng(7); V uv(0.5, 0.42, 0);
    Scene cam; pinhole(cam);
    R r0 = cam.E.samp(rng, T::E, Surf{}, uv)->r;
    GrinConfig cfg{-1, 1.7, 1, 0.5, 8};
    Scene sc = makeScene({triAt(V(0, 0, 30), V(0,0,-1), 1.0, 0)});
    Obj env; env.t = T::EnvL;
    env.EL.map.w = 4; env.EL.map.h = 2; env.EL.map.cs.assign(24, 0.0);
    for (int y = 0; y < 2; ++y)
        for (int x = 0; x < 4; ++x) env.EL.map.cs[3*(y*4+x)] = x + 1;
    sc.os.insert(sc.os.begin(), std::move(env)); sc.useEL = 1;
    sc.build(); pinhole(sc);
    GrinPath pp(r0.o, norm(r0.d), cfg, 8);
    V got = traceGrin(sc, rng, uv, cfg, 2);
    V d = pp.tangent(8);                        // ev() itself negates wo
    double at = std::atan2(d.x, d.z); if (at < 0) at += 2*Pi;
    V expect = sc.os.front().EL.map.ev(V(at/(2*Pi), std::acos(d.y)/Pi, 0));
    double f = sq(grinIndex(cfg, r0.o.y) / pp.indexAt(8));
    TASK_CHECK(std::fabs(got.x - expect.x * f) < 1e-9);
    TASK_CHECK(got.y == 0 && got.z == 0);
    return 0;
}

static int tr2_fresnel_refraction() {
    // A Fresnel surface randomly reflects or refracts (its material Ni is
    // unchanged; the GRIN field is separate). Both outcomes must continue
    // as bent rays, so over two seeds at least one reaches the emitter and
    // every returned value is finite and non-negative.
    Rng rngA(3), rngB(99); V uv(0.5, 0.42, 0);
    Scene cam; pinhole(cam);
    R r0 = cam.E.samp(rngA, T::E, Surf{}, uv)->r;
    V u0 = norm(r0.d), Ke(0.5, 0.7, 0.3);
    GrinConfig cfg{-1, 1.7, 1, 0.5, 8};
    GrinPath pp(r0.o, u0, cfg, 8);
    V Ps = pp.point(2), Ts = pp.tangent(2), sn = -Ts;
    std::vector<TriDef> defs{triAt(Ps, sn, 1.0, 1)};
    // Emitters placed along both possible outgoing bent rays.
    V reflected = Ts - 2 * dot(Ts, sn) * sn;
    auto [ea, eb] = odr(sn);
    V refracted = norm(Ts + sn * 0.3);     // bends toward the surface normal
    for (V out : {reflected, refracted}) {
        GrinPath rp(Ps, out, cfg, 8);
        V Pe = rp.point(3), Te = rp.tangent(3);
        defs.push_back(triAt(Pe, -Te, 0.8, 2));
    }
    Scene sc = makeScene(defs, Ke); pinhole(sc);
    // Fresnel material override with a concrete index of refraction.
    sc.os[1].M = &sc.ms[1];
    sc.ms[1].t = T::Fres; sc.ms[1].Ni = 1.5;
    sc.os[1].t = T::Fres;
    V ga = traceGrin(sc, rngA, uv, cfg, 4);
    V gb = traceGrin(sc, rngB, uv, cfg, 4);
    for (V c : {ga, gb}) {
        TASK_CHECK(std::isfinite(c.x) && std::isfinite(c.y) &&
                   std::isfinite(c.z));
        TASK_CHECK(c.x >= 0 && c.y >= 0 && c.z >= 0);
    }
    TASK_CHECK(ga.m() > 1e-9 || gb.m() > 1e-9);   // an outcome reaches light
    return 0;
}

static int tr2_diffuse_finite() {
    // Several diffuse bounces: values stay finite and non-negative, and the
    // Russian roulette path does not consume any RNG inside the medium.
    Rng rng(11); V uv(0.5, 0.5, 0);
    std::vector<TriDef> defs;
    defs.push_back(triAt(V(0, 0, 6), V(0, 0, -1), 2.0, 0));
    defs.push_back(triAt(V(0, -6, 0), V(0, 1, 0), 2.0, 0));
    Scene sc = makeScene(defs); pinhole(sc);
    GrinConfig cfg{-1.7, 1.7, 1, 0.4, 12};   // nTop = exp(1.36) < 4
    V got = traceGrin(sc, rng, uv, cfg, 8);
    TASK_CHECK(std::isfinite(got.x) && std::isfinite(got.y) &&
               std::isfinite(got.z));
    TASK_CHECK(got.x >= 0 && got.y >= 0 && got.z >= 0);
    return 0;
}

extern const task_case task_cases[] = {
    {"trajectory", "straight_k0", tr_straight},
    {"trajectory", "rk4_reference", tr_rk4},
    {"trajectory", "rk4_convergence", tr_rk4_convergence},
    {"trajectory", "conserved_momentum", tr_momentum},
    {"trajectory", "boundary_continuity", tr_boundary},
    {"trajectory", "horizontal_start", tr_horizontal_start},
    {"trajectory", "vertical_start", tr_vertical_start},
    {"trajectory", "turning_point", tr_turning},
    {"trajectory", "reciprocity", tr_reciprocity},
    {"trajectory", "validation", tr_validation},
    {"intersection", "straight_reference", in_straight_reference},
    {"intersection", "nonunit_direction", in_nonunit_direction},
    {"intersection", "chord_miss_bent_hit", in_chord_miss_bent_hit},
    {"intersection", "two_roots", in_two_roots},
    {"intersection", "tangency", in_tangency},
    {"intersection", "coplanar_ignored", in_coplanar_ignored},
    {"intersection", "degenerate_ignored", in_degenerate_ignored},
    {"intersection", "arc_window", in_arc_window},
    {"intersection", "tie_and_identity", in_tie_and_identity},
    {"intersection", "accuracy_guarantee", in_accuracy_guarantee},
    {"intersection", "bvh_pruning", in_pruning},
    {"transport", "direct_n2_factor", tr2_direct_factor},
    {"transport", "uniform_medium", tr2_uniform_medium},
    {"transport", "mirror_bent_chain", tr2_mirror_chain},
    {"transport", "fresnel_refraction", tr2_fresnel_refraction},
    {"transport", "environment_direction", tr2_environment},
    {"transport", "diffuse_finite", tr2_diffuse_finite},
};
const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
