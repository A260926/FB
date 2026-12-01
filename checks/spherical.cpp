#include "../task_support/check.h"
#include <mapbox/spherical.hpp>

#include <array>
#include <cmath>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace {

using P3 = mapbox::SpherePoint;
using Rings = mapbox::SphereRings;
using Mesh = mapbox::SphereMesh;
constexpr double PI = 3.14159265358979323846;

// ---------- geometry helpers ----------

static double dot(const P3& a, const P3& b) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}
static P3 cross(const P3& a, const P3& b) {
    return {a[1] * b[2] - a[2] * b[1],
            a[2] * b[0] - a[0] * b[2],
            a[0] * b[1] - a[1] * b[0]};
}
static double len(const P3& a) { return std::sqrt(dot(a, a)); }
static P3 sub(const P3& a, const P3& b) {
    return {a[0] - b[0], a[1] - b[1], a[2] - b[2]};
}
static P3 norm(const P3& a) {
    double l = len(a);
    return {a[0] / l, a[1] / l, a[2] / l};
}
// unit sphere point from longitude/latitude in degrees
static P3 ll(double lonDeg, double latDeg) {
    double lo = lonDeg * PI / 180.0, la = latDeg * PI / 180.0;
    return {std::cos(la) * std::cos(lo), std::cos(la) * std::sin(lo), std::sin(la)};
}
static P3 slerp(const P3& a, const P3& b, double t) {
    double c = std::max(-1.0, std::min(1.0, dot(a, b)));
    double theta = std::acos(c);
    if (theta < 1e-14) return a;
    double s = std::sin(theta);
    double k0 = std::sin((1 - t) * theta) / s;
    double k1 = std::sin(t * theta) / s;
    return norm(P3{a[0] * k0 + b[0] * k1, a[1] * k0 + b[1] * k1, a[2] * k0 + b[2] * k1});
}

// Signed solid angle of a unit-sphere triangle (Van Oosterom & Strackee), vertices
// normalized so the formula is exact.
static double solidAngle(P3 a, P3 b, P3 c) {
    a = norm(a); b = norm(b); c = norm(c);
    return 2.0 * std::atan2(dot(a, cross(b, c)),
                            1.0 + dot(a, b) + dot(b, c) + dot(c, a));
}
static double ringArea(const std::vector<P3>& ring) {
    double a = 0.0;
    for (std::size_t i = 1; i + 1 < ring.size(); ++i)
        a += solidAngle(ring[0], ring[i], ring[i + 1]);
    return a;
}
static double polygonArea(const Rings& rings) {
    double a = std::abs(ringArea(rings[0]));
    for (std::size_t r = 1; r < rings.size(); ++r) a -= std::abs(ringArea(rings[r]));
    return a;
}
static double meshArea(const Mesh& m) {
    double a = 0.0;
    for (std::size_t i = 0; i < m.indices.size(); i += 3)
        a += solidAngle(m.positions[m.indices[i]], m.positions[m.indices[i + 1]],
                        m.positions[m.indices[i + 2]]);
    return a;
}

// Independent origin-to-planar-triangle minimum distance.
static double segMinR(const P3& a, const P3& b) {
    P3 d = sub(b, a);
    double dd = dot(d, d);
    if (dd < 1e-24) return len(a);
    double u = std::max(0.0, std::min(1.0, -dot(a, d) / dd));
    return len(P3{a[0] + d[0] * u, a[1] + d[1] * u, a[2] + d[2] * u});
}
static double triMinR(const P3& a, const P3& b, const P3& c) {
    P3 ab = sub(b, a), ac = sub(c, a), n = cross(ab, ac);
    double nn = dot(n, n);
    double best = std::min({len(a), len(b), len(c), segMinR(a, b), segMinR(b, c), segMinR(c, a)});
    if (nn < 1e-24) return best;
    double t = dot(a, n) / nn;
    P3 p{n[0] * t, n[1] * t, n[2] * t};
    double wa = dot(cross(sub(c, b), sub(p, b)), n) / nn;
    double wb = dot(cross(sub(a, c), sub(p, c)), n) / nn;
    double wc = 1.0 - wa - wb;
    if (wa >= -1e-10 && wb >= -1e-10 && wc >= -1e-10) best = std::min(best, len(p));
    return best;
}

