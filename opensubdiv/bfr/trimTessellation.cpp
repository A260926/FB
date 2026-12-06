//
//   Conservative-bound adaptive clipping and conforming trimmed
//   tessellation for regular Bfr Catmull-Clark bicubic patches.
//
//   Algorithm outline
//   -----------------
//   * Every selected face exposes its exact Bfr regular bicubic evaluation
//     (position + analytic derivatives + channel-0 face-varying UV).  The
//     plane scalar g(u,v) = dot(n, P(u,v)) + d is a bicubic polynomial on
//     the face parameter square; its monomial coefficients are recovered by
//     exact-degree fitting to Bfr evaluations and converted to Bernstein
//     (Bézier) form.  Bézier convex-hull ranges give *conservative* bounds
//     on g over every adaptive cell, and control-difference Hessian bounds
//     give a conservative linear-interpolation error bound per cell.
//   * A quadtree planner subdivides cells while the sign range is unresolved
//     (which discovers interior closed contours even when every coarse
//     corner is on the same side) or while the error bound exceeds the
//     geometric tolerance.  Simple transverse crossing cells are emitted;
//     unresolved configurations at maxDepth are a hard failure.
//   * Knots on coarse edges are coordinated through a global edge schedule
//     built from the topology (canonical endpoint order): plane crossings
//     are solved as cubic roots (polished against real Bfr evaluation),
//     and the union of both incident faces' adaptive edge partitions is
//     refined with a conservative chord-error bound.  Adjacent faces share
//     one global key per edge knot and therefore one position index and
//     identical sub-segments.
//   * Each leaf polygon is triangulated with ear clipping; every corner
//     keeps its own face parameter, FVar UV and analytic normal, so UV
//     seams are preserved while geometric edge positions are shared.
//

#include "opensubdiv/bfr/trimTessellation.h"
#include "opensubdiv/bfr/clipSurface.h"

