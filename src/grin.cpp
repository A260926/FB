#include "minpt_grin.h"
// GRIN medium: analytic trajectory of a stratified exponential index field,
// conservative traversal of the original scene BVH with one-dimensional
// root isolation, and path-tracing transport used by the CLI and example.

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

thread_local GrinWork grinWork;
void resetGrinWork() { grinWork = GrinWork{}; }

// --------------------------------------------------------------------------
// Validation and index field
// --------------------------------------------------------------------------
double grinIndex(const GrinConfig& cfg, double y) {
    if (y < cfg.y0) return cfg.n0;
    if (y > cfg.y1) return cfg.n0 * std::exp(cfg.k * (cfg.y1 - cfg.y0));
    return cfg.n0 * std::exp(cfg.k * (y - cfg.y0));
}

static bool finiteV(const V& v) {
    return std::isfinite(v.x) && std::isfinite(v.y) &&
           std::isfinite(v.z);
}

void grinCheckConfig(const GrinConfig& cfg, double arcMin) {
    auto bad = [](const char* msg) { throw std::invalid_argument(msg); };
    if (!std::isfinite(cfg.y0) || !std::isfinite(cfg.y1) ||
        !std::isfinite(cfg.n0) || !std::isfinite(cfg.k) ||
        !std::isfinite(cfg.maxArc))
        bad("GrinConfig contains non-finite values");
    if (!(cfg.y1 > cfg.y0)) bad("GrinConfig requires y1 > y0");
    if (!(arcMin >= 0.0)) bad("GrinConfig requires arcMin >= 0");
    if (!(cfg.maxArc > arcMin)) bad("GrinConfig requires maxArc > arcMin");
    if (!(std::fabs(cfg.k) <= 2.0)) bad("GrinConfig requires |k| <= 2");
    if (!(cfg.n0 > 0.0)) bad("GrinConfig requires positive n0");
    const double nTop = cfg.n0 * std::exp(cfg.k * (cfg.y1 - cfg.y0));
    const double nLo = std::min(cfg.n0, nTop);
    const double nHi = std::max(cfg.n0, nTop);
    if (!(nLo >= 0.25 && nHi <= 4.0))
        bad("GrinConfig layer index must stay within [0.25, 4]");
}

void grinCheckRay(const R& ray) {
    auto bad = [](const char* msg) { throw std::invalid_argument(msg); };
    if (!finiteV(ray.o) || !finiteV(ray.d)) bad("GRIN ray must be finite");
    if (dot(ray.d, ray.d) <= 0.0)
        bad("GRIN ray direction must be non-zero");
}

// --------------------------------------------------------------------------
// Analytic trajectory
//
// Inside the layer n(y) = nE exp(k (y-yE)). Only the horizontal optical
// momenta px = n ux and pz = n uz are conserved. With q = |(ux,uz)| at
// entry and the signed constant C0 = asinh(uy/q), C(t) = C0 + k t where t
// is arc length elapsed since entry:
//   y(t) = yE + (ln cosh C(t) - ln cosh C0) / k
//   n(t) = nE q cosh C(t),  uy(t) = tanh C(t)
//   ux(t) = ux0 / (q cosh C(t)),  uz(t) likewise
//   x(t) = xE + ux0/(q k) (atan(sinh C(t)) - atan(sinh C0))
// C0 carries the sign of the entry vertical direction, so C crosses zero at
// a turning point: the ray bends back and stays in the layer, never
// exiting there. q = 0 is the purely vertical elementary exponential case.
// --------------------------------------------------------------------------
namespace {

constexpr double GRIN_INF = std::numeric_limits<double>::infinity();

struct ExpEval { V p, u; double n; };

static ExpEval evalExp(const GrinPiece& e, double t) {
    if (e.vertical) {
        // dy/dt = sigma, n = nE exp(k sigma t), horizontal position fixed.
        return {V(e.xE, e.yE + e.sig * t, e.zE), V(0, e.sig, 0),
                e.nE * std::exp(e.kk * e.sig * t)};
    }
    const double C = e.C0 + e.kk * t;
    const double ch = std::cosh(C), sh = std::sinh(C);
    const double inv = 1.0 / (e.q * ch);
    const double dA = std::atan(sh) - std::atan(std::sinh(e.C0));
    const double f = 1.0 / (e.q * e.kk);
    return {
        V(e.xE + e.ux0 * f * dA,
          e.yE + (std::log(ch) - std::log(std::cosh(e.C0))) / e.kk,
          e.zE + e.uz0 * f * dA),
        V(e.ux0 * inv, std::tanh(C), e.uz0 * inv),
        e.nE * e.q * ch};
}

// Small absolute slack so float-rounded bounds never clip the true curve.
static B slacken(B b, double span) {
    const double d = 1e-12 * std::max(1.0, span);
    b.mi = b.mi - V(d);
    b.ma = b.ma + V(d);
    return b;
}

} // namespace

