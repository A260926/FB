// Gradient-index (GRIN) medium support for minpt.
//
// The medium index varies only with the world y coordinate:
//   y < y0            : n = n0
//   y0 <= y <= y1     : n = n0 * exp(k * (y - y0))
//   y > y1            : n = n0 * exp(k * (y1 - y0))
// The index is continuous; there is no reflection, absorption or scattering
// at the layer boundaries. Rays travel on the ray equation
//   dx/ds = u,
//   du/ds = (grad n - u * dot(u, grad n)) / n,
// parametrized by the true arc length s measured from the ray origin.
//
// Inside the exponential layer the trajectory is available in closed form
// (conservation of the horizontal optical momentum n*(u.x,u.z), with the
// vertical motion integrated analytically), so no generic medium solver is
// needed. Turning points (u.y == 0 followed by a reversal of the vertical
// motion) are handled explicitly: they are not treated as leaving the layer.
#ifndef MINPT_GRIN_H
#define MINPT_GRIN_H

#include "minpt_scene.h"

#include <cmath>
#include <limits>
#include <optional>
#include <stdexcept>
#include <vector>

// Configuration of the stratified exponential index field.
struct GrinConfig {
    F y0 = 0;      // Lower boundary of the graded layer.
    F y1 = 1;      // Upper boundary of the graded layer (y1 > y0).
    F n0 = 1;      // Index below the layer.
    F k = 0;       // Logarithmic index gradient inside the layer.
    F maxArc = 1;  // Per-segment far clip expressed as true arc length.
};

// Result of a curved ray intersection. `arc` is the true arc length measured
// from the ray origin (not the non-unit-direction parameter of R). `tangent`
// is the unit propagation direction at the hit.
struct GrinHit {
    H hit;
    F arc;
    V tangent;
    int object;  // Index of the hit object in Scene::os.
    int face;    // First face index of the triangle in Obj::fs.
};

// Read-only query workload counters. They count real visits of the original
// Scene BVH (ns/ti/trs) performed by the last intersectGrin call.
struct GrinCounters {
    long long boundsTests = 0;
    long long triangleTests = 0;
    void reset() { boundsTests = triangleTests = 0; }
};
inline GrinCounters grinCounters;

