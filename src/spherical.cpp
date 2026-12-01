#include <mapbox/spherical.hpp>
#include <mapbox/earcut.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <unordered_map>
#include <vector>

namespace mapbox {
namespace {

using P2 = std::array<double, 2>;
using Tri = std::array<uint32_t, 3>;

constexpr double EPS = 1e-12;
constexpr double PI = 3.14159265358979323846;

// ---------- small vector helpers (unit sphere points) ----------

inline double dot3(const SpherePoint& a, const SpherePoint& b) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

inline SpherePoint cross3(const SpherePoint& a, const SpherePoint& b) {
    return {a[1] * b[2] - a[2] * b[1],
            a[2] * b[0] - a[0] * b[2],
            a[0] * b[1] - a[1] * b[0]};
}

inline double len3(const SpherePoint& a) { return std::sqrt(dot3(a, a)); }

inline SpherePoint sub3(const SpherePoint& a, const SpherePoint& b) {
    return {a[0] - b[0], a[1] - b[1], a[2] - b[2]};
}

inline SpherePoint add3(const SpherePoint& a, const SpherePoint& b) {
    return {a[0] + b[0], a[1] + b[1], a[2] + b[2]};
}

inline SpherePoint scale3(const SpherePoint& a, double k) {
    return {a[0] * k, a[1] * k, a[2] * k};
}

inline bool finite3(const SpherePoint& a) {
    return std::isfinite(a[0]) && std::isfinite(a[1]) && std::isfinite(a[2]);
}

inline SpherePoint normalized(const SpherePoint& a) {
    const double l = len3(a);
    return {a[0] / l, a[1] / l, a[2] / l};
}

// Great-circle interpolation between unit vectors, t in [0,1]. The short arc is used.
inline SpherePoint slerp(const SpherePoint& a, const SpherePoint& b, double t) {
    double c = std::max(-1.0, std::min(1.0, dot3(a, b)));
    double theta = std::acos(c);
    if (theta < 1e-14) {
        SpherePoint r = add3(scale3(a, 1.0 - t), scale3(b, t));
        return normalized(r);
    }
    double s = std::sin(theta);
    double k0 = std::sin((1.0 - t) * theta) / s;
    double k1 = std::sin(t * theta) / s;
    return normalized(add3(scale3(a, k0), scale3(b, k1)));
}

inline double cross2(const P2& a, const P2& b) { return a[0] * b[1] - a[1] * b[0]; }
inline P2 sub2(const P2& a, const P2& b) { return {a[0] - b[0], a[1] - b[1]}; }

inline uint64_t edgeKey(uint32_t a, uint32_t b) {
    if (a > b) std::swap(a, b);
    return (static_cast<uint64_t>(a) << 32) | b;
}

// ---------- mesh under construction ----------

struct Vertex {
    SpherePoint s; // unit direction
    P2 q;          // tangent-plane projection
};

struct EdgeData {
    // extra interior vertices placed on this great-circle edge, parameter t in (0,1)
    std::vector<std::pair<double, uint32_t>> points;
};

struct Builder {
    static constexpr uint32_t INVALID = std::numeric_limits<uint32_t>::max();
    SpherePoint H{};
    SpherePoint e1{}, e2{};
    std::vector<Vertex> verts;
    std::vector<Tri> faces;
    std::unordered_map<uint64_t, EdgeData> edges;
    // edge key -> indices of the (one or two) faces incident to it
    std::unordered_map<uint64_t, std::vector<std::size_t>> adj;
    std::size_t budget = 0;
    int poleNorth = -1;
    int poleSouth = -1;

    // Gnomonic projection from tangent plane at H. Under it every great circle maps to a
    // straight line, so short great-circle edges are straight segments here and
    // project(unproject(q)) == q exactly (all input points satisfy s.H >= 0.1).
    P2 project(const SpherePoint& s) const {
        const double inv = 1.0 / dot3(s, H);
        return {dot3(s, e1) * inv, dot3(s, e2) * inv};
    }

    SpherePoint unproject(const P2& q) const {
        return normalized(add3(add3(H, scale3(e1, q[0])), scale3(e2, q[1])));
    }

    uint32_t addVertex(const SpherePoint& s) {
        Vertex v;
        v.s = s;
        v.q = project(s);
        verts.push_back(v);
        if (verts.size() > std::numeric_limits<uint32_t>::max())
            throw std::length_error("spherical mesh: vertex count exceeds uint32 range");
        return static_cast<uint32_t>(verts.size() - 1);
    }

    // Register an already-known vertex at parameter t on edge a-b.
    void registerEdgePoint(uint32_t a, uint32_t b, double t, uint32_t id) {
        if (t <= EPS || t >= 1.0 - EPS) return;
        if (a > b) { std::swap(a, b); t = 1.0 - t; }
        EdgeData& d = edges[edgeKey(a, b)];
        for (auto& pr : d.points) {
            if (std::abs(pr.first - t) < 1e-10) return;
        }
        d.points.emplace_back(t, id);
    }