GrinPath::GrinPath(const V& origin, const V& dir, const GrinConfig& cfg,
                   double arcMax) {
    V p = origin, u = dir;
    double s = 0.0;
    while (s < arcMax - 1e-15) {
        const double remain = arcMax - s;
        // A point sitting exactly on a boundary belongs to the layer only
        // when the ray is entering it; an outward ray continues straight
        // in the constant-index region.
        const bool inside = p.y > cfg.y0 && p.y < cfg.y1;
        const bool entering =
            (std::fabs(p.y - cfg.y0) <= 1e-12 && u.y > 0.0) ||
            (std::fabs(p.y - cfg.y1) <= 1e-12 && u.y < 0.0);
        const bool inLayer = cfg.k != 0.0 && (inside || entering);
        if (!inLayer) {
            // Constant-index region: straight line up to a layer boundary.
            double tb = GRIN_INF;
            if (cfg.k != 0.0) {
                if (p.y < cfg.y0 && u.y > 0.0) tb = (cfg.y0 - p.y) / u.y;
                else if (p.y > cfg.y1 && u.y < 0.0)
                    tb = (cfg.y1 - p.y) / u.y;
            }
            if (tb >= remain) {
                GrinPiece g;
                g.exp = false; g.s0 = s; g.s1 = arcMax;
                g.origin = p; g.dir = u; g.nConst = grinIndex(cfg, p.y);
                pieces_.push_back(g);
                bounds_ = merge(bounds_, p);
                bounds_ = merge(bounds_, p + u * remain);
                break;
            }
            GrinPiece g;
            g.exp = false; g.s0 = s; g.s1 = s + tb;
            g.origin = p; g.dir = u; g.nConst = grinIndex(cfg, p.y);
            pieces_.push_back(g);
            bounds_ = merge(bounds_, p);
            bounds_ = merge(bounds_, p + u * tb);
            p = p + u * tb;
            p.y = (p.y < 0.5 * (cfg.y0 + cfg.y1)) ? cfg.y0 : cfg.y1;
            s += tb;
            continue;
        }
        // Exponential layer piece.
        GrinPiece e;
        e.exp = true; e.kk = cfg.k;
        e.nE = grinIndex(cfg, p.y); e.yE = p.y;
        e.xE = p.x; e.zE = p.z;
        e.ux0 = u.x; e.uz0 = u.z;
        e.sig = u.y >= 0.0 ? 1.0 : -1.0;
        e.q = std::sqrt(u.x * u.x + u.z * u.z);
        e.vertical = e.q <= 0.0;
        // Signed entry constant; tanh(C0) = uy exactly.
        if (!e.vertical) e.C0 = std::asinh(u.y / e.q);

        // Arc length t > 0 at which the piece reaches y0 or y1. C = C0+k t
        // can reach either +Cb or -Cb; take the first positive crossing.
        double tOut = GRIN_INF;
        if (e.vertical) {
            for (double yb : {cfg.y0, cfg.y1}) {
                const double t = e.sig * (yb - e.yE);
                if (t > 1e-12) tOut = std::min(tOut, t);
            }
        } else {
            const double lch0 = std::log(std::cosh(e.C0));
            for (double yb : {cfg.y0, cfg.y1}) {
                const double rhs = lch0 + e.kk * (yb - e.yE);
                if (rhs < 0.0) continue;                    // cosh C >= 1
                const double Cb = std::acosh(std::exp(rhs));
                for (double sgn : {-1.0, 1.0}) {
                    const double t = (sgn * Cb - e.C0) / e.kk;
                    if (t > 1e-12) tOut = std::min(tOut, t);
                }
            }
        }
        const double tEnd = std::min(tOut, remain);
        e.s0 = s; e.s1 = s + tEnd;
        pieces_.push_back(e);

        // Conservative extrema: x,z are monotone in the layer; y turns at
        // C = 0, which must be included instead of being mistaken for an
        // exit.
        ExpEval a = evalExp(e, 0.0), b = evalExp(e, tEnd);
        bounds_ = merge(bounds_, a.p);
        bounds_ = merge(bounds_, b.p);
        if (!e.vertical) {
            const double tTurn = -e.C0 / e.kk;
            if (tTurn > 0.0 && tTurn < tEnd)
                bounds_ = merge(bounds_, evalExp(e, tTurn).p);
        }
        if (tOut >= remain) break;
        p = b.p;
        p.y = (p.y <= 0.5 * (cfg.y0 + cfg.y1)) ? cfg.y0 : cfg.y1;
        u = b.u;
        s += tEnd;
    }
    bounds_ = slacken(bounds_, arcMax);
}