#include <opensubdiv/far/topologyRefiner.h>
#include <opensubdiv/far/topologyLevel.h>
#include <opensubdiv/bfr/refinerSurfaceFactory.h>
#include <opensubdiv/bfr/surface.h>
#include <opensubdiv/sdc/types.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <functional>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace OpenSubdiv {
namespace OPENSUBDIV_VERSION {
namespace Bfr {
namespace trim_detail {

// ---------------------------------------------------------------------------
// Small vector math
// ---------------------------------------------------------------------------

struct V3 {
    double x = 0.0, y = 0.0, z = 0.0;
    V3() = default;
    V3(double a, double b, double c) : x(a), y(b), z(c) {}
    explicit V3(std::array<double, 3> const & a) : x(a[0]), y(a[1]), z(a[2]) {}
    explicit V3(double const a[3]) : x(a[0]), y(a[1]), z(a[2]) {}
    std::array<double, 3> arr() const { return { x, y, z }; }
};

inline V3 operator+(V3 const & a, V3 const & b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
inline V3 operator-(V3 const & a, V3 const & b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
inline V3 operator*(V3 const & a, double s) { return { a.x * s, a.y * s, a.z * s }; }
inline V3 operator*(double s, V3 const & a) { return a * s; }
inline double dot(V3 const & a, V3 const & b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline V3 cross(V3 const & a, V3 const & b) {
    return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x };
}
inline double vlen(V3 const & a) { return std::sqrt(dot(a, a)); }
inline V3 vnorm(V3 const & a) { double l = vlen(a); return a * (1.0 / l); }

struct Plane {
    V3 n;
    double d = 0.0;
};

constexpr double DEG_REL_EPS = 1e-11;       // polynomial-identity slack
constexpr double HULL_REL_EPS = 1e-12;      // conservative hull widening
constexpr double ZERO_G_EPS = 1e-8;         // g treated as "on plane" at a knot
constexpr double END_ROOT_EPS = 1e-10;      // root too close to a coarse corner
constexpr double MATCH_PARAM_EPS = 1e-9;    // canonical knot matching
constexpr int ROOT_ISOLATE_DEPTH = 22;
constexpr long long MAX_CELLS_TOTAL = 6000000;
constexpr double MIN_TANGENT_LEN = 1e-3;
constexpr double MAX_TANGENT_LEN = 100.0;
constexpr double MIN_TANGENT_SIN = 1e-4;
constexpr double MIN_GRAD_NORM = 1e-3;

// ---------------------------------------------------------------------------
// Bicubic polynomial model: fitting, Bezier form, subdivision, bounds
// ---------------------------------------------------------------------------

struct BezPatch {
    double g[4][4] = {};
    V3 p[4][4];
};

struct BicubicModel {
    double gm[4][4] = {};   // monomial coefficients of g(u,v)
    V3 pm[4][4];            // monomial coefficients of P(u,v)
    BezPatch root;          // bicubic Bezier controls over [0,1]^2
};

static void invertVandermonde4(double const t[4], double inv[4][4]) {
    double m[4][8];
    for (int i = 0; i < 4; ++i) {
        double tp = 1.0;
        for (int a = 0; a < 4; ++a) {
            m[i][a] = tp;
            m[i][4 + a] = (i == a) ? 1.0 : 0.0;
            tp *= t[i];
        }
    }
    for (int col = 0; col < 4; ++col) {
        int piv = col;
        for (int r = col + 1; r < 4; ++r)
            if (std::fabs(m[r][col]) > std::fabs(m[piv][col])) piv = r;
        if (piv != col) for (int k = 0; k < 8; ++k) std::swap(m[col][k], m[piv][k]);
        double d = m[col][col];
        for (int k = 0; k < 8; ++k) m[col][k] /= d;
        for (int r = 0; r < 4; ++r) if (r != col) {
            double f = m[r][col];
            for (int k = 0; k < 8; ++k) m[r][k] -= f * m[col][k];
        }
    }
    for (int i = 0; i < 4; ++i) for (int j = 0; j < 4; ++j) inv[i][j] = m[i][4 + j];
}

// Bernstein degree-3 monomial conversion factor cf[i][a] = C(i,a)/C(3,a),
// the coefficient of Bernstein control i contributed by monomial t^a.
static double const CF[4][4] = {
    { 1.0,        0.0,        0.0,        0.0 },
    { 1.0,        1.0 / 3.0,  0.0,        0.0 },
    { 1.0,        2.0 / 3.0,  1.0 / 3.0,  0.0 },
    { 1.0,        1.0,        1.0,        1.0 }
};

template <class EvalPos>
static BicubicModel fitBicubicModel(EvalPos const & evalPos, Plane const & pl) {
    BicubicModel mdl;
    double const nodes[4] = { 0.0, 1.0 / 3.0, 2.0 / 3.0, 1.0 };
    double vinv[4][4];
    invertVandermonde4(nodes, vinv);

    V3 val[4][4]; // val[vNode][uNode]
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j)
            val[i][j] = evalPos(nodes[j], nodes[i]);

    // Fit u coefficients for each v node, then v coefficients.
    V3 ku[4][4]; // ku[a][i]: coefficient of u^a sampled at v=nodes[i]
    for (int i = 0; i < 4; ++i)
        for (int a = 0; a < 4; ++a) {
            V3 s;
            for (int j = 0; j < 4; ++j) s = s + val[i][j] * vinv[a][j];
            ku[a][i] = s;
        }
    for (int a = 0; a < 4; ++a)
        for (int b = 0; b < 4; ++b) {
            V3 c;
            for (int i = 0; i < 4; ++i) c = c + ku[a][i] * vinv[b][i];
            mdl.pm[a][b] = c;
            mdl.gm[a][b] = dot(pl.n, c) + ((a == 0 && b == 0) ? pl.d : 0.0);
        }

    // Monomial -> tensor cubic Bezier controls over [0,1]^2.
    for (int bi = 0; bi < 4; ++bi) {
        for (int bj = 0; bj < 4; ++bj) {
            V3 pc;
            double gc = 0.0;
            for (int a = 0; a <= bj; ++a) {
                double fu = CF[bj][a];
                for (int b = 0; b <= bi; ++b) {
                    double fv = CF[bi][b];
                    double w = fu * fv;
                    pc = pc + mdl.pm[a][b] * w;
                    gc += mdl.gm[a][b] * w;
                }
            }
            mdl.root.p[bi][bj] = pc;
            mdl.root.g[bi][bj] = gc;
        }
    }
    return mdl;
}

static void splitCubic1D(double const c[4], double t, double L[4], double R[4]) {
    double d[4][4];
    for (int i = 0; i < 4; ++i) d[0][i] = c[i];
    for (int r = 1; r <= 3; ++r)
        for (int i = 0; i <= 3 - r; ++i)
            d[r][i] = (1.0 - t) * d[r - 1][i] + t * d[r - 1][i + 1];
    L[0] = d[0][0]; L[1] = d[1][0]; L[2] = d[2][0]; L[3] = d[3][0];
    R[0] = d[3][0]; R[1] = d[2][1]; R[2] = d[1][2]; R[3] = d[0][3];
}

static void splitCubic1D(V3 const c[4], double t, V3 L[4], V3 R[4]) {
    V3 d[4][4];
    for (int i = 0; i < 4; ++i) d[0][i] = c[i];
    for (int r = 1; r <= 3; ++r)
        for (int i = 0; i <= 3 - r; ++i)
            d[r][i] = d[r - 1][i] * (1.0 - t) + d[r - 1][i + 1] * t;
    L[0] = d[0][0]; L[1] = d[1][0]; L[2] = d[2][0]; L[3] = d[3][0];
    R[0] = d[3][0]; R[1] = d[2][1]; R[2] = d[1][2]; R[3] = d[0][3];
}

static double bezierEval4(double const c[4], double t) {
    double mt = 1.0 - t;
    return mt * mt * mt * c[0] + 3.0 * mt * mt * t * c[1] +
           3.0 * mt * t * t * c[2] + t * t * t * c[3];
}

// Split a bicubic patch along u (second index) at its midpoint.
static void splitPatchU(BezPatch const & b, BezPatch & lo, BezPatch & hi) {
    for (int i = 0; i < 4; ++i) {
        double gc[4] = { b.g[i][0], b.g[i][1], b.g[i][2], b.g[i][3] };
        double gl[4], gr[4];
        splitCubic1D(gc, 0.5, gl, gr);
        for (int j = 0; j < 4; ++j) { lo.g[i][j] = gl[j]; hi.g[i][j] = gr[j]; }
        V3 pc[4] = { b.p[i][0], b.p[i][1], b.p[i][2], b.p[i][3] };
        V3 pl[4], pr[4];
        splitCubic1D(pc, 0.5, pl, pr);
        for (int j = 0; j < 4; ++j) { lo.p[i][j] = pl[j]; hi.p[i][j] = pr[j]; }
    }
}

// Split a bicubic patch along v (first index) at its midpoint.
static void splitPatchV(BezPatch const & b, BezPatch & lo, BezPatch & hi) {
    for (int j = 0; j < 4; ++j) {
        double gc[4] = { b.g[0][j], b.g[1][j], b.g[2][j], b.g[3][j] };
        double gl[4], gr[4];
        splitCubic1D(gc, 0.5, gl, gr);
        for (int i = 0; i < 4; ++i) { lo.g[i][j] = gl[i]; hi.g[i][j] = gr[i]; }
        V3 pc[4] = { b.p[0][j], b.p[1][j], b.p[2][j], b.p[3][j] };
        V3 pl[4], pr[4];
        splitCubic1D(pc, 0.5, pl, pr);
        for (int i = 0; i < 4; ++i) { lo.p[i][j] = pl[i]; hi.p[i][j] = pr[i]; }
    }
}

// Conservative bound on ||P(t) - chord(t)|| for a cubic Bezier segment.
// The degree-3 elevation of the endpoint chord has controls
// L_i = (1-i/3) C0 + (i/3) C3; the error controls E_i = C_i - L_i have the
// convex-hull property, so max_i ||E_i|| is a rigorous upper bound.
static double chordErrorBound(V3 const c[4]) {
    double m = 0.0;
    for (int i = 0; i < 4; ++i) {
        double w = static_cast<double>(i) / 3.0;
        V3 chordCtrl = c[0] * (1.0 - w) + c[3] * w;
        m = std::max(m, vlen(c[i] - chordCtrl));
    }
    return m;
}

// Cubic Bezier sub-curve controls for the parameter interval [a,b].
static void subcurve1D(V3 const c[4], double a, double b, V3 out[4]) {
    V3 L1[4], R1[4];
    splitCubic1D(c, a, L1, R1);
    double t2 = (b - a) / (1.0 - a);
    V3 L2[4], R2[4];
    splitCubic1D(R1, t2, L2, R2);
    for (int i = 0; i < 4; ++i) out[i] = L2[i];
}

// Conservative cell-wide bound on the maximum second derivative of P with
// respect to the actual (u,v) coordinates, from Bezier control differences.
static double hessianBound(BezPatch const & b, double hu, double hv) {
    double mu = 0.0, mv = 0.0, muv = 0.0;
    // d2/du2: u is the second control index j; second differences start at k=0,1.
    for (int i = 0; i < 4; ++i)
        for (int k = 0; k < 2; ++k)
            mu = std::max(mu, vlen(b.p[i][k + 2] - b.p[i][k + 1] * 2.0 + b.p[i][k]));
    mu *= 6.0 / (hu * hu);
    // d2/dv2: v is the first control index i.
    for (int j = 0; j < 4; ++j)
        for (int k = 0; k < 2; ++k)
            mv = std::max(mv, vlen(b.p[k + 2][j] - b.p[k + 1][j] * 2.0 + b.p[k][j]));
    mv *= 6.0 / (hv * hv);
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) {
            V3 dm = (b.p[i + 1][j + 1] - b.p[i][j + 1]) -
                    (b.p[i + 1][j] - b.p[i][j]);
            muv = std::max(muv, vlen(dm));
        }
    muv *= 9.0 / (hu * hv);
    return std::max(mu, std::max(mv, muv));
}

// ---------------------------------------------------------------------------
// Cubic root isolation against the real evaluator (used for clip curves)
// ---------------------------------------------------------------------------

static double bisectScalar(std::function<double(double)> const & f, double lo, double hi) {
    double flo = f(lo);
    double fhi = f(hi);
    if (flo == 0.0) return lo;
    if (fhi == 0.0) return hi;
    for (int it = 0; it < 90; ++it) {
        double m = 0.5 * (lo + hi);
        double fm = f(m);
        if (fm == 0.0 || hi - lo < 1e-17) return m;
        if ((flo < 0.0) == (fm < 0.0)) { lo = m; flo = fm; }
        else { hi = m; fhi = fm; }
    }
    return 0.5 * (lo + hi);
}

struct CubicRoots {
    std::vector<double> roots;
    bool ambiguous = false; // tangent / unresolved multiplicity
};

static CubicRoots findCubicRoots(std::array<double, 4> c,
                                 std::function<double(double)> const & g) {
    CubicRoots res;
    double scale = 1.0;
    for (double v : c) scale = std::max(scale, std::fabs(v));
    double eps = HULL_REL_EPS * scale + 1e-15;

    std::function<void(std::array<double, 4>, double, double, int)> isolate =
        [&](std::array<double, 4> cc, double a, double b, int depth) {
            double lo = cc[0], hi = cc[0];
            for (double v : cc) { lo = std::min(lo, v); hi = std::max(hi, v); }
            if (hi < -eps || lo > eps) return; // constant sign, no root
            if (depth >= ROOT_ISOLATE_DEPTH || (b - a) < 2e-12) {
                double ga = g(a), gb = g(b);
                if (ga == 0.0) res.roots.push_back(a);
                else if (gb == 0.0) res.roots.push_back(b);
                else if (ga * gb < 0.0) res.roots.push_back(bisectScalar(g, a, b));
                else res.ambiguous = true; // likely tangent / double root
                return;
            }
            std::array<double, 4> L{}, R{};
            splitCubic1D(cc.data(), 0.5, L.data(), R.data());
            double m = 0.5 * (a + b);
            isolate(L, a, m, depth + 1);
            isolate(R, m, b, depth + 1);
        };
    isolate(c, 0.0, 1.0, 0);

    std::sort(res.roots.begin(), res.roots.end());
    std::vector<double> dedup;
    for (double r : res.roots) {
        if (!dedup.empty() && std::fabs(r - dedup.back()) < 1e-11) continue;
        dedup.push_back(r);
    }
    res.roots = dedup;
    return res;
}

// ---------------------------------------------------------------------------
// Topology coordination map over the coarse level (level 0)
// ---------------------------------------------------------------------------

struct TopoMap {
    int numV = 0, numF = 0, numE = 0;
    std::vector<int> edgeA, edgeB;                 // canonical endpoint ids
    std::vector<std::vector<int>> edgeFaces;       // incident coarse faces
    std::map<std::pair<int, int>, int> pairEdge;
    std::vector<std::array<int, 4>> faceVerts;     // face corner vertex ids
    std::vector<std::array<int, 4>> faceEdge;     // global edge id per local segment
    std::vector<std::array<int, 4>> faceDir;      // +1 local t == canonical a->b
};

static bool buildTopoMap(Far::TopologyRefiner const & ref, TopoMap & t,
                         std::string & error) {
    if (ref.GetSchemeType() != Sdc::SCHEME_CATMARK) {
        error = "ClipRegularSurfaceMesh: only Catmull-Clark topology is supported";
        return false;
    }
    Far::TopologyLevel const & lvl = ref.GetLevel(0);
    t.numV = lvl.GetNumVertices();
    t.numF = lvl.GetNumFaces();
    t.numE = lvl.GetNumEdges();

    for (int f = 0; f < t.numF; ++f) {
        if (lvl.IsFaceHole(f)) {
            error = "ClipRegularSurfaceMesh: hole faces are not supported";
            return false;
        }
    }
    if (ref.HasHoles()) {
        error = "ClipRegularSurfaceMesh: topology contains holes";
        return false;
    }

    t.faceVerts.resize(t.numF);
    for (int f = 0; f < t.numF; ++f) {
        Far::ConstIndexArray fv = lvl.GetFaceVertices(f);
        if (fv.size() != 4) {
            error = "ClipRegularSurfaceMesh: only quadrilateral faces are supported";
            return false;
        }
        for (int k = 0; k < 4; ++k) t.faceVerts[f][k] = fv[k];
    }

    for (int v = 0; v < t.numV; ++v) {
        if (lvl.IsVertexNonManifold(v)) {
            error = "ClipRegularSurfaceMesh: non-manifold vertex is not supported";
            return false;
        }
        if (lvl.GetVertexSharpness(v) != 0.0f) {
            error = "ClipRegularSurfaceMesh: explicit vertex creases are not supported";
            return false;
        }
    }

    t.edgeA.resize(t.numE);
    t.edgeB.resize(t.numE);
    t.edgeFaces.resize(t.numE);
    for (int e = 0; e < t.numE; ++e) {
        Far::ConstIndexArray ev = lvl.GetEdgeVertices(e);
        if (ev.size() != 2) {
            error = "ClipRegularSurfaceMesh: invalid edge topology";
            return false;
        }
        int a = std::min(ev[0], ev[1]);
        int b = std::max(ev[0], ev[1]);
        t.edgeA[e] = a;
        t.edgeB[e] = b;
        t.pairEdge[{ a, b }] = e;

        if (lvl.IsEdgeNonManifold(e)) {
            error = "ClipRegularSurfaceMesh: non-manifold edge is not supported";
            return false;
        }
        float sharp = lvl.GetEdgeSharpness(e);
        bool infSharp = lvl.IsEdgeInfSharp(e);
        bool semiSharp = lvl.IsEdgeSemiSharp(e);
        bool boundary = lvl.IsEdgeBoundary(e);
        if (semiSharp) {
            error = "ClipRegularSurfaceMesh: explicit semi-sharp edges are not supported";
            return false;
        }
        // Boundary interpolation (e.g. VTX_BOUNDARY_EDGE_ONLY) tags cage
        // boundary edges as infinitely sharp; those are implicit boundary
        // handling, not explicit user creases, and the supported regular
        // interior faces do not depend on them.  Reject every other sharp tag.
        if (sharp != 0.0f && !(boundary && infSharp)) {
            error = "ClipRegularSurfaceMesh: explicit sharp edges are not supported";
            return false;
        }

        Far::ConstIndexArray ef = lvl.GetEdgeFaces(e);
        if (ef.size() > 2) {
            error = "ClipRegularSurfaceMesh: edge with more than two incident faces";
            return false;
        }
        for (int k = 0; k < ef.size(); ++k) t.edgeFaces[e].push_back(ef[k]);
    }

    t.faceEdge.resize(t.numF);
    t.faceDir.resize(t.numF);
    for (int f = 0; f < t.numF; ++f) {
        for (int i = 0; i < 4; ++i) {
            int va = t.faceVerts[f][i];
            int vb = t.faceVerts[f][(i + 1) % 4];
            auto it = t.pairEdge.find({ std::min(va, vb), std::max(va, vb) });
            if (it == t.pairEdge.end()) {
                error = "ClipRegularSurfaceMesh: failed to map face edge";
                return false;
            }
            int e = it->second;
            t.faceEdge[f][i] = e;
            t.faceDir[f][i] = (va == t.edgeA[e] && vb == t.edgeB[e]) ? 1 : -1;
        }
    }

    // Oriented manifold: the two faces of every interior edge must traverse
    // it in opposite directions relative to the canonical endpoint order.
    for (int e = 0; e < t.numE; ++e) {
        if (t.edgeFaces[e].size() != 2) continue;
        int f0 = t.edgeFaces[e][0];
        int f1 = t.edgeFaces[e][1];
        int d0 = 0, d1 = 0;
        for (int i = 0; i < 4; ++i) {
            if (t.faceEdge[f0][i] == e) d0 = t.faceDir[f0][i];
            if (t.faceEdge[f1][i] == e) d1 = t.faceDir[f1][i];
        }
        if (d0 == 0 || d1 == 0 || d0 == d1) {
            error = "ClipRegularSurfaceMesh: cage winding is not consistently oriented";
            return false;
        }
    }
    return true;
}

// ---------------------------------------------------------------------------
// Per-face Bfr evaluation context
// ---------------------------------------------------------------------------

static std::array<double, 2> edgeUV(int edgeI, double t) {
    switch (edgeI) {
    case 0: return { t, 0.0 };
    case 1: return { 1.0, t };
    case 2: return { 1.0 - t, 1.0 };
    default: return { 0.0, 1.0 - t };
    }
}

struct FaceCtx {
    int face = -1;
    std::array<int, 4> cv{};
    OpenSubdiv::Bfr::Surface<double> posSurf;
    std::vector<double> posPatch;
    OpenSubdiv::Bfr::Surface<double> uvSurf;
    std::vector<double> uvPatch;
    BicubicModel model;
    std::array<int, 4> edgeId{};
    std::array<int, 4> edgeDir{};