namespace grin_detail {

inline F finiteAll(V v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

// Validates a configuration together with the arc-length window. Throws
// std::invalid_argument on any illegal value.
inline void validate(const GrinConfig& c, F arcMin) {
    if (!(std::isfinite(c.y0) && std::isfinite(c.y1) &&
          std::isfinite(c.n0) && std::isfinite(c.k) &&
          std::isfinite(c.maxArc)))
        throw std::invalid_argument("grin: non-finite configuration");
    if (!(c.y1 > c.y0)) throw std::invalid_argument("grin: require y1 > y0");
    if (!(arcMin >= 0.0 && std::isfinite(arcMin)))
        throw std::invalid_argument("grin: require arcMin >= 0");
    if (!(c.maxArc > arcMin))
        throw std::invalid_argument("grin: require maxArc > arcMin");
    if (!(std::fabs(c.k) <= 2.0))
        throw std::invalid_argument("grin: require |k| <= 2");
    // The whole layer spans the index range between n0 and n(y1).
    const F n1 = c.n0 * std::exp(c.k * (c.y1 - c.y0));
    const F nLo = std::min(c.n0, n1), nHi = std::max(c.n0, n1);
    if (!(nLo >= 0.25 && nHi <= 4.0))
        throw std::invalid_argument("grin: layer index must stay in [0.25,4]");
}

// Index of the profile at a world height.
inline F indexAt(const GrinConfig& c, F y) {
    if (y < c.y0) return c.n0;
    if (y > c.y1) return c.n0 * std::exp(c.k * (c.y1 - c.y0));
    return c.n0 * std::exp(c.k * (y - c.y0));
}

// One arc-length interval on which the branch of the analytic solution is
// fixed (constant sign of u.y inside the layer, or a straight exterior line).
struct Seg {
    F a, b;            // Arc-length interval [a,b].
    V pa;              // Position at arc a.
    F sy;              // Sign of u.y on the interval (inside layer only).
    bool inside;       // True while the interval is inside the graded layer.
    F wa;              // exp(-k*(pa.y-y0), inside intervals only.
};

// Analytic trajectory of a ray through the stratified profile. The ray
// direction is normalized on construction; arc length therefore equals the
// Euclidean length traveled.
struct Traj {
    GrinConfig c;
    V p0, u0;
    F px, pz;          // Conserved horizontal optical momentum components.
    F mu;              // sqrt(px^2+pz^2).
    F amu;             // mu / n0.
    bool k0;           // Uniform-medium shortcut for k == 0.
    std::vector<Seg> segs;

    Traj(const R& r, const GrinConfig& cfg) : c(cfg) {
        if (!finiteAll(r.o) || !finiteAll(r.d))
            throw std::invalid_argument("grin: non-finite ray");
        const F dl = std::sqrt(dot(r.d, r.d));
        if (!(dl > 0.0 && std::isfinite(dl)))
            throw std::invalid_argument("grin: ray direction must be non-zero");
        p0 = r.o;
        u0 = r.d / dl;
        const F nS = indexAt(c, p0.y);
        px = nS * u0.x;
        pz = nS * u0.z;
        mu = std::sqrt(px * px + pz * pz);
        amu = mu / c.n0;
        k0 = c.k == 0.0;
        build();
    }

    // q(w) = sqrt(1 - a^2 w^2), clamped against roundoff.
    F qw(F w) const { return std::sqrt(std::max(0.0, 1.0 - sq(amu * w))); }

    // L(w) = log((1 + sqrt(1-a^2 w^2)) / (a w)).
    F Lw(F w) const {
        const F q = qw(w);
        return std::log((1.0 + q) / (amu * w));
    }

    // Vertical coordinate on an inside branch anchored at (pa, wa) with the
    // given sign of u.y, for local arc offset ds. Only called for mu > 0.
    F yBranch(F wa, F sy, F ds) const {
        const F K = Lw(wa) + (c.k / sy) * ds;
        const F w = 1.0 / (amu * std::cosh(K));  // sech(K)/a
        return c.y0 - std::log(w) / c.k;
    }

    // Position and unit direction at arc s.
    V pos(F s) const {
        if (k0) return p0 + u0 * s;
        const Seg& g = at(s);
        const F ds = s - g.a;
        if (!g.inside) return g.pa + uAt(s) * ds;
        const F y = yAt(s);
        V p;
        p.y = y;
        if (mu == 0.0) { p.x = g.pa.x; p.z = g.pa.z; return p; }
        const F nY = indexAt(c, y), nA = indexAt(c, g.pa.y);
        const F asY = std::asin(std::min(1.0, mu / nY));
        const F asA = std::asin(std::min(1.0, mu / nA));
        // x(s)-x(a) = -(sy px / (k mu)) [asin(mu/n(y))-asin(mu/n(pa))].
        p.x = g.pa.x - (g.sy * px / (c.k * mu)) * (asY - asA);
        p.z = g.pa.z - (g.sy * pz / (c.k * mu)) * (asY - asA);
        return p;
    }

    V uAt(F s) const {
        if (k0) return u0;
        const Seg& g = at(s);
        if (!g.inside) return uInside(g.pa, g.sy);  // Straight segment.
        const F y = yAt(s);
        const F nY = indexAt(c, y);
        V u;
        u.x = px / nY;
        u.z = pz / nY;
        const F q = std::sqrt(std::max(0.0, 1.0 - sq(mu / nY)));
        u.y = g.sy * q;
        return u;
    }

    F yAt(F s) const {
        if (k0) return p0.y + u0.y * s;
        const Seg& g = at(s);
        if (!g.inside) {
            const F uy = uAt(s).y;
            return g.pa.y + uy * (s - g.a);
        }
        if (mu == 0.0) return g.pa.y + g.sy * (s - g.a);
        return yBranch(g.wa, g.sy, s - g.a);
    }

    const Seg& at(F s) const {
        size_t lo = 0, hi = segs.size();
        while (lo + 1 < hi) {
            size_t mid = (lo + hi) / 2;
            if (segs[mid].a <= s) lo = mid; else hi = mid;
        }
        return segs[lo];
    }

    // Direction at an inside anchor point with vertical sign sy.
    V uInside(V p, F sy) const {
        const F nY = indexAt(c, p.y);
        V u(px / nY, 0, pz / nY);
        u.y = sy * std::sqrt(std::max(0.0, 1.0 - sq(mu / nY)));
        return u;
    }

    void pushStraight(F& sc, V& pc, F sy, F send) {
        Seg g; g.a = sc; g.b = send; g.pa = pc; g.sy = sy;
        g.inside = false; g.wa = 0;
        const V u = uInside(pc, sy);
        segs.push_back(g);
        pc = pc + u * (send - sc);
        sc = send;
    }

    void pushInside(F& sc, V& pc, F sy, F send) {
        Seg g; g.a = sc; g.b = send; g.pa = pc; g.sy = sy;
        g.inside = true; g.wa = std::exp(-c.k * (pc.y - c.y0));
        segs.push_back(g);
        pc = pos(send);
        sc = send;
    }

    // Splits [0,maxArc] at every layer crossing and every turning point.
    void build() {
        const F S = c.maxArc;
        if (k0) { Seg g{0.0, S, p0, u0.y >= 0 ? 1.0 : -1.0, false, 0.0};
                  segs.push_back(g); return; }
        F sc = 0; V pc = p0;
        F sy = u0.y >= 0 ? 1.0 : -1.0;
        // A ray starting exactly at a turning point leaves it toward lower
        // optical density: upward for k>0, downward for k<0.
        if (pc.y >= c.y0 && pc.y <= c.y1 && std::fabs(u0.y) < 1e-12)
            sy = c.k >= 0 ? 1.0 : -1.0;
        const F yTol = 1e-12 * std::max(1.0, c.y1 - c.y0);
        for (int guard = 0; guard < 128 && sc < S - 1e-14; ++guard) {
            // Strict interior test: a point on a boundary is handled by the
            // travel direction, so rays can actually leave the layer.
            const bool inside =
                (pc.y > c.y0 && pc.y < c.y1) ||
                (std::fabs(pc.y - c.y0) <= yTol && sy > 0) ||
                (std::fabs(pc.y - c.y1) <= yTol && sy < 0);
            if (!inside) {
                const V u = uInside(pc, sy);
                F sTo = Inf;
                F target = pc.y < c.y0 ? c.y0 : c.y1;
                if (pc.y < c.y0 && u.y > 0.0) sTo = (c.y0 - pc.y) / u.y;
                else if (pc.y > c.y1 && u.y < 0.0) sTo = (c.y1 - pc.y) / u.y;
                if (!(sTo > 0.0) || sc + sTo >= S) { pushStraight(sc, pc, sy, S); break; }
                pushStraight(sc, pc, sy, sc + sTo);
                pc.y = target;  // Snap to the boundary approached.
                continue;
            }
            const F wc = std::exp(-c.k * (pc.y - c.y0));
            const F Lc = mu == 0.0 ? 0.0 : Lw(wc);
            // Arc length to the layer boundary ahead.
            const F yb = sy > 0 ? c.y1 : c.y0;
            F sExit;
            if (mu == 0.0)
                sExit = std::fabs(yb - pc.y);  // Vertical ray: |u.y| == 1.
            else {
                const F wb = std::exp(-c.k * (yb - c.y0));
                sExit = (sy / c.k) * (Lw(wb) - Lc);
            }
            // Arc length to the turning point (L(w_turn) == 0).
            const F yTurn = mu == 0.0 ? 0.0 : c.y0 + std::log(amu) / c.k;
            const F sTurn = mu == 0.0 ? Inf : -(sy / c.k) * Lc;
            const bool canTurn = mu > 0.0 && sTurn > 1e-12 &&
                                 yTurn > c.y0 && yTurn < c.y1;
            F next = S - sc;
            bool turn = false, exit = false;
            if (canTurn && sTurn < next) { next = sTurn; turn = true; }
            if (sExit > 1e-14 && sExit < next) { next = sExit; turn = false; exit = true; }
            if (next <= 1e-14) {
                // Numerical stall at a boundary: snap and reclassify.
                pc.y = yb;
                continue;
            }
            pushInside(sc, pc, sy, sc + next);
            if (exit) pc.y = yb;  // Exact boundary height for the next segment.
            if (sc >= S - 1e-14) break;
            if (turn) sy = -sy;  // Reversed vertical motion, still in layer.
            // Otherwise we crossed a boundary and continue straight.
        }
        // Guarantee coverage of the full arc window.
        if (sc < S - 1e-14) {
            const bool inside = pc.y > c.y0 && pc.y < c.y1;
            if (inside) pushInside(sc, pc, sy, S);
            else pushStraight(sc, pc, sy, S);
        }
        if (segs.empty())
            throw std::runtime_error("grin: trajectory construction failed");
    }
};

// Conservative AABB of the whole arc from the coordinate extrema of the true
// trajectory. Horizontal coordinates are monotone on each branch and the
// vertical coordinate is monotone on every segment, so all extrema occur at
// segment junctions (which include both arc ends and every turn).
inline B curveBounds(const Traj& tr) {
    B b;
    const F pad = 1e-9 * std::max(1.0, tr.c.maxArc) + 1e-12;
    for (const Seg& g : tr.segs) {
        const V pe = tr.pos(g.b);
        for (V p : {g.pa, pe}) {
            b = merge(b, p);
        }
    }
    b.mi = b.mi - V(pad);
    b.ma = b.ma + V(pad);
    return b;
}

inline bool boxesOverlap(const B& a, const B& b) {
    for (int i = 0; i < 3; ++i)
        if (a.ma[i] < b.mi[i] || a.mi[i] > b.ma[i]) return false;
    return true;
}

// Barycentric coordinates of a point in the triangle plane.
inline bool barycentric(const Scene::Tri& tr, V p, F& bu, F& bv) {
    const V v2 = p - tr.p1;
    const F d00 = dot(tr.e1, tr.e1), d01 = dot(tr.e1, tr.e2),
            d11 = dot(tr.e2, tr.e2), d20 = dot(v2, tr.e1),
            d21 = dot(v2, tr.e2);
    const F den = d00 * d11 - d01 * d01;
    if (std::fabs(den) <= 1e-20) return false;  // Zero-area face.
    bu = (d11 * d20 - d01 * d21) / den;
    bv = (d00 * d21 - d01 * d20) / den;
    return true;
}

inline bool inTriangle(const Scene::Tri& tr, V p, F& bu, F& bv) {
    if (!barycentric(tr, p, bu, bv)) return false;
    const F tol = 1e-8;
    return bu >= -tol && bv >= -tol && bu + bv <= 1.0 + tol;
}

// Builds a production hit identical in shading data to Scene::isect, using
// the original object material and interpolated UV/normals.
inline GrinHit makeHit(Scene& sc, const Scene::Tri& tr, const Traj& traj, F s) {
    Obj& o = sc.os[tr.oi];
    const V p = traj.pos(s);
    F bu, bv;
    barycentric(tr, p, bu, bv);
    Ind& ia = o.fs[tr.fi], &ib = o.fs[tr.fi + 1], &ic = o.fs[tr.fi + 2];
    const V n = ia.n < 0 ? tr.n
                         : norm(intp(sc.G.ns[ia.n], sc.G.ns[ib.n],
                                      sc.G.ns[ic.n], bu, bv));
    const V t = ia.t < 0 ? V(0)
                         : intp(sc.G.ts[ia.t], sc.G.ts[ib.t],
                                sc.G.ts[ic.t], bu, bv);
    GrinHit gh;
    gh.hit = H{Surf(p, n, t), &o};
    gh.arc = s;
    gh.tangent = traj.uAt(s);
    gh.object = tr.oi;
    gh.face = tr.fi;
    return gh;
}

// Roots of f(s) = dot(N, x(s)) - d on [lo,hi], including tangential contacts.
// A trajectory that lies entirely in the triangle plane makes the face
// ignored. On every trajectory segment each component of u(s) is monotone,
// hence f' = dot(N,u) is monotone too: f is convex/concave with at most one
// stationary point, which isolates at most two crossing roots and one
// tangential contact per segment.
inline std::vector<F> planeRoots(const Traj& traj, V N, F d0, F lo, F hi,
                                 bool& coplanar) {
    std::vector<F> roots;
    coplanar = false;
    auto f = [&](F s) { return dot(N, traj.pos(s)) - d0; };
    auto fp = [&](F s) { return dot(N, traj.uAt(s)); };
    const F S = std::max(1.0, traj.c.maxArc);
    const F tolF = 1e-10 * S, tolD = 1e-12;

    // Coplanarity probe over segment endpoints, midpoints and junctions.
    F maxF = 0, maxFp = 0;
    for (const Seg& g : traj.segs) {
        for (F s : {g.a, 0.5 * (g.a + g.b), g.b}) {
            maxF = std::max(maxF, std::fabs(f(s)));
            maxFp = std::max(maxFp, std::fabs(fp(s)));
        }
    }
    if (maxF <= tolF && maxFp <= 1e-11) {
        coplanar = true;  // Whole arc embedded in the plane: ignore face.
        return roots;
    }

    auto bisect = [&](F a, F b, bool deriv) {
        auto gv = [&](F s) { return deriv ? fp(s) : f(s); };
        F va = gv(a);
        for (int it = 0; it < 100; ++it) {
            const F m = 0.5 * (a + b);
            const F vm = gv(m);
            if (vm == 0.0 || b - a < 1e-15 * S) return m;
            if ((va < 0) == (vm < 0)) { a = m; va = vm; } else b = m;
        }
        return 0.5 * (a + b);
    };
    auto monotoneRoot = [&](F a, F b) {
        // f is monotone on [a,b]; collect a crossing root or an endpoint hit.
        const F fa = f(a), fb = f(b);
        if (std::fabs(fa) <= tolF) roots.push_back(a);
        if (std::fabs(fb) <= tolF) roots.push_back(b);
        if ((fa < 0) != (fb < 0) && std::fabs(fa) + std::fabs(fb) > 0)
            roots.push_back(bisect(a, b, false));
    };

    for (const Seg& g : traj.segs) {
        const F a = std::max(g.a, lo), b = std::min(g.b, hi);
        if (a > b + tolD) continue;
        const F da = fp(a), db = fp(b);
        if ((da < 0) != (db < 0) && std::fabs(da) + std::fabs(db) > 0) {
            const F st = bisect(a, b, true);  // Stationary point of f.
            monotoneRoot(a, st);
            monotoneRoot(st, b);
            if (std::fabs(f(st)) <= 1e-8 * S) roots.push_back(st);  // Tangency.
        } else {
            monotoneRoot(a, b);
        }
    }
    std::sort(roots.begin(), roots.end());
    std::vector<F> uniq;
    for (F s : roots) {
        if (s < lo - tolD || s > hi + tolD) continue;
        s = std::max(lo, std::min(hi, s));
        if (uniq.empty() || std::fabs(s - uniq.back()) > 1e-11 * S)
            uniq.push_back(s);
    }
    return uniq;
}

}  // namespace grin_detail

// Index of the GRIN profile at a world height.
inline F grinIndexAt(const GrinConfig& c, F y) {
    return grin_detail::indexAt(c, y);
}

// Intersects a curved ray with the original scene triangles. The original BVH
// is traversed with conservative bounds derived from the true arc extrema;
// only leaves whose bounds overlap are opened and only the original triangles
// are tested against the curve. Ties resolve by object index, then face order.
inline op<GrinHit> intersectGrin(Scene& sc, const R& r, const GrinConfig& cfg,
                                 F arcMin = Eps) {
    grin_detail::validate(cfg, arcMin);
    if (!grin_detail::finiteAll(r.o) || !grin_detail::finiteAll(r.d))
        throw std::invalid_argument("grin: non-finite ray");
    if (dot(r.d, r.d) <= 0.0)
        throw std::invalid_argument("grin: ray direction must be non-zero");
    grinCounters.reset();
    if (sc.ns.empty() || sc.trs.empty()) return op<GrinHit>{};

    const grin_detail::Traj traj(r, cfg);
    const B cb = grin_detail::curveBounds(traj);
    const F S = std::max(1.0, cfg.maxArc);

    op<GrinHit> best;
    std::vector<I> stack;
    stack.push_back(0);
    while (!stack.empty()) {
        const Scene::N& n = sc.ns.at(stack.back());
        stack.pop_back();
        ++grinCounters.boundsTests;
        if (!grin_detail::boxesOverlap(n.b, cb)) continue;
        if (!n.leaf) { stack.push_back(n.c1); stack.push_back(n.c2); continue; }
        for (I i = n.s; i < n.e; ++i) {
            const Scene::Tri& tr = sc.trs[sc.ti[i]];
            if (dot(cross(tr.e1, tr.e2), cross(tr.e1, tr.e2)) <= 1e-20)
                continue;  // Zero-area face.
            if (!grin_detail::boxesOverlap(tr.b, cb)) continue;
            ++grinCounters.triangleTests;
            const F d0 = dot(tr.n, tr.p1);
            bool coplanar = false;
            std::vector<F> roots =
                grin_detail::planeRoots(traj, tr.n, d0, arcMin, cfg.maxArc,
                                        coplanar);
            if (coplanar) continue;
            for (F s : roots) {
                const V p = traj.pos(s);
                F bu, bv;
                if (!grin_detail::inTriangle(tr, p, bu, bv)) continue;
                GrinHit gh = grin_detail::makeHit(sc, tr, traj, s);
                if (!best || gh.arc < best->arc - 1e-12 * S) {
                    best = gh;
                } else if (std::fabs(gh.arc - best->arc) <= 1e-12 * S) {
                    if (gh.object < best->object ||
                        (gh.object == best->object && gh.face < best->face))
                        best = gh;
                }
            }
        }
    }
    return best;
}

// Endpoint position and tangent of a curved ray of length cfg.maxArc.
inline pair<V, V> grinEndpoint(const R& r, const GrinConfig& cfg) {
    grin_detail::validate(cfg, Eps);
    const grin_detail::Traj traj(r, cfg);
    return {traj.pos(cfg.maxArc), traj.uAt(cfg.maxArc)};
}

// GRIN path transport. The original camera and Obj::samp BSDF sampling are
// reused; explicit light sampling and its MIS are disabled, and emitters are
// accumulated with full weight. Each segment carries the radiance factor
// (n_start/n_end)^2. Surface scattering depth and Russian roulette follow the
// original convention; layer boundaries and turns consume neither.
inline V traceGrin(Scene& sc, Rng& rn, V pixelUV, const GrinConfig& cfg,
                   int maxBounces) {
    grin_detail::validate(cfg, Eps);
    V L, T(1);
    auto cam = sc.E.samp(rn, T::E, Surf(), pixelUV);
    if (!cam) return V();
    R ray = cam->r;
    T = T / cam->pcs;
    V w = cam->w;
    F nStart = grin_detail::indexAt(cfg, ray.o.y);

    for (I b = 0; b < maxBounces; ++b) {
        auto gh = intersectGrin(sc, ray, cfg);
        F nEnd;
        V endTan;
        if (!gh) {
            // Miss: query the environment with the far-end tangent.
            V endP;
            tie(endP, endTan) = grinEndpoint(ray, cfg);
            nEnd = grin_detail::indexAt(cfg, endP.y);
            if (Obj* env = sc.envL()) {
                const V Le = env->ev(T::EnvL, Surf(), {}, -endTan);
                L = L + T * w * Le * sq(nStart / nEnd);
            }
            break;
        }
        nEnd = grin_detail::indexAt(cfg, gh->hit.sp.p.y);
        endTan = gh->tangent;
        T = T * w * sq(nStart / nEnd);

        H hit = gh->hit;
        Obj* oH = hit.o;
        if (oH->t & T::L) {
            // Emitter hit: full weight, no NEE/MIS.
            L = L + T * oH->ev(oH->t & T::L, hit.sp, {}, -endTan);
            break;
        }

        // Russian roulette, same convention as the original transport loop.
        if (b > 3) {
            const F q = std::max(0.2, 1.0 - T.m());
            T = T / (1 - q);
            if (rn.u() < q) break;
        }

        // BSDF continuation driven by the arrival tangent; the scattered ray
        // starts at the hit point and bends through the medium again.
        const V wi = -endTan;
        auto s = oH->samp(rn, oH->t & ~T::L, hit.sp, wi);
        if (!s) break;
        T = T / s->pcs;
        w = s->w;
        ray = s->r;
        nStart = grin_detail::indexAt(cfg, ray.o.y);
    }
    return L;
}

#endif