const GrinPiece& GrinPath::pieceAt(double s) const {
    size_t lo = 0, hi = pieces_.size();
    while (lo + 1 < hi) {
        size_t mid = (lo + hi) / 2;
        if (pieces_[mid].s0 <= s) lo = mid; else hi = mid;
    }
    return pieces_[lo];
}

V GrinPath::point(double s) const {
    const GrinPiece& g = pieceAt(s);
    if (!g.exp) return g.origin + g.dir * (s - g.s0);
    return evalExp(g, s - g.s0).p;
}

V GrinPath::tangent(double s) const {
    const GrinPiece& g = pieceAt(s);
    if (!g.exp) return g.dir;
    return evalExp(g, s - g.s0).u;
}

double GrinPath::indexAt(double s) const {
    const GrinPiece& g = pieceAt(s);
    if (!g.exp) return g.nConst;
    return evalExp(g, s - g.s0).n;
}

// --------------------------------------------------------------------------
// Curve / AABB overlap per piece (conservative coordinate-range test)
// --------------------------------------------------------------------------
namespace {

bool straightHitsBox(const GrinPiece& g, const B& box, double lo,
                     double hi) {
    double t0 = lo - g.s0, t1 = hi - g.s0;
    for (int ax = 0; ax < 3; ++ax) {
        const double d = g.dir[ax], o = g.origin[ax];
        if (std::fabs(d) < 1e-15) {
            if (o < box.mi[ax] || o > box.ma[ax]) return false;
            continue;
        }
        double a = (box.mi[ax] - o) / d, b = (box.ma[ax] - o) / d;
        if (a > b) std::swap(a, b);
        t0 = std::max(t0, a);
        t1 = std::min(t1, b);
        if (t1 < t0) return false;
    }
    return true;
}

bool expHitsBox(const GrinPiece& g, const B& box, double lo, double hi) {
    const double ta = lo - g.s0, tb = hi - g.s0;
    const ExpEval ea = evalExp(g, ta), eb = evalExp(g, tb);
    // ux and uz keep their entry sign throughout the layer, so the
    // horizontal coordinates are monotone on each piece.
    for (int ax : {0, 2}) {
        const double a = ea.p[ax], b = eb.p[ax];
        if (std::min(a, b) > box.ma[ax] || std::max(a, b) < box.mi[ax])
            return false;
    }
    double yLo = std::min(ea.p.y, eb.p.y), yHi = std::max(ea.p.y, eb.p.y);
    if (!g.vertical) {
        const double tTurn = -g.C0 / g.kk;
        if (tTurn > ta && tTurn < tb) {
            const double yt = evalExp(g, tTurn).p.y;
            yLo = std::min(yLo, yt);
            yHi = std::max(yHi, yt);
        }
    }
    return yHi >= box.mi.y && yLo <= box.ma.y;
}

bool pieceHitsBox(const GrinPiece& g, const B& box, double lo, double hi) {
    return g.exp ? expHitsBox(g, box, lo, hi)
                 : straightHitsBox(g, box, lo, hi);
}

// Plane residual f(s) = dot(N, P(s) - A).
double planeResidual(const GrinPath& path, const V& N, const V& A,
                     double s) {
    return dot(N, path.point(s) - A);
}

// Barycentric coordinates of P in the original triangle. The three
// components are returned; the point is inside when all are >= -eps.
bool barycentric(const Scene::Tri& tr, const V& P, double& b0, double& b1,
                 double& b2) {
    const V d = P - tr.p1;
    const V cr = cross(tr.e1, tr.e2);
    const double denom = dot(tr.n, cr);
    if (std::fabs(denom) <= 1e-20) return false;       // degenerate face
    b1 = dot(tr.n, cross(d, tr.e2)) / denom;
    b2 = dot(tr.n, cross(tr.e1, d)) / denom;
    b0 = 1.0 - b1 - b2;
    const double eps = 1e-8;
    return b0 >= -eps && b1 >= -eps && b2 >= -eps;
}

struct Candidate {
    double s;
    int oi, fi, leafTri;
};

} // namespace

