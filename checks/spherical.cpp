// Task checks for mapbox::triangulate_spherical, registered as the
// surface / texture / limits groups (see task_support/README.md).
#include "task_support/check.h"
#include <mapbox/spherical.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <set>
#include <stdexcept>
#include <vector>

using mapbox::SphereMesh;
using mapbox::SpherePoint;
using mapbox::SphereRings;

namespace {

constexpr double PI = 3.14159265358979323846;

using V3 = std::array<double, 3>;

V3 vadd(const V3& a, const V3& b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
V3 vsub(const V3& a, const V3& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
V3 vscale(const V3& a, double s) { return {a[0] * s, a[1] * s, a[2] * s}; }
double vdot(const V3& a, const V3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
V3 vcross(const V3& a, const V3& b) {
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}
double vnorm(const V3& a) { return std::sqrt(vdot(a, a)); }
V3 vunit(const V3& a) { return vscale(a, 1.0 / vnorm(a)); }

V3 latlon(double lonDeg, double latDeg) {
    const double lo = lonDeg * PI / 180.0, la = latDeg * PI / 180.0;
    return {std::cos(la) * std::cos(lo), std::cos(la) * std::sin(lo), std::sin(la)};
}

// ---- test regions -----------------------------------------------------------

SphereRings regionCap() { // ~20 deg square around (1,0,0)
    return {{latlon(-10, -10), latlon(10, -10), latlon(10, 10), latlon(-10, 10)}};
}
SphereRings regionHole() { // square around (0,1,0) with a square hole
    return {{latlon(80, -10), latlon(100, -10), latlon(100, 10), latlon(80, 10)},
            {latlon(87, -4), latlon(93, -4), latlon(93, 4), latlon(87, 4)}};
}
SphereRings regionSeam() { // square straddling the date line around (-1,0,0)
    return {{latlon(170, -15), latlon(170, 15), latlon(-170, 15), latlon(-170, -15)}};
}
SphereRings regionPole() { // diamond around the north pole; one vertex exactly on the seam
    const double r = 0.86602540378443864676; // sin(60 deg)
    return {{{0.5, 0.0, r}, {0.0, 0.5, r}, {-0.5, 0.0, r}, {0.0, -0.5, r}}};
}
SphereRings regionNotch() { // big square with a 1-degree notch: forces mixed triangle sizes
    return {{latlon(0, 0), latlon(30, 0), latlon(30, 30), latlon(16, 30), latlon(15, 29), latlon(14, 30),
             latlon(0, 30)}};
}
SphereRings regionPoleCap() { // triangle around the north pole, date line crosses its interior
    return {{latlon(0, 50), latlon(120, 50), latlon(240, 50)}};
}
SphereRings regionPoleHole() { // annulus around the pole: the pole sits inside the hole
    return {{latlon(0, 45), latlon(90, 45), latlon(180, 45), latlon(270, 45)},
            {latlon(0, 70), latlon(90, 70), latlon(180, 70), latlon(270, 70)}};
}

// ---- analytic areas ---------------------------------------------------------

// Unsigned solid angle of the spherical triangle (van Oosterom-Strackee).
double triSolidAngle(const V3& a, const V3& b, const V3& c) {
    return 2.0 * std::atan2(std::fabs(vdot(a, vcross(b, c))), 1.0 + vdot(a, b) + vdot(b, c) + vdot(c, a));
}

double meshArea(const SphereMesh& m) {
    double s = 0.0;
    for (std::size_t i = 0; i + 2 < m.indices.size(); i += 3)
        s += triSolidAngle(m.positions[m.indices[i]], m.positions[m.indices[i + 1]], m.positions[m.indices[i + 2]]);
    return s;
}

// Signed solid angle of one ring, summed from a reference point (independent of the mesh).
double ringSolidAngle(const std::vector<SpherePoint>& ring, const V3& ref) {
    double s = 0.0;
    for (std::size_t i = 0; i < ring.size(); ++i) {
        const V3 a = vunit(ring[i]);
        const V3 b = vunit(ring[(i + 1) % ring.size()]);
        s += 2.0 * std::atan2(vdot(ref, vcross(a, b)), 1.0 + vdot(ref, a) + vdot(a, b) + vdot(b, ref));
    }
    return s;
}

double regionArea(const SphereRings& rings) {
    V3 c{0.0, 0.0, 0.0};
    for (const auto& p : rings[0]) c = vadd(c, vunit(p));
    c = vunit(c);
    double a = std::fabs(ringSolidAngle(rings[0], c));
    for (std::size_t i = 1; i < rings.size(); ++i) a -= std::fabs(ringSolidAngle(rings[i], c));
    return std::fabs(a);
}

// ---- independent geometry checks --------------------------------------------

// Distance from the origin to a flat triangle (independent re-implementation).
double triOriginDist(const V3& a, const V3& b, const V3& c) {
    const V3 n = vcross(vsub(b, a), vsub(c, a));
    const double n2 = vdot(n, n);
    double best = 1e300;
    if (n2 > 0.0) {
        const V3 p = vscale(n, vdot(a, n) / n2);
        if (vdot(vcross(vsub(b, a), vsub(p, a)), n) >= 0.0 && vdot(vcross(vsub(c, b), vsub(p, b)), n) >= 0.0 &&
            vdot(vcross(vsub(a, c), vsub(p, c)), n) >= 0.0)
            best = vnorm(p);
    }
    const V3 v[3] = {a, b, c};
    for (int i = 0; i < 3; ++i) {
        const V3 e = vsub(v[(i + 1) % 3], v[i]);
        const double ee = vdot(e, e);
        double t = ee > 0.0 ? -vdot(v[i], e) / ee : 0.0;
        t = t < 0.0 ? 0.0 : (t > 1.0 ? 1.0 : t);
        best = std::min(best, vnorm(vadd(v[i], vscale(e, t))));
    }
    return best;
}

int checkBasics(const SphereMesh& m, double maxGap) {
    TASK_CHECK(m.indices.size() % 3 == 0);
    TASK_CHECK(m.indices.size() >= 3);
    TASK_CHECK(m.corner_uv.size() == m.indices.size());
    for (uint32_t i : m.indices) TASK_CHECK(i < m.positions.size());
    for (const auto& p : m.positions) {
        TASK_CHECK(std::isfinite(p[0]) && std::isfinite(p[1]) && std::isfinite(p[2]));
        TASK_CHECK(std::fabs(vnorm(p) - 1.0) <= 1e-10);
    }
    for (std::size_t i = 0; i + 2 < m.indices.size(); i += 3) {
        const V3 a = m.positions[m.indices[i]];
        const V3 b = m.positions[m.indices[i + 1]];
        const V3 c = m.positions[m.indices[i + 2]];
        // winding faces outward
        TASK_CHECK(vdot(vcross(vsub(b, a), vsub(c, a)), vadd(vadd(a, b), c)) > 0.0);
        // radial gap limit: 1 - |p| <= max_gap + 1e-10 everywhere in the triangle
        TASK_CHECK(1.0 - triOriginDist(a, b, c) <= maxGap + 1e-10);
    }
    return 0;
}

// Directed shared edges: every directed edge appears exactly once (no flips, no
// overlaps, no T-junctions); every undirected edge is shared by 1 (boundary) or 2 faces.
int checkManifold(const SphereMesh& m) {
    std::map<std::pair<uint32_t, uint32_t>, int> directed;
    for (std::size_t i = 0; i + 2 < m.indices.size(); i += 3)
        for (int k = 0; k < 3; ++k) ++directed[{m.indices[i + k], m.indices[i + (k + 1) % 3]}];
    std::map<std::pair<uint32_t, uint32_t>, int> undirected;
    for (const auto& kv : directed) {
        TASK_CHECK(kv.second == 1);
        undirected[{std::min(kv.first.first, kv.first.second), std::max(kv.first.first, kv.first.second)}] += 1;
    }
    for (const auto& kv : undirected) TASK_CHECK(kv.second == 1 || kv.second == 2);
    return 0;
}

// Boundary edges linked into loops; returns the loop count or -1 if malformed.
int boundaryLoops(const SphereMesh& m) {
    std::map<std::pair<uint32_t, uint32_t>, int> undirected;
    std::map<uint32_t, uint32_t> next;
    for (std::size_t i = 0; i + 2 < m.indices.size(); i += 3)
        for (int k = 0; k < 3; ++k) {
            const uint32_t a = m.indices[i + k], b = m.indices[i + (k + 1) % 3];
            ++undirected[{std::min(a, b), std::max(a, b)}];
        }
    // second pass: keep directed edges whose undirected count is 1
    for (std::size_t i = 0; i + 2 < m.indices.size(); i += 3)
        for (int k = 0; k < 3; ++k) {
            const uint32_t a = m.indices[i + k], b = m.indices[i + (k + 1) % 3];
            if (undirected[{std::min(a, b), std::max(a, b)}] == 1) {
                if (next.count(a)) return -1; // two boundary edges out of one vertex
                next[a] = b;
            }
        }
    int loops = 0;
    while (!next.empty()) {
        const uint32_t start = next.begin()->first;
        uint32_t cur = start;
        do {
            auto it = next.find(cur);
            if (it == next.end()) return -1;
            const uint32_t nxt = it->second;
            next.erase(it);
            cur = nxt;
        } while (cur != start);
        ++loops;
    }
    return loops;
}

double sphDist(const V3& a, const V3& b) { return std::atan2(vnorm(vcross(a, b)), vdot(a, b)); }

// Every boundary edge must lie on one of the original rings' great-circle arcs.
int checkBoundaryOnArcs(const SphereMesh& m, const SphereRings& rings) {
    std::vector<std::pair<V3, V3>> arcs;
    for (const auto& ring : rings)
        for (std::size_t i = 0; i < ring.size(); ++i)
            arcs.push_back({vunit(ring[i]), vunit(ring[(i + 1) % ring.size()])});
    std::map<std::pair<uint32_t, uint32_t>, int> undirected;
    for (std::size_t i = 0; i + 2 < m.indices.size(); i += 3)
        for (int k = 0; k < 3; ++k) {
            const uint32_t a = m.indices[i + k], b = m.indices[i + (k + 1) % 3];
            ++undirected[{std::min(a, b), std::max(a, b)}];
        }
    for (std::size_t i = 0; i + 2 < m.indices.size(); i += 3)
        for (int k = 0; k < 3; ++k) {
            const uint32_t ai = m.indices[i + k], bi = m.indices[i + (k + 1) % 3];
            if (undirected[{std::min(ai, bi), std::max(ai, bi)}] != 1) continue;
            const V3 a = m.positions[ai], b = m.positions[bi];
            bool ok = false;
            for (const auto& arc : arcs) {
                const V3 n = vcross(arc.first, arc.second);
                const double nl = vnorm(n);
                if (nl < 1e-15) continue;
                if (std::fabs(vdot(n, a)) / nl > 1e-9 || std::fabs(vdot(n, b)) / nl > 1e-9) continue;
                const double d = sphDist(arc.first, arc.second);
                if (sphDist(arc.first, a) + sphDist(a, arc.second) <= d + 1e-9 &&
                    sphDist(arc.first, b) + sphDist(b, arc.second) <= d + 1e-9) {
                    ok = true;
                    break;
                }
            }
            TASK_CHECK(ok);
        }
    return 0;
}

int checkArea(const SphereMesh& m, const SphereRings& rings) {
    const double expect = regionArea(rings);
    TASK_CHECK(expect > 0.0);
    TASK_CHECK(std::fabs(meshArea(m) - expect) <= 1e-8 * std::max(1.0, expect));
    return 0;
}

int checkNoDuplicatePositions(const SphereMesh& m) {
    std::set<std::tuple<int64_t, int64_t, int64_t>> seen;
    for (const auto& p : m.positions) {
        const auto key = std::make_tuple(static_cast<int64_t>(std::llround(p[0] * 1e9)),
                                         static_cast<int64_t>(std::llround(p[1] * 1e9)),
                                         static_cast<int64_t>(std::llround(p[2] * 1e9)));
        TASK_CHECK(seen.insert(key).second);
    }
    return 0;
}

// ---- UV checks ---------------------------------------------------------------

// Per-corner inverse mapping and per-triangle span; pole corners get the averaged u.
int checkUV(const SphereMesh& m) {
    TASK_CHECK(m.corner_uv.size() == m.indices.size());
    for (std::size_t t = 0; t + 2 < m.indices.size(); t += 3) {
        double us[3];
        bool pole[3];
        int npole = 0, pk = -1;
        for (int k = 0; k < 3; ++k) {
            const auto uv = m.corner_uv[t + k];
            const V3 p = m.positions[m.indices[t + k]];
            TASK_CHECK(uv[0] >= 0.0 && uv[0] <= 1.0);
            TASK_CHECK(uv[1] >= 0.0 && uv[1] <= 1.0);
            pole[k] = std::fabs(p[0]) < 1e-12 && std::fabs(p[1]) < 1e-12;
            if (pole[k]) {
                ++npole;
                pk = k;
            } else {
                // recover the direction from (u,v) and compare with the position
                const double lon = uv[0] * 2.0 * PI - PI;
                const double z = std::cos(uv[1] * PI), r = std::sin(uv[1] * PI);
                const V3 q{r * std::cos(lon), r * std::sin(lon), z};
                TASK_CHECK(vnorm(vsub(q, vunit(p))) <= 1e-9);
            }
            us[k] = uv[0];
        }
        TASK_CHECK(npole <= 1);
        const double mn = std::min({us[0], us[1], us[2]}), mx = std::max({us[0], us[1], us[2]});
        TASK_CHECK(mx - mn <= 0.5 + 1e-12);
        if (npole == 1) {
            double u1 = us[(pk + 1) % 3], u2 = us[(pk + 2) % 3];
            if (u1 < u2) {
                if (u2 - u1 > 0.5) u2 -= 1.0;
            } else {
                if (u1 - u2 > 0.5) u1 -= 1.0;
            }
            const double avg = 0.5 * (u1 + u2);
            TASK_CHECK(std::fabs(avg - us[pk]) <= 1e-9);
            const V3 pp = m.positions[m.indices[t + pk]];
            TASK_CHECK(std::fabs(m.corner_uv[t + pk][1] - (pp[2] > 0.0 ? 0.0 : 1.0)) <= 1e-9);
        }
    }
    return 0;
}

// Date line must be mesh edges; seam corners use u=0 on one side, u=1 on the other,
// while sharing the same geometry index.
int checkSeam(const SphereMesh& m) {
    // no edge interior crosses {y=0, x<0}
    std::map<std::pair<uint32_t, uint32_t>, int> seen;
    for (std::size_t i = 0; i + 2 < m.indices.size(); i += 3)
        for (int k = 0; k < 3; ++k) {
            const uint32_t a = m.indices[i + k], b = m.indices[i + (k + 1) % 3];
            const auto key = std::make_pair(std::min(a, b), std::max(a, b));
            if (seen[key]++) continue;
            const V3 pa = m.positions[a], pb = m.positions[b];
            if (pa[1] * pb[1] < 0.0) {
                const double t = pa[1] / (pa[1] - pb[1]);
                const V3 q = vadd(pa, vscale(vsub(pb, pa), t));
                TASK_CHECK(q[0] >= -1e-12);
            }
        }
    bool anySeam = false, anyU0 = false, anyU1 = false;
    std::map<uint32_t, int> sideOf; // vertex -> bitmask 1: y>0 side, 2: y<0 side
    for (std::size_t t = 0; t + 2 < m.indices.size(); t += 3) {
        for (int k = 0; k < 3; ++k) {
            const V3 p = m.positions[m.indices[t + k]];
            if (!(std::fabs(p[1]) <= 1e-12 && p[0] < 0.0)) continue;
            anySeam = true;
            const double u = m.corner_uv[t + k][0];
            TASK_CHECK(u <= 1e-9 || u >= 1.0 - 1e-9);
            if (u <= 1e-9) anyU0 = true;
            if (u >= 1.0 - 1e-9) anyU1 = true;
            // the u choice must match the side of the triangle's other corners
            for (int k2 = 0; k2 < 3; ++k2) {
                if (k2 == k) continue;
                const V3 p2 = m.positions[m.indices[t + k2]];
                if (std::fabs(p2[1]) <= 1e-9) continue;
                if (p2[1] > 0.0) {
                    TASK_CHECK(u >= 1.0 - 1e-9);
                    sideOf[m.indices[t + k]] |= 1;
                } else {
                    TASK_CHECK(u <= 1e-9);
                    sideOf[m.indices[t + k]] |= 2;
                }
                break;
            }
        }
    }
    TASK_CHECK(anySeam);
    TASK_CHECK(anyU0 && anyU1); // both sides of the seam are represented
    bool shared = false;
    for (const auto& kv : sideOf)
        if (kv.second == 3) shared = true; // one geometry index used on both sides
    TASK_CHECK(shared);
    return 0;
}

// ---- surface cases -----------------------------------------------------------

int surface_cap() {
    SphereMesh m;
    triangulate_spherical(regionCap(), {1, 0, 0}, 1e-4, 1000000, m);
    if (checkBasics(m, 1e-4)) return 1;
    if (checkManifold(m)) return 1;
    TASK_CHECK(boundaryLoops(m) == 1);
    if (checkBoundaryOnArcs(m, regionCap())) return 1;
    if (checkArea(m, regionCap())) return 1;
    if (checkNoDuplicatePositions(m)) return 1;
    // coarse limit: the planar triangulation already satisfies it, no extra vertices
    SphereMesh coarse;
    triangulate_spherical(regionCap(), {1, 0, 0}, 0.1, 1000000, coarse);
    TASK_CHECK(coarse.indices.size() == 6);
    TASK_CHECK(coarse.positions.size() == 4);
    return 0;
}

int surface_hole() {
    SphereMesh m;
    triangulate_spherical(regionHole(), {0, 1, 0}, 2e-4, 1000000, m);
    if (checkBasics(m, 2e-4)) return 1;
    if (checkManifold(m)) return 1;
    TASK_CHECK(boundaryLoops(m) == 2); // outer ring plus hole, hole not filled
    if (checkBoundaryOnArcs(m, regionHole())) return 1;
    if (checkArea(m, regionHole())) return 1;
    if (checkNoDuplicatePositions(m)) return 1;
    return 0;
}

int surface_seam() {
    SphereMesh m;
    triangulate_spherical(regionSeam(), {-1, 0, 0}, 2e-3, 1000000, m);
    if (checkBasics(m, 2e-3)) return 1;
    if (checkManifold(m)) return 1;
    TASK_CHECK(boundaryLoops(m) == 1);
    if (checkBoundaryOnArcs(m, regionSeam())) return 1;
    if (checkArea(m, regionSeam())) return 1;
    if (checkNoDuplicatePositions(m)) return 1;
    bool seamVertex = false;
    for (const auto& p : m.positions)
        if (std::fabs(p[1]) <= 1e-12 && p[0] < -0.5) seamVertex = true;
    TASK_CHECK(seamVertex); // the date line is realized as mesh vertices
    return 0;
}

int surface_pole() {
    SphereMesh m;
    triangulate_spherical(regionPole(), {0, 0, 1}, 0.1, 1000000, m);
    if (checkBasics(m, 0.1)) return 1;
    if (checkManifold(m)) return 1;
    TASK_CHECK(boundaryLoops(m) == 1);
    if (checkBoundaryOnArcs(m, regionPole())) return 1;
    if (checkArea(m, regionPole())) return 1;
    TASK_CHECK(m.indices.size() == 12); // 2 earcut triangles split by the pole vertex
    int poleVertices = 0;
    for (const auto& p : m.positions)
        if (std::fabs(p[0]) < 1e-12 && std::fabs(p[1]) < 1e-12 && p[2] > 0.9) ++poleVertices;
    TASK_CHECK(poleVertices == 1);
    // refined variant: pole stays a single shared vertex, gap holds locally
    SphereMesh r;
    triangulate_spherical(regionPole(), {0, 0, 1}, 5e-3, 1000000, r);
    if (checkBasics(r, 5e-3)) return 1;
    if (checkManifold(r)) return 1;
    if (checkArea(r, regionPole())) return 1;
    if (checkNoDuplicatePositions(r)) return 1;
    poleVertices = 0;
    for (const auto& p : r.positions)
        if (std::fabs(p[0]) < 1e-12 && std::fabs(p[1]) < 1e-12 && p[2] > 0.9) ++poleVertices;
    TASK_CHECK(poleVertices == 1);
    return 0;
}

int surface_mixed() {
    SphereMesh m;
    triangulate_spherical(regionNotch(), latlon(15, 15), 0.02, 1000000, m);
    if (checkBasics(m, 0.02)) return 1;
    if (checkManifold(m)) return 1;
    TASK_CHECK(boundaryLoops(m) == 1);
    if (checkBoundaryOnArcs(m, regionNotch())) return 1;
    if (checkArea(m, regionNotch())) return 1;
    // local error control: tiny notch triangles survive next to big refined ones
    double minEdge = 1e300, maxEdge = 0.0;
    for (std::size_t i = 0; i + 2 < m.indices.size(); i += 3)
        for (int k = 0; k < 3; ++k) {
            const V3 a = m.positions[m.indices[i + k]], b = m.positions[m.indices[i + (k + 1) % 3]];
            const double l = vnorm(vsub(a, b));
            minEdge = std::min(minEdge, l);
            maxEdge = std::max(maxEdge, l);
        }
    TASK_CHECK(minEdge < 0.05);
    TASK_CHECK(maxEdge > 0.15);
    TASK_CHECK(maxEdge / minEdge > 3.0);
    // tighter limit refines only where needed: more triangles, same area
    SphereMesh fine;
    triangulate_spherical(regionNotch(), latlon(15, 15), 2e-4, 1000000, fine);
    if (checkBasics(fine, 2e-4)) return 1;
    TASK_CHECK(fine.indices.size() > m.indices.size() * 4);
    if (checkArea(fine, regionNotch())) return 1;
    return 0;
}

int surface_pole_hole() {
    // the pole is inside the hole: no pole vertex may appear, the seam still cuts the annulus
    SphereMesh m;
    triangulate_spherical(regionPoleHole(), {0, 0, 1}, 5e-3, 1000000, m);
    if (checkBasics(m, 5e-3)) return 1;
    if (checkManifold(m)) return 1;
    TASK_CHECK(boundaryLoops(m) == 2);
    if (checkBoundaryOnArcs(m, regionPoleHole())) return 1;
    if (checkArea(m, regionPoleHole())) return 1;
    if (checkNoDuplicatePositions(m)) return 1;
    for (const auto& p : m.positions) TASK_CHECK(!(std::fabs(p[0]) < 1e-12 && std::fabs(p[1]) < 1e-12));
    bool seamVertex = false;
    for (const auto& p : m.positions)
        if (std::fabs(p[1]) <= 1e-12 && p[0] < -0.3) seamVertex = true;
    TASK_CHECK(seamVertex);
    return 0;
}

// ---- texture cases -----------------------------------------------------------

int texture_basic() {
    SphereMesh a, b;
    triangulate_spherical(regionCap(), {1, 0, 0}, 1e-4, 1000000, a);
    triangulate_spherical(regionHole(), {0, 1, 0}, 2e-4, 1000000, b);
    if (checkUV(a)) return 1;
    if (checkUV(b)) return 1;
    return 0;
}

int texture_seam() {
    SphereMesh m;
    triangulate_spherical(regionSeam(), {-1, 0, 0}, 2e-3, 1000000, m);
    if (checkUV(m)) return 1;
    if (checkSeam(m)) return 1;
    if (checkNoDuplicatePositions(m)) return 1;
    return 0;
}

int texture_pole() {
    SphereMesh m, r;
    triangulate_spherical(regionPole(), {0, 0, 1}, 0.1, 1000000, m);
    triangulate_spherical(regionPole(), {0, 0, 1}, 5e-3, 1000000, r);
    if (checkUV(m)) return 1;
    if (checkUV(r)) return 1;
    if (checkSeam(r)) return 1; // the pole diamond has a vertex exactly on the date line
    return 0;
}

int texture_pole_seam() {
    // pole vertex plus a date line crossing the mesh interior between them
    SphereMesh m;
    triangulate_spherical(regionPoleCap(), {0, 0, 1}, 5e-3, 1000000, m);
    if (checkUV(m)) return 1;
    if (checkSeam(m)) return 1;
    if (checkNoDuplicatePositions(m)) return 1;
    int poleVertices = 0;
    for (const auto& p : m.positions)
        if (std::fabs(p[0]) < 1e-12 && std::fabs(p[1]) < 1e-12 && p[2] > 0.9) ++poleVertices;
    TASK_CHECK(poleVertices == 1);
    return 0;
}

// ---- limits cases ------------------------------------------------------------

SphereMesh prefilled() {
    SphereMesh m;
    m.positions.push_back({9.0, 8.0, 7.0});
    m.indices.push_back(42);
    m.corner_uv.push_back({0.25, 0.75});
    return m;
}

int checkUntouched(const SphereMesh& m) {
    TASK_CHECK(m.positions.size() == 1 && m.positions[0][0] == 9.0);
    TASK_CHECK(m.indices.size() == 1 && m.indices[0] == 42);
    TASK_CHECK(m.corner_uv.size() == 1 && m.corner_uv[0][0] == 0.25);
    return 0;
}

template <typename F>
int expectInvalid(F&& f) {
    SphereMesh m = prefilled();
    try {
        f(m);
    } catch (const std::invalid_argument&) {
        return checkUntouched(m);
    } catch (...) {
        return 1;
    }
    task_check(0, "expected std::invalid_argument", __FILE__, __LINE__);
    return 1;
}

int limits_invalid() {
    const SphereRings cap = regionCap();
    const SpherePoint h{1, 0, 0};
    // degenerate direction (< 1e-12), in a vertex and in the hemisphere
    if (expectInvalid([](SphereMesh& m) {
            triangulate_spherical({{{1, 0, 0}, {0, 1, 0}, {0, 0, 0}}}, {1, 0, 0}, 0.01, 100, m);
        }))
        return 1;
    if (expectInvalid([](SphereMesh& m) {
            triangulate_spherical({{{1, 0, 0}, {0, 1, 0}, {1e-13, 0, 0}}}, {1, 0, 0}, 0.01, 100, m);
        }))
        return 1;
    if (expectInvalid([&cap](SphereMesh& m) { triangulate_spherical(cap, {0, 0, 0}, 0.01, 100, m); })) return 1;
    // non-finite coordinates
    const double nan = std::numeric_limits<double>::quiet_NaN();
    if (expectInvalid([&cap, nan](SphereMesh& m) { triangulate_spherical(cap, {nan, 0, 0}, 0.01, 100, m); }))
        return 1;
    if (expectInvalid([](SphereMesh& m) {
            triangulate_spherical({{{1, 0, 0}, {0, 1, 0}, {std::numeric_limits<double>::infinity(), 0, 0}}},
                                  {1, 0, 0}, 0.01, 100, m);
        }))
        return 1;
    // invalid rings: too few vertices
    if (expectInvalid([](SphereMesh& m) { triangulate_spherical({{{1, 0, 0}, {0, 1, 0}}}, {1, 0, 0}, 0.01, 100, m); }))
        return 1;
    if (expectInvalid([&cap](SphereMesh& m) {
            SphereRings r = cap;
            r.push_back({{0, 1, 0}});
            triangulate_spherical(r, {1, 0, 0}, 0.01, 100, m);
        }))
        return 1;
    // max_gap outside [1e-6, 0.1]
    for (double g : {0.0, -0.5, 1e-7, 0.1000001, 1.0, std::numeric_limits<double>::quiet_NaN()})
        if (expectInvalid([&cap, &h, g](SphereMesh& m) { triangulate_spherical(cap, h, g, 100, m); })) return 1;
    // max_triangles == 0
    if (expectInvalid([&cap, &h](SphereMesh& m) { triangulate_spherical(cap, h, 0.01, 0, m); })) return 1;
    // hemisphere condition violated (dot with center below 0.1)
    if (expectInvalid([&cap](SphereMesh& m) { triangulate_spherical(cap, {0, 0, 1}, 0.01, 100, m); })) return 1;
    if (expectInvalid([](SphereMesh& m) {
            triangulate_spherical({{{1, 0, 0}, {1, 0.2, 0}, {1, 0, 0.2}}}, {-1, 0, 0}, 0.01, 100, m);
        }))
        return 1;
    return 0;
}

int limits_budget() {
    // refinement cannot fit into the budget
    {
        SphereMesh m = prefilled();
        try {
            triangulate_spherical(regionCap(), {1, 0, 0}, 1e-4, 10, m);
            task_check(0, "expected std::length_error", __FILE__, __LINE__);
            return 1;
        } catch (const std::length_error&) {
            if (checkUntouched(m)) return 1;
        } catch (...) {
            return 1;
        }
    }
    // even the planar triangulation exceeds the budget
    {
        SphereMesh m = prefilled();
        try {
            triangulate_spherical(regionHole(), {0, 1, 0}, 0.1, 2, m);
            task_check(0, "expected std::length_error", __FILE__, __LINE__);
            return 1;
        } catch (const std::length_error&) {
            if (checkUntouched(m)) return 1;
        } catch (...) {
            return 1;
        }
    }
    // generous budget succeeds
    {
        SphereMesh m;
        triangulate_spherical(regionCap(), {1, 0, 0}, 1e-4, 1000000, m);
        TASK_CHECK(m.indices.size() / 3 > 10);
    }
    return 0;
}

int limits_edges() {
    // empty rings: success with an empty result
    SphereMesh m = prefilled();
    triangulate_spherical(SphereRings{}, {1, 0, 0}, 0.01, 100, m);
    TASK_CHECK(m.positions.empty() && m.indices.empty() && m.corner_uv.empty());
    // boundary max_gap values are accepted
    SphereMesh a, b;
    triangulate_spherical(regionCap(), {1, 0, 0}, 1e-6, 1000000, a);
    TASK_CHECK(a.indices.size() >= 3);
    if (checkBasics(a, 1e-6)) return 1;
    triangulate_spherical(regionCap(), {1, 0, 0}, 0.1, 1000000, b);
    TASK_CHECK(b.indices.size() >= 3);
    if (checkBasics(b, 0.1)) return 1;
    // hemisphere center need not be unit
    SphereMesh c;
    triangulate_spherical(regionCap(), {7.0, 0.0, 0.0}, 0.1, 1000000, c);
    TASK_CHECK(c.indices.size() == b.indices.size());
    return 0;
}

} // namespace

const task_case task_cases[] = {
    {"surface", "cap", surface_cap},
    {"surface", "hole", surface_hole},
    {"surface", "seam", surface_seam},
    {"surface", "pole", surface_pole},
    {"surface", "mixed", surface_mixed},
    {"surface", "pole_hole", surface_pole_hole},
    {"texture", "basic", texture_basic},
    {"texture", "seam", texture_seam},
    {"texture", "pole", texture_pole},
    {"texture", "pole_seam", texture_pole_seam},
    {"limits", "invalid", limits_invalid},
    {"limits", "budget", limits_budget},
    {"limits", "edges", limits_edges},
};
const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
