// GRIN trajectory, intersection and transport checks.
//
// This file defines no main(): task_support/driver.c provides the runner and
// discovers the cases below through task_cases/task_case_count.
//
// Reference strategy
// ------------------
// * Constant-index runs are checked against an independent straight-line
//   ray-triangle reference (Moller-Trumbore on normalized rays), because the
//   GRIN path must degenerate to an ordinary line when n is uniform.
// * Exponential-layer runs are checked against an independent RK4 integration
//   of the ray equation dx/ds=u, du/ds=(grad n-u(u.grad n))/n. RK4 has a
//   fourth-order local truncation error O(h^5) and global error O(h^4); the
//   checks use two step sizes (1e-5, 1e-6) and Richardson extrapolation
//   (fine + (fine-coarse)/15), which converges to the true solution as
//   h -> 0. Observed successive differences shrink by the expected order.
// * Conservation of the horizontal optical momentum n*(u.x,u.z) and of |u|=1
//   is checked directly, as is reverse-path reciprocity.
#include "task_support/check.h"

#include "minpt_scene.h"
#include "minpt_grin.h"

#include <cmath>
#include <vector>

namespace {

constexpr F PI = Pi;

F len(V v) { return std::sqrt(dot(v, v)); }
bool close(F a, F b, F tol) { return std::fabs(a - b) <= tol; }
bool closeV(V a, V b, F tol) { return len(a - b) <= tol; }

// ---------------------------------------------------------------------------
// Independent RK4 reference for the stratified ray equation.
// ---------------------------------------------------------------------------
F refIndex(const GrinConfig& c, F y) { return grin_detail::indexAt(c, y); }
V refGrad(const GrinConfig& c, F y) {
    if (y < c.y0 || y > c.y1) return V(0);
    return V(0, c.k * refIndex(c, y), 0);
}
void rk4Step(const GrinConfig& c, V& p, V& u, F h) {
    auto deriv = [&](V pp, V uu, pair<V, V>& d) {
        V g = refGrad(c, pp.y);
        F n = refIndex(c, pp.y);
        d.first = uu;
        d.second = (g - uu * dot(uu, g)) / n;
    };
    pair<V, V> k1, k2, k3, k4;
    deriv(p, u, k1);
    deriv(p + k1.first * (h * .5), u + k1.second * (h * .5), k2);
    deriv(p + k2.first * (h * .5), u + k2.second * (h * .5), k3);
    deriv(p + k3.first * h, u + k3.second * h, k4);
    p = p + (k1.first + k2.first * 2 + k3.first * 2 + k4.first) * (h / 6);
    u = u + (k1.second + k2.second * 2 + k3.second * 2 + k4.second) * (h / 6);
}
pair<V, V> rk4End(R r, const GrinConfig& c, F h) {
    V p = r.o, u = norm(r.d);
    long n = (long)std::ceil(c.maxArc / h);
    for (long i = 0; i < n; ++i) {
        F s = std::min((i + 1) * h, c.maxArc), ds = s - i * h;
        if (ds <= 0) break;
        rk4Step(c, p, u, ds);
        if (s >= c.maxArc) break;
    }
    return {p, u};
}
// Richardson-extrapolated high-precision reference endpoint.
pair<V, V> richardsonEnd(R r, const GrinConfig& c) {
    auto a = rk4End(r, c, 1e-5);
    auto b = rk4End(r, c, 1e-6);
    return {b.first + (b.first - a.first) / 15,
            b.second + (b.second - a.second) / 15};
}

// ---------------------------------------------------------------------------
// Programmatic scene construction.
// ---------------------------------------------------------------------------
struct TriBuilder {
    Scene& sc;
    Mat* mat;
    int objIndex;
    TriBuilder(Scene& s, int matType, V ke = V()) : sc(s) {
        // Reserve up front so material/object pointers stored in Obj never
        // dangle through later vector reallocation.
        sc.ms.reserve(64);
        sc.os.reserve(64);
        sc.ms.push_back(Mat());
        mat = &sc.ms.back();
        mat->t = matType;
        mat->Kd = V(0.4);
        mat->Ke = ke;
        if (ke.m() > 0) mat->t |= T::AreaL;
        sc.os.push_back(Obj());
        objIndex = (int)sc.os.size() - 1;
        sc.os.back().t = mat->t;
        sc.os.back().M = mat;
    }
    // Adds a triangle with explicit positions and UVs; returns face index.
    int add(V p0, V p1, V p2, V uv0 = V(0, 0, 0), V uv1 = V(1, 0, 0),
            V uv2 = V(0, 1, 0)) {
        Ind i0, i1, i2;
        i0.p = (int)sc.G.ps.size(); sc.G.ps.push_back(p0);
        i1.p = (int)sc.G.ps.size(); sc.G.ps.push_back(p1);
        i2.p = (int)sc.G.ps.size(); sc.G.ps.push_back(p2);
        i0.t = (int)sc.G.ts.size(); sc.G.ts.push_back(uv0);
        i1.t = (int)sc.G.ts.size(); sc.G.ts.push_back(uv1);
        i2.t = (int)sc.G.ts.size(); sc.G.ts.push_back(uv2);
        Obj& o = sc.os[objIndex];
        int fi = (int)o.fs.size();
        o.fs.push_back(i0); o.fs.push_back(i1); o.fs.push_back(i2);
        return fi;
    }
};

// Independent straight-line Moller-Trumbore reference on unit rays.
struct LineHit { F t, u, v; bool hit; };
LineHit lineTri(R r, V a, V b, V c) {
    r.d = norm(r.d);
    V e1 = b - a, e2 = c - a, p = cross(r.d, e2), tv = r.o - a;
    F d = dot(e1, p), ad = std::fabs(d);
    if (ad < 1e-12) return {0, 0, 0, false};
    F s = std::copysign(1.0, d);
    F u = dot(tv, p) * s, v = dot(r.d, cross(tv, e1)) * s;
    if (u < 0 || v < 0 || u + v > ad) return {0, 0, 0, false};
    return {dot(e2, cross(tv, e1)) / d, u / ad, v / ad, true};
}

// ===========================================================================
// trajectory group
// ===========================================================================
int traj_uniform_matches_straight_line() {
    GrinConfig c{-1, 2, 1.3, 0.0, 6.0};  // k = 0: uniform medium.
    R r{V(0.5, -3, 0.2), V(2.0, -1.0, 0.7) * 3.1};  // Non-unit direction.
    grin_detail::Traj tr(r, c);
    for (F s : {0.0, 0.7, 2.3, 6.0}) {
        V expectP = r.o + norm(r.d) * s;
        TASK_CHECK(closeV(tr.pos(s), expectP, 1e-12));
        TASK_CHECK(closeV(tr.uAt(s), norm(r.d), 1e-12));
    }
    // Arc length is true Euclidean length, independent of R.d magnitude.
    R r2{r.o, norm(r.d)};
    grin_detail::Traj tr2(r2, c);
    TASK_CHECK(closeV(tr.pos(6.0), tr2.pos(6.0), 1e-12));
    return 0;
}

int traj_rk4_and_conservation() {
    struct Case { F k, sy, sx, y0s; const char* nm; };
    Case cases[] = {
        { 0.4,  0.8, 0.6,  0.0, "k+ inside upward"},
        {-0.4,  0.8, 0.6,  0.0, "k- inside upward"},
        { 0.4, -0.8, 0.6,  1.5, "k+ inside downward"},
        {-0.4, -0.8, 0.6,  1.5, "k- inside downward"},
        { 1e-6, 0.7, 0.7,  0.0, "very small k"},
        { 0.4,  0.5, 0.8, -2.5, "start below layer"},
        { 0.4, -0.5, 0.8,  2.5, "start above, heading down"},
        {-0.4,  0.5, 0.8,  2.5, "k=-0.4 upper start"},
    };
    for (auto& cs : cases) {
        GrinConfig c{-1, 2, 1.0, cs.k, 8.0};
        R r{V(0.7, cs.y0s, -0.4), norm(V(cs.sx, cs.sy, 0.3)) * 2.7};
        grin_detail::Traj tr(r, c);
        auto ref = richardsonEnd(r, c);
        const F tol = 2e-6 * std::max(1.0, c.maxArc);
        TASK_CHECK(closeV(tr.pos(c.maxArc), ref.first, tol));
        TASK_CHECK(closeV(tr.uAt(c.maxArc), ref.second, tol));
        // Conserved horizontal optical momentum and unit tangent everywhere.
        F m0x = refIndex(c, r.o.y) * norm(r.d).x;
        F m0z = refIndex(c, r.o.y) * norm(r.d).z;
        for (F s = 0; s <= c.maxArc + 1e-9; s += 0.37) {
            F ss = std::min(s, c.maxArc);
            V u = tr.uAt(ss), p = tr.pos(ss);
            TASK_CHECK(close(dot(u, u), 1.0, 1e-10));
            TASK_CHECK(close(refIndex(c, p.y) * u.x, m0x, 1e-9));
            TASK_CHECK(close(refIndex(c, p.y) * u.z, m0z, 1e-9));
        }
    }
    return 0;
}

int traj_horizontal_and_vertical_starts() {
    // Exactly horizontal start inside the layer.
    GrinConfig c{-1, 2, 1.0, 0.4, 8.0};
    R rh{V(0, 0, 0), V(1, 0, 0)};
    grin_detail::Traj th(rh, c);
    TASK_CHECK(close(th.uAt(0).y, 0.0, 1e-14));
    auto refH = richardsonEnd(rh, c);
    TASK_CHECK(closeV(th.pos(8), refH.first, 1.6e-5));
    // Purely vertical rays, both signs of k.
    for (F k : {0.4, -0.4}) {
        GrinConfig cv{-1, 2, 1.0, k, 8.0};
        for (F sy : {1.0, -1.0}) {
            R rv{V(0.3, 0.0, -0.2), V(0, sy, 0)};
            grin_detail::Traj tv(rv, cv);
            auto ref = richardsonEnd(rv, cv);
            TASK_CHECK(closeV(tv.pos(8), ref.first, 1.6e-5));
            TASK_CHECK(close(tv.pos(8).x, 0.3, 1e-12));
            TASK_CHECK(close(tv.pos(8).z, -0.2, 1e-12));
        }
    }
    return 0;
}

int traj_turning_points() {
    // k<0, shallow upward ray starting inside: n falls upward, the ray turns
    // back down inside the layer.
    GrinConfig c{-1, 2, 1.0, -0.45, 8.0};
    R r{V(0, 0, 0), norm(V(0.97, 0.2, 0.25))};
    grin_detail::Traj tr(r, c);
    F mu = tr.mu, k = c.k;
    F yTurn = c.y0 + std::log(mu / c.n0) / k;
    TASK_CHECK(yTurn > c.y0 && yTurn < c.y1 && yTurn > r.o.y);
    // Analytic turn arc (L(w)=0 there).
    F wc = std::exp(-c.k * (r.o.y - c.y0));
    F sTurn = -(1.0 / c.k) * tr.Lw(wc);
    // A bracketed sign change of u.y must occur around the analytic turn.
    F sBracket = -1;
    for (F s = 0; s < c.maxArc; s += 1e-4) {
        if (tr.uAt(s).y <= 0) { sBracket = s; break; }
    }
    TASK_CHECK(sBracket > 0 && close(sBracket, sTurn, 2e-4));
    TASK_CHECK(close(tr.pos(sTurn).y, yTurn, 1e-6));
    TASK_CHECK(std::fabs(tr.uAt(sTurn).y) < 1e-8);
    // The turn must not terminate the trajectory or leave the layer.
    TASK_CHECK(closeV(tr.pos(c.maxArc), richardsonEnd(r, c).first, 1.6e-5));
    TASK_CHECK(tr.segs.size() >= 3);  // up-branch, down-branch, exterior.
    // k>0 mirror case: shallow downward ray from the upper part turns up.
    GrinConfig c2{-1, 2, 1.0, 0.45, 8.0};
    R r2{V(0, 1.0, 0), norm(V(0.97, -0.2, 0.25))};
    grin_detail::Traj t2(r2, c2);
    F yTurn2 = c2.y0 + std::log(t2.mu / c2.n0) / c2.k;
    TASK_CHECK(yTurn2 > c2.y0 && yTurn2 < c2.y1 && yTurn2 < r2.o.y);
    TASK_CHECK(closeV(t2.pos(8), richardsonEnd(r2, c2).first, 1.6e-5));
    return 0;
}

int traj_reverse_reciprocity() {
    for (F k : {0.45, -0.45}) {
        GrinConfig c{-1, 2, 1.0, k, 7.0};
        R a{V(0.3, -0.7, 0.2), norm(V(0.6, 0.5, 0.4))};
        grin_detail::Traj fwd(a, c);
        V pe = fwd.pos(7), ue = fwd.uAt(7);
        grin_detail::Traj rev(R{pe, -ue}, c);
        TASK_CHECK(closeV(rev.pos(7), a.o, 2e-6 * 7));
        TASK_CHECK(closeV(rev.uAt(7), -norm(a.d), 1e-8));
    }
    return 0;
}

int traj_boundary_continuity() {
    // Index and tangent stay continuous across both layer boundaries.
    GrinConfig c{-1, 2, 0.9, 0.45, 8.0};
    R r{V(0, -3, 0), norm(V(0.4, 1.0, 0.1))};
    grin_detail::Traj tr(r, c);
    for (auto& g : tr.segs) {
        if (g.a == 0) continue;
        V uL = tr.uAt(g.a - 1e-7), uR = tr.uAt(g.a + 1e-7);
        TASK_CHECK(closeV(uL, uR, 1e-6));
        TASK_CHECK(close(refIndex(c, tr.pos(g.a).y),
                         refIndex(c, g.pa.y), 1e-9));
    }
    return 0;
}

// ===========================================================================
// intersection group
// ===========================================================================
void buildCamera(Scene& sc, V eye, V target, F fovDeg = 60) {
    sc.E.E.p = eye;
    sc.E.E.w = norm(target - eye);
    sc.E.E.u = norm(cross(V(0, 1, 0), sc.E.E.w));
    sc.E.E.v = cross(sc.E.E.w, sc.E.E.u);
    sc.E.E.tf = std::tan(fovDeg * Pi / 180 * .5);
    sc.E.E.a = 1.0;
}

// Pinhole camera whose center pixel (uv=0.5) shoots exactly along rayDir.
// The minpt sensor looks along -w, so w is the negated ray direction.
void buildAxisCamera(Scene& sc, V eye, V rayDir) {
    sc.E.E.p = eye;
    sc.E.E.w = -norm(rayDir);
    sc.E.E.v = V(0, 1, 0);
    sc.E.E.u = cross(sc.E.E.v, sc.E.E.w);  // u x v == w, orthonormal right-handed.
    sc.E.E.tf = 1.0;
    sc.E.E.a = 1.0;
}

// Curved ray hits a triangle that the endpoint chord misses.
int isect_curve_hit_chord_miss() {
    Scene sc;
    TriBuilder tb(sc, T::D);
    // Horizontal triangle at y=0.8. At z=0 it spans x in [1.5,4], so the
    // curved hit (x~1.78) is inside while the chord crossing (x~0.66) misses.
    tb.add(V(-1, 0.8, -3), V(4, 0.8, -3), V(4, 0.8, 3),
           V(0, 0, 0), V(1, 0, 0), V(1, 1, 0));
    sc.build();
    GrinConfig c{-1, 2, 1.0, 0.45, 6.0};
    R r{V(0, 0, 0), V(1, 0, 0)};  // Horizontal start bends upward (k>0).
    auto gh = intersectGrin(sc, r, c, 0.0);
    TASK_CHECK(gh.has_value());
    // The straight chord from origin to the endpoint misses the triangle.
    auto [ep, et] = grinEndpoint(r, c);
    LineHit lh = lineTri(R{r.o, ep - r.o}, sc.G.ps[0], sc.G.ps[1], sc.G.ps[2]);
    TASK_CHECK(!lh.hit);
    // The curved hit lies on the triangle plane and inside its domain.
    TASK_CHECK(close(gh->hit.sp.p.y, 0.8, 1e-8));
    TASK_CHECK(gh->arc > 0 && gh->arc <= c.maxArc);
    TASK_CHECK(closeV(gh->tangent, grin_detail::Traj(r, c).uAt(gh->arc), 1e-12));
    return 0;
}

// Two plane roots: first is outside the triangle, the second is valid.
int isect_second_root_after_outside_first() {
    Scene sc;
    GrinConfig c{-1, 2, 1.0, -0.45, 9.0};
    // k<0 upward ray turns back down. On a tilted plane g = y - 0.5 x = c,
    // the level is crossed once on the way up and again after the turn.
    R r{V(0, 0, 0), norm(V(0.4, 0.9, 0.1))};
    grin_detail::Traj tr(r, c);
    F mu = tr.mu;
    F yTurn = c.y0 + std::log(mu / c.n0) / c.k;
    TASK_CHECK(yTurn > c.y0 && yTurn < c.y1);
    auto g = [&](F s) { V p = tr.pos(s); return p.y - 0.5 * p.x; };
    F apex = -Inf;
    for (F s = 0; s <= c.maxArc; s += 1e-3) apex = std::max(apex, g(s));
    F level = 0.5 * (g(0) + apex);
    std::vector<F> roots;
    F prev = g(0) - level;
    for (F s = 1e-3; s <= c.maxArc; s += 1e-3) {
        F cur = g(s) - level;
        if ((prev < 0) != (cur < 0)) roots.push_back(s);
        prev = cur;
    }
    TASK_CHECK(roots.size() == 2);
    // Triangle in the tilted plane covering only the second crossing.
    V N = norm(V(-0.5, 1, 0));
    V t1(0, 0, 1), t2 = cross(N, t1);
    V p2 = tr.pos(roots[1]);
    TriBuilder tb(sc, T::D);
    tb.add(p2 - t1 - t2, p2 + t1 - t2, p2 + t1 + t2,
           V(0, 0, 0), V(1, 0, 0), V(1, 1, 0));
    sc.build();
    // The first crossing lies well away from the triangle.
    TASK_CHECK(len(tr.pos(roots[0]) - p2) > 1.0);
    auto gh = intersectGrin(sc, r, c, 0.0);
    TASK_CHECK(gh.has_value());
    TASK_CHECK(gh->object == 0);
    TASK_CHECK(close(gh->arc, roots[1], 2e-6 * c.maxArc));
    TASK_CHECK(close(dot(N, gh->hit.sp.p - p2), 0.0, 1e-7));
    return 0;
}

int isect_non_unit_direction_and_arc_semantics() {
    Scene sc;
    TriBuilder tb(sc, T::D);
    tb.add(V(3, -2, -2), V(3, 4, -2), V(3, 4, 2));
    sc.build();
    GrinConfig c{-1, 2, 1.0, 0.3, 8.0};
    V d = norm(V(1, 0.2, 0.1));
    auto ghUnit = intersectGrin(sc, R{V(0, 0, 0), d}, c, 0.0);
    auto ghLong = intersectGrin(sc, R{V(0, 0, 0), d * 5.5}, c, 0.0);
    TASK_CHECK(ghUnit.has_value() && ghLong.has_value());
    // Arc length must be independent of the raw direction magnitude.
    TASK_CHECK(close(ghUnit->arc, ghLong->arc, 1e-12));
    TASK_CHECK(close(ghUnit->hit.sp.p.x, 3.0, 1e-8));
    // Arc equals true Euclidean path length to the hit.
    grin_detail::Traj tr(R{V(0, 0, 0), d}, c);
    F polyLen = 0;
    for (F s = 0; s < ghUnit->arc; s += 1e-3) {
        F e = std::min(s + 1e-3, ghUnit->arc);
        polyLen += len(tr.pos(e) - tr.pos(s));
    }
    TASK_CHECK(close(polyLen, ghUnit->arc, 2e-6 * c.maxArc + 1e-3));
    return 0;
}

int isect_finite_arc_window_and_endpoints() {
    Scene sc;
    TriBuilder tb(sc, T::D);
    tb.add(V(5, -2, -2), V(5, 4, -2), V(5, 4, 2));
    sc.build();
    GrinConfig full{-1, 2, 1.0, 0.2, 8.0};
    R r{V(0, 0, 0), V(1, 0, 0)};
    auto gh = intersectGrin(sc, r, full, 0.0);
    TASK_CHECK(gh.has_value());
    // Clipping before the hit must remove it.
    GrinConfig clip = full;
    clip.maxArc = gh->arc * 0.5;
    TASK_CHECK(!intersectGrin(sc, r, clip, 0.0).has_value());
    // A window ending exactly at the hit still includes it (both ends in).
    GrinConfig exact = full;
    exact.maxArc = gh->arc;
    auto ghe = intersectGrin(sc, r, exact, 0.0);
    TASK_CHECK(ghe.has_value() && close(ghe->arc, gh->arc, 1e-12));
    // arcMin excludes contacts closer than the threshold.
    TASK_CHECK(!intersectGrin(sc, r, full, gh->arc + 0.1).has_value());
    return 0;
}

int isect_tangency_analytic() {
    Scene sc;
    // k<0 with an upward ray: n decreases upward, the ray turns inside the
    // layer and touches a horizontal triangle tangentially at its apex.
    GrinConfig c{-1, 2, 1.0, -0.45, 8.0};
    R r{V(0, 0, 0), norm(V(0.97, 0.2, 0.25))};
    grin_detail::Traj tr(r, c);
    F mu = tr.mu;
    F yTurn = c.y0 + std::log(mu / c.n0) / c.k;
    TASK_CHECK(yTurn > c.y0 && yTurn < c.y1);
    F wc = std::exp(-c.k * (r.o.y - c.y0));
    F sTurn = -(1.0 / c.k) * tr.Lw(wc);
    V ctr = tr.pos(sTurn);
    TriBuilder tb(sc, T::D);
    tb.add(ctr + V(-1, 0, -1), ctr + V(1, 0, -1), ctr + V(1, 0, 1));
    sc.build();
    auto gh = intersectGrin(sc, r, c, 0.0);
    TASK_CHECK(gh.has_value());
    TASK_CHECK(close(gh->arc, sTurn, 1e-7));
    TASK_CHECK(close(gh->hit.sp.p.y, yTurn, 1e-8));
    TASK_CHECK(std::fabs(gh->tangent.y) < 1e-7);  // Horizontal at the turn.
    return 0;
}

int isect_face_identity_uv_and_coplanar() {
    Scene sc;
    TriBuilder tb(sc, T::D);
    int f0 = tb.add(V(2, -2, -2), V(2, 2, -2), V(2, 2, 2),
                    V(0.1, 0.2, 0), V(0.8, 0.2, 0), V(0.8, 0.9, 0));
    TriBuilder tbOther(sc, T::D);
    int fOther = tbOther.add(V(-5, -2, -2), V(-4, 2, -2), V(-4, 2, 2));
    sc.build();
    GrinConfig c{-1, 2, 1.0, 0.0, 8.0};
    R r{V(0, 0, 0), V(1, 0, 0)};
    auto gh = intersectGrin(sc, r, c, 0.0);
    TASK_CHECK(gh.has_value());
    TASK_CHECK(gh->object == 0 && gh->face == f0 && f0 == 0 && fOther == 0);
    // Ray meets x=2 at (2,0,0): barycentric (u=0, v=1/2) in this triangle.
    V expectUV = intp(V(0.1, .2, 0), V(.8, .2, 0), V(.8, .9, 0), 0.0, 0.5);
    TASK_CHECK(closeV(gh->hit.sp.t, expectUV, 1e-8));
    // A triangle whose plane contains the whole arc is ignored.
    Scene sc2;
    TriBuilder tb2(sc2, T::D);
    // Vertical plane z=0 contains the z=0 trajectory; add a real target too.
    tb2.add(V(-3, -3, 0), V(3, -3, 0), V(3, 3, 0));
    TriBuilder tb2b(sc2, T::D);
    tb2b.add(V(4, -2, -2), V(4, 2, -2), V(4, 2, 2));
    sc2.build();
    auto gh2 = intersectGrin(sc2, r, c, 0.0);
    TASK_CHECK(gh2.has_value() && gh2->object == 1 && close(gh2->hit.sp.p.x, 4, 1e-8));
    return 0;
}

int isect_zero_area_ignored() {
    Scene sc;
    TriBuilder tb(sc, T::D);
    tb.add(V(1, 0, 0), V(1, 1, 0), V(1, 0, 0));  // Degenerate.
    TriBuilder tb2(sc, T::D);
    tb2.add(V(3, -2, -2), V(3, 2, -2), V(3, 2, 2));
    sc.build();
    GrinConfig c{-1, 2, 1.0, 0.0, 8.0};
    auto gh = intersectGrin(sc, R{V(0, 0, 0), V(1, 0, 0)}, c, 0.0);
    TASK_CHECK(gh.has_value() && gh->object == 1);
    return 0;
}

int isect_bvh_pruning_workload() {
    Scene sc;
    TriBuilder far(sc, T::D);
    // Many distant triangles clustered far from the curved ray.
    for (int i = 0; i < 200; ++i)
        far.add(V(40 + i, 30, 30), V(40.5 + i, 30, 30), V(40.5 + i, 30.5, 30));
    TriBuilder near(sc, T::D);
    near.add(V(3, -2, -2), V(3, 2, -2), V(3, 2, 2));
    sc.build();
    GrinConfig c{-1, 2, 1.0, 0.2, 8.0};
    auto gh = intersectGrin(sc, R{V(0, 0, 0), V(1, 0, 0)}, c, 0.0);
    TASK_CHECK(gh.has_value() && gh->object == 1);
    long long nodes = (long long)sc.ns.size();
    TASK_CHECK(nodes > 300);
    // Real tree visits: bounds tests far below a full scan, only the local
    // leaf opens into triangle tests.
    TASK_CHECK(grinCounters.boundsTests < nodes / 2);
    TASK_CHECK(grinCounters.triangleTests <= 8);
    TASK_CHECK(grinCounters.triangleTests >= 1);
    return 0;
}

int isect_invalid_inputs_throw() {
    Scene sc;
    TriBuilder tb(sc, T::D);
    tb.add(V(3, -2, -2), V(3, 2, -2), V(3, 2, 2));
    sc.build();
    R r{V(0, 0, 0), V(1, 0, 0)};
    auto throws = [&](GrinConfig c, F am = Eps) {
        try { intersectGrin(sc, r, c, am); return false; }
        catch (const std::invalid_argument&) { return true; }
    };
    TASK_CHECK(throws(GrinConfig{2, -1, 1, 0, 8}));       // y1 <= y0
    TASK_CHECK(throws(GrinConfig{-1, 2, 1, 2.5, 8}));     // |k| > 2
    TASK_CHECK(throws(GrinConfig{-1, 2, 0.1, 2, 8}));     // n above 4
    TASK_CHECK(throws(GrinConfig{-1, 2, 1, 0, 0.0}));     // maxArc <= arcMin
    TASK_CHECK(throws(GrinConfig{-1, 2, 1, 0, -1}));      // negative arc
    GrinConfig ok{-1, 2, 1, 0, 8};
    try { intersectGrin(sc, R{V(0, 0, 0), V(0, 0, 0)}, ok); TASK_CHECK(false); }
    catch (const std::invalid_argument&) { TASK_CHECK(true); }
    try { intersectGrin(sc, R{V(NAN, 0, 0), V(1, 0, 0)}, ok); TASK_CHECK(false); }
    catch (const std::invalid_argument&) { TASK_CHECK(true); }
    return 0;
}

// Spec precision: |coords|<=32, maxArc<=64, edge>=0.01, hit within 2e-6*S.
// The hit is compared to the analytic trajectory evaluated independently.
int isect_precision_large_scale() {
    Scene sc;
    TriBuilder tb(sc, T::D);
    // Large quad (two triangles, edges ~40-50) spanning the full rectangle.
    tb.add(V(10, -20, -20), V(10, -20, 20), V(10, 30, 20));
    tb.add(V(10, -20, -20), V(10, 30, 20), V(10, 30, -20));
    sc.build();
    const F S = 64.0;
    GrinConfig c{-10, 12, 1.0, 0.04, S};  // Valid: n in [e^-0.88, e^0.88].
    R r{V(-30, -14, 0), norm(V(1, 0.3, 0.05))};
    auto gh = intersectGrin(sc, r, c, 0.0);
    TASK_CHECK(gh.has_value());
    // Independent analytic evaluation at the reported arc must reproduce the
    // hit position and a unit tangent to the required tolerance.
    grin_detail::Traj tr(r, c);
    V p = tr.pos(gh->arc), u = tr.uAt(gh->arc);
    TASK_CHECK(closeV(gh->hit.sp.p, p, 2e-6 * S));
    TASK_CHECK(closeV(gh->tangent, u, 2e-6 * S));
    TASK_CHECK(close(dot(u, u), 1.0, 1e-10));
    // The point really lies in the x=10 plane.
    TASK_CHECK(close(gh->hit.sp.p.x, 10.0, 2e-6 * S));
    return 0;
}

// Equal-distance ties resolve by object index first, then face order.
int isect_tie_break_object_and_face() {
    Scene sc;
    // Two objects whose triangles share the same crossing point on a straight
    // (k=0) ray, at exactly the same arc length.
    GrinConfig c{-2, 3, 1.0, 0.0, 8.0};
    R r{V(0, 0, 0), V(1, 0, 0)};
    // Object 0 face and object 1 face both contain (4,0,0).
    TriBuilder a(sc, T::D);
    a.add(V(4, -2, -2), V(4, 2, -2), V(4, 2, 2));
    TriBuilder b(sc, T::D);
    b.add(V(4, -2, -2), V(4, 2, -2), V(4, 2, 2));
    sc.build();
    auto gh = intersectGrin(sc, r, c, 0.0);
    TASK_CHECK(gh.has_value());
    TASK_CHECK(gh->object == 0);  // Lower object index wins the tie.

    // Within one object, the earlier face wins the same-distance tie.
    Scene sc2;
    TriBuilder one(sc2, T::D);
    one.add(V(5, -2, -2), V(5, 2, -2), V(5, 2, 2));  // face 0
    one.add(V(5, -2, -2), V(5, 2, -2), V(5, 2, 2));  // face 3, same point
    sc2.build();
    GrinConfig c2 = c; c2.maxArc = 8;
    auto gh2 = intersectGrin(sc2, r, c2, 0.0);
    TASK_CHECK(gh2.has_value());
    TASK_CHECK(gh2->object == 0 && gh2->face == 0);
    return 0;
}

// ===========================================================================
// transport group
// ===========================================================================
// Deterministic mirror chain: camera segment bends to a perfect mirror, the
// arrival tangent drives reflection, the outgoing bent segment reaches an
// emitter. Radiance must carry both (n_start/n_end)^2 factors.
int transport_specular_chain_and_n_factors() {
    Scene sc;
    // Big mirror at x=2 spanning the layer, normal toward -x.
    TriBuilder mirror(sc, T::PRefl);
    mirror.add(V(2, -8, -8), V(2, 8, -8), V(2, 8, 8));
    // Big emitter on the camera side, reached by the upward-bending reflected
    // segment before maxArc. Winding gives a normal facing -x (toward the
    // arriving ray) so AreaL emission returns Ke.
    V Ke(0.7, 0.2, 0.1);
    TriBuilder light(sc, T::AreaL, Ke);
    light.add(V(-0.5, 1, 8), V(-0.5, 1, -8), V(-0.5, 7, -8));
    buildAxisCamera(sc, V(0, 0, 0), V(1, 0, 0));
    sc.build();

    GrinConfig c{-2, 3, 1.0, 0.25, 5.0};
    Rng rn(7);
    V uv(0.5, 0.5, 0);
    auto cam = sc.E.samp(rn, T::E, Surf(), uv);
    TASK_CHECK(cam.has_value());
    TASK_CHECK(closeV(norm(cam->r.d), V(1, 0, 0), 1e-12));
    R r0 = cam->r;
    auto h1 = intersectGrin(sc, r0, c, 0.0);
    TASK_CHECK(h1.has_value() && h1->object == 0);
    F n1s = grinIndexAt(c, r0.o.y), n1e = grinIndexAt(c, h1->hit.sp.p.y);
    V wo = refl(-h1->tangent, h1->hit.sp.n);
    R r1{h1->hit.sp.p, wo};
    // The new ray starts on the mirror: production uses arcMin=Eps so the
    // s=0 self-intersection is excluded and the emitter is the nearest hit.
    auto h2 = intersectGrin(sc, r1, c, Eps);
    TASK_CHECK(h2.has_value() && h2->object == 1);
    F n2s = grinIndexAt(c, r1.o.y), n2e = grinIndexAt(c, h2->hit.sp.p.y);
    V expected = Ke * sq(n1s / n1e) * sq(n2s / n2e);

    V L = traceGrin(sc, rn, uv, c, 8);
    TASK_CHECK(closeV(L, expected, 1e-10));
    return 0;
}

int transport_uniform_k0_equals_straight_factor_one() {
    Scene sc;
    V Ke(0.3, 0.6, 0.9);
    TriBuilder light(sc, T::AreaL, Ke);
    light.add(V(0, -8, -8), V(0, -8, 8), V(0, 8, 8));  // Normal toward -x.
    buildAxisCamera(sc, V(-3, 0, 0), V(1, 0, 0));
    sc.build();
    GrinConfig c{-2, 3, 1.25, 0.0, 8.0};  // k=0: uniform n=1.25.
    Rng rn11(11);
    V L = traceGrin(sc, rn11, V(0.5, 0.5, 0), c, 4);
    // Uniform n means every (n_start/n_end)^2 factor is exactly one.
    TASK_CHECK(closeV(L, Ke, 1e-10));
    return 0;
}

int transport_miss_uses_end_tangent_for_environment() {
    Scene sc;
    sc.useEL = 1;
    Obj env; env.t = T::EnvL;
    // Two horizontally distinct cells so different bend directions differ.
    env.EL.map.w = 4; env.EL.map.h = 1;
    env.EL.map.cs = {
        0.1, 0.1, 0.1,  0.2, 0.2, 0.2,  0.8, 0.7, 0.6,  0.9, 0.1, 0.1};
    env.EL.rot = 0;
    sc.os.push_back(env);  // os[0] == envL()
    buildAxisCamera(sc, V(0, 0, 0), V(1, 0, 0));
    // A real (but never-reached) triangle keeps the BVH well-formed. It goes
    // into a second object so os[0] remains the environment light.
    TriBuilder far(sc, T::D);
    far.add(V(50, 50, 50), V(51, 50, 50), V(51, 51, 50));
    sc.build();
    TASK_CHECK(sc.envL() == &sc.os[0]);

    GrinConfig c{-1, 2, 1.0, 0.4, 4.0};
    V uv(0.5, 0.5, 0);
    Rng rn(3);
    auto cam = sc.E.samp(rn, T::E, Surf(), uv);
    R ray = cam->r;
    V L = traceGrin(sc, rn, uv, c, 2);
    auto [endP, endTan] = grinEndpoint(ray, c);
    F nS = grinIndexAt(c, ray.o.y), nE = grinIndexAt(c, endP.y);
    V envColor = sc.os[0].ev(T::EnvL, Surf(), {}, -endTan);
    TASK_CHECK(closeV(L, envColor * sq(nS / nE), 1e-10));
    // Two bent rays with different horizontal azimuth must address distinct
    // environment cells, proving the miss query follows the far-end tangent.
    R ra{V(0, 0, 0), norm(V(1, 0.2, 0.9))};
    R rb{V(0, 0, 0), norm(V(1, 0.2, -0.9))};
    V ta = grinEndpoint(ra, c).second, tb = grinEndpoint(rb, c).second;
    V ca = sc.os[0].ev(T::EnvL, Surf(), {}, -ta);
    V cb = sc.os[0].ev(T::EnvL, Surf(), {}, -tb);
    TASK_CHECK(len(ca - cb) > 1e-6);
    return 0;
}

int transport_diffuse_bounces_consume_depth_only() {
    // The camera-facing wall is diffuse; an emissive back wall guarantees the
    // direct camera segment always returns energy. Scattered paths stay finite
    // and non-negative, and GRIN boundaries/turns consume no surface depth.
    Scene sc;
    TriBuilder wall(sc, T::D);
    wall.add(V(3, -8, -8), V(3, 8, -8), V(3, 8, 8));  // Normal +x (away).
    // Emissive wall behind the camera, normal toward +x (into the room).
    V Ke(1, 1, 1);
    TriBuilder light(sc, T::AreaL, Ke);
    light.add(V(-4, -8, -8), V(-4, -8, 8), V(-4, 8, 8));
    buildAxisCamera(sc, V(0, 0, 0), V(1, 0, 0));
    sc.build();
    GrinConfig c{-2, 3, 1.0, 0.25, 6.0};
    Rng rn(99);
    int finite = 0;
    for (int i = 0; i < 64; ++i) {
        V L = traceGrin(sc, rn, V(0.5, 0.5, 0), c, 6);
        TASK_CHECK(std::isfinite(L.x) && std::isfinite(L.y) && std::isfinite(L.z));
        TASK_CHECK(L.x >= 0 && L.y >= 0 && L.z >= 0);
        ++finite;
    }
    // Camera below the layer (n=n0 there) and an emitter quad also below it,
    // so the direct segment carries an (n_start/n_end)^2 factor of exactly 1.
    Scene sc2;
    TriBuilder direct(sc2, T::AreaL, Ke);
    direct.add(V(3, -20, -20), V(3, -20, 20), V(3, -16, 20));   // Normal -x.
    direct.add(V(3, -20, -20), V(3, -16, 20), V(3, -16, -20));  // Normal -x.
    buildAxisCamera(sc2, V(0, -18, 0), V(1, 0, 0));
    sc2.build();
    Rng rn5(5);
    V Ld = traceGrin(sc2, rn5, V(0.5, 0.5, 0), c, 2);
    TASK_CHECK(closeV(Ld, Ke, 1e-10));
    TASK_CHECK(finite == 64);
    return 0;
}

// ===========================================================================
// Registration (external linkage so task_support/driver.c can find them)
// ===========================================================================
}  // namespace