    V3 evalPos(double u, double v) const {
        double uv[2] = { u, v };
        double P[3];
        posSurf.Evaluate(uv, posPatch.data(),
                         OpenSubdiv::Bfr::Surface<double>::PointDescriptor(3, 3), P);
        return V3(P);
    }
    void evalDeriv(double u, double v, V3 & P, V3 & Du, V3 & Dv) const {
        double uv[2] = { u, v };
        double p[3], du[3], dv[3];
        posSurf.Evaluate(uv, posPatch.data(),
                         OpenSubdiv::Bfr::Surface<double>::PointDescriptor(3, 3),
                         p, du, dv);
        P = V3(p); Du = V3(du); Dv = V3(dv);
    }
    bool evalUV(double u, double v, std::array<double, 2> & tex) const {
        double uv[2] = { u, v };
        double t[2];
        uvSurf.Evaluate(uv, uvPatch.data(),
                        OpenSubdiv::Bfr::Surface<double>::PointDescriptor(2, 2), t);
        tex = { t[0], t[1] };
        return std::isfinite(t[0]) && std::isfinite(t[1]);
    }
    double evalG(Plane const & pl, double u, double v) const {
        return dot(pl.n, evalPos(u, v)) + pl.d;
    }
    double gradNorm(Plane const & pl, double u, double v) const {
        V3 P, Du, Dv;
        evalDeriv(u, v, P, Du, Dv);
        return std::sqrt(dot(pl.n, Du) * dot(pl.n, Du) +
                         dot(pl.n, Dv) * dot(pl.n, Dv));
    }
    V3 edgePos(int edgeI, double t) const {
        std::array<double, 2> uv = edgeUV(edgeI, t);
        return evalPos(uv[0], uv[1]);
    }
};

static bool checkTangents(FaceCtx const & fc, double u, double v,
                          std::string & error) {
    V3 P, Du, Dv;
    fc.evalDeriv(u, v, P, Du, Dv);
    double lu = vlen(Du), lv = vlen(Dv);
    if (!std::isfinite(lu) || !std::isfinite(lv) ||
        lu < MIN_TANGENT_LEN || lu > MAX_TANGENT_LEN ||
        lv < MIN_TANGENT_LEN || lv > MAX_TANGENT_LEN) {
        error = "ClipRegularSurfaceMesh: surface tangent length outside the "
                "supported range [1e-3,100]";
        return false;
    }
    double sn = vlen(cross(Du, Dv)) / (lu * lv);
    if (!std::isfinite(sn) || sn < MIN_TANGENT_SIN) {
        error = "ClipRegularSurfaceMesh: parametric tangents are nearly parallel";
        return false;
    }
    return true;
}

// Scalar g Bezier controls of one local edge in local edge parameter t.
static std::array<double, 4> edgeGControls(FaceCtx const & fc, int i) {
    std::array<double, 4> c{};
    BezPatch const & b = fc.model.root;
    switch (i) {
    case 0: for (int j = 0; j < 4; ++j) c[j] = b.g[0][j]; break;       // v=0, t=u
    case 1: for (int k = 0; k < 4; ++k) c[k] = b.g[k][3]; break;       // u=1, t=v
    case 2: for (int k = 0; k < 4; ++k) c[k] = b.g[3][3 - k]; break;    // v=1, t=1-u
    default: for (int k = 0; k < 4; ++k) c[k] = b.g[3 - k][0]; break;  // u=0, t=1-v
    }
    return c;
}

static std::array<V3, 4> edgePControls(FaceCtx const & fc, int i) {
    std::array<V3, 4> c;
    BezPatch const & b = fc.model.root;
    switch (i) {
    case 0: for (int j = 0; j < 4; ++j) c[j] = b.p[0][j]; break;
    case 1: for (int k = 0; k < 4; ++k) c[k] = b.p[k][3]; break;
    case 2: for (int k = 0; k < 4; ++k) c[k] = b.p[3][3 - k]; break;
    default: for (int k = 0; k < 4; ++k) c[k] = b.p[3 - k][0]; break;
    }
    return c;
}

static double modelScale(FaceCtx const & fc) {
    double s = 1.0;
    for (int i = 0; i < 4; ++i) for (int j = 0; j < 4; ++j)
        s = std::max(s, std::fabs(fc.model.root.g[i][j]));
    return s;
}

// ---------------------------------------------------------------------------
// Per-face line knot map (canonical doubles shared by adjacent cells)
// ---------------------------------------------------------------------------

struct LineMap {
    std::map<double, std::set<double>> hNodes; // fixed v -> u coords
    std::map<double, std::set<double>> vNodes; // fixed u -> v coords
    std::map<double, std::vector<double>> hRoots; // fixed v -> roots in u
    std::map<double, std::vector<double>> vRoots; // fixed u -> roots in v