static bool isPole(const P3& p) {
    return std::abs(p[2]) >= 1.0 - 1e-9 && std::abs(p[0]) <= 1e-9 && std::abs(p[1]) <= 1e-9;
}
static bool isSeam(const P3& p) { return p[0] < -1e-9 && std::abs(p[1]) <= 1e-9; }

// Every undirected edge must be shared by exactly two faces with opposite winding;
// positions must be unit length.
static bool checkManifoldAndUnit(const Mesh& m) {
    for (const P3& p : m.positions)
        if (std::abs(len(p) - 1.0) > 1e-10) return false;
    struct E { int dir; };
    std::unordered_map<uint64_t, std::vector<E>> emap;
    auto key = [](uint32_t a, uint32_t b) -> uint64_t {
        if (a > b) std::swap(a, b);
        return (uint64_t(a) << 32) | b;
    };
    for (std::size_t f = 0; f < m.indices.size() / 3; ++f)
        for (int k = 0; k < 3; ++k) {
            uint32_t a = m.indices[3 * f + k], b = m.indices[3 * f + (k + 1) % 3];
            emap[key(a, b)].push_back({a < b ? 1 : -1});
        }
    for (const auto& kv : emap) {
        if (kv.second.size() > 2) return false;            // non-manifold
        if (kv.second.size() == 2 &&
            kv.second[0].dir == kv.second[1].dir)
            return false;                                   // winding conflict on interior edge
    }
    return true;
}

static bool onArc(const P3& p, const P3& a, const P3& b) {
    if (len(sub(p, a)) < 1e-10 || len(sub(p, b)) < 1e-10) return true;
    P3 n = cross(a, b);
    if (std::abs(dot(p, n)) > 1e-8) return false;
    double th = std::acos(std::max(-1.0, std::min(1.0, dot(a, b))));
    double ta = std::acos(std::max(-1.0, std::min(1.0, dot(a, p))));
    double tb = std::acos(std::max(-1.0, std::min(1.0, dot(p, b))));
    return std::abs(ta + tb - th) < 1e-8;
}

// A boundary (single-incidence) edge midpoint must lie on an input ring arc; interior
// edges are shared and need no check.
static bool checkBoundaryConforming(const Mesh& m, const Rings& rings) {
    Rings nr;
    for (const auto& r : rings) {
        std::vector<P3> q;
        for (const P3& p : r) q.push_back(norm(p));
        nr.push_back(q);
    }
    auto key = [](uint32_t a, uint32_t b) -> uint64_t {
        if (a > b) std::swap(a, b);
        return (uint64_t(a) << 32) | b;
    };
    std::unordered_map<uint64_t, int> count;
    for (std::size_t f = 0; f < m.indices.size() / 3; ++f)
        for (int k = 0; k < 3; ++k) {
            uint32_t a = m.indices[3 * f + k], b = m.indices[3 * f + (k + 1) % 3];
            ++count[key(a, b)];
        }
    for (const auto& kv : count) {
        if (kv.second == 2) continue; // interior edge
        uint32_t a = uint32_t(kv.first >> 32), b = uint32_t(kv.first & 0xffffffffu);
        P3 mid = slerp(m.positions[a], m.positions[b], 0.5);
        bool covered = false;
        for (const auto& r : nr) {
            for (std::size_t i = 0; i < r.size(); ++i)
                if (onArc(mid, r[i], r[(i + 1) % r.size()])) { covered = true; break; }
            if (covered) break;
        }
        if (!covered) return false;
    }
    return true;
}

static bool checkGap(const Mesh& m, double maxGap) {
    for (std::size_t i = 0; i < m.indices.size(); i += 3) {
        double r = triMinR(m.positions[m.indices[i]], m.positions[m.indices[i + 1]],
                           m.positions[m.indices[i + 2]]);
        if (1.0 - r > maxGap + 1e-10) return false;
    }
    return true;
}

