// Triangulate a spherical polygon (great-circle boundary arcs, holes allowed) into a
// unit-sphere triangle mesh with a bounded radial gap per flat triangle, plus z-up
// texture coordinates with a clean date-line seam.
//
// Pipeline: gnomonic projection onto the tangent plane at `hemisphere` -> earcut +
// Delaunay refine in the plane -> conforming longest-edge bisection on the sphere
// until 1-|p| <= max_gap inside every triangle -> insert the pole as a vertex into
// any face the z-axis passes through -> cut edges crossing the date line {y=0,x<0}
// -> per-corner UV assignment (u may differ between the two sides of the seam while
// sharing the same geometry index).

#include <mapbox/spherical.hpp>
#include <mapbox/earcut.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <stdexcept>
#include <tuple>
#include <utility>
#include <vector>

namespace mapbox {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kTwoPi = 2.0 * kPi;

using Vec3 = std::array<double, 3>;

inline Vec3 vadd(const Vec3& a, const Vec3& b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
inline Vec3 vsub(const Vec3& a, const Vec3& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
inline Vec3 vscale(const Vec3& a, double s) { return {a[0] * s, a[1] * s, a[2] * s}; }
inline double vdot(const Vec3& a, const Vec3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
inline Vec3 vcross(const Vec3& a, const Vec3& b) {
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}
inline double vnorm(const Vec3& a) { return std::sqrt(vdot(a, a)); }
inline bool vfinite(const Vec3& a) {
    return std::isfinite(a[0]) && std::isfinite(a[1]) && std::isfinite(a[2]);
}
// Canonicalize vertices that land (numerically) on the texture singularities: near
// the z-axis snap to the exact pole (so the pole-corner UV rule applies), and on the
// date line snap y to exactly 0 (so seam crossings fall on existing vertices instead
// of creating 1e-16-away slivers).
inline Vec3 vcanonical(const Vec3& a) {
    if (a[0] * a[0] + a[1] * a[1] < 1e-24) return {0.0, 0.0, a[2] >= 0.0 ? 1.0 : -1.0};
    if (a[0] < 0.0 && std::fabs(a[1]) < 1e-12) {
        const Vec3 s{a[0], 0.0, a[2]};
        return vscale(s, 1.0 / vnorm(s));
    }
    return a;
}

// Radial gap of a flat triangle whose vertices lie on the unit sphere:
// max over the triangle of (1 - |p|) == 1 - min|p|. The minimum of |p| is attained
// at the origin's projection onto the plane when that falls inside, else on an edge.
double triGap(const Vec3& A, const Vec3& B, const Vec3& C) {
    const Vec3 n = vcross(vsub(B, A), vsub(C, A));
    const double n2 = vdot(n, n);
    double best = 1.0; // vertices are unit
    if (n2 > 0.0) {
        const Vec3 p = vscale(n, vdot(A, n) / n2); // closest point to origin on the plane
        const double tol = -1e-9 * n2;
        if (vdot(vcross(vsub(B, A), vsub(p, A)), n) >= tol &&
            vdot(vcross(vsub(C, B), vsub(p, B)), n) >= tol &&
            vdot(vcross(vsub(A, C), vsub(p, C)), n) >= tol) {
            best = std::min(best, vnorm(p));
        }
    }
    const Vec3 v[3] = {A, B, C};
    for (int i = 0; i < 3; ++i) {
        const Vec3 e = vsub(v[(i + 1) % 3], v[i]);
        const double ee = vdot(e, e);
        double t = ee > 0.0 ? -vdot(v[i], e) / ee : 0.0;
        t = t < 0.0 ? 0.0 : (t > 1.0 ? 1.0 : t);
        best = std::min(best, vnorm(vadd(v[i], vscale(e, t))));
    }
    return 1.0 - best;
}

// Conforming triangle soup on the sphere: shared vertices, an edge -> triangles
// adjacency map, and splits that always propagate across the edge (no T-junctions).
struct Mesh {
    std::vector<Vec3> pos;
    std::vector<std::array<uint32_t, 3>> tri;
    std::vector<char> dead;
    std::map<std::pair<uint32_t, uint32_t>, std::vector<uint32_t>> edges;
    std::map<std::tuple<int64_t, int64_t, int64_t>, uint32_t> vmap; // position dedup
    std::size_t alive = 0;

    static std::pair<uint32_t, uint32_t> ekey(uint32_t a, uint32_t b) {
        return a < b ? std::make_pair(a, b) : std::make_pair(b, a);
    }
    void regEdge(uint32_t a, uint32_t b, uint32_t t) { edges[ekey(a, b)].push_back(t); }
    void unregEdge(uint32_t a, uint32_t b, uint32_t t) {
        auto it = edges.find(ekey(a, b));
        if (it == edges.end()) return;
        auto& v = it->second;
        for (std::size_t i = 0; i < v.size(); ++i) {
            if (v[i] == t) {
                v[i] = v.back();
                v.pop_back();
                break;
            }
        }
        if (v.empty()) edges.erase(it);
    }
    // Insert a vertex, reusing an existing one at (numerically) the same position.
    uint32_t addVertex(const Vec3& p) {
        const auto key = std::make_tuple(static_cast<int64_t>(std::llround(p[0] * 1e12)),
                                         static_cast<int64_t>(std::llround(p[1] * 1e12)),
                                         static_cast<int64_t>(std::llround(p[2] * 1e12)));
        const auto it = vmap.find(key);
        if (it != vmap.end()) return it->second;
        const uint32_t i = static_cast<uint32_t>(pos.size());
        pos.push_back(p);
        vmap.emplace(key, i);
        return i;
    }
    // Add a triangle, flipping its winding if needed so the normal points outward.
    uint32_t addTri(uint32_t a, uint32_t b, uint32_t c) {
        const Vec3 n = vcross(vsub(pos[b], pos[a]), vsub(pos[c], pos[a]));
        const Vec3 s = vadd(vadd(pos[a], pos[b]), pos[c]);
        if (vdot(n, s) < 0.0) std::swap(b, c);
        const uint32_t t = static_cast<uint32_t>(tri.size());
        tri.push_back({a, b, c});
        dead.push_back(0);
        regEdge(a, b, t);
        regEdge(b, c, t);
        regEdge(c, a, t);
        ++alive;
        return t;
    }
    void killTri(uint32_t t) {
        if (dead[t]) return;
        dead[t] = 1;
        --alive;
        const auto& T = tri[t];
        unregEdge(T[0], T[1], t);
        unregEdge(T[1], T[2], t);
        unregEdge(T[2], T[0], t);
    }
    // Split every triangle sharing edge (a,b) at vertex m; returns the new triangles.
    std::vector<uint32_t> splitEdge(uint32_t a, uint32_t b, uint32_t m) {
        std::vector<uint32_t> out;
        if (m == a || m == b) return out; // would degenerate; nothing to split
        const auto it = edges.find(ekey(a, b));
        if (it == edges.end()) return out;
        const std::vector<uint32_t> tris = it->second; // copy: we mutate the map
        for (uint32_t t : tris) {
            if (dead[t]) continue;
            const auto T = tri[t];
            for (int i = 0; i < 3; ++i) {
                const uint32_t d0 = T[i], d1 = T[(i + 1) % 3], c = T[(i + 2) % 3];
                if ((d0 == a && d1 == b) || (d0 == b && d1 == a)) {
                    killTri(t);
                    out.push_back(addTri(d0, m, c));
                    out.push_back(addTri(m, d1, c));
                    break;
                }
            }
        }
        return out;
    }
};

void checkBudget(const Mesh& mesh, std::size_t maxTriangles) {
    if (mesh.alive > maxTriangles)
        throw std::length_error("triangulate_spherical: max_triangles exceeded");
}

// Longest-edge (Rivara) bisection driven by the local radial gap. An edge is only
// ever split when it is the longest edge of every triangle sharing it — otherwise the
// neighbor is refined first, recursively. That keeps the mesh conforming with angles
// bounded away from zero (no slivers, no T-junctions); faces already within the limit
// are only touched through splits propagated from a neighbor.
void refineGap(Mesh& mesh, double maxGap, std::size_t maxTriangles) {
    auto longestEdge = [&mesh](uint32_t t, uint32_t& p, uint32_t& q) {
        const auto T = mesh.tri[t];
        const double l01 = vdot(vsub(mesh.pos[T[0]], mesh.pos[T[1]]), vsub(mesh.pos[T[0]], mesh.pos[T[1]]));
        const double l12 = vdot(vsub(mesh.pos[T[1]], mesh.pos[T[2]]), vsub(mesh.pos[T[1]], mesh.pos[T[2]]));
        const double l20 = vdot(vsub(mesh.pos[T[2]], mesh.pos[T[0]]), vsub(mesh.pos[T[2]], mesh.pos[T[0]]));
        if (l01 >= l12 && l01 >= l20) {
            p = T[0];
            q = T[1];
        } else if (l12 >= l20) {
            p = T[1];
            q = T[2];
        } else {
            p = T[2];
            q = T[0];
        }
    };
    auto neighborAcross = [&mesh](uint32_t t, uint32_t p, uint32_t q) -> uint32_t {
        const auto it = mesh.edges.find(Mesh::ekey(p, q));
        if (it == mesh.edges.end()) return 0xffffffffu;
        for (uint32_t o : it->second)
            if (o != t && !mesh.dead[o]) return o;
        return 0xffffffffu;
    };
    std::vector<uint32_t> work;   // triangles awaiting a gap check
    std::vector<uint32_t> chain;  // longest-edge propagation path for the current split
    for (uint32_t t = 0; t < mesh.tri.size(); ++t)
        if (!mesh.dead[t]) work.push_back(t);
    while (!work.empty()) {
        const uint32_t t0 = work.back();
        work.pop_back();
        if (mesh.dead[t0]) continue;
        {
            const auto T = mesh.tri[t0];
            if (triGap(mesh.pos[T[0]], mesh.pos[T[1]], mesh.pos[T[2]]) <= maxGap) continue;
        }
        // Bisect t0 along its longest edge, first refining any incompatible neighbor.
        chain.push_back(t0);
        while (!chain.empty()) {
            const uint32_t t = chain.back();
            if (mesh.dead[t]) {
                chain.pop_back();
                continue;
            }
            uint32_t p, q;
            longestEdge(t, p, q);
            const uint32_t other = neighborAcross(t, p, q);
            uint32_t rp = 0, rq = 0;
            if (other != 0xffffffffu) longestEdge(other, rp, rq);
            // Cycles of equal-length longest edges would loop forever; break them by
            // accepting the split even though the neighbor is incompatible.
            const bool cycle =
                other != 0xffffffffu && std::find(chain.begin(), chain.end(), other) != chain.end();
            if (other == 0xffffffffu || (rp == p && rq == q) || (rp == q && rq == p) || cycle) {
                // Compatible (or boundary): split. Midpoint projects back to the sphere,
                // so boundary edges stay on their original great-circle arc.
                const Vec3 mid = vadd(mesh.pos[p], mesh.pos[q]);
                const uint32_t m = mesh.addVertex(vcanonical(vscale(mid, 1.0 / vnorm(mid))));
                const std::vector<uint32_t> fresh = mesh.splitEdge(p, q, m);
                checkBudget(mesh, maxTriangles);
                work.insert(work.end(), fresh.begin(), fresh.end());
                chain.pop_back();
            } else {
                chain.push_back(other); // longest edges strictly increase along the chain
            }
        }
    }
}

// Any face the z-axis passes through must have the pole as a vertex, otherwise its
// longitude range is ill-defined. Interior crossings get a 3-way split at the pole;
// crossings exactly on an edge split that edge at the pole.
void polePass(Mesh& mesh, std::size_t maxTriangles) {
    constexpr double eps = 1e-12;
    for (int iter = 0; iter < 16; ++iter) {
        bool changed = false;
        const std::size_t n = mesh.tri.size();
        for (uint32_t t = 0; t < n; ++t) {
            if (mesh.dead[t]) continue;
            const auto T = mesh.tri[t];
            const Vec3 A = mesh.pos[T[0]], B = mesh.pos[T[1]], C = mesh.pos[T[2]];
            // Solve A + s(B-A) + u(C-A) == (0,0,z) for (s,u) in the xy plane.
            const double ex1 = B[0] - A[0], ey1 = B[1] - A[1];
            const double ex2 = C[0] - A[0], ey2 = C[1] - A[1];
            const double det = ex1 * ey2 - ey1 * ex2;
            if (std::fabs(det) < 1e-18) continue; // projection degenerate: no isolated crossing
            const double s = (-A[0] * ey2 + A[1] * ex2) / det;
            const double u = (-A[1] * ex1 + A[0] * ey1) / det;
            if (s < -eps || u < -eps || s + u > 1.0 + eps) continue;
            const double zc = A[2] + s * (B[2] - A[2]) + u * (C[2] - A[2]);
            if (std::fabs(zc) < 1e-9) continue; // chord passes through the origin region
            const Vec3 P{0.0, 0.0, zc > 0.0 ? 1.0 : -1.0};
            if (s > eps && u > eps && s + u < 1.0 - eps) {
                const uint32_t pi = mesh.addVertex(P);
                mesh.killTri(t);
                mesh.addTri(T[0], T[1], pi);
                mesh.addTri(T[1], T[2], pi);
                mesh.addTri(T[2], T[0], pi);
                checkBudget(mesh, maxTriangles);
                changed = true;
            } else {
                const bool s0 = s <= eps, u0 = u <= eps, w0 = s + u >= 1.0 - eps;
                if ((s0 && u0) || (s0 && w0) || (u0 && w0)) continue; // crossing at a vertex
                uint32_t p, q;
                if (s0) {
                    p = T[2];
                    q = T[0];
                } else if (u0) {
                    p = T[0];
                    q = T[1];
                } else {
                    p = T[1];
                    q = T[2];
                }
                const uint32_t pi = mesh.addVertex(P);
                mesh.splitEdge(p, q, pi);
                checkBudget(mesh, maxTriangles);
                changed = true;
            }
        }
        if (!changed) return;
    }
}

// The date line {y=0, x<0} must consist of mesh edges. Splitting every edge whose
// interior crosses that half-plane is sufficient: the split points then connect into
// seam edges automatically, shared by the triangles on both sides.
void seamPass(Mesh& mesh, std::size_t maxTriangles) {
    std::vector<std::pair<uint32_t, uint32_t>> work;
    for (const auto& kv : mesh.edges) {
        const uint32_t a = kv.first.first, b = kv.first.second;
        const double ya = mesh.pos[a][1], yb = mesh.pos[b][1];
        if (ya == 0.0 || yb == 0.0) continue;       // touches the plane at an endpoint only
        if ((ya > 0.0) == (yb > 0.0)) continue;     // same side
        const double t = ya / (ya - yb);
        const Vec3 q = vadd(mesh.pos[a], vscale(vsub(mesh.pos[b], mesh.pos[a]), t));
        if (q[0] < 0.0) work.push_back({a, b});
    }
    for (const auto& e : work) {
        const uint32_t a = e.first, b = e.second;
        if (mesh.edges.find(Mesh::ekey(a, b)) == mesh.edges.end()) continue;
        const double ya = mesh.pos[a][1], yb = mesh.pos[b][1];
        const double t = ya / (ya - yb);
        Vec3 q = vadd(mesh.pos[a], vscale(vsub(mesh.pos[b], mesh.pos[a]), t));
        q[1] = 0.0; // exactly on the seam
        const Vec3 m = vcanonical(vscale(q, 1.0 / vnorm(q)));
        const uint32_t mi = mesh.addVertex(m);
        mesh.splitEdge(a, b, mi);
        checkBudget(mesh, maxTriangles);
    }
}

inline double rawU(const Vec3& p) { return (std::atan2(p[1], p[0]) + kPi) / kTwoPi; }

} // namespace

void triangulate_spherical(const SphereRings& rings, const SpherePoint& hemisphere, double max_gap,
                           std::size_t max_triangles, SphereMesh& out) {
    if (!std::isfinite(max_gap) || max_gap < 1e-6 || max_gap > 0.1)
        throw std::invalid_argument("triangulate_spherical: max_gap outside [1e-6, 0.1]");
    if (max_triangles == 0) throw std::invalid_argument("triangulate_spherical: max_triangles is zero");
    if (!vfinite(hemisphere)) throw std::invalid_argument("triangulate_spherical: non-finite hemisphere");
    const double hlen = vnorm(hemisphere);
    if (hlen < 1e-12) throw std::invalid_argument("triangulate_spherical: degenerate hemisphere");
    const Vec3 c = vscale(hemisphere, 1.0 / hlen);

    if (rings.empty()) {
        out = SphereMesh{};
        return;
    }

    // Validate and normalize the input directions; project onto the tangent plane at c.
    const Vec3 ref = (std::fabs(c[2]) < 0.9) ? Vec3{0.0, 0.0, 1.0} : Vec3{1.0, 0.0, 0.0};
    const Vec3 e1 = vscale(vcross(ref, c), 1.0 / vnorm(vcross(ref, c)));
    const Vec3 e2 = vcross(c, e1); // (e1, e2, c) right-handed: planar CCW == outward on the sphere

    std::vector<Vec3> verts;
    std::vector<std::vector<std::array<double, 2>>> poly;
    std::vector<std::array<double, 2>> coords;
    for (const auto& ring : rings) {
        if (ring.size() < 3) throw std::invalid_argument("triangulate_spherical: invalid ring");
        std::vector<std::array<double, 2>> proj;
        proj.reserve(ring.size());
        for (const auto& p : ring) {
            if (!vfinite(p)) throw std::invalid_argument("triangulate_spherical: non-finite coordinate");
            const double len = vnorm(p);
            if (len < 1e-12) throw std::invalid_argument("triangulate_spherical: degenerate direction");
            const Vec3 pn = vcanonical(vscale(p, 1.0 / len));
            const double d = vdot(pn, c);
            if (d < 0.1 - 1e-12)
                throw std::invalid_argument("triangulate_spherical: vertex outside hemisphere");
            proj.push_back({vdot(pn, e1) / d, vdot(pn, e2) / d});
            coords.push_back(proj.back());
            verts.push_back(pn);
        }
        poly.push_back(std::move(proj));
    }

    // Planar triangulation of the projected hemisphere, then Delaunay legalization.
    std::vector<uint32_t> idx = mapbox::earcut<uint32_t>(poly);
    mapbox::refine(idx, coords);

    Mesh mesh;
    for (const Vec3& v : verts) mesh.addVertex(v);
    for (std::size_t i = 0; i + 2 < idx.size(); i += 3) mesh.addTri(idx[i], idx[i + 1], idx[i + 2]);
    checkBudget(mesh, max_triangles);

    refineGap(mesh, max_gap, max_triangles);
    polePass(mesh, max_triangles);
    refineGap(mesh, max_gap, max_triangles); // pole splits can enlarge the gap locally
    seamPass(mesh, max_triangles);

    // Compact the mesh and emit per-corner UVs.
    std::vector<uint32_t> remap(mesh.pos.size(), 0xffffffffu);
    std::vector<char> used(mesh.pos.size(), 0);
    for (uint32_t t = 0; t < mesh.tri.size(); ++t)
        if (!mesh.dead[t])
            for (int k = 0; k < 3; ++k) used[mesh.tri[t][k]] = 1;
    SphereMesh result;
    for (std::size_t i = 0; i < mesh.pos.size(); ++i)
        if (used[i]) {
            remap[i] = static_cast<uint32_t>(result.positions.size());
            result.positions.push_back(mesh.pos[i]);
        }

    std::vector<std::array<uint32_t, 3>> tris;
    for (uint32_t t = 0; t < mesh.tri.size(); ++t)
        if (!mesh.dead[t])
            tris.push_back({remap[mesh.tri[t][0]], remap[mesh.tri[t][1]], remap[mesh.tri[t][2]]});

    result.indices.reserve(tris.size() * 3);
    result.corner_uv.reserve(tris.size() * 3);
    for (const auto& T : tris) {
        double u[3];
        bool isPole[3];
        int npole = 0, pk = -1;
        for (int k = 0; k < 3; ++k) {
            const Vec3& p = result.positions[T[k]];
            isPole[k] = (p[0] == 0.0 && p[1] == 0.0);
            if (isPole[k]) {
                ++npole;
                pk = k;
            }
        }
        if (npole == 1) {
            // Pole corner: u is the average of the two other corners' unwrapped u.
            double uu[2];
            int j = 0;
            for (int k = 0; k < 3; ++k)
                if (!isPole[k]) uu[j++] = rawU(result.positions[T[k]]);
            if (uu[0] < uu[1]) {
                if (uu[1] - uu[0] > 0.5) uu[1] -= 1.0;
            } else {
                if (uu[0] - uu[1] > 0.5) uu[0] -= 1.0;
            }
            for (double& x : uu)
                if (x < 0.0 && x > -1e-12) x = 0.0;
            j = 0;
            for (int k = 0; k < 3; ++k)
                if (!isPole[k]) u[k] = uu[j++];
            u[pk] = 0.5 * (uu[0] + uu[1]);
        } else {
            for (int k = 0; k < 3; ++k) u[k] = rawU(result.positions[T[k]]);
            const double mn = std::min({u[0], u[1], u[2]}), mx = std::max({u[0], u[1], u[2]});
            if (mx - mn > 0.5)
                for (double& x : u)
                    if (x > 0.5) x -= 1.0; // unwrap across the date line (seam corners land on 0)
            for (double& x : u)
                if (x < 0.0 && x > -1e-12) x = 0.0;
        }
        for (int k = 0; k < 3; ++k) {
            const Vec3& p = result.positions[T[k]];
            double z = p[2];
            z = z < -1.0 ? -1.0 : (z > 1.0 ? 1.0 : z);
            result.indices.push_back(T[k]);
            result.corner_uv.push_back({u[k], std::acos(z) / kPi});
        }
    }

    out = std::move(result);
}

} // namespace mapbox
