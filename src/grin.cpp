// Runtime support for the gradient-index extension.
//
// The medium index is n(y) = n0 * exp(k * clamp(y - y0, 0, y1 - y0)).  Inside
// the layer grad(n) = k n ey, so the ray equation
//     dx/ds = u,   du/ds = (grad(n) - u dot(u, grad(n))) / n
// has the invariants n*u.x, n*u.z and n^2 = ph^2 + w^2 (ph: horizontal
// optical momentum, w = n*u.y).  Writing w = ph sinh(theta) turns the
// vertical motion into theta(s) = theta0 + k s, with
//     u_y(s)  = tanh(theta),   n(s) = ph cosh(theta)
//     y(s)    = y0 + log(n(s) / n0) / k
//     along uh: h(s) = (2/k) atan(sinh(k ds / 2) / cosh((theta0+theta)/2))
// and u(s) = uh / cosh(theta) + ey tanh(theta).  A turn (u_y = 0) is just
// theta = 0 and is not a boundary event.  Outside the layer the ray is
// straight.  A trajectory is therefore a short list of pieces.  Each layer
// piece is split at its turn, and each piece is monotone in y and in the
// horizontal displacement; its coordinate-wise AABB is then the box of its
// two ends, which is conservative, and the intersection with a triangle plane
// has at most two roots (isolated on the two sides of the single critical
// point).

#include "minpt_grin.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <vector>

long long BoundsTests = 0;
long long TriangleTests = 0;

// The counters are also updated from the parallel renderer in minpt.cpp, so
// use relaxed atomic adds on the plain long long variables (the tests read
// them serially).
static void addCounter(long long& c, long long v) {
#if defined(__GNUC__) || defined(__clang__)
    __atomic_add_fetch(&c, v, __ATOMIC_RELAXED);
#else
    c += v;
#endif
}

namespace {

constexpr double kInf = 1e+10;

bool finite1(double v) { return std::isfinite(v); }

double nAt(const GrinConfig& g, double y) {
    if (y <= g.y0) return g.n0;
    if (y >= g.y1) return g.n0 * std::exp(g.k * (g.y1 - g.y0));
    return g.n0 * std::exp(g.k * (y - g.y0));
}

void validate(const R& r, const GrinConfig& g, double arcMin) {
    if (!finite1(g.y0) || !finite1(g.y1) || !finite1(g.n0) ||
        !finite1(g.k) || !finite1(g.maxArc) || !finite1(arcMin))
        throw std::invalid_argument("grin: configuration must be finite");
    if (!(g.y1 > g.y0))
        throw std::invalid_argument("grin: y1 must be greater than y0");
    if (!(g.maxArc > arcMin) || !(arcMin >= 0))
        throw std::invalid_argument("grin: need maxArc > arcMin >= 0");
    if (std::abs(g.k) > 2)
        throw std::invalid_argument("grin: |k| must be at most 2");
    if (!(g.n0 > 0))
        throw std::invalid_argument("grin: n0 must be positive");
    const double nmax = g.n0 * std::exp(g.k * (g.y1 - g.y0));
    if (!(g.n0 >= 0.25 && g.n0 <= 4.0 && nmax >= 0.25 && nmax <= 4.0))
        throw std::invalid_argument("grin: index outside [0.25, 4]");
    if (!finite1(r.o.x) || !finite1(r.o.y) || !finite1(r.o.z) ||
        !finite1(r.d.x) || !finite1(r.d.y) || !finite1(r.d.z))
        throw std::invalid_argument("grin: ray must be finite");
    const double len2 = dot(r.d, r.d);
    if (!(len2 > 0) || !finite1(len2))
        throw std::invalid_argument("grin: direction must be nonzero");
}

bool curved(const GrinConfig& g) { return std::abs(g.k) > 1e-9; }

V horizontal(V u) { return V(u.x, 0, u.z); }

// A single trajectory piece.  A straight (Line) piece or an inside-layer
// (Curve) piece, both evaluated by true arc length from the segment origin.
struct Seg {
    bool curve = false;
    double s0 = 0, s1 = 0;
    // Line data.
    V p0, u0;
    // Curve data, s measured from the piece start: theta = th0 + kk * ds.
    V c;        // point at the piece start
    V uh;       // unit horizontal direction
    double th0 = 0, kk = 0, ph = 0, gy = 0, gn0 = 1;