// No great-circle edge may cross the antimeridian (y=0, x<0) in its interior.
static bool checkSeamEdges(const Mesh& m) {
    for (std::size_t f = 0; f < m.indices.size() / 3; ++f) {
        for (int k = 0; k < 3; ++k) {
            P3 a = m.positions[m.indices[3 * f + k]];
            P3 b = m.positions[m.indices[3 * f + (k + 1) % 3]];
            if (isSeam(a) && isSeam(b)) continue;
            auto ys = [&](double t) { return slerp(a, b, t)[1]; };
            double y0 = ys(1e-9), y1 = ys(1 - 1e-9);
            if (y0 * y1 < 0) {
                double lo = 1e-9, hi = 1 - 1e-9;
                for (int it = 0; it < 60; ++it) {
                    double md = (lo + hi) / 2;
                    if (ys(md) * ys(lo) < 0) hi = md; else lo = md;
                }
                if (slerp(a, b, (lo + hi) / 2)[0] < 0) return false;
            }
        }
    }
    return true;
}

// Per-corner u/v range, per-face u span, non-pole direction reconstruction, pole mean
// rule, and (when present) seam vertices referenced with both u=0 and u=1.
static bool checkTexture(const Mesh& m, bool expectSeam) {
    if (m.corner_uv.size() != m.indices.size()) return false;
    for (const auto& uv : m.corner_uv)
        if (uv[0] < -1e-12 || uv[0] > 1 + 1e-12 || uv[1] < -1e-12 || uv[1] > 1 + 1e-12)
            return false;
    for (std::size_t f = 0; f < m.indices.size() / 3; ++f) {
        double lo = 1.0, hi = 0.0;
        for (int k = 0; k < 3; ++k) {
            double u = m.corner_uv[3 * f + k][0];
            lo = std::min(lo, u); hi = std::max(hi, u);
        }
        if (hi - lo > 0.5 + 1e-12) return false;
    }
    for (std::size_t c = 0; c < m.indices.size(); ++c) {
        P3 p = m.positions[m.indices[c]];
        double u = m.corner_uv[c][0], v = m.corner_uv[c][1];
        double lam = 2 * PI * u - PI, phi = PI * v;
        P3 q{std::sin(phi) * std::cos(lam), std::sin(phi) * std::sin(lam), std::cos(phi)};
        if (isPole(p)) {
            if (std::abs(q[2] - p[2]) > 1e-8) return false;
            std::size_t f = c / 3;
            double sum = 0.0; int cnt = 0;
            for (int j = 0; j < 3; ++j) {
                P3 pj = m.positions[m.indices[3 * f + j]];
                if (!isPole(pj)) { sum += m.corner_uv[3 * f + j][0]; ++cnt; }
            }
            if (cnt == 2 && std::abs(u - sum / 2) > 1e-9) return false;
        } else if (len(sub(q, p)) > 1e-8) {
            return false;
        }
    }
    if (expectSeam) {
        std::unordered_map<uint32_t, std::pair<bool, bool>> sides;
        for (std::size_t c = 0; c < m.indices.size(); ++c) {
            P3 p = m.positions[m.indices[c]];
            if (isSeam(p)) {
                double u = m.corner_uv[c][0];
                auto& s = sides[m.indices[c]];
                if (u < 0.25) s.first = true;
                if (u > 0.75) s.second = true;
            }
        }
        bool both = false;
        for (const auto& kv : sides)
            if (kv.second.first && kv.second.second) { both = true; break; }
        if (!both) return false;
    }
    return true;
}

// Does any ring arc cross the antimeridian?
static bool crossesSeam(const Rings& rings) {
    const P3 n{0, 1, 0};
    for (const auto& r : rings) {
        for (std::size_t i = 0; i < r.size(); ++i) {
            P3 a = norm(r[i]), b = norm(r[(i + 1) % r.size()]);
            P3 d = cross(n, cross(a, b));
            double dl = len(d);
            if (dl < 1e-12) continue;
            d = norm(d);
            for (P3 cand : {d, P3{-d[0], -d[1], -d[2]}}) {
                if (cand[0] >= 0) continue;
                double ta = std::acos(std::max(-1.0, std::min(1.0, dot(cand, a))));
                double tb = std::acos(std::max(-1.0, std::min(1.0, dot(cand, b))));
                double th = std::acos(std::max(-1.0, std::min(1.0, dot(a, b))));
                if (std::abs(ta + tb - th) < 1e-8) return true;
            }
        }
    }
    return false;
}