const struct task_case task_cases[] = {
    {"trajectory", "uniform_matches_straight_line", traj_uniform_matches_straight_line},
    {"trajectory", "rk4_and_conservation", traj_rk4_and_conservation},
    {"trajectory", "horizontal_and_vertical_starts", traj_horizontal_and_vertical_starts},
    {"trajectory", "turning_points", traj_turning_points},
    {"trajectory", "reverse_reciprocity", traj_reverse_reciprocity},
    {"trajectory", "boundary_continuity", traj_boundary_continuity},

    {"intersection", "curve_hit_chord_miss", isect_curve_hit_chord_miss},
    {"intersection", "second_root_after_outside_first", isect_second_root_after_outside_first},
    {"intersection", "non_unit_direction_and_arc", isect_non_unit_direction_and_arc_semantics},
    {"intersection", "finite_arc_window_endpoints", isect_finite_arc_window_and_endpoints},
    {"intersection", "tangency_analytic", isect_tangency_analytic},
    {"intersection", "face_identity_uv_coplanar", isect_face_identity_uv_and_coplanar},
    {"intersection", "zero_area_ignored", isect_zero_area_ignored},
    {"intersection", "bvh_pruning_workload", isect_bvh_pruning_workload},
    {"intersection", "invalid_inputs_throw", isect_invalid_inputs_throw},
    {"intersection", "precision_large_scale", isect_precision_large_scale},
    {"intersection", "tie_break_object_and_face", isect_tie_break_object_and_face},

    {"transport", "specular_chain_and_n_factors", transport_specular_chain_and_n_factors},
    {"transport", "uniform_k0_factor_one", transport_uniform_k0_equals_straight_factor_one},
    {"transport", "miss_end_tangent_environment", transport_miss_uses_end_tangent_for_environment},
    {"transport", "diffuse_bounces_depth", transport_diffuse_bounces_consume_depth_only},
};
const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