// --------------------------------------------------------------------------
// Curved-ray intersection against the original BVH
// --------------------------------------------------------------------------
std::optional<GrinHit> intersectGrin(Scene& scene, const R& ray,
                                     const GrinConfig& cfg, double arcMin) {
    grinCheckConfig(cfg, arcMin);
    grinCheckRay(ray);
    resetGrinWork();
    const double arcMax = cfg.maxArc;
    const V u = norm(ray.d);
    GrinPath path(ray.o, u, cfg, arcMax);

    // Root isolation grid. A triangle plane cuts an exponential piece in
    // at most two points; a uniform sign-change scan plus an explicit
    // stationary-point check finds crossings and isolated tangencies alike.
    auto subdivs = [&](double span) {
        return std::max(64, int(std::ceil(4.0 * span)));
    };
    const double tol = 1e-8 * std::max(1.0, arcMax);
    std::vector<Candidate> hits;

    auto tryTriangle = [&](const Scene::Tri& tr, int leafTri) {
        const V cr = cross(tr.e1, tr.e2);
        if (dot(cr, cr) <= 0.0) return;                  // zero-area face
        const V N = tr.n, A = tr.p1;
        bool allCoplanar = true;
        std::vector<double> roots;
        auto addRoot = [&](double s) {
            for (double q : roots)
                if (std::fabs(q - s) <= 1e-9 * std::max(1.0, arcMax)) return;
            roots.push_back(s);
        };
        for (const GrinPiece& g : path.pieces()) {
            const double lo = std::max(arcMin, g.s0);
            const double hi = std::min(arcMax, g.s1);
            if (hi < lo) continue;
            if (!pieceHitsBox(g, tr.b, lo, hi)) continue;
            const double fL = planeResidual(path, N, A, lo);
            const double fH = planeResidual(path, N, A, hi);
            if (!g.exp) {
                if (std::fabs(fL) <= tol && std::fabs(fH) <= tol)
                    continue;   // whole straight segment lies in the plane
                allCoplanar = false;
                if (fL * fH <= 0.0) {
                    double a = lo, b = hi, fa = fL;
                    for (int it = 0; it < 80; ++it) {
                        const double m = 0.5 * (a + b);
                        const double fm = planeResidual(path, N, A, m);
                        if (fa * fm <= 0.0) b = m;
                        else { a = m; fa = fm; }
                    }
                    addRoot(0.5 * (a + b));
                }
                continue;
            }
            // Exponential piece: scan for sign changes (up to two roots)
            // and for stationary near-zero residuals (tangent contact).
            const int grid = subdivs(hi - lo);
            double prevS = lo, prevF = fL;
            bool coplanar = std::fabs(fL) <= tol;
            for (int j = 1; j <= grid; ++j) {
                const double s = lo + (hi - lo) * j / grid;
                const double f = planeResidual(path, N, A, s);
                if (std::fabs(f) > tol) coplanar = false;
                if (prevF * f < 0.0) {
                    double a = prevS, b = s, fa = prevF;
                    for (int it = 0; it < 80; ++it) {
                        const double m = 0.5 * (a + b);
                        const double fm = planeResidual(path, N, A, m);
                        if (fa * fm <= 0.0) b = m;
                        else { a = m; fa = fm; }
                    }
                    addRoot(0.5 * (a + b));
                }
                prevS = s; prevF = f;
            }
            if (coplanar) continue;
            allCoplanar = false;
            // Stationary points of f inside the piece locate tangencies.
            auto df = [&](double s) {
                return dot(N, path.tangent(s));
            };
            double pa = lo, da = df(pa);
            for (int j = 1; j <= grid; ++j) {
                const double s = lo + (hi - lo) * j / grid;
                const double ds = df(s);
                if (da * ds < 0.0) {
                    double a = pa, b = s;
                    for (int it = 0; it < 80; ++it) {
                        const double m = 0.5 * (a + b);
                        if (df(a) * df(m) <= 0.0) b = m; else a = m;
                    }
                    const double st = 0.5 * (a + b);
                    if (std::fabs(planeResidual(path, N, A, st)) <= tol)
                        addRoot(st);
                }
                pa = s; da = ds;
            }
            // Endpoints count too (both ends of the query are included).
            if (std::fabs(fL) <= tol) addRoot(lo);
            if (std::fabs(fH) <= tol) addRoot(hi);
        }
        if (allCoplanar) return;     // whole trajectory inside this plane
        std::sort(roots.begin(), roots.end());
        // A plane may have two roots: test the barycentric domain first
        // and only accept the nearest root that is inside the triangle,
        // never stopping at an out-of-domain root.
        for (double s : roots) {
            if (s < arcMin - tol || s > arcMax + tol) continue;
            const V P = path.point(s);
            double b0, b1, b2;
            if (!barycentric(tr, P, b0, b1, b2)) continue;
            hits.push_back(Candidate{s, tr.oi, tr.fi, leafTri});
            break;
        }
    };

    // Traverse the original BVH with a conservative whole-path box test
    // followed by per-piece curve tests. Counts reflect real tree visits.
    std::vector<int> stack;
    stack.push_back(0);
    while (!stack.empty()) {
        const Scene::N& node = scene.ns.at(stack.back());
        stack.pop_back();
        ++grinWork.boundsTests;
        // Conservative curve test against the node bounds. The straight
        // chord is never used: a bent ray can reach a box its endpoints'
        // chord misses.
        bool overlap = false;
        for (const GrinPiece& g : path.pieces()) {
            const double lo = std::max(arcMin, g.s0);
            const double hi = std::min(arcMax, g.s1);
            if (hi < lo) continue;
            if (pieceHitsBox(g, node.b, lo, hi)) { overlap = true; break; }
        }
        if (!overlap) continue;
        if (!node.leaf) {
            stack.push_back(node.c1);
            stack.push_back(node.c2);
            continue;
        }
        for (int i = node.s; i < node.e; ++i) {
            ++grinWork.triangleTests;
            tryTriangle(scene.trs[scene.ti[i]], scene.ti[i]);
        }
    }

    if (hits.empty()) return {};
    // Nearest arc; ties resolved by original object index and then by the
    // triangle's order inside that object.
    std::sort(hits.begin(), hits.end(), [](const Candidate& a,
                                           const Candidate& b) {
        if (a.s != b.s) return a.s < b.s;
        if (a.oi != b.oi) return a.oi < b.oi;
        return a.fi < b.fi;
    });
    const Candidate& c = hits.front();
    const Scene::Tri& tr = scene.trs[c.leafTri];
    Obj& o = scene.os[tr.oi];
    const V P = path.point(c.s);
    double b0, b1, b2;
    barycentric(tr, P, b0, b1, b2);
    b0 = std::max(0.0, b0); b1 = std::max(0.0, b1); b2 = std::max(0.0, b2);
    const Ind& ia = o.fs[tr.fi], ib = o.fs[tr.fi + 1],
              ic = o.fs[tr.fi + 2];
    const V n = ia.n < 0
                    ? tr.n
                    : norm(intp(scene.G.ns[ia.n], scene.G.ns[ib.n],
                                 scene.G.ns[ic.n], b1, b2));
    const V t = ia.t < 0
                    ? V(0)
                    : intp(scene.G.ts[ia.t], scene.G.ts[ib.t],
                           scene.G.ts[ic.t], b1, b2);
    GrinHit gh;
    gh.hit = H{{P, n, t}, &o};
    gh.arc = c.s;
    gh.tangent = path.tangent(c.s);
    gh.object = tr.oi;
    gh.face = tr.fi;
    return gh;
}