    V eval(double s) const {
        const double ds = s - s0;
        if (!curve) return p0 + u0 * ds;
        const double th = th0 + kk * ds;
        const double n = ph * std::cosh(th);
        const double h = hdisp(th, ds);
        const double y = gy + std::log(std::max(n / gn0, 1e-300)) / kk;
        return V(c.x + uh.x * h, y, c.z + uh.z * h);
    }
    V dir(double s) const {
        if (!curve) return u0;
        const double th = th0 + kk * (s - s0);
        return uh * (1.0 / std::cosh(th)) + V(0, std::tanh(th), 0);
    }
    // Horizontal distance travelled since the piece start.  With
    // theta' = kk and h' = sech(theta) one has
    // h(th) = (2/kk) atan(sinh((th - th0)/2) / cosh((th + th0)/2)),
    // the stable form of the difference of 2 atan(tanh(theta/2)).
    double hdisp(double th, double ds) const {
        const double a = kk * ds * 0.5;
        const double u = std::sinh(a);
        const double v = std::cosh((th + th0) * 0.5);
        return (2.0 / kk) * std::atan2(u, v);
    }
};

struct Bend {
    std::vector<Seg> segs;
    double sMax = 0;
    V origin;
    double clampArc(double s) const { return std::max(0.0, std::min(sMax, s)); }
    const Seg* find(double s) const {
        for (const Seg& g : segs)
            if (s <= g.s1 || &g == &segs.back()) return &g;
        return nullptr;
    }
    V eval(double s) const {
        const Seg* g = find(s);
        return g ? g->eval(clampArc(s)) : origin;
    }
    V dir(double s) const {
        const Seg* g = find(s);
        return g ? g->dir(clampArc(s)) : V(0, 1, 0);
    }
};

enum Region { kLow, kIn, kHigh };

Region regionOf(const GrinConfig& g, V p, V u) {
    if (p.y < g.y0) return kLow;
    if (p.y > g.y1) return kHigh;
    if (p.y == g.y0 && u.y < 0) return kLow;
    if (p.y == g.y1 && u.y > 0) return kHigh;
    return kIn;
}

Seg lineSeg(double a, double b, V p, V u) {
    Seg s;
    s.curve = false;
    s.s0 = a;
    s.s1 = b;
    s.p0 = p;
    s.u0 = u;
    return s;
}

// Inside-layer curve anchored at (p, u).  th0 yields u_y = tanh(th0).
Seg curveSeg(double a, double b, V p, V uh, double ph, double th0,
             const GrinConfig& g) {
    Seg s;
    s.curve = true;
    s.s0 = a;
    s.s1 = b;
    s.c = p;
    s.uh = uh;
    s.th0 = th0;
    s.kk = g.k;
    s.ph = ph;
    s.gy = g.y0;
    s.gn0 = g.n0;
    return s;
}

// Builds the pieces covering [0, maxArc] from start point p and unit
// direction u.
void buildBendImpl(const GrinConfig& g, V p, V u, Bend& out) {
    out.sMax = g.maxArc;
    out.origin = p;
    const double epsS = 1e-12 * std::max(1.0, g.maxArc);
    const double n1 = g.n0 * std::exp(g.k * (g.y1 - g.y0));
    double s = 0;
    int guard = 0;
    while (s < g.maxArc - 1e-12 && guard++ < 256) {
        const double remain = g.maxArc - s;
        const Region rg = regionOf(g, p, u);
        if (rg == kLow || rg == kHigh) {
            double sEnter = kInf;
            if (rg == kLow && u.y > 0)
                sEnter = (g.y0 - p.y) / u.y;
            else if (rg == kHigh && u.y < 0)
                sEnter = (g.y1 - p.y) / u.y;
            if (!(sEnter > 0) || sEnter >= remain) {
                out.segs.push_back(lineSeg(s, g.maxArc, p, u));
                break;
            }
            out.segs.push_back(lineSeg(s, s + sEnter, p, u));
            p = p + u * sEnter;
            s += sEnter;
            continue;
        }

        // Inside the layer.
        const double ncur = nAt(g, p.y);
        const double uhLen = std::sqrt(u.x * u.x + u.z * u.z);
        const double ph = ncur * uhLen;
        if (!curved(g) || ph <= 1e-9 * ncur) {
            // Uniform medium, or a vertical ray that stays vertical.
            out.segs.push_back(lineSeg(s, g.maxArc, p, u));
            break;
        }
        const V uh = horizontal(u) / uhLen;
        const double th0 = std::asinh(ncur * u.y / ph);
        // Distance to the next layer boundary.
        double len = remain;
        bool mayExit = false;
        double exitY = 0;
        // n(y0) = n0 and n(y1) = n0 exp(k dy); a theta branch reaches one of
        // them whenever ph cosh(theta) equals that boundary index.  The
        // boundary is identified by the index value, not the sign of theta,
        // so this also covers negative k.
        for (int which = 0; which < 2; ++which) {
            const double c = (which == 0 ? g.n0 : n1) / ph;
            const double yb = (which == 0 ? g.y0 : g.y1);
            if (c < 1) continue;
            const double ac = std::acosh(c);
            for (double tv : {ac, -ac}) {
                const double ds = (tv - th0) / g.k;
                if (ds > epsS && ds < len) {
                    len = ds;
                    mayExit = true;
                    exitY = yb;
                }
            }
        }
        if (!mayExit && !(len > epsS)) {
            // Degenerate: no progress possible inside.  Fall through to a
            // straight line (this also keeps maxArc-bounded termination).
            out.segs.push_back(lineSeg(s, g.maxArc, p, u));
            break;
        }
        // Split at the turn so each curve piece has monotone y.
        double cuts[3] = {0.0, len, len};
        int nc = 2;
        const double sTurn = (0.0 - th0) / g.k;
        if (sTurn > epsS && sTurn < len - epsS) {
            cuts[1] = sTurn;
            cuts[2] = len;
            nc = 3;
        }
        Seg ref = curveSeg(s, s + len, p, uh, ph, th0, g);
        for (int i = 0; i + 1 < nc; ++i) {
            const double a = cuts[i], b = cuts[i + 1];
            if (!(b > a)) continue;
            const V pa = ref.eval(s + a);
            out.segs.push_back(
                curveSeg(s + a, s + b, pa, uh, ph, th0 + g.k * a, g));
        }
        p = ref.eval(s + len);
        if (mayExit) p.y = exitY;  // snap off round-off at the boundary
        u = ref.dir(s + len);
        s += len;
    }
}

void buildBend(const GrinConfig& g, V p, V u, Bend& out) {
    buildBendImpl(g, p, u, out);

}

B segBox(const Seg& s) {
    B b;
    b = merge(b, s.eval(s.s0));
    b = merge(b, s.eval(s.s1));
    return b;
}

bool overlap(const B& a, const B& b) {
    for (int i = 0; i < 3; ++i)
        if (a.ma[i] < b.mi[i] || b.ma[i] < a.mi[i]) return false;
    return true;
}

// Axis-aligned bounds of [s a, b] of a piece.  Conservatively padded just
// beyond the end points so that a contact exactly at the far end is still
// accepted by the node-overlap test.
B padBox(B b) {
    double* mi = &b.mi.x;
    double* ma = &b.ma.x;
    for (int i = 0; i < 3; ++i) {
        const double d = std::max(1e-9, (ma[i] - mi[i]) * 1e-9);
        mi[i] -= d;
        ma[i] += d;
    }
    return b;
}

double clampd(double v, double lo, double hi) {
    return std::max(lo, std::min(hi, v));
}

struct TriPlane {
    V p1, e1, e2, n;
    bool ok = false;
};

TriPlane planeOf(const Scene::Tri& tr) {
    TriPlane tp;
    tp.p1 = tr.p1;
    tp.e1 = tr.e1;
    tp.e2 = tr.e2;
    const V cr = cross(tr.e1, tr.e2);
    const double a2 = std::sqrt(dot(cr, cr));
    tp.ok = a2 > 1e-12;
    tp.n = tp.ok ? cr / a2 : V(0, 1, 0);
    return tp;
}

// Barycentric coordinates of a point of the triangle plane; false when the
// point is outside the triangle.
bool bary(const TriPlane& tp, V p, double& u, double& v) {
    const V q = p - tp.p1;
    const double d00 = dot(tp.e1, tp.e1), d01 = dot(tp.e1, tp.e2);
    const double d11 = dot(tp.e2, tp.e2);
    const double d20 = dot(q, tp.e1), d21 = dot(q, tp.e2);
    const double den = d00 * d11 - d01 * d01;
    if (!(std::abs(den) > 0)) return false;
    u = (d11 * d20 - d01 * d21) / den;
    v = (d00 * d21 - d01 * d20) / den;
    const double eb = 1e-9;
    return u >= -eb && v >= -eb && u + v <= 1 + eb;
}

double planeF(const Seg& g, const TriPlane& tp, double s) {
    return dot(tp.n, g.eval(s) - tp.p1);
}

void bisect(const Seg& g, const TriPlane& tp, double lo, double hi, double flo,
            double tol, std::vector<double>& out) {
    for (int i = 0; i < 100; ++i) {
        const double mid = 0.5 * (lo + hi);
        const double fm = planeF(g, tp, mid);
        if (fm == 0 || hi - lo <= tol) {
            out.push_back(mid);
            return;
        }
        if ((flo < 0) != (fm < 0)) {
            hi = mid;
        } else {
            lo = mid;
            flo = fm;
        }
    }
    out.push_back(0.5 * (lo + hi));
}

// Appends the arc lengths inside [s0, s1] where the piece crosses the triangle
// plane.  Sets `coplanar` when the whole piece lies inside that plane.
void planeRoots(const Seg& g, const TriPlane& tp, double scale,
                std::vector<double>& out, bool& coplanar) {
    const double tol = 1e-9 * scale;
    const double s0 = g.s0, s1 = g.s1;
    if (!(s1 > s0)) return;
    const double f0 = planeF(g, tp, s0);
    const double f1 = planeF(g, tp, s1);
    if (!g.curve) {
        // A straight piece parallel to and inside the plane is coplanar; one
        // that only touches it at a single end is an isolated contact.
        if (std::abs(f0) <= tol && std::abs(f1) <= tol) {
            const double dn = dot(tp.n, g.u0);
            if (std::abs(dn) <= 1e-14) {
                coplanar = true;
                return;
            }
        }
        if (std::abs(f0) <= tol) out.push_back(s0);
        if (std::abs(f1) <= tol) out.push_back(s1);
        if ((f0 < 0) != (f1 < 0))
            bisect(g, tp, s0, s1, f0, 1e-14 * scale, out);
        return;
    }
    // Curve piece: isolate the single critical point of F, if any.
    const double nhu = dot(tp.n, g.uh);
    const double ny = tp.n.y;
    double br[3] = {s0, s1, s1};
    int nb = 2;
    double f[3] = {f0, f1, 0.0};
    if (std::abs(ny) > 1e-15) {
        const double thC = std::asinh(-nhu / ny);
        const double sc = s0 + (thC - g.th0) / g.kk;
        if (sc > s0 && sc < s1) {
            br[1] = sc;
            br[2] = s1;
            nb = 3;
            f[1] = planeF(g, tp, sc);
            f[2] = f1;
        }
    }
    // A piece lying wholly inside the plane (both ends and the critical
    // point on it) is ignored, as required.  A genuine tangency only has the
    // critical point on the plane, so its ends are away from it.
    bool allOn = std::abs(f[0]) <= tol && std::abs(f[nb - 1]) <= tol;
    if (allOn && (nb == 2 || std::abs(f[1]) <= tol)) {
        coplanar = true;
        return;
    }
    for (int i = 0; i + 1 < nb; ++i) {
        const double a = br[i], b = br[i + 1];
        if (std::abs(f[i]) <= tol) out.push_back(a);
        if (i + 2 == nb && std::abs(f[i + 1]) <= tol) out.push_back(b);
        if ((f[i] < 0) != (f[i + 1] < 0) && f[i] != 0 && f[i + 1] != 0)
            bisect(g, tp, a, b, f[i], 1e-14 * scale, out);
    }
    // Genuine tangency: the critical point is a double root of F.  Accept it
    // when the critical value is small compared with the tolerance scale
    // (round-off in y at the turn is ~1e-16, far below this), which is the
    // touching-contact case; a merely nearby minimum is rejected.
    if (nb == 3 && std::abs(f[1]) <= 1e-6 * scale) out.push_back(br[1]);
}

void traverse(Scene& sc, const Seg& seg, const B& box, const GrinConfig& cfg,
              double arcMin, double scale, std::optional<GrinHit>& best,
              double& bestArc, long long& bounds, long long& tris) {
    if (sc.ns.empty() || sc.ti.empty()) return;
    const double tie = 1e-9 * scale;
    std::vector<int> stack;
    stack.push_back(0);
    std::vector<double> roots;
    while (!stack.empty()) {
        const int ni = stack.back();
        stack.pop_back();
        const Scene::N& node = sc.ns[ni];
        ++bounds;
        if (!overlap(node.b, box)) continue;
        if (!node.leaf) {
            stack.push_back(node.c1);
            stack.push_back(node.c2);
            continue;
        }
        for (int i = node.s; i < node.e; ++i) {
            const int t = sc.ti[i];
            ++tris;
            const TriPlane tp = planeOf(sc.trs[t]);
            if (!tp.ok) continue;
            bool coplanar = false;
            roots.clear();
            planeRoots(seg, tp, scale, roots, coplanar);
            if (coplanar || roots.empty()) continue;
            const Scene::Tri& tr = sc.trs[t];
            for (double sr : roots) {
                if (sr < arcMin - 1e-12 || sr > cfg.maxArc + 1e-12) continue;
                sr = clampd(sr, seg.s0, seg.s1);
                const V pos = seg.eval(sr);
                double u, v;
                if (!bary(tp, pos, u, v)) continue;
                bool take = false;
                if (!best)
                    take = true;
                else if (sr < bestArc - tie)
                    take = true;
                else if (std::abs(sr - bestArc) <= tie) {
                    if (tr.oi < best->object)
                        take = true;
                    else if (tr.oi == best->object && tr.fi < best->face)
                        take = true;
                }
                if (!take) continue;
                Obj& o = sc.os[tr.oi];
                const Ind& i0 = o.fs[tr.fi];
                const Ind& i1 = o.fs[tr.fi + 1];
                const Ind& i2 = o.fs[tr.fi + 2];
                V nn = i0.n < 0 ? tr.n
                                : norm(intp(sc.G.ns[i0.n], sc.G.ns[i1.n],
                                            sc.G.ns[i2.n], u, v));
                V tt = i0.t < 0 ? V(0)
                                : intp(sc.G.ts[i0.t], sc.G.ts[i1.t],
                                       sc.G.ts[i2.t], u, v);
                GrinHit gh;
                gh.hit = H{Surf{pos, nn, tt}, &o};
                gh.arc = sr;
                gh.tangent = seg.dir(sr);
                gh.object = tr.oi;
                gh.face = tr.fi;
                best = gh;
                bestArc = sr;
            }
        }
    }
}

}  // namespace