static int checkSurface(const Rings& rings, P3 H, double gap, std::size_t budget,
                        double areaTol) {
    Mesh m;
    mapbox::triangulate_spherical(rings, H, gap, budget, m);
    TASK_CHECK(m.positions.size() >= 3);
    TASK_CHECK(m.indices.size() % 3 == 0);
    TASK_CHECK(m.indices.size() / 3 <= budget);
    TASK_CHECK(checkManifoldAndUnit(m));
    TASK_CHECK(checkGap(m, gap));
    TASK_CHECK(checkBoundaryConforming(m, rings));
    TASK_CHECK(checkSeamEdges(m));
    TASK_CHECK(std::abs(meshArea(m) - polygonArea(rings)) < areaTol);
    TASK_CHECK(checkTexture(m, crossesSeam(rings)));
    return 0;
}

} // namespace

// ============================== surface group ==============================

static int surface_small_triangle() {
    Rings r{{{{1.0, 0.0, 0.0}, {1.0, 0.1, 0.0}, {1.0, 0.0, 0.1}}}};
    return checkSurface(r, {1, 0, 0}, 0.02, 100000, 1e-6);
}
static int surface_with_hole() {
    Rings r;
    r.push_back({ll(0, 0), ll(40, 0), ll(40, 40), ll(0, 40)});
    r.push_back({ll(15, 15), ll(25, 15), ll(25, 25), ll(15, 25)});
    return checkSurface(r, {1, 0, 0}, 0.01, 200000, 1e-6);
}
static int surface_cross_date_line() {
    Rings r;
    r.push_back({ll(160, -25), ll(-160, -25), ll(-160, 25), ll(160, 25)});
    return checkSurface(r, {-1, 0, 0}, 0.01, 200000, 1e-6);
}
static int surface_mixed_sizes() {
    Rings r;
    r.push_back({ll(-50, -50), ll(50, -50), ll(50, 50), ll(-50, 50)});
    r.push_back({ll(2, 2), ll(4, 2), ll(4, 4), ll(2, 4)});
    return checkSurface(r, {1, 0, 0}, 0.005, 500000, 1e-6);
}

// ============================== texture group ==============================

static int texture_uv_reconstruct() {
    Rings r{{{{1.0, 0.0, 0.0}, {0.2, 0.9, 0.3}, {0.1, 0.2, 0.95}}}};
    return checkSurface(r, {1, 0, 0}, 0.02, 100000, 1e-6);
}
static int texture_north_pole() {
    Rings r;
    r.push_back({ll(0, 60), ll(90, 60), ll(180, 60), ll(-90, 60)});
    return checkSurface(r, {0, 0, 1}, 0.01, 200000, 1e-6);
}
static int texture_seam_two_sides() {
    Rings r;
    r.push_back({ll(160, -25), ll(-160, -25), ll(-160, 25), ll(160, 25)});
    Mesh m;
    mapbox::triangulate_spherical(r, {-1, 0, 0}, 0.01, 200000, m);
    TASK_CHECK(checkTexture(m, true));
    TASK_CHECK(checkSeamEdges(m));
    return 0;
}

// =============================== limits group ==============================