    void addNode(double u, double v) {
        hNodes[v].insert(u);
        vNodes[u].insert(v);
    }
};

struct LeafPlan {
    double u0 = 0, u1 = 1, v0 = 0, v1 = 1;
    int kind = 0; // 0 keep, 1 reject, 2 clip
    int depth = 0;
};

struct FacePlan {
    int face = -1;
    std::vector<LeafPlan> leaves;
    LineMap lines;
    std::array<std::set<double>, 4> outerDyadic; // local edge t partitions
};

struct Cell {
    double u0, u1, v0, v1;
    BezPatch bz;
};

struct Budget { long long cells = 0; };

// Roots of g along a horizontal line v=fv (varying u) or vertical u=fu.
static std::vector<double> lineRoots(FaceCtx const & fc, LineMap & lm,
                                     Plane const & pl, bool horizontal, double fixed) {
    if (horizontal) {
        auto it = lm.hRoots.find(fixed);
        if (it != lm.hRoots.end()) return it->second;
        std::array<double, 4> c{};
        for (int j = 0; j < 4; ++j)
            c[j] = bezierEval4(std::array<double, 4>{
                fc.model.root.g[0][j], fc.model.root.g[1][j],
                fc.model.root.g[2][j], fc.model.root.g[3][j]}.data(), fixed);
        CubicRoots rr = findCubicRoots(c, [&](double u) { return fc.evalG(pl, u, fixed); });
        lm.hRoots[fixed] = rr.roots;
        return rr.roots;
    } else {
        auto it = lm.vRoots.find(fixed);
        if (it != lm.vRoots.end()) return it->second;
        std::array<double, 4> c{};
        for (int i = 0; i < 4; ++i)
            c[i] = bezierEval4(std::array<double, 4>{
                fc.model.root.g[i][0], fc.model.root.g[i][1],
                fc.model.root.g[i][2], fc.model.root.g[i][3]}.data(), fixed);
        CubicRoots rr = findCubicRoots(c, [&](double v) { return fc.evalG(pl, fixed, v); });
        lm.vRoots[fixed] = rr.roots;
        return rr.roots;
    }
}

static void recordOuterPartitions(FacePlan & plan, Cell const & c) {
    // side 0: bottom v=v0 == 0 -> edge 0, t = u
    if (c.v0 == 0.0) { plan.outerDyadic[0].insert(c.u0); plan.outerDyadic[0].insert(c.u1); }
    // side 1: right u=u1 == 1 -> edge 1, t = v
    if (c.u1 == 1.0) { plan.outerDyadic[1].insert(c.v0); plan.outerDyadic[1].insert(c.v1); }
    // side 2: top v=v1 == 1 -> edge 2, t = 1-u
    if (c.v1 == 1.0) { plan.outerDyadic[2].insert(1.0 - c.u0); plan.outerDyadic[2].insert(1.0 - c.u1); }
    // side 3: left u=u0 == 0 -> edge 3, t = 1-v
    if (c.u0 == 0.0) { plan.outerDyadic[3].insert(1.0 - c.v0); plan.outerDyadic[3].insert(1.0 - c.v1); }
}

static bool planCell(FaceCtx & fc, FacePlan & plan, ClipOptions const & opt,
                     Plane const & pl, Budget & budget, Cell const & cell, int depth,
                     std::string & error);

static bool splitAndRecurse(FaceCtx & fc, FacePlan & plan, ClipOptions const & opt,
                            Plane const & pl, Budget & budget, Cell const & c, int depth,
                            std::string & error) {
    double um = 0.5 * (c.u0 + c.u1);
    double vm = 0.5 * (c.v0 + c.v1);
    plan.lines.addNode(um, c.v0);
    plan.lines.addNode(c.u1, vm);
    plan.lines.addNode(um, c.v1);
    plan.lines.addNode(c.u0, vm);
    plan.lines.addNode(um, vm);

    BezPatch uLo, uHi;
    splitPatchU(c.bz, uLo, uHi);
    BezPatch c00bz, c01bz, c10bz, c11bz;
    splitPatchV(uLo, c00bz, c01bz); // v low / high for u-low
    splitPatchV(uHi, c10bz, c11bz); // v low / high for u-high

    Cell children[4] = {
        { c.u0, um, c.v0, vm, c00bz },
        { c.u0, um, vm, c.v1, c01bz },
        { um, c.u1, c.v0, vm, c10bz },
        { um, c.u1, vm, c.v1, c11bz }
    };
    for (Cell & ch : children)
        if (!planCell(fc, plan, opt, pl, budget, ch, depth + 1, error)) return false;
    return true;
}

static bool planCell(FaceCtx & fc, FacePlan & plan, ClipOptions const & opt,
                     Plane const & pl, Budget & budget, Cell const & c, int depth,
                     std::string & error) {
    ++budget.cells;
    if (budget.cells > MAX_CELLS_TOTAL) {
        error = "ClipRegularSurfaceMesh: adaptive subdivision resource limit exceeded";
        return false;
    }

    plan.lines.addNode(c.u0, c.v0);
    plan.lines.addNode(c.u1, c.v0);
    plan.lines.addNode(c.u1, c.v1);
    plan.lines.addNode(c.u0, c.v1);

    double gmin = c.bz.g[0][0], gmax = c.bz.g[0][0];
    double scale = 1.0;
    for (int i = 0; i < 4; ++i) for (int j = 0; j < 4; ++j) {
        gmin = std::min(gmin, c.bz.g[i][j]);
        gmax = std::max(gmax, c.bz.g[i][j]);
        scale = std::max(scale, std::fabs(c.bz.g[i][j]));
    }
    double hullEps = HULL_REL_EPS * scale + 1e-14;
    double lo = gmin - hullEps;
    double hi = gmax + hullEps;

    double hu = c.u1 - c.u0, hv = c.v1 - c.v0;
    double diag = std::sqrt(hu * hu + hv * hv);
    double M = hessianBound(c.bz, hu, hv);
    double errBound = 2.0 * M * diag * diag + 1e-12;
    bool errorOK = errBound <= opt.geometricTolerance;

    if (lo >= 0.0) {
        // Conservatively fully inside the retained half-space.
        if (errorOK) {
            plan.leaves.push_back({ c.u0, c.u1, c.v0, c.v1, 0 /*keep*/, depth });
            recordOuterPartitions(plan, c);
            return true;
        }
        if (depth >= opt.maxDepth) {
            error = "ClipRegularSurfaceMesh: geometric tolerance could not be reached "
                    "within maxDepth";
            return false;
        }
        return splitAndRecurse(fc, plan, opt, pl, budget, c, depth, error);
    }
    if (hi <= 0.0) {
        // Conservatively fully outside: no geometry from this cell.
        plan.leaves.push_back({ c.u0, c.u1, c.v0, c.v1, 1 /*reject*/, depth });
        recordOuterPartitions(plan, c);
        return true;
    }

    // Sign range straddles zero: resolve the local clip configuration.
    struct Cross { double u, v; };
    std::vector<Cross> crosses;
    auto addCross = [&](double u, double v) {
        for (Cross const & q : crosses)
            if (std::fabs(q.u - u) < 1e-11 && std::fabs(q.v - v) < 1e-11) return;
        crosses.push_back({ u, v });
    };
    double segEps = 1e-12;
    // side 0 bottom (v=v0, u in [u0,u1])
    for (double r : lineRoots(fc, plan.lines, pl, true, c.v0))
        if (r >= c.u0 - segEps && r <= c.u1 + segEps) addCross(std::max(c.u0, std::min(c.u1, r)), c.v0);
    // side 1 right (u=u1, v in [v0,v1])
    for (double r : lineRoots(fc, plan.lines, pl, false, c.u1))
        if (r >= c.v0 - segEps && r <= c.v1 + segEps) addCross(c.u1, std::max(c.v0, std::min(c.v1, r)));
    // side 2 top (v=v1, u in [u0,u1])
    for (double r : lineRoots(fc, plan.lines, pl, true, c.v1))
        if (r >= c.u0 - segEps && r <= c.u1 + segEps) addCross(std::max(c.u0, std::min(c.u1, r)), c.v1);
    // side 3 left (u=u0, v in [v0,v1])
    for (double r : lineRoots(fc, plan.lines, pl, false, c.u0))
        if (r >= c.v0 - segEps && r <= c.v1 + segEps) addCross(c.u0, std::max(c.v0, std::min(c.v1, r)));

    bool transverse = true;
    for (Cross const & x : crosses)
        if (fc.gradNorm(pl, x.u, x.v) < MIN_GRAD_NORM) transverse = false;

    if (crosses.size() == 2 && transverse && errorOK) {
        plan.leaves.push_back({ c.u0, c.u1, c.v0, c.v1, 2 /*clip*/, depth });
        recordOuterPartitions(plan, c);
        return true;
    }
    if (depth >= opt.maxDepth) {
        error = "ClipRegularSurfaceMesh: clip contour could not be resolved "
                "(closed loop, multiple branches or tangency) within maxDepth";
        return false;
    }
    return splitAndRecurse(fc, plan, opt, pl, budget, c, depth, error);
}

// ---------------------------------------------------------------------------
// Global coarse-edge schedules and shared position keys
// ---------------------------------------------------------------------------

struct Key {
    int kind = 0;       // 0 coarse vertex, 1 edge knot, 2 face parameter
    int a = 0, b = 0;
    double u = 0.0, v = 0.0;
    bool operator<(Key const & o) const {
        if (kind != o.kind) return kind < o.kind;
        if (a != o.a) return a < o.a;
        if (b != o.b) return b < o.b;
        if (u != o.u) return u < o.u;
        return v < o.v;
    }
    bool operator==(Key const & o) const {
        return kind == o.kind && a == o.a && b == o.b && u == o.u && v == o.v;
    }
};

struct EdgeKnot {
    double s = 0.0;     // canonical parameter along edgeA -> edgeB
    double tOwn = 0.0;  // owner-face local edge parameter
    V3 pos;
};

struct EdgeSchedule {
    int eid = -1;
    int va = -1, vb = -1;
    int ownerFaceIdx = -1; // index into the engine FaceCtx vector
    int ownerEdge = 0;
    int ownerDir = 1;      // canonical s -> owner local t: t = dir>0 ? s : 1-s
    std::vector<EdgeKnot> knots; // sorted by canonical s
};

struct Coord {
    std::map<int, int> edgeIndex; // global edge id -> schedules index
    std::vector<EdgeSchedule> schedules;
    std::map<int, V3> cornerPos;  // coarse vertex id -> canonical limit pos
};

struct PositionCache {
    std::map<Key, unsigned> index;
    std::vector<std::array<double, 3>> positions;
    unsigned get(Key const & k, V3 const & p) {
        auto it = index.find(k);
        if (it != index.end()) return it->second;
        unsigned id = static_cast<unsigned>(positions.size());
        index.emplace(k, id);
        positions.push_back(p.arr());
        return id;
    }
};

static bool mergeSortedUnique(std::vector<double> & v, double tol) {
    std::sort(v.begin(), v.end());
    std::vector<double> out;
    for (double x : v) {
        if (!out.empty() && std::fabs(x - out.back()) <= tol) continue;
        out.push_back(x);
    }
    v.swap(out);
    return true;
}

static bool buildSchedules(std::vector<FaceCtx> & fcs,
                           std::vector<FacePlan> & plans,
                           TopoMap const & topo,
                           std::vector<int> const & selectedSorted,
                           std::map<int, int> faceIdx,
                           Plane const & pl, ClipOptions const & opt,
                           Coord & coord, std::string & error) {
    // Canonical coarse-corner limit positions: first (lowest id) selected
    // face claiming a vertex evaluates that corner with the real Bfr surface.
    for (size_t fi = 0; fi < fcs.size(); ++fi) {
        FaceCtx const & fc = fcs[fi];
        for (int j = 0; j < 4; ++j) {
            int vid = fc.cv[j];
            if (coord.cornerPos.find(vid) != coord.cornerPos.end()) continue;
            static double const cornerUV[4][2] = {
                { 0.0, 0.0 }, { 1.0, 0.0 }, { 1.0, 1.0 }, { 0.0, 1.0 }
            };
            coord.cornerPos[vid] = fc.evalPos(cornerUV[j][0], cornerUV[j][1]);
        }
    }

    std::set<int> usedEdges;
    for (int f : selectedSorted)
        for (int i = 0; i < 4; ++i) usedEdges.insert(topo.faceEdge[f][i]);

    for (int eid : usedEdges) {
        int va = topo.edgeA[eid], vb = topo.edgeB[eid];
        std::vector<int> selFaces;
        for (int f : topo.edgeFaces[eid])
            if (faceIdx.find(f) != faceIdx.end()) selFaces.push_back(f);
        if (selFaces.empty()) continue;
        std::sort(selFaces.begin(), selFaces.end());
        int ownerFace = selFaces[0];
        int ofi = faceIdx[ownerFace];
        FaceCtx & owner = fcs[ofi];
        int ownerEdge = -1, ownerDir = 0;
        for (int i = 0; i < 4; ++i) if (topo.faceEdge[ownerFace][i] == eid) {
            ownerEdge = i; ownerDir = topo.faceDir[ownerFace][i]; break;
        }
        if (ownerEdge < 0) { error = "ClipRegularSurfaceMesh: edge coordination failure"; return false; }

        std::array<double, 4> cOwn = edgeGControls(owner, ownerEdge);
        double degEps = DEG_REL_EPS * modelScale(owner) + 1e-12;
        double cmax = 0.0;
        for (double c : cOwn) cmax = std::max(cmax, std::fabs(c));
        if (cmax <= degEps) {
            error = "ClipRegularSurfaceMesh: a whole coarse edge lies in the clip plane; "
                    "degenerate coplanar clipping is not supported";
            return false;
        }

        // Transverse cubic roots in owner-local edge parameter.
        auto gEdge = [&](double t) {
            std::array<double, 2> uv = edgeUV(ownerEdge, t);
            return owner.evalG(pl, uv[0], uv[1]);
        };
        CubicRoots rr = findCubicRoots(cOwn, gEdge);
        if (rr.ambiguous) {
            error = "ClipRegularSurfaceMesh: tangent or non-transverse clip on a coarse edge "
                    "is not supported";
            return false;
        }
        std::vector<double> canonicalS;
        canonicalS.push_back(0.0);
        canonicalS.push_back(1.0);
        for (double t : rr.roots) {
            if (t < END_ROOT_EPS || t > 1.0 - END_ROOT_EPS) {
                error = "ClipRegularSurfaceMesh: clip line passes through a coarse vertex; "
                        "this degenerate case is not supported";
                return false;
            }
            std::array<double, 2> uv = edgeUV(ownerEdge, t);
            if (owner.gradNorm(pl, uv[0], uv[1]) < MIN_GRAD_NORM) {
                error = "ClipRegularSurfaceMesh: non-transverse clip crossing on a coarse edge";
                return false;
            }
            double s = (ownerDir > 0) ? t : 1.0 - t;
            canonicalS.push_back(s);
        }

        // Union of the adaptive dyadic edge partitions recorded by every
        // selected incident face (mapped into canonical parameters).
        for (int f : selFaces) {
            int fi = faceIdx[f];
            FaceCtx const & fc = fcs[fi];
            FacePlan const & fp = plans[fi];
            int li = -1, dir = 0;
            for (int i = 0; i < 4; ++i) if (topo.faceEdge[f][i] == eid) {
                li = i; dir = topo.faceDir[f][i]; break;
            }
            if (li < 0) continue;
            for (double tLocal : fp.outerDyadic[li]) {
                double s = (dir > 0) ? tLocal : 1.0 - tLocal;
                canonicalS.push_back(s);
            }
        }
        mergeSortedUnique(canonicalS, MATCH_PARAM_EPS);

        // Conservative chord-error refinement in owner-local coordinates.
        std::vector<double> tOwn;
        for (double s : canonicalS) tOwn.push_back((ownerDir > 0) ? s : 1.0 - s);
        std::sort(tOwn.begin(), tOwn.end());
        mergeSortedUnique(tOwn, MATCH_PARAM_EPS);
        std::array<V3, 4> pOwn = edgePControls(owner, ownerEdge);
        std::vector<double> extra;
        std::function<bool(double, double, int)> refineChord = [&](double ta, double tb, int depth) -> bool {
            if (tb - ta <= 1e-15) return true;
            V3 q[4];
            subcurve1D(pOwn.data(), ta, tb, q);
            double err = chordErrorBound(q);
            if (err <= opt.geometricTolerance) return true;
            if (depth >= opt.maxDepth) {
                error = "ClipRegularSurfaceMesh: coarse-edge error bound not met within maxDepth";
                return false;
            }
            double tm = 0.5 * (ta + tb);
            extra.push_back(tm);
            return refineChord(ta, tm, depth + 1) && refineChord(tm, tb, depth + 1);
        };
        for (size_t k = 0; k + 1 < tOwn.size(); ++k)
            if (!refineChord(tOwn[k], tOwn[k + 1], 0)) return false;
        for (double t : extra) tOwn.push_back(t);
        mergeSortedUnique(tOwn, MATCH_PARAM_EPS);

        EdgeSchedule sch;
        sch.eid = eid; sch.va = va; sch.vb = vb;
        sch.ownerFaceIdx = ofi; sch.ownerEdge = ownerEdge; sch.ownerDir = ownerDir;
        for (double t : tOwn) {
            double s = (ownerDir > 0) ? t : 1.0 - t;
            EdgeKnot k;
            k.tOwn = t; k.s = s;
            if (t <= MATCH_PARAM_EPS) k.pos = coord.cornerPos[va];
            else if (t >= 1.0 - MATCH_PARAM_EPS) k.pos = coord.cornerPos[vb];
            else {
                std::array<double, 2> uv = edgeUV(ownerEdge, t);
                k.pos = owner.evalPos(uv[0], uv[1]);
            }
            sch.knots.push_back(k);
        }
        std::sort(sch.knots.begin(), sch.knots.end(),
                  [](EdgeKnot const & a, EdgeKnot const & b) { return a.s < b.s; });
        // Re-assert canonical endpoints from the corner table after sort.
        if (!sch.knots.empty()) {
            sch.knots.front().s = 0.0; sch.knots.front().pos = coord.cornerPos[va];
            sch.knots.back().s = 1.0; sch.knots.back().pos = coord.cornerPos[vb];
        }
        coord.edgeIndex[eid] = static_cast<int>(coord.schedules.size());
        coord.schedules.push_back(std::move(sch));
    }
    return true;
}

// ---------------------------------------------------------------------------
// Polygon construction, clipping and ear triangulation
// ---------------------------------------------------------------------------

struct PVertex {
    double u = 0, v = 0;
    Key key;
    V3 pos;
};

static void clampUnit(double & x) {
    if (x < 0.0) x = 0.0;
    if (x > 1.0) x = 1.0;
}

static double uvCross(PVertex const & a, PVertex const & b, PVertex const & c) {
    return (b.u - a.u) * (c.v - a.v) - (b.v - a.v) * (c.u - a.u);
}

static bool pointInTriUV(double px, double py,
                          PVertex const & a, PVertex const & b, PVertex const & c) {
    auto sign = [&](double x1, double y1, double x2, double y2, double x3, double y3) {
        return (x1 - x3) * (y2 - y3) - (y1 - y3) * (x2 - x3);
    };
    double d1 = sign(px, py, a.u, a.v, b.u, b.v);
    double d2 = sign(px, py, b.u, b.v, c.u, c.v);
    double d3 = sign(px, py, c.u, c.v, a.u, a.v);
    bool hasNeg = (d1 < -1e-14) || (d2 < -1e-14) || (d3 < -1e-14);
    bool hasPos = (d1 > 1e-14) || (d2 > 1e-14) || (d3 > 1e-14);
    return !(hasNeg && hasPos);
}

// Ear-clip a CCW polygon into index triples into @p poly.
static bool earTriangulate(std::vector<PVertex> const & poly,
                           std::vector<std::array<int, 3>> & tris,
                           std::string & error) {
    int m = static_cast<int>(poly.size());
    if (m < 3) { error = "ClipRegularSurfaceMesh: empty trimmed polygon"; return false; }
    double area2 = 0.0;
    for (int i = 0; i < m; ++i) {
        int j = (i + 1) % m;
        area2 += poly[i].u * poly[j].v - poly[i].v * poly[j].u;
    }
    std::vector<int> active(m);
    for (int i = 0; i < m; ++i) active[i] = i;
    if (area2 < 0.0) std::reverse(active.begin(), active.end());

    double edgeScale = 1.0;
    for (int i = 0; i < m; ++i) {
        int j = (i + 1) % m;
        edgeScale = std::max(edgeScale, std::fabs(poly[i].u - poly[j].u));
        edgeScale = std::max(edgeScale, std::fabs(poly[i].v - poly[j].v));
    }
    double areaEps = 1e-15 * edgeScale * edgeScale;

    while (static_cast<int>(active.size()) > 3) {
        bool found = false;
        int n = static_cast<int>(active.size());
        for (int k = 0; k < n; ++k) {
            int i = active[k];
            int pr = active[(k + n - 1) % n];
            int nx = active[(k + 1) % n];
            double cr = uvCross(poly[pr], poly[i], poly[nx]);
            if (cr <= areaEps) continue;
            bool contains = false;
            for (int q : active) {
                if (q == pr || q == i || q == nx) continue;
                if (pointInTriUV(poly[q].u, poly[q].v, poly[pr], poly[i], poly[nx])) {
                    contains = true; break;
                }
            }
            if (contains) continue;
            tris.push_back({ pr, i, nx });
            active.erase(active.begin() + k);
            found = true;
            break;
        }
        if (!found) {
            // Convex polygons with collinear boundary knots always have an
            // ear; reaching here means an unexpected non-convex config.
            error = "ClipRegularSurfaceMesh: conforming polygon triangulation failed";
            return false;
        }
    }
    tris.push_back({ active[0], active[1], active[2] });
    return true;
}

// Unified key/position for a leaf cell corner: a corner on a face boundary
// resolves to the shared coarse-topology key (coarse vertex at a square
// corner, otherwise the matching global edge knot); an interior corner uses
// the face-local parameter identity.
static PVertex unifiedCorner(FaceCtx const & fc, Coord const & coord,
                             double u, double v, std::string & error) {
    bool onV0 = (v == 0.0), onV1 = (v == 1.0);
    bool onU0 = (u == 0.0), onU1 = (u == 1.0);
    if (onV0 && onU0)
        return { u, v, Key{ 0, fc.cv[0], 0, 0, 0 }, coord.cornerPos.at(fc.cv[0]) };
    if (onV0 && onU1)
        return { u, v, Key{ 0, fc.cv[1], 0, 0, 0 }, coord.cornerPos.at(fc.cv[1]) };
    if (onV1 && onU1)
        return { u, v, Key{ 0, fc.cv[2], 0, 0, 0 }, coord.cornerPos.at(fc.cv[2]) };
    if (onV1 && onU0)
        return { u, v, Key{ 0, fc.cv[3], 0, 0, 0 }, coord.cornerPos.at(fc.cv[3]) };

    int edgeI = -1;
    double tLocal = 0.0;
    if (onV0) { edgeI = 0; tLocal = u; }
    else if (onU1) { edgeI = 1; tLocal = v; }
    else if (onV1) { edgeI = 2; tLocal = 1.0 - u; }
    else if (onU0) { edgeI = 3; tLocal = 1.0 - v; }

    if (edgeI >= 0) {
        int eid = fc.edgeId[edgeI];
        auto it = coord.edgeIndex.find(eid);
        if (it == coord.edgeIndex.end()) {
            error = "ClipRegularSurfaceMesh: missing edge schedule";
            return {};
        }
        EdgeSchedule const & sch = coord.schedules[it->second];
        int dir = fc.edgeDir[edgeI];
        double best = 1e300;
        int bestK = -1;
        for (size_t ki = 0; ki < sch.knots.size(); ++ki) {
            double tFace = (dir > 0) ? sch.knots[ki].s : 1.0 - sch.knots[ki].s;
            double d = std::fabs(tFace - tLocal);
            if (d < best) { best = d; bestK = static_cast<int>(ki); }
        }
        if (bestK < 0 || best > MATCH_PARAM_EPS) {
            error = "ClipRegularSurfaceMesh: edge partition coordination mismatch";
            return {};
        }
        return { u, v, Key{ 1, eid, bestK, 0, 0 }, sch.knots[bestK].pos };
    }

    return { u, v, Key{ 2, fc.face, 0, u, v }, fc.evalPos(u, v) };
}

// Walk metric for a cell side: increasing values follow the CCW cycle order
// C0->C1 (bottom), C1->C2 (right), C2->C3 (top), C3->C0 (left).
static double sideWalkCoord(int side, double u, double v) {
    switch (side) {
    case 0: return u;
    case 1: return v;
    case 2: return -u;
    default: return -v;
    }
}

// Ordered knots strictly between the two endpoints of one cell side.
static std::vector<PVertex> sideInteriorKnots(FaceCtx const & fc, FacePlan & plan,
                                              Coord const & coord, Plane const & pl,
                                              LeafPlan const & leaf, int side,
                                              PVertex const & cA, PVertex const & cB,
                                              std::string & error) {
    double u0 = leaf.u0, u1 = leaf.u1, v0 = leaf.v0, v1 = leaf.v1;
    std::vector<PVertex> out;

    bool outer = (side == 0 && v0 == 0.0) || (side == 1 && u1 == 1.0) ||
                 (side == 2 && v1 == 1.0) || (side == 3 && u0 == 0.0);

    double wA = sideWalkCoord(side, cA.u, cA.v);
    double wB = sideWalkCoord(side, cB.u, cB.v);
    double wLo = std::min(wA, wB);
    double wHi = std::max(wA, wB);
    constexpr double KNOT_EPS = 1e-12;

    if (outer) {
        int edgeI = side;
        int eid = fc.edgeId[edgeI];
        auto it = coord.edgeIndex.find(eid);
        if (it == coord.edgeIndex.end()) {
            error = "ClipRegularSurfaceMesh: missing edge schedule";
            return out;
        }
        EdgeSchedule const & sch = coord.schedules[it->second];
        int dir = fc.edgeDir[edgeI];
        for (size_t ki = 0; ki < sch.knots.size(); ++ki) {
            EdgeKnot const & k = sch.knots[ki];
            double tFace = (dir > 0) ? k.s : 1.0 - k.s;
            std::array<double, 2> uv = edgeUV(edgeI, tFace);
            double w = sideWalkCoord(side, uv[0], uv[1]);
            if (w <= wLo + KNOT_EPS || w >= wHi - KNOT_EPS) continue;
            out.push_back({ uv[0], uv[1], Key{ 1, eid, static_cast<int>(ki), 0, 0 }, k.pos });
        }
    } else {
        bool horizontal = (side == 0 || side == 2);
        double fixed = horizontal ? (side == 0 ? v0 : v1)
                                 : (side == 1 ? u1 : u0);
        double lo = horizontal ? u0 : v0;
        double hi = horizontal ? u1 : v1;
        std::vector<double> coords;
        std::set<double> const & nodes = horizontal ? plan.lines.hNodes[fixed]
                                                   : plan.lines.vNodes[fixed];
        std::vector<double> roots = lineRoots(fc, plan.lines, pl, horizontal, fixed);
        for (double x : nodes)
            if (x > lo + KNOT_EPS && x < hi - KNOT_EPS) coords.push_back(x);
        for (double r : roots) {
            if (r <= lo + KNOT_EPS || r >= hi - KNOT_EPS) continue;
            bool nearNode = false;
            for (double x : coords) if (std::fabs(x - r) < 1e-10) { nearNode = true; break; }
            if (!nearNode) coords.push_back(r);
        }
        mergeSortedUnique(coords, 1e-11);
        for (double x : coords) {
            double u = horizontal ? x : fixed;
            double v = horizontal ? fixed : x;
            double w = sideWalkCoord(side, u, v);
            if (w <= wLo + KNOT_EPS || w >= wHi - KNOT_EPS) continue;
            out.push_back({ u, v, Key{ 2, fc.face, 0, u, v }, fc.evalPos(u, v) });
        }
    }

    std::sort(out.begin(), out.end(), [&](PVertex const & a, PVertex const & b) {
        return sideWalkCoord(side, a.u, a.v) < sideWalkCoord(side, b.u, b.v);
    });
    return out;
}

// Build the CCW boundary cycle of a leaf cell with unified corner keys.
static bool buildLeafCycle(FaceCtx & fc, FacePlan & plan, Coord & coord, Plane const & pl,
                           LeafPlan const & leaf, std::vector<PVertex> & cyc,
                           std::string & error) {
    double u0 = leaf.u0, u1 = leaf.u1, v0 = leaf.v0, v1 = leaf.v1;
    PVertex C[4] = {
        unifiedCorner(fc, coord, u0, v0, error),
        unifiedCorner(fc, coord, u1, v0, error),
        unifiedCorner(fc, coord, u1, v1, error),
        unifiedCorner(fc, coord, u0, v1, error)
    };
    if (!error.empty()) return false;
    cyc.push_back(C[0]);
    for (int s = 0; s < 4; ++s) {
        PVertex const & cA = C[s];
        PVertex const & cB = C[(s + 1) % 4];
        std::vector<PVertex> knots = sideInteriorKnots(fc, plan, coord, pl, leaf, s, cA, cB, error);
        if (!error.empty()) return false;
        cyc.insert(cyc.end(), knots.begin(), knots.end());
        cyc.push_back(cB);
    }
    // The cycle closes back at C0; drop the repeated final corner.
    cyc.pop_back();
    return true;
}

static bool assembleFace(FaceCtx & fc, FacePlan & plan, TopoMap const & topo,
                         Coord & coord, ClipOptions const & opt, Plane const & pl,
                         PositionCache & cache, ClippedMesh & out,
                         std::string & error) {
    (void)topo; (void)opt;
    for (LeafPlan const & leaf : plan.leaves) {
        if (leaf.kind == 1) continue; // fully rejected cell

        std::vector<PVertex> cyc;
        if (!buildLeafCycle(fc, plan, coord, pl, leaf, cyc, error)) return false;
        if (cyc.size() < 3) { error = "ClipRegularSurfaceMesh: degenerate cell polygon"; return false; }

        std::vector<PVertex> poly;
        if (leaf.kind == 0) {
            poly = cyc;
        } else {
            std::vector<int> zeroIdx;
            std::vector<double> gv(cyc.size());
            for (size_t i = 0; i < cyc.size(); ++i) {
                gv[i] = fc.evalG(pl, cyc[i].u, cyc[i].v);
                if (std::fabs(gv[i]) <= ZERO_G_EPS) zeroIdx.push_back(static_cast<int>(i));
            }
            if (zeroIdx.size() != 2) {
                error = "ClipRegularSurfaceMesh: internal clip configuration mismatch during assembly";
                return false;
            }
            int za = zeroIdx[0], zb = zeroIdx[1];
            auto chain = [&](int start, int end) {
                std::vector<int> ch;
                int i = start;
                ch.push_back(i);
                while (i != end) { i = (i + 1) % static_cast<int>(cyc.size()); ch.push_back(i); }
                return ch;
            };
            std::vector<int> ch1 = chain(za, zb);
            std::vector<int> ch2 = chain(zb, za);
            double s1 = 0.0, s2 = 0.0;
            for (size_t k = 1; k + 1 < ch1.size(); ++k) s1 += gv[ch1[k]];
            for (size_t k = 1; k + 1 < ch2.size(); ++k) s2 += gv[ch2[k]];
            std::vector<int> & keep = (s1 >= s2) ? ch1 : ch2;
            for (int idx : keep) poly.push_back(cyc[idx]);
        }

        // Normalize polygon orientation to CCW in parameter space.
        double area2 = 0.0;
        for (size_t i = 0; i < poly.size(); ++i) {
            PVertex const & a = poly[i];
            PVertex const & b = poly[(i + 1) % poly.size()];
            area2 += a.u * b.v - a.v * b.u;
        }
        if (area2 < 0.0) std::reverse(poly.begin(), poly.end());
        if (std::fabs(area2) < 1e-18) {
            error = "ClipRegularSurfaceMesh: zero-area trimmed polygon";
            return false;
        }

        std::vector<std::array<int, 3>> tris;
        if (!earTriangulate(poly, tris, error)) return false;

        for (auto const & t : tris) {
            std::array<unsigned, 3> tidx{};
            std::array<ClipCorner, 3> corners{};
            for (int k = 0; k < 3; ++k) {
                PVertex const & pv = poly[t[k]];
                if (!checkTangents(fc, pv.u, pv.v, error)) return false;
                V3 P, Du, Dv;
                fc.evalDeriv(pv.u, pv.v, P, Du, Dv);
                std::array<double, 2> tex{ 0.0, 0.0 };
                if (!fc.evalUV(pv.u, pv.v, tex)) {
                    error = "ClipRegularSurfaceMesh: face-varying UV evaluation failed";
                    return false;
                }
                V3 nrm = vnorm(cross(Du, Dv));
                ClipCorner cc;
                cc.parameter = { pv.u, pv.v };
                clampUnit(cc.parameter[0]); clampUnit(cc.parameter[1]);
                cc.uv = tex;
                cc.normal = nrm.arr();
                corners[k] = cc;
                tidx[k] = cache.get(pv.key, pv.pos);
            }
            out.triangles.push_back(tidx);
            out.sourceFaces.push_back(fc.face);
            for (ClipCorner const & cc : corners) out.corners.push_back(cc);
        }
    }
    return true;
}

} // namespace trim_detail

// ---------------------------------------------------------------------------
// Engine entry point
// ---------------------------------------------------------------------------

bool TrimClipRegularMesh(
    Far::TopologyRefiner const & topology,
    std::vector<double> const & positions,
    std::vector<double> const & uv,
    std::vector<int> const & selectedFaces,
    ClipPlane const & planeIn,
    ClipOptions const & options,
    ClippedMesh & result,
    std::string & error) {

    using namespace trim_detail;
    result = ClippedMesh();

    // Normalize the plane defensively (the public wrapper already does).
    Plane pl;
    double nl = std::sqrt(planeIn.normal[0] * planeIn.normal[0] +
                          planeIn.normal[1] * planeIn.normal[1] +
                          planeIn.normal[2] * planeIn.normal[2]);
    if (!(nl > 0.0) || !std::isfinite(nl)) { error = "ClipRegularSurfaceMesh: invalid plane normal"; return false; }
    pl.n = V3(planeIn.normal[0] / nl, planeIn.normal[1] / nl, planeIn.normal[2] / nl);
    pl.d = planeIn.offset / nl;

    TopoMap topo;
    if (!buildTopoMap(topology, topo, error)) return false;

    std::vector<int> sel = selectedFaces;
    std::sort(sel.begin(), sel.end());
    sel.erase(std::unique(sel.begin(), sel.end()), sel.end());
    std::map<int, int> faceIdx;
    for (size_t i = 0; i < sel.size(); ++i) faceIdx[sel[i]] = static_cast<int>(i);

    OpenSubdiv::Bfr::RefinerSurfaceFactory<> factory(topology);

    std::vector<FaceCtx> fcs(sel.size());
    std::vector<FacePlan> plans(sel.size());

    for (size_t fi = 0; fi < sel.size(); ++fi) {
        int f = sel[fi];
        FaceCtx & fc = fcs[fi];
        fc.face = f;
        for (int k = 0; k < 4; ++k) fc.cv[k] = topo.faceVerts[f][k];
        for (int i = 0; i < 4; ++i) { fc.edgeId[i] = topo.faceEdge[f][i]; fc.edgeDir[i] = topo.faceDir[f][i]; }
        plans[fi].face = f;

        if (!factory.InitVertexSurface<double>(f, &fc.posSurf) || !fc.posSurf.IsValid()) {
            error = "ClipRegularSurfaceMesh: failed to initialize Bfr position surface for face " +
                    std::to_string(f);
            return false;
        }
        if (!fc.posSurf.IsRegular()) {
            error = "ClipRegularSurfaceMesh: selected face " + std::to_string(f) +
                    " is not a regular bicubic Bfr patch (unsupported topology/features)";
            return false;
        }
        int npp = fc.posSurf.GetNumPatchPoints();
        fc.posPatch.assign(static_cast<size_t>(npp) * 3, 0.0);
        fc.posSurf.PreparePatchPoints(positions.data(),
            OpenSubdiv::Bfr::Surface<double>::PointDescriptor(3, 3),
            fc.posPatch.data(),
            OpenSubdiv::Bfr::Surface<double>::PointDescriptor(3, 3));

        if (!factory.InitFaceVaryingSurface<double>(f, &fc.uvSurf, 0) || !fc.uvSurf.IsValid()) {
            error = "ClipRegularSurfaceMesh: failed to initialize channel-0 face-varying surface for face " +
                    std::to_string(f);
            return false;
        }
        int nuvpp = fc.uvSurf.GetNumPatchPoints();
        fc.uvPatch.assign(static_cast<size_t>(nuvpp) * 2, 0.0);
        fc.uvSurf.PreparePatchPoints(uv.data(),
            OpenSubdiv::Bfr::Surface<double>::PointDescriptor(2, 2),
            fc.uvPatch.data(),
            OpenSubdiv::Bfr::Surface<double>::PointDescriptor(2, 2));

        fc.model = fitBicubicModel([&](double u, double v) { return fc.evalPos(u, v); }, pl);

        // Explicit degeneracy gates for the supported transverse class.
        double degEps = DEG_REL_EPS * modelScale(fc) + 1e-12;
        double gmax = 0.0;
        for (int i = 0; i < 4; ++i) for (int j = 0; j < 4; ++j)
            gmax = std::max(gmax, std::fabs(fc.model.root.g[i][j]));
        if (gmax <= degEps) {
            error = "ClipRegularSurfaceMesh: selected face " + std::to_string(f) +
                    " lies entirely in the clip plane; coplanar clipping is not supported";
            return false;
        }
        for (int j = 0; j < 4; ++j) {
            int vid = fc.cv[j];
            double gc = dot(pl.n, V3(positions[vid * 3], positions[vid * 3 + 1],
                                    positions[vid * 3 + 2])) + pl.d;
            if (std::fabs(gc) <= 1e-10) {
                error = "ClipRegularSurfaceMesh: clip plane passes through coarse vertex " +
                        std::to_string(vid) + "; this degenerate case is not supported";
                return false;
            }
            static double const cornerUV[4][2] = {
                { 0.0, 0.0 }, { 1.0, 0.0 }, { 1.0, 1.0 }, { 0.0, 1.0 }
            };
            if (!checkTangents(fc, cornerUV[j][0], cornerUV[j][1], error)) return false;
        }
        if (!checkTangents(fc, 0.5, 0.5, error)) return false;
    }

    // Adaptive planning for every selected face.
    Budget budget;
    for (size_t fi = 0; fi < fcs.size(); ++fi) {
        Cell root{ 0.0, 1.0, 0.0, 1.0, fcs[fi].model.root };
        if (!planCell(fcs[fi], plans[fi], options, pl, budget, root, 0, error)) return false;
    }

    // Global coordinated coarse-edge schedules.
    Coord coord;
    if (!buildSchedules(fcs, plans, topo, sel, faceIdx, pl, options, coord, error)) return false;

    // Conforming assembly with a global topological position cache.
    PositionCache cache;
    for (size_t fi = 0; fi < fcs.size(); ++fi) {
        if (!assembleFace(fcs[fi], plans[fi], topo, coord, options, pl, cache, result, error))
            return false;
    }
    result.positions = cache.positions;

    if (result.triangles.size() != result.sourceFaces.size() ||
        result.corners.size() != 3u * result.triangles.size()) {
        error = "ClipRegularSurfaceMesh: internal result layout mismatch";
        return false;
    }
    for (auto const & t : result.triangles)
        for (unsigned id : t)
            if (id >= result.positions.size()) {
                error = "ClipRegularSurfaceMesh: output triangle references missing position";
                return false;
            }
    return true;
}

} // namespace Bfr
} // namespace OPENSUBDIV_VERSION

using namespace OPENSUBDIV_VERSION;

} // namespace OpenSubdiv