    // If an exact pole vertex already exists and a candidate point lands within a tiny
    // angular distance of it, reuse the pole instead of creating a near-coincident vertex.
    // Without this, midpoint bisection near a pole would spawn duplicates that break the
    // pole texture-u mean rule. Returns Builder::INVALID when no pole is close enough.
    uint32_t snapToPole(const SpherePoint& s) const {
        static const SpherePoint north{0.0, 0.0, 1.0};
        static const SpherePoint south{0.0, 0.0, -1.0};
        if (poleNorth >= 0 &&
            std::acos(std::max(-1.0, std::min(1.0, dot3(s, north)))) < 1e-5)
            return static_cast<uint32_t>(poleNorth);
        if (poleSouth >= 0 &&
            std::acos(std::max(-1.0, std::min(1.0, dot3(s, south)))) < 1e-5)
            return static_cast<uint32_t>(poleSouth);
        return INVALID;
    }

    // Get (or create) the vertex at great-circle parameter t on edge a-b.
    uint32_t edgePoint(uint32_t a, uint32_t b, double t) {
        if (t <= EPS) return a;
        if (t >= 1.0 - EPS) return b;
        bool rev = a > b;
        if (rev) { std::swap(a, b); t = 1.0 - t; }
        EdgeData& d = edges[edgeKey(a, b)];
        for (auto& pr : d.points) {
            if (std::abs(pr.first - t) < 1e-11) return pr.second;
        }
        SpherePoint s = slerp(verts[a].s, verts[b].s, t);
        uint32_t snap = snapToPole(s);
        uint32_t id = (snap != INVALID) ? snap : addVertex(s);
        d.points.emplace_back(t, id);
        return id;
    }

    // Insert a known sphere point (e.g. the exact meridian crossing) at parameter t.
    uint32_t edgePointAt(uint32_t a, uint32_t b, double t, const SpherePoint& s) {
        if (t <= EPS) return a;
        if (t >= 1.0 - EPS) return b;
        if (a > b) { std::swap(a, b); t = 1.0 - t; }
        EdgeData& d = edges[edgeKey(a, b)];
        for (auto& pr : d.points) {
            if (std::abs(pr.first - t) < 1e-11) return pr.second;
        }
        uint32_t id = addVertex(s);
        d.points.emplace_back(t, id);
        return id;
    }

    // Ordered walk of every vertex lying on edge a->b (endpoints included).
    std::vector<uint32_t> edgeChain(uint32_t a, uint32_t b) const {
        bool rev = a > b;
        uint32_t lo = rev ? b : a, hi = rev ? a : b;
        std::vector<std::pair<double, uint32_t>> pts;
        pts.emplace_back(0.0, lo);
        pts.emplace_back(1.0, hi);
        auto it = edges.find(edgeKey(lo, hi));
        if (it != edges.end()) {
            for (const auto& pr : it->second.points) pts.push_back(pr);
        }
        std::sort(pts.begin(), pts.end(),
                  [](const auto& x, const auto& y) { return x.first < y.first; });
        std::vector<uint32_t> out;
        for (auto& pr : pts) {
            if (out.empty() || out.back() != pr.second) out.push_back(pr.second);
        }
        if (rev) std::reverse(out.begin(), out.end());
        return out;
    }