void validateGrinConfig(const GrinConfig& cfg) {
    R dummy{V(0), V(0, 1, 0)};
    validate(dummy, cfg, 0.0);
}

double grinIndexAt(const GrinConfig& cfg, double y) { return nAt(cfg, y); }

GrinState grinStateAt(const R& r, const GrinConfig& cfg, double arc) {
    validate(r, cfg, 0.0);
    const V u = norm(r.d);
    Bend bend;
    buildBend(cfg, r.o, u, bend);
    GrinState st;
    const double s = bend.clampArc(arc);
    st.p = bend.segs.empty() ? r.o : bend.eval(s);
    st.tangent = bend.segs.empty() ? u : bend.dir(s);
    st.n = nAt(cfg, st.p.y);
    return st;
}

std::optional<GrinHit> intersectGrin(Scene& scene, const R& r,
                                     const GrinConfig& cfg, double arcMin) {
    validate(r, cfg, arcMin);
    const V u = norm(r.d);
    Bend bend;
    buildBend(cfg, r.o, u, bend);
    std::optional<GrinHit> best;
    double bestArc = kInf;
    const double scale = std::max(1.0, cfg.maxArc);
    long long bnds = 0, tris = 0;
    for (const Seg& seg : bend.segs) {
        if (seg.s1 < arcMin - 1e-12) continue;
        const B box = padBox(segBox(seg));
        traverse(scene, seg, box, cfg, arcMin, scale, best, bestArc, bnds,
                 tris);
    }
    addCounter(BoundsTests, bnds);
    addCounter(TriangleTests, tris);
    return best;
}