// --------------------------------------------------------------------------
// Transport
// --------------------------------------------------------------------------
V traceGrin(Scene& scene, Rng& rng, V pixelUV, const GrinConfig& cfg,
            int maxBounces) {
    grinCheckConfig(cfg, Eps);
    V L, throughput(1);
    V wi = pixelUV;
    int ty = T::E;
    Obj* o = &scene.E;
    Surf sp;
    for (int b = 0; b < maxBounces; ++b) {
        auto sampled = o->samp(rng, ty, sp, wi);
        if (!sampled) break;
        auto [stype, r, w, pcs] = *sampled;
        throughput = throughput / pcs;
        throughput = throughput * w;

        grinCheckRay(r);
        const V u0 = norm(r.d);
        const double nStart = grinIndex(cfg, r.o.y);
        auto gh = intersectGrin(scene, r, cfg, Eps);

        double nEnd;
        V endTangent;
        if (gh) {
            nEnd = grinIndex(cfg, gh->hit.sp.p.y);
            endTangent = gh->tangent;
        } else {
            // Far clip: query the environment with the far-end tangent.
            GrinPath far(r.o, u0, cfg, cfg.maxArc);
            endTangent = far.tangent(cfg.maxArc);
            nEnd = far.indexAt(cfg.maxArc);
        }
        // Radiance carried along a segment scales with (n_start/n_end)^2.
        const double scale = sq(nStart / nEnd);
        throughput = throughput * V(scale);

        if (!gh) {
            Obj* env = scene.envL();
            if (!env) break;
            L = L + throughput *
                    env->ev(T::EnvL, Surf{}, {}, -endTangent);
            break;
        }
        H h = gh->hit;
        Obj* oH = h.o;
        if (oH->t & T::L)
            L = L + throughput *
                    oH->ev(oH->t & T::L, h.sp, {}, -endTangent);

        // Surface scattering depth and Russian roulette follow the original
        // convention; layer boundaries and turns consume neither.
        if (b > 3) {
            const double q = std::max(0.2, 1.0 - throughput.m());
            throughput = throughput / (1.0 - q);
            if (rng.u() < q) break;
        }
        wi = -endTangent;
        o = oH;
        sp = h.sp;
        ty = o->t & ~T::L;
    }
    return L;
}