    void noteFace(const Tri& f) {
        faces.push_back(f);
        if (faces.size() > budget)
            throw std::length_error("triangulate_spherical: triangle budget exceeded");
    }
};

static double loopArea2(const Builder& B, const std::vector<uint32_t>& loop) {
    double area2 = 0.0;
    for (std::size_t i = 0; i < loop.size(); ++i)
        area2 += cross2(B.verts[loop[i]].q,
                        B.verts[loop[(i + 1) % loop.size()]].q);
    return area2;
}

// Fan a simple CCW boundary loop from its first vertex. The loop is orientated from
// planar signed area, and consecutive duplicate ids are collapsed. Returns an empty
// vector for degenerate (zero-area) loops.
static std::vector<Tri> fanLoop(const Builder& B, const std::vector<uint32_t>& loopIn) {
    std::vector<uint32_t> loop;
    for (uint32_t id : loopIn)
        if (loop.empty() || loop.back() != id) loop.push_back(id);
    while (loop.size() > 1 && loop.front() == loop.back()) loop.pop_back();
    std::vector<Tri> out;
    if (loop.size() < 3) return out;
    double area2 = loopArea2(B, loop);
    if (std::abs(area2) <= 1e-15) return out;
    // A repeated id pinches the loop; fanning it would emit duplicate/opposite faces.
    for (std::size_t i = 0; i < loop.size(); ++i)
        for (std::size_t j = i + 1; j < loop.size(); ++j)
            if (loop[i] == loop[j]) return out;
    if (area2 < 0) std::reverse(loop.begin() + 1, loop.end());
    uint32_t apex = loop[0];
    for (std::size_t i = 1; i + 1 < loop.size(); ++i) {
        Tri t{apex, loop[i], loop[i + 1]};
        double a2 = cross2(sub2(B.verts[t[1]].q, B.verts[t[0]].q),
                           sub2(B.verts[t[2]].q, B.verts[t[0]].q));
        if (a2 > 1e-15) out.push_back(t);
    }
    return out;
}

static constexpr uint32_t INVALID_IDX = Builder::INVALID;

static bool isDead(const Tri& f) { return f[0] == INVALID_IDX; }

static void adjErase(Builder& B, const Tri& f, std::size_t fi) {
    for (int i = 0; i < 3; ++i) {
        auto it = B.adj.find(edgeKey(f[i], f[(i + 1) % 3]));
        if (it == B.adj.end()) continue;
        auto& v = it->second;
        for (std::size_t k = 0; k < v.size(); ++k)
            if (v[k] == fi) { v[k] = v.back(); v.pop_back(); break; }
    }
}

static void adjAdd(Builder& B, std::size_t fi) {
    const Tri& f = B.faces[fi];
    for (int i = 0; i < 3; ++i)
        B.adj[edgeKey(f[i], f[(i + 1) % 3])].push_back(fi);
}

// Conforming split of canonical edge (lo,hi) at parameter tCanon. If fixedPoint is
// non-null it is used verbatim as the new vertex (exact seam point); otherwise the
// great-circle slerp point is created. Every incident (one boundary, two interior) face
// is replaced 1->2 from its opposite corner; old faces become tombstones and the children
// are appended with stable indices. Returns the inserted vertex and the live-face delta.
struct SplitResult { uint32_t mid; std::vector<std::size_t> newFaces; };
static SplitResult splitConforming(Builder& B, uint32_t lo, uint32_t hi,
                                   double tCanon, const SpherePoint* fixedPoint) {
    const uint64_t key = edgeKey(lo, hi);
    uint32_t m = fixedPoint ? B.edgePointAt(lo, hi, tCanon, *fixedPoint)
                            : B.edgePoint(lo, hi, tCanon);
    auto fit = B.adj.find(key);
    std::vector<std::size_t> incident = (fit == B.adj.end())
                                            ? std::vector<std::size_t>{}
                                            : fit->second;
    SplitResult res{m, {}};
    for (std::size_t fi : incident) {
        Tri f = B.faces[fi];
        if (isDead(f)) continue;
        int pos = -1;
        for (int i = 0; i < 3; ++i)
            if (edgeKey(f[i], f[(i + 1) % 3]) == key) { pos = i; break; }
        if (pos < 0) continue;
        uint32_t a = f[pos], b = f[(pos + 1) % 3], w = f[(pos + 2) % 3];
        adjErase(B, f, fi);
        B.faces[fi] = {INVALID_IDX, INVALID_IDX, INVALID_IDX}; // tombstone
        B.faces.push_back({w, a, m});
        res.newFaces.push_back(B.faces.size() - 1);
        adjAdd(B, B.faces.size() - 1);
        B.faces.push_back({w, m, b});
        res.newFaces.push_back(B.faces.size() - 1);
        adjAdd(B, B.faces.size() - 1);
    }
    auto kt = B.adj.find(key);
    if (kt != B.adj.end() && kt->second.empty()) B.adj.erase(kt);
    return res;
}

// Great-circle parameter t in (0,1) where edge (u,v) crosses the date-line meridian
// (x<0, y=0), or -1 when its interior does not cross. Uses the gnomonic projection, in
// which the meridian and every great-circle edge are straight lines, so the intersection
// is exact. outPoint receives the intersection point on the unit sphere (it lies on both
// the edge great circle and the meridian).
static double seamCrossT(const Builder& B, uint32_t u, uint32_t v,
                         const P2& rayO, const P2& rayD, SpherePoint* outPoint) {
    const P2& a = B.verts[u].q;
    const P2& b = B.verts[v].q;
    P2 e = sub2(b, a);
    double den = cross2(rayD, e);
    if (std::abs(den) < 1e-18) return -1.0;           // parallel / collinear
    P2 ao = sub2(a, rayO);
    double rayParam = cross2(ao, e) / den;           // point on the meridian line
    double t = cross2(ao, rayD) / den;                // parameter along edge a->b
    if (t <= 1e-9 || t >= 1.0 - 1e-9) return -1.0;
    P2 qh{rayO[0] + rayParam * rayD[0], rayO[1] + rayParam * rayD[1]};
    SpherePoint sp = B.unproject(qh);
    if (sp[0] >= -1e-10) return -1.0;                // x>0 half: not the date line
    if (outPoint) *outPoint = sp;
    return t;
}

// ---------- planar predicates ----------

static bool onSegment(const P2& p, const P2& a, const P2& b) {
    if (std::abs(cross2(sub2(b, a), sub2(p, a))) > 1e-10) return false;
    return p[0] >= std::min(a[0], b[0]) - 1e-10 && p[0] <= std::max(a[0], b[0]) + 1e-10 &&
           p[1] >= std::min(a[1], b[1]) - 1e-10 && p[1] <= std::max(a[1], b[1]) + 1e-10;
}

static bool segmentsCross(const P2& a, const P2& b, const P2& c, const P2& d) {
    double d1 = cross2(sub2(d, c), sub2(a, c));
    double d2 = cross2(sub2(d, c), sub2(b, c));
    double d3 = cross2(sub2(b, a), sub2(c, a));
    double d4 = cross2(sub2(b, a), sub2(d, a));
    if (((d1 > 1e-10 && d2 < -1e-10) || (d1 < -1e-10 && d2 > 1e-10)) &&
        ((d3 > 1e-10 && d4 < -1e-10) || (d3 < -1e-10 && d4 > 1e-10)))
        return true;
    if (std::abs(d1) <= 1e-10 && onSegment(a, c, d)) return true;
    if (std::abs(d2) <= 1e-10 && onSegment(b, c, d)) return true;
    if (std::abs(d3) <= 1e-10 && onSegment(c, a, b)) return true;
    if (std::abs(d4) <= 1e-10 && onSegment(d, a, b)) return true;
    return false;
}

static bool ringSimple(const std::vector<P2>& r) {
    const std::size_t n = r.size();
    if (n < 3) return false;
    double area2 = 0.0;
    for (std::size_t i = 0; i < n; ++i)
        area2 += cross2(r[i], r[(i + 1) % n]);
    if (std::abs(area2) < 1e-14) return false;
    for (std::size_t i = 0; i < n; ++i) {
        const P2& a = r[i];
        const P2& b = r[(i + 1) % n];
        if (std::abs(a[0] - b[0]) < EPS && std::abs(a[1] - b[1]) < EPS) {
            // a zero-length edge is only tolerated for a repeated closing vertex
            if (!((i == n - 1) &&
                  std::abs(a[0] - r[0][0]) < EPS && std::abs(a[1] - r[0][1]) < EPS))
                return false;
        }
        for (std::size_t j = i + 1; j < n; ++j) {
            bool adjacent = (j == i + 1) || (i == 0 && j == n - 1);
            if (adjacent) continue;
            if (segmentsCross(a, b, r[j], r[(j + 1) % n])) return false;
        }
    }
    return true;
}

static bool pointInRing(const P2& p, const std::vector<P2>& ring) {
    bool inside = false;
    for (std::size_t i = 0, j = ring.size() - 1; i < ring.size(); j = i++) {
        const P2& a = ring[j];
        const P2& b = ring[i];
        if (((b[1] > p[1]) != (a[1] > p[1])) &&
            (p[0] < (a[0] - b[0]) * (p[1] - b[1]) / (a[1] - b[1]) + b[0]))
            inside = !inside;
    }
    return inside;
}

// Barycentric location of p in triangle (a,b,c). Returns 0 outside, 1 strict inside,
// 2 on the boundary; fills barycentric weights w.
static int locateInTri(const P2& p, const P2& a, const P2& b, const P2& c, double w[3]) {
    P2 v0 = sub2(b, a), v1 = sub2(c, a), v2 = sub2(p, a);
    double den = cross2(v0, v1);
    if (std::abs(den) < 1e-18) return 0;
    double w1 = cross2(v2, v1) / den;
    double w2 = cross2(v0, v2) / den;
    double w0 = 1.0 - w1 - w2;
    w[0] = w0;
    w[1] = w1;
    w[2] = w2;
    const double tol = 1e-9;
    int onEdge = 0;
    for (int i = 0; i < 3; ++i) {
        if (w[i] < -tol) return 0;
        if (w[i] <= tol) onEdge = 1;
    }
    return onEdge ? 2 : 1;
}

// ---------- texture helpers ----------

static double canonicalU(const SpherePoint& s) {
    double ang = std::atan2(s[1], s[0]); // (-pi, pi]
    return (ang + PI) / (2.0 * PI);      // [0,1)
}

static bool isSeamPoint(const SpherePoint& s) {
    return s[0] < -1e-9 && std::abs(s[1]) <= 1e-9;
}

static bool isPolePoint(const SpherePoint& s) {
    return std::abs(s[2]) >= 1.0 - 1e-10 && std::abs(s[0]) <= 1e-9 && std::abs(s[1]) <= 1e-9;
}

// Choose per-corner u values for one triangle so all u lie in [0,1] with span <= 0.5.
// Seam vertices may take either 0 or 1; pole corners take the mean of the other two.
// Returns false if no assignment works (triangle needs more subdivision).
static bool assignUV(const Builder& B, const Tri& f, double us[3]) {
    bool seam[3] = {false, false, false};
    bool pole[3] = {false, false, false};
    for (int i = 0; i < 3; ++i) {
        const SpherePoint& s = B.verts[f[i]].s;
        seam[i] = isSeamPoint(s);
        pole[i] = isPolePoint(s);
    }
    double base[3];
    for (int i = 0; i < 3; ++i) base[i] = canonicalU(B.verts[f[i]].s);

    int seamIdx[3], k = 0;
    for (int i = 0; i < 3; ++i)
        if (seam[i] && !pole[i]) seamIdx[k++] = i;
    for (int mask = 0; mask < (1 << k); ++mask) {
        double cand[3];
        for (int i = 0; i < 3; ++i) cand[i] = base[i];
        for (int j = 0; j < k; ++j) cand[seamIdx[j]] = (mask & (1 << j)) ? 1.0 : 0.0;
        for (int i = 0; i < 3; ++i) {
            if (pole[i]) cand[i] = 0.5 * (cand[(i + 1) % 3] + cand[(i + 2) % 3]);
        }
        double lo = cand[0], hi = cand[0];
        for (int i = 1; i < 3; ++i) {
            lo = std::min(lo, cand[i]);
            hi = std::max(hi, cand[i]);
        }
        if (lo >= -1e-12 && hi <= 1.0 + 1e-12 && hi - lo <= 0.5 + 1e-12) {
            for (int i = 0; i < 3; ++i)
                us[i] = std::max(0.0, std::min(1.0, cand[i]));
            return true;
        }
    }
    return false;
}

} // namespace

void triangulate_spherical(const SphereRings& rings, const SpherePoint& hemisphere,
                           double max_gap, std::size_t max_triangles, SphereMesh& out) {
    // ---------------- validation ----------------
    if (!std::isfinite(max_gap) || max_gap < 1e-6 || max_gap > 0.1)
        throw std::invalid_argument("triangulate_spherical: max_gap out of range");
    if (max_triangles == 0)
        throw std::invalid_argument("triangulate_spherical: max_triangles must be nonzero");
    if (!finite3(hemisphere))
        throw std::invalid_argument("triangulate_spherical: non-finite hemisphere");
    double hl = len3(hemisphere);
    if (!std::isfinite(hl) || hl < 1e-12)
        throw std::invalid_argument("triangulate_spherical: hemisphere vector too short");

    if (rings.empty()) {
        out.positions.clear();
        out.indices.clear();
        out.corner_uv.clear();
        return;
    }
    for (const auto& ring : rings) {
        if (ring.size() < 3)
            throw std::invalid_argument("triangulate_spherical: ring needs at least 3 points");
        for (const auto& p : ring) {
            if (!finite3(p))
                throw std::invalid_argument("triangulate_spherical: non-finite coordinate");
            if (len3(p) < 1e-12)
                throw std::invalid_argument("triangulate_spherical: input vector too short");
        }
    }

    Builder B;
    B.budget = max_triangles;
    B.H = normalized(hemisphere);

    // orthonormal tangent frame
    SpherePoint ref = {0.0, 0.0, 1.0};
    if (std::abs(dot3(ref, B.H)) > 0.9) ref = {1.0, 0.0, 0.0};
    B.e1 = normalized(sub3(ref, scale3(B.H, dot3(ref, B.H))));
    B.e2 = cross3(B.H, B.e1);

    // ---------------- normalize vertices & rings ----------------
    std::vector<std::vector<SpherePoint>> normRings(rings.size());
    for (std::size_t r = 0; r < rings.size(); ++r) {
        normRings[r].reserve(rings[r].size());
        for (const auto& p : rings[r]) normRings[r].push_back(normalized(p));
        for (const auto& s : normRings[r]) {
            if (dot3(s, B.H) < 0.1 - 1e-12)
                throw std::invalid_argument(
                    "triangulate_spherical: vertex violates hemisphere condition");
        }
    }

    std::vector<std::vector<P2>> planeRings(rings.size());
    for (std::size_t r = 0; r < normRings.size(); ++r) {
        planeRings[r].reserve(normRings[r].size());
        for (const auto& s : normRings[r]) planeRings[r].push_back(B.project(s));
        if (!ringSimple(planeRings[r]))
            throw std::invalid_argument("triangulate_spherical: invalid ring");
    }
    // holes strictly inside the outer ring
    for (std::size_t r = 1; r < planeRings.size(); ++r) {
        for (const P2& p : planeRings[r]) {
            if (!pointInRing(p, planeRings[0]))
                throw std::invalid_argument("triangulate_spherical: hole outside outer ring");
        }
    }
    // rings must not touch or cross each other
    for (std::size_t r = 0; r < planeRings.size(); ++r) {
        for (std::size_t k = r + 1; k < planeRings.size(); ++k) {
            const auto& A = planeRings[r];
            const auto& C = planeRings[k];
            for (std::size_t i = 0; i < A.size(); ++i)
                for (std::size_t j = 0; j < C.size(); ++j)
                    if (segmentsCross(A[i], A[(i + 1) % A.size()],
                                      C[j], C[(j + 1) % C.size()]))
                        throw std::invalid_argument(
                            "triangulate_spherical: rings touch or intersect");
        }
    }

    // normalize winding: outer CCW, holes CW, in the tangent plane
    for (std::size_t r = 0; r < planeRings.size(); ++r) {
        double area2 = 0.0;
        for (std::size_t i = 0; i < planeRings[r].size(); ++i)
            area2 += cross2(planeRings[r][i],
                            planeRings[r][(i + 1) % planeRings[r].size()]);
        bool wantCCW = (r == 0);
        if ((area2 > 0) != wantCCW) {
            std::reverse(planeRings[r].begin(), planeRings[r].end());
            std::reverse(normRings[r].begin(), normRings[r].end());
        }
    }

    // ---------------- global vertex table ----------------
    // Rings do not touch, so a repeated direction can only occur inside one ring
    // (typically a duplicated closing vertex); reuse the same index there.
    std::vector<uint32_t> flatIds;
    flatIds.reserve(normRings.size() * 4);
    for (std::size_t r = 0; r < normRings.size(); ++r) {
        for (std::size_t i = 0; i < normRings[r].size(); ++i) {
            const SpherePoint& s = normRings[r][i];
            uint32_t id;
            if (i > 0 && dot3(s, normRings[r][i - 1]) > 1.0 - 1e-14) {
                id = flatIds.back();
            } else if (i == normRings[r].size() - 1 &&
                       dot3(s, normRings[r][0]) > 1.0 - 1e-14) {
                id = flatIds[flatIds.size() - (normRings[r].size() - 1)];
            } else {
                id = B.addVertex(s);
            }
            flatIds.push_back(id);
        }
    }

    // ---------------- planar earcut (chord polygon) + Delaunay refine ----------------
    std::vector<P2> flat;
    for (const auto& ring : planeRings) flat.insert(flat.end(), ring.begin(), ring.end());
    std::vector<uint32_t> tri = earcut<uint32_t>(planeRings);
    if (tri.empty() || tri.size() % 3 != 0)
        throw std::invalid_argument("triangulate_spherical: triangulation failed");
    mapbox::refine(tri, flat);
    B.faces.reserve(tri.size() / 3);
    for (std::size_t i = 0; i < tri.size(); i += 3)
        B.noteFace({flatIds[tri[i]], flatIds[tri[i + 1]], flatIds[tri[i + 2]]});

    // ---------------- seam geometry (enforced later by conforming edge splits) ----------------
    // Under the gnomonic projection the whole date-line meridian is one straight line;
    // only its x<0 half is the seam. rayO/rayD describe that line in tangent-plane coords;
    // the refinement loop splits every edge whose interior crosses it, so the seam ends up
    // made of mesh edges with no fragile per-triangle polygon clipping.
    const SpherePoint seamDir = normalized(SpherePoint{-1.0, 0.0, 0.0});
    // In gnomonic coords a great circle with unit normal n is the line
    // (n.H) + (n.e1) q1 + (n.e2) q2 = 0. The date line is y = 0, so n = (0,1,0). Its line
    // normal in (q1,q2) is N = (e1.y, e2.y), direction perpendicular to N, and a point on
    // the line is q0 = -(n.H)/|N|^2 N. When |N| ~ 0 the meridian is the horizon and no seam
    // point lies in the visible hemisphere (dot >= 0.1), so crossings simply never occur.
    P2 normalLine{B.e1[1], B.e2[1]};
    double nlen2 = normalLine[0] * normalLine[0] + normalLine[1] * normalLine[1];
    P2 rayO{0.0, 0.0}, rayD{0.0, 0.0};
    if (nlen2 > 1e-18) {
        double c = B.H[1];
        rayO = {-c / nlen2 * normalLine[0], -c / nlen2 * normalLine[1]};
        rayD = {B.e2[1], -B.e1[1]};
        double dl = std::hypot(rayD[0], rayD[1]);
        rayD[0] /= dl;
        rayD[1] /= dl;
    }
    (void)seamDir;

    // ---------------- poles: a cone crossing a pole gets the pole as a vertex ----------------
    const SpherePoint poles[2] = {{0, 0, 1}, {0, 0, -1}};
    for (int pi = 0; pi < 2; ++pi) {
        if (dot3(poles[pi], B.H) < 0.1 - 1e-12) continue;
        P2 qp = B.project(poles[pi]);
        int& poleSlot = pi == 0 ? B.poleNorth : B.poleSouth;
        std::vector<Tri> next;
        next.reserve(B.faces.size());
        for (const Tri& f : B.faces) {
            double w[3];
            int loc = locateInTri(qp, B.verts[f[0]].q, B.verts[f[1]].q,
                                  B.verts[f[2]].q, w);
            if (loc == 0) {
                next.push_back(f);
                continue;
            }
            if (poleSlot < 0) poleSlot = static_cast<int>(B.addVertex(poles[pi]));
            uint32_t pid = static_cast<uint32_t>(poleSlot);
            if (loc == 1) {
                for (int i = 0; i < 3; ++i)
                    next.push_back({pid, f[i], f[(i + 1) % 3]});
            } else {
                int edge = -1;
                for (int i = 0; i < 3; ++i)
                    if (w[i] <= 1e-9) { edge = i; break; }
                const P2& a = B.verts[f[edge]].q;
                const P2& b = B.verts[f[(edge + 1) % 3]].q;
                P2 e = sub2(b, a);
                double ee = e[0] * e[0] + e[1] * e[1];
                double t = ee > 0.0
                               ? ((qp[0] - a[0]) * e[0] + (qp[1] - a[1]) * e[1]) / ee
                               : 0.5;
                t = std::max(0.0, std::min(1.0, t));
                B.registerEdgePoint(f[edge], f[(edge + 1) % 3], t, pid);
                std::vector<uint32_t> loop = {f[edge], pid, f[(edge + 1) % 3],
                                              f[(edge + 2) % 3]};
                for (const Tri& g : fanLoop(B, loop)) next.push_back(g);
            }
        }
        B.faces.swap(next);
        if (B.faces.size() > B.budget)
            throw std::length_error("triangulate_spherical: triangle budget exceeded");
    }

    // ---------------- conforming refinement: seam edges then radial-gap cap ----------------
    // Every insertion is a shared edge point (never an interior vertex on a satisfied
    // face), so the mesh stays conforming: no T-junctions, no cross-face diagonals. An
    // incremental edge->faces adjacency map makes each conforming split O(1) amortized.
    B.edges.clear();
    B.adj.clear();
    B.adj.reserve(B.faces.size() * 3);
    for (std::size_t fi = 0; fi < B.faces.size(); ++fi) adjAdd(B, fi);

    // Enforce the date line conformingly. A great-circle edge crosses the projected
    // meridian line at most once; every crossing edge is split at its exact gnomonic
    // intersection, shared across incident faces. Run after gap bisection so the new
    // (sub)edges never exceed the edge cap, and re-run inside the loop below to cover edges
    // introduced by earlier seam splits.
    auto enforceSeam = [&]() -> std::size_t {
        B.adj.clear();
        B.adj.reserve(B.faces.size() * 3);
        for (std::size_t fi = 0; fi < B.faces.size(); ++fi) adjAdd(B, fi);
        std::unordered_map<uint64_t, std::pair<uint32_t, uint32_t>> crossing;
        for (const Tri& f : B.faces) {
            if (isDead(f)) continue;
            for (int i = 0; i < 3; ++i) {
                uint32_t a = f[i], b = f[(i + 1) % 3];
                SpherePoint crossPt;
                double t = seamCrossT(B, a, b, rayO, rayD, &crossPt);
                if (t < 0.0) continue;
                uint32_t lo = std::min(a, b), hi = std::max(a, b);
                crossing[edgeKey(lo, hi)] = {lo, hi};
                B.edgePointAt(lo, hi, (a == lo) ? t : 1.0 - t, crossPt);
            }
        }
        for (auto& kv : crossing) {
            auto it = B.edges.find(kv.first);
            double tCanon = it->second.points.back().first;
            SpherePoint fixed = B.verts[it->second.points.back().second].s;
            splitConforming(B, kv.second.first, kv.second.second, tCanon, &fixed);
        }
        std::size_t w1 = 0;
        for (std::size_t i = 0; i < B.faces.size(); ++i)
            if (!isDead(B.faces[i])) B.faces[w1++] = B.faces[i];
        B.faces.resize(w1);
        return crossing.size();
    };

    // Phase 1: red-green 1->4 midpoint bisection rounds driven by an edge-angular cap.
    // For an equilateral spherical triangle whose edges subtend angle theta the planar
    // minimum radius is r = cos(theta/2)/cos(theta/(2 sqrt(3))); bounding every edge by
    // thetaCap therefore bounds the radial gap from above for any triangle shape. Each
    // round marks the over-long edges, propagates the marks so every face has 0 or 3 marked
    // edges (red-green closure), inserts shared midpoints, and splits each marked face 1->4
    // by joining the midpoints. Only shared edge midpoints are created, so the mesh stays
    // conforming with no cross-face diagonals; edge lengths halve each round, so the cap is
    // reached after O(log) rounds.
    double thetaCap;
    {
        double lo = 0.0, hi = 1.0;
        for (int it = 0; it < 80; ++it) {
            double a = 0.5 * (lo + hi);
            double r = std::cos(a) / std::cos(a / std::sqrt(3.0));
            if (1.0 - r < max_gap) lo = a; else hi = a;
        }
        thetaCap = 0.8 * (lo + hi); // full edge angle, with safety margin for skew faces
    }
    for (int round = 0; round < 64; ++round) {
        // mark every edge that still exceeds the angular cap
        std::unordered_map<uint64_t, char> marked;
        for (const Tri& f : B.faces) {
            if (isDead(f)) continue;
            for (int i = 0; i < 3; ++i) {
                uint32_t a = f[i], b = f[(i + 1) % 3];
                double theta = std::acos(std::max(-1.0, std::min(
                    1.0, dot3(B.verts[a].s, B.verts[b].s))));
                if (theta > thetaCap) marked[edgeKey(std::min(a, b), std::max(a, b))] = 1;
            }
        }
        if (marked.empty()) break;
        // red-green closure: any face touching a marked edge has all three edges marked
        bool changed = true;
        while (changed) {
            changed = false;
            for (const Tri& f : B.faces) {
                if (isDead(f)) continue;
                int cnt = 0;
                for (int i = 0; i < 3; ++i) {
                    uint32_t a = std::min(f[i], f[(i + 1) % 3]);
                    uint32_t b = std::max(f[i], f[(i + 1) % 3]);
                    if (marked.count(edgeKey(a, b))) ++cnt;
                }
                if (cnt == 0 || cnt == 3) continue;
                for (int i = 0; i < 3; ++i) {
                    uint32_t a = std::min(f[i], f[(i + 1) % 3]);
                    uint32_t b = std::max(f[i], f[(i + 1) % 3]);
                    if (marked.emplace(edgeKey(a, b), 1).second) changed = true;
                }
            }
        }
        // insert one shared midpoint per marked edge
        std::unordered_map<uint64_t, uint32_t> midpoint;
        for (const auto& kv : marked) {
            uint32_t lo = static_cast<uint32_t>(kv.first >> 32);
            uint32_t hi = static_cast<uint32_t>(kv.first & 0xffffffffu);
            midpoint[kv.first] = B.edgePoint(lo, hi, 0.5);
        }
        // rebuild: unmarked faces kept, marked faces split 1->4
        std::vector<Tri> rebuilt;
        rebuilt.reserve(B.faces.size() * 4);
        auto midOf = [&](uint32_t a, uint32_t b) -> uint32_t {
            return midpoint[edgeKey(std::min(a, b), std::max(a, b))];
        };
        for (const Tri& f : B.faces) {
            if (isDead(f)) continue;
            int cnt = 0;
            for (int i = 0; i < 3; ++i) {
                uint32_t a = std::min(f[i], f[(i + 1) % 3]);
                uint32_t b = std::max(f[i], f[(i + 1) % 3]);
                if (marked.count(edgeKey(a, b))) ++cnt;
            }
            if (cnt == 0) { rebuilt.push_back(f); continue; }
            uint32_t A = f[0], Bv = f[1], C = f[2];
            uint32_t Mab = midOf(A, Bv), Mbc = midOf(Bv, C), Mca = midOf(C, A);
            rebuilt.push_back({Mca, A, Mab});
            rebuilt.push_back({Mab, Bv, Mbc});
            rebuilt.push_back({Mbc, C, Mca});
            rebuilt.push_back({Mca, Mab, Mbc});
        }
        B.faces.swap(rebuilt);
        if (B.faces.size() > B.budget)
            throw std::length_error("triangulate_spherical: triangle budget exceeded");
        if (round == 63)
            throw std::length_error("triangulate_spherical: gap refinement did not converge");
    }
    // rebuild adjacency against the rebuilt face list
    B.adj.clear();
    B.adj.reserve(B.faces.size() * 3);
    for (std::size_t fi = 0; fi < B.faces.size(); ++fi) adjAdd(B, fi);

    // Phase 2: enforce the date line on the already gap-safe mesh. Seam splits only create
    // sub-edges shorter than the cap, so the radial-gap bound is preserved.
    enforceSeam();

    // ---------------- texture-driven splits: every triangle u-span <= 0.5 ----------------
    // With the seam already exact and the gap cap met, a remaining u-span violation can
    // only sit on an edge whose longitude separation is too large. Each iteration rebuilds
    // the (small) adjacency map, conformingly bisects the worst edge, and compacts the
    // tombstones, so adjacency never goes stale. Longitude separation halves each time.
    for (int guard = 0; guard < 1000000; ++guard) {
        B.adj.clear();
        B.adj.reserve(B.faces.size() * 3);
        for (std::size_t fi = 0; fi < B.faces.size(); ++fi)
            if (!isDead(B.faces[fi])) adjAdd(B, fi);
        Tri bad{};
        double us[3];
        bool found = false;
        for (const Tri& f : B.faces) {
            if (isDead(f)) continue;
            if (!assignUV(B, f, us)) { bad = f; found = true; break; }
        }
        if (!found) break;
        int best = 0;
        double bestSpan = -1.0;
        for (int i = 0; i < 3; ++i) {
            double ua = canonicalU(B.verts[bad[i]].s);
            double ub = canonicalU(B.verts[bad[(i + 1) % 3]].s);
            double span = std::min(std::abs(ua - ub), 1.0 - std::abs(ua - ub));
            if (span > bestSpan) { bestSpan = span; best = i; }
        }
        uint32_t a = bad[best], b = bad[(best + 1) % 3];
        uint32_t lo = std::min(a, b), hi = std::max(a, b);
        SplitResult sr = splitConforming(B, lo, hi, 0.5, nullptr);
        if (sr.newFaces.empty())
            throw std::length_error("triangulate_spherical: texture subdivision did not converge");
        // compact tombstones so the next adjacency rebuild is fresh
        std::size_t w = 0;
        for (std::size_t i = 0; i < B.faces.size(); ++i)
            if (!isDead(B.faces[i])) B.faces[w++] = B.faces[i];
        B.faces.resize(w);
        if (B.faces.size() > B.budget)
            throw std::length_error("triangulate_spherical: triangle budget exceeded");
        if (guard == 999999)
            throw std::length_error("triangulate_spherical: texture subdivision did not converge");
    }

    // ---------------- orientation: outward winding ----------------
    // The tangent frame (e1, e2, H) is right-handed, so planar CCW winding is exactly
    // outward spherical orientation. Use the stable planar signed area (the spherical
    // normal dot center loses its sign on skinny faces) and only repair faces that are
    // not already CCW.
    for (Tri& f : B.faces) {
        double area2 = cross2(sub2(B.verts[f[1]].q, B.verts[f[0]].q),
                              sub2(B.verts[f[2]].q, B.verts[f[0]].q));
        if (area2 < 0) std::swap(f[1], f[2]);
    }

    // ---------------- emit positions, indices and corner UVs ----------------
    SphereMesh local;
    local.positions.reserve(B.verts.size());
    for (const Vertex& v : B.verts) local.positions.push_back(v.s);
    local.indices.reserve(B.faces.size() * 3);
    local.corner_uv.reserve(B.faces.size() * 3);
    for (const Tri& f : B.faces) {
        double us[3];
        if (!assignUV(B, f, us))
            throw std::length_error("triangulate_spherical: unresolved texture seam");
        for (int i = 0; i < 3; ++i) {
            const SpherePoint& s = B.verts[f[i]].s;
            double v = std::acos(std::max(-1.0, std::min(1.0, s[2]))) / PI;
            local.indices.push_back(f[i]);
            local.corner_uv.push_back({us[i], v});
        }
    }
    if (local.indices.size() / 3 > max_triangles)
        throw std::length_error("triangulate_spherical: triangle budget exceeded");

    out = std::move(local);
}

} // namespace mapbox