V traceGrin(Scene& scene, Rng& rng, V pixelUV, const GrinConfig& cfg,
            int maxBounces) {
    validateGrinConfig(cfg);
    V L, T(1), wi = pixelUV;
    I ty = T::E;
    Obj* o = &scene.E;
    Surf sp;
    for (I b = 0; b < maxBounces; b++) {
        auto s = o->samp(rng, ty, sp, wi);
        if (!s) break;
        auto [t, r, w, pcs] = *s;
        T = T / pcs;
        T = T * w;

        R ray = r;
        ray.d = norm(r.d);
        const double nStart = nAt(cfg, ray.o.y);
        auto hit = intersectGrin(scene, ray, cfg, Eps);

        GrinState end;
        if (hit) {
            end.p = hit->hit.sp.p;
            end.tangent = hit->tangent;
            end.n = nAt(cfg, end.p.y);
        } else {
            end = grinStateAt(ray, cfg, cfg.maxArc);
        }
        const double ratio = nStart / end.n;
        T = T * (ratio * ratio);

        if (hit) {
            Obj* oH = hit->hit.o;
            if (oH->t & T::L)
                L = L + T * oH->ev(oH->t & T::L, hit->hit.sp, {},
                                   -end.tangent);
            wi = -end.tangent;
            o = oH;
            sp = hit->hit.sp;
            ty = oH->t & ~T::L;
        } else {
            Obj* env = scene.envL();
            if (env) {
                Surf dummy;
                L = L + T * env->ev(T::EnvL, dummy, {}, -end.tangent);
            }
            break;
        }

        if (b > 3) {
            F q = max(.2, 1 - T.m());
            T = T / (1 - q);
            if (rng.u() < q) break;
        }
    }
    return L;
}