static int limits_gap_too_small() {
    Rings r{{{{1, 0, 0}, {1, 1, 0}, {0, 1, 0}}}};
    bool threw = false;
    try { Mesh m; mapbox::triangulate_spherical(r, {1, 0, 0}, 1e-7, 1000, m); }
    catch (const std::invalid_argument&) { threw = true; }
    TASK_CHECK(threw);
    return 0;
}
static int limits_gap_too_large() {
    Rings r{{{{1, 0, 0}, {1, 1, 0}, {0, 1, 0}}}};
    bool threw = false;
    try { Mesh m; mapbox::triangulate_spherical(r, {1, 0, 0}, 0.5, 1000, m); }
    catch (const std::invalid_argument&) { threw = true; }
    TASK_CHECK(threw);
    return 0;
}
static int limits_gap_nan() {
    Rings r{{{{1, 0, 0}, {1, 1, 0}, {0, 1, 0}}}};
    bool threw = false;
    try { Mesh m; mapbox::triangulate_spherical(r, {1, 0, 0}, std::nan(""), 1000, m); }
    catch (const std::invalid_argument&) { threw = true; }
    TASK_CHECK(threw);
    return 0;
}
static int limits_zero_budget() {
    Rings r{{{{1, 0, 0}, {1, 1, 0}, {0, 1, 0}}}};
    bool threw = false;
    try { Mesh m; mapbox::triangulate_spherical(r, {1, 0, 0}, 0.02, 0, m); }
    catch (const std::invalid_argument&) { threw = true; }
    TASK_CHECK(threw);
    return 0;
}
static int limits_short_input_vector() {
    Rings r{{{{1, 0, 0}, {1, 1, 0}, {0, 1, 0}}}};
    bool threw = false;
    try { Mesh m; mapbox::triangulate_spherical(r, {0, 0, 0}, 0.02, 1000, m); }
    catch (const std::invalid_argument&) { threw = true; }
    TASK_CHECK(threw);
    return 0;
}
static int limits_non_finite_coordinate() {
    Rings r{{{{1, 0, 0}, {std::nan(""), 1, 0}, {0, 1, 0}}}};
    bool threw = false;
    try { Mesh m; mapbox::triangulate_spherical(r, {1, 0, 0}, 0.02, 1000, m); }
    catch (const std::invalid_argument&) { threw = true; }
    TASK_CHECK(threw);
    return 0;
}
static int limits_hemisphere_violation() {
    Rings r{{{{1, 0, 0}, {0.05, 1, 0}, {0, 1, 0}}}};
    bool threw = false;
    try { Mesh m; mapbox::triangulate_spherical(r, {1, 0, 0}, 0.02, 1000, m); }
    catch (const std::invalid_argument&) { threw = true; }
    TASK_CHECK(threw);
    return 0;
}
static int limits_budget_exceeded() {
    Rings r;
    r.push_back({ll(-30, -30), ll(30, -30), ll(30, 30), ll(-30, 30)});
    bool threw = false;
    try { Mesh m; mapbox::triangulate_spherical(r, {1, 0, 0}, 0.001, 2, m); }
    catch (const std::length_error&) { threw = true; }
    TASK_CHECK(threw);
    return 0;
}
static int limits_failure_preserves_output() {
    Rings r{{{{1, 0, 0}, {1, 0.1, 0}, {1, 0, 0.1}}}};
    Mesh m;
    m.positions.push_back({7, 8, 9});
    m.indices = {1, 2, 3};
    m.corner_uv = {{0.1, 0.2}, {0.3, 0.4}, {0.5, 0.6}};
    try { mapbox::triangulate_spherical(r, {1, 0, 0}, 0.02, 0, m); }
    catch (...) {}
    TASK_CHECK(m.positions.size() == 1 && m.indices.size() == 3 &&
               m.corner_uv.size() == 3);
    return 0;
}
static int limits_empty_rings() {
    Mesh m;
    m.positions.push_back({1, 2, 3});
    mapbox::triangulate_spherical({}, {1, 0, 0}, 0.02, 100, m);
    TASK_CHECK(m.positions.empty() && m.indices.empty() && m.corner_uv.empty());
    return 0;
}

const struct task_case task_cases[] = {
    {"surface", "small_triangle", surface_small_triangle},
    {"surface", "with_hole", surface_with_hole},
    {"surface", "cross_date_line", surface_cross_date_line},
    {"surface", "mixed_sizes", surface_mixed_sizes},
    {"texture", "uv_reconstruct", texture_uv_reconstruct},
    {"texture", "north_pole", texture_north_pole},
    {"texture", "seam_two_sides", texture_seam_two_sides},
    {"limits", "gap_too_small", limits_gap_too_small},
    {"limits", "gap_too_large", limits_gap_too_large},
    {"limits", "gap_nan", limits_gap_nan},
    {"limits", "zero_budget", limits_zero_budget},
    {"limits", "short_input_vector", limits_short_input_vector},
    {"limits", "non_finite_coordinate", limits_non_finite_coordinate},
    {"limits", "hemisphere_violation", limits_hemisphere_violation},
    {"limits", "budget_exceeded", limits_budget_exceeded},
    {"limits", "failure_preserves_output", limits_failure_preserves_output},
    {"limits", "empty_rings", limits_empty_rings},
    {nullptr, nullptr, nullptr},
};
const size_t task_case_count =
    sizeof(task_cases) / sizeof(task_cases[0]) - 1;
