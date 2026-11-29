#include "surface_lic.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace surface_lic
{

namespace
{

constexpr double EPS_FIELD = 1.0e-12;      /* minimum projected field length */
constexpr double EPS_BARY  = 1.0e-12;      /* public barycentric tolerance   */
constexpr double EPS_GEOM  = 1.0e-10;      /* edge / vertex event tolerance  */
constexpr double EPS_PARALLEL = 1.0e-11;   /* tangent glued to an edge       */

struct DVec3
{
    double x = 0.0, y = 0.0, z = 0.0;

    DVec3() = default;
    DVec3(double x_, double y_, double z_) : x(x_), y(y_), z(z_) {}
    explicit DVec3(const Vec3& v) : x(v.x), y(v.y), z(v.z) {}
};

DVec3 operator +(const DVec3& a, const DVec3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
DVec3 operator -(const DVec3& a, const DVec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
DVec3 operator -(const DVec3& a) { return {-a.x, -a.y, -a.z}; }
DVec3 operator *(const DVec3& a, double s) { return {a.x * s, a.y * s, a.z * s}; }

double dot(const DVec3& a, const DVec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
DVec3 cross(const DVec3& a, const DVec3& b)
{
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
double lengthSquared(const DVec3& a) { return dot(a, a); }
double length(const DVec3& a) { return std::sqrt(lengthSquared(a)); }
DVec3 normalize(const DVec3& a)
{
    const double l = length(a);
    return l > 0.0 ? a * (1.0 / l) : DVec3{};
}

bool finite(const std::array<double, 3>& a)
{
    return std::isfinite(a[0]) && std::isfinite(a[1]) && std::isfinite(a[2]);
}

struct DVec4
{
    double x = 0.0, y = 0.0, z = 0.0, w = 1.0;
};

DVec4 multiply(const Mat4& M, const DVec3& p)
{
    DVec4 r;
    r.x = M(0, 0) * p.x + M(0, 1) * p.y + M(0, 2) * p.z + M(0, 3);
    r.y = M(1, 0) * p.x + M(1, 1) * p.y + M(1, 2) * p.z + M(1, 3);
    r.z = M(2, 0) * p.x + M(2, 1) * p.y + M(2, 2) * p.z + M(2, 3);
    r.w = M(3, 0) * p.x + M(3, 1) * p.y + M(3, 2) * p.z + M(3, 3);
    return r;
}

uint64_t edge_key(uint32_t a, uint32_t b)
{
    if(a > b) std::swap(a, b);
    return (static_cast<uint64_t>(a) << 32) | static_cast<uint64_t>(b);
}

struct TriKey
{
    std::array<uint32_t, 3> v;

    bool operator ==(const TriKey& o) const { return v == o.v; }
};

struct TriKeyHash
{
    size_t operator ()(const TriKey& k) const
    {
        uint64_t h = 1469598103934665603ull;
        for(uint32_t x : k.v)
        {
            h ^= x;
            h *= 1099511628211ull;
        }
        return static_cast<size_t>(h);
    }
};

void validate_bary(std::array<double, 3>& b)
{
    if(!finite(b)) throw std::invalid_argument("surface_lic: barycentric coordinates must be finite");

    double sum = 0.0;
    for(double x : b)
    {
        if(x < -EPS_BARY) throw std::invalid_argument("surface_lic: barycentric coordinate outside [0,1]");
        sum += x;
    }
    if(!(sum > 0.0)) throw std::invalid_argument("surface_lic: barycentric coordinates must have positive sum");

    for(double& x : b) if(x < 0.0) x = 0.0;
    sum = b[0] + b[1] + b[2];
    for(double& x : b) x /= sum;
}

/* Deterministic, camera-independent orientation of a line field: the axis of
 * largest absolute tangent component must point along the positive world axis.
 * This makes every result invariant under a global reversal of the input
 * direction signs while per-corner interpolation stays unchanged. */
DVec3 canonical_orientation(DVec3 t)
{
    if(std::abs(t.x) >= std::abs(t.y) && std::abs(t.x) >= std::abs(t.z))
    {
        if(t.x < 0.0) t = -t;
    }
    else if(std::abs(t.y) >= std::abs(t.z))
    {
        if(t.y < 0.0) t = -t;
    }
    else if(t.z < 0.0)
    {
        t = -t;
    }
    return t;
}

} // namespace

struct SurfaceLIC::Engine
{
    struct Neighbor
    {
        uint32_t face = 0;
        uint32_t local = 0; /* edge (v[local], v[(local+1)%3]) of the neighbor */
        bool valid = false;
    };

    std::vector<DVec3> positions;
    std::vector<std::array<uint32_t, 3>> triangles;
    std::vector<std::array<DVec3, 3>> directions;
    std::vector<std::array<double, 3>> noise;

    std::vector<std::array<Neighbor, 3>> adjacency;
    std::vector<DVec3> face_normal;
    std::vector<std::array<DVec3, 3>> bary_grad; /* gradient of each barycentric coordinate */

    explicit Engine(const Mesh& mesh)
    {
        if(mesh.directions.size() != mesh.triangles.size() ||
           mesh.noise.size() != mesh.triangles.size())
        {
            throw std::invalid_argument("surface_lic: directions/noise face count must match triangles");
        }

        positions.reserve(mesh.positions.size());
        for(const Vec3& p : mesh.positions)
        {
            if(!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z))
                throw std::invalid_argument("surface_lic: non-finite vertex position");
            positions.emplace_back(p);
        }

        triangles = mesh.triangles;
        directions.reserve(mesh.directions.size());
        for(const auto& corners : mesh.directions)
        {
            std::array<DVec3, 3> d;
            for(int i = 0; i < 3; i++)
            {
                if(!std::isfinite(corners[i].x) || !std::isfinite(corners[i].y) ||
                   !std::isfinite(corners[i].z))
                    throw std::invalid_argument("surface_lic: non-finite direction");
                d[i] = DVec3(corners[i]);
            }
            directions.push_back(d);
        }

        noise.reserve(mesh.noise.size());
        for(const auto& n : mesh.noise)
        {
            for(int i = 0; i < 3; i++)
            {
                if(!std::isfinite(n[i]) || n[i] < 0.0 || n[i] > 1.0)
                    throw std::invalid_argument("surface_lic: noise values must be finite and in [0,1]");
            }
            noise.push_back(n);
        }

        std::unordered_set<TriKey, TriKeyHash> unique_faces;
        std::unordered_map<uint64_t, std::vector<std::pair<uint32_t, uint32_t>>> edge_uses;

        const uint32_t face_count = static_cast<uint32_t>(triangles.size());
        for(uint32_t f = 0; f < face_count; f++)
        {
            const auto& tri = triangles[f];
            for(uint32_t idx : tri)
                if(idx >= positions.size())
                    throw std::invalid_argument("surface_lic: triangle index out of range");

            const DVec3& p0 = positions[tri[0]];
            const DVec3& p1 = positions[tri[1]];
            const DVec3& p2 = positions[tri[2]];
            if(lengthSquared(cross(p1 - p0, p2 - p0)) == 0.0)
                throw std::invalid_argument("surface_lic: degenerate triangle");

            TriKey key{tri};
            std::sort(key.v.begin(), key.v.end());
            if(!unique_faces.insert(key).second)
                throw std::invalid_argument("surface_lic: duplicate triangle");

            for(uint32_t e = 0; e < 3; e++)
            {
                const uint32_t a = tri[e];
                const uint32_t b = tri[(e + 1) % 3];
                edge_uses[edge_key(a, b)].push_back({f, e});
            }
        }

        adjacency.assign(triangles.size(), {});
        for(const auto& [key, uses] : edge_uses)
        {
            if(uses.size() > 2)
                throw std::invalid_argument("surface_lic: edge shared by more than two triangles");

            if(uses.size() == 2)
            {
                /* An oriented manifold must traverse a shared edge in opposite directions. */
                const auto oriented = [&](uint32_t face, uint32_t local) {
                    const uint32_t a = triangles[face][local];
                    const uint32_t b = triangles[face][(local + 1) % 3];
                    return a < b ? 1 : -1; /* relative to the sorted (lo, hi) edge */
                };
                if(oriented(uses[0].first, uses[0].second) ==
                   oriented(uses[1].first, uses[1].second))
                    throw std::invalid_argument("surface_lic: shared edge oriented the same way in both faces");

                Neighbor& n0 = adjacency[uses[0].first][uses[0].second];
                n0 = {uses[1].first, uses[1].second, true};
                Neighbor& n1 = adjacency[uses[1].first][uses[1].second];
                n1 = {uses[0].first, uses[0].second, true};
            }
        }

        face_normal.resize(triangles.size());
        bary_grad.resize(triangles.size());
        for(uint32_t f = 0; f < face_count; f++)
        {
            const auto& tri = triangles[f];
            const DVec3 n = normalize(cross(positions[tri[1]] - positions[tri[0]],
                                            positions[tri[2]] - positions[tri[0]]));
            face_normal[f] = n;

            for(uint32_t i = 0; i < 3; i++)
            {
                const DVec3& va = positions[tri[i]];
                const DVec3& vb = positions[tri[(i + 1) % 3]];
                const DVec3& vc = positions[tri[(i + 2) % 3]];
                const DVec3 q = cross(n, vc - vb); /* parallel to gradient of lambda_i */
                const double denom = dot(q, va - vb);
                bary_grad[f][i] = q * (1.0 / denom);
            }
        }
    }

    DVec3 point_at(uint32_t face, const std::array<double, 3>& b) const
    {
        const auto& tri = triangles[face];
        return positions[tri[0]] * b[0] + positions[tri[1]] * b[1] + positions[tri[2]] * b[2];
    }

    std::array<double, 3> world_to_bary(uint32_t face, const DVec3& p) const
    {
        const auto& tri = triangles[face];
        std::array<double, 3> b;
        b[0] = 1.0 + dot(bary_grad[face][0], p - positions[tri[0]]);
        b[1] = 1.0 + dot(bary_grad[face][1], p - positions[tri[1]]);
        b[2] = 1.0 - b[0] - b[1];
        return b;
    }

    double noise_at(uint32_t face, const std::array<double, 3>& b) const
    {
        const auto& n = noise[face];
        return b[0] * n[0] + b[1] * n[1] + b[2] * n[2];
    }

    /* Interpolated corner direction projected onto the face tangent plane.
     * Returns false when the projected line field vanishes. */
    bool projected_field(uint32_t face, const std::array<double, 3>& b, DVec3& d) const
    {
        const auto& dc = directions[face];
        d = dc[0] * b[0] + dc[1] * b[1] + dc[2] * b[2];
        const DVec3& n = face_normal[face];
        d = d - n * dot(d, n);
        const double l2 = lengthSquared(d);
        if(!(l2 >= EPS_FIELD * EPS_FIELD)) return false;
        d = d * (1.0 / std::sqrt(l2));
        return true;
    }

    /* Unit line-field tangent at a face point, sign-aligned to the incoming
     * tangent so the streamline stays continuous across the surface. */
    bool aligned_tangent(uint32_t face, const std::array<double, 3>& b,
                         const DVec3& reference, DVec3& t) const
    {
        if(!projected_field(face, b, t)) return false;
        if(dot(t, reference) < 0.0) t = -t;
        return true;
    }
};

namespace
{

/* RK4 unit-arc ODE step dp/ds = t(p) on a single face. The reference tangent
 * fixes the line-field sign for every stage of the step. */
DVec3 rk4_step(const SurfaceLIC::Engine& eng, uint32_t face,
               const DVec3& p, const DVec3& t0, double h, bool& ok)
{
    auto tangent = [&](const DVec3& q, DVec3& t) -> bool {
        return eng.aligned_tangent(face, eng.world_to_bary(face, q), t0, t);
    };

    DVec3 k1, k2, k3, k4;
    ok = tangent(p, k1);
    if(ok) ok = tangent(p + k1 * (0.5 * h), k2);
    if(ok) ok = tangent(p + k2 * (0.5 * h), k3);
    if(ok) ok = tangent(p + k3 * h, k4);
    if(!ok) return p;

    return p + (k1 + k2 * 2.0 + k3 * 2.0 + k4) * (h / 6.0);
}

enum class Event { Continue, StopVertex, StopBoundary, StopField, StopLimit };

struct WalkResult
{
    std::vector<TraceRecord> records;
    double integral_noise = 0.0;   /* integral of w(s) * noise(s) */
    double integral_weight = 0.0;  /* integral of w(s) */
    bool moved = false;
};

struct Walker
{
    const SurfaceLIC::Engine& eng;
    const double limit;
    const double tolerance;
    const int sign;

    uint32_t face;
    std::array<double, 3> bary;
    DVec3 tangent;
    double s = 0.0;
    double step = 0.0;
    WalkResult out;

    Walker(const SurfaceLIC::Engine& engine, uint32_t f, std::array<double, 3> b,
           int direction, double max_length, double tol)
        : eng(engine), limit(max_length), tolerance(tol), sign(direction),
          face(f), bary(b)
    {
        step = std::clamp(std::sqrt(tolerance), 1.0e-9, 0.25);
    }

    void push_record(uint32_t f, const std::array<double, 3>& b, double arc)
    {
        if(!out.records.empty())
        {
            const TraceRecord& last = out.records.back();
            if(last.face == f && last.s == arc &&
               std::abs(last.bary[0] - b[0]) <= EPS_GEOM &&
               std::abs(last.bary[1] - b[1]) <= EPS_GEOM &&
               std::abs(last.bary[2] - b[2]) <= EPS_GEOM)
                return;
        }
        out.records.push_back({f, b, arc});
    }

    /* Directed local edge id of the first edge hit by p + s * tangent.
     * Edge e runs v[e] -> v[(e+1)%3] and is where bary[(e+2)%3] vanishes. */
    double edge_hit(uint32_t& hit_edge) const
    {
        double best = std::numeric_limits<double>::infinity();
        hit_edge = 3;
        for(uint32_t i = 0; i < 3; i++)
        {
            const double rate = dot(eng.bary_grad[face][i], tangent);
            if(bary[i] <= EPS_GEOM && std::abs(rate) < EPS_PARALLEL)
                continue; /* running parallel along this edge: stay on the face */
            if(rate < 0.0)
            {
                const double d = -bary[i] / rate;
                if(d >= 0.0 && d < best)
                {
                    best = d;
                    hit_edge = (i + 1) % 3;
                }
            }
        }
        return best;
    }

    /* Locates a hit on directed edge e, classifies it and moves across the
     * edge when the surface continues. */
    Event handle_edge(uint32_t e)
    {
        const uint32_t opposite = (e + 2) % 3; /* bary[opposite] vanishes on edge e */

        /* Snap exactly onto the edge: no post-crossing clamping ever happens. */
        std::array<double, 3> b = bary;
        b[opposite] = 0.0;
        double sum = 0.0;
        for(double x : b) sum += x;
        for(double& x : b) x /= sum;

        if(b[e] <= EPS_GEOM || b[(e + 1) % 3] <= EPS_GEOM)
        {
            /* vertex event: record the exact endpoint and stop this direction */
            bary = b;
            push_record(face, b, s);
            return Event::StopVertex;
        }

        const auto& nbr = eng.adjacency[face][e];
        if(!nbr.valid)
        {
            bary = b;
            push_record(face, b, s);
            return Event::StopBoundary;
        }

        /* Rotate the incoming tangent around the oriented shared edge into
         * the neighbor's tangent plane (unfolding rotation). */
        const auto& tri_a = eng.triangles[face];
        const uint32_t va = tri_a[e];
        const uint32_t vb = tri_a[(e + 1) % 3];
        DVec3 axis = normalize(eng.positions[vb] - eng.positions[va]);

        const DVec3& nf = eng.face_normal[face];
        const DVec3& ng = eng.face_normal[nbr.face];
        const double cos_a = std::clamp(dot(nf, ng), -1.0, 1.0);
        const double sin_a = dot(axis, cross(nf, ng));
        const DVec3 rotated =
            tangent * cos_a + cross(axis, tangent) * sin_a +
            axis * dot(axis, tangent) * (1.0 - cos_a);

        /* Same physical edge point expressed in the neighbor's barycentric frame. */
        std::array<double, 3> bn = {0.0, 0.0, 0.0};
        const auto& tri_b = eng.triangles[nbr.face];
        for(uint32_t i = 0; i < 3; i++)
        {
            if(tri_b[i] == va) bn[i] = b[e];
            else if(tri_b[i] == vb) bn[i] = b[(e + 1) % 3];
            else bn[i] = 0.0;
        }

        push_record(face, b, s);
        face = nbr.face;
        bary = bn;
        push_record(face, bn, s);

        DVec3 next;
        if(!eng.aligned_tangent(face, bary, normalize(rotated), next))
            return Event::StopField;
        tangent = next;
        return Event::Continue;
    }

    /* Adaptive RK4 with step-doubling error control inside one face, stopping
     * precisely at the requested arc target (an edge hit or the walk limit).
     * The two-half-step solution is the accepted one; its midpoint also feeds
     * composite Simpson quadrature of the noise/weight integrals. */
    Event integrate_segment(double target)
    {
        DVec3 p = eng.point_at(face, bary);
        double covered = 0.0;

        while(covered < target - EPS_GEOM)
        {
            double h = std::min(step, target - covered);
            DVec3 p_full, p_half, p_mid;
            double err = 0.0;

            for(;;)
            {
                bool ok_full = true, ok_half = true;
                p_full = rk4_step(eng, face, p, tangent, h, ok_full);
                p_mid = rk4_step(eng, face, p, tangent, 0.5 * h, ok_half);
                if(ok_half)
                    p_half = rk4_step(eng, face, p_mid, tangent, 0.5 * h, ok_half);
                if(!(ok_full && ok_half)) return Event::StopField;

                err = length(p_full - p_half) / 15.0;
                if(err <= tolerance * h || h <= 1.0e-11) break;
                h *= 0.5;
                if(step > h) step = h;
            }

            /* Composite Simpson over [s, s+h], evaluated on the accepted path. */
            const double s0 = s, s1 = s + h, sm = 0.5 * (s0 + s1);
            const double n0 = eng.noise_at(face, eng.world_to_bary(face, p));
            const double nm = eng.noise_at(face, eng.world_to_bary(face, p_mid));
            const double ne = eng.noise_at(face, eng.world_to_bary(face, p_half));
            const double w0 = 1.0 - s0 / limit;
            const double wm = 1.0 - sm / limit;
            const double we = 1.0 - s1 / limit;
            out.integral_noise += h / 6.0 * (w0 * n0 + 4.0 * wm * nm + we * ne);
            out.integral_weight += h / 6.0 * (w0 + 4.0 * wm + we);

            p = p_half;
            covered += h;
            s += h;
            out.moved = true;

            /* Persist a moderate growth of the accepted step size for the
             * next segment instead of restarting with a fixed value. */
            if(err < 0.25 * tolerance * h) step = std::min(step * 1.5, 0.25);
            else step = h;
        }

        bary = eng.world_to_bary(face, p);
        for(double& x : bary) x = std::max(x, 0.0);
        double sum = bary[0] + bary[1] + bary[2];
        for(double& x : bary) x /= sum;
        return Event::Continue;
    }

    WalkResult run()
    {
        push_record(face, bary, 0.0);

        DVec3 initial;
        if(!eng.projected_field(face, bary, initial))
            return out; /* zero field: immediate stop in this direction */
        initial = canonical_orientation(initial);
        if(sign < 0) initial = -initial;
        tangent = initial;

        unsigned guard = 0;
        while(s < limit - EPS_GEOM)
        {
            if(++guard > 1000000) break; /* defensive: finite arc can never spin forever */

            DVec3 current;
            if(!eng.aligned_tangent(face, bary, tangent, current))
            {
                push_record(face, bary, s);
                break;
            }
            tangent = current;

            uint32_t e = 3;
            const double d_hit = edge_hit(e);
            const double remaining = limit - s;

            if(d_hit <= EPS_GEOM)
            {
                const Event ev = handle_edge(e);
                if(ev != Event::Continue) return out;
                continue;
            }

            const double target = std::min(remaining, d_hit);
            const Event ev = integrate_segment(target);
            if(ev == Event::StopField)
            {
                push_record(face, bary, s);
                return out;
            }

            if(d_hit <= remaining + EPS_GEOM)
            {
                const Event edge_ev = handle_edge(e);
                if(edge_ev != Event::Continue) return out;
            }
        }

        push_record(face, bary, s);
        return out;
    }
};

Evaluation evaluate_walks(const SurfaceLIC::Engine& eng, uint32_t face,
                          const std::array<double, 3>& bary,
                          double half_length, double tolerance)
{
    Walker forward(eng, face, bary, +1, half_length, tolerance);
    Walker backward(eng, face, bary, -1, half_length, tolerance);
    WalkResult a = forward.run();
    WalkResult b = backward.run();

    const double weight = a.integral_weight + b.integral_weight;
    if((!a.moved && !b.moved) || weight <= 0.0)
        return {eng.noise_at(face, bary), 0.0};

    const double value = (a.integral_noise + b.integral_noise) / weight;
    return {value, weight};
}

/* ---------- homogeneous clipping ---------- */

struct ClipVertex
{
    DVec4 clip;
    uint32_t face;
    std::array<double, 3> bary;
};

double plane_value(const DVec4& c, int plane)
{
    switch(plane)
    {
    case 0: return c.w + c.x; /* x >= -w */
    case 1: return c.w - c.x; /* x <=  w */
    case 2: return c.w + c.y;
    case 3: return c.w - c.y;
    case 4: return c.w + c.z;
    default: return c.w - c.z;
    }
}

bool inside(const DVec4& c, int plane) { return plane_value(c, plane) >= 0.0; }

ClipVertex intersect_clip(const ClipVertex& a, const ClipVertex& b, int plane)
{
    const double da = plane_value(a.clip, plane);
    const double db = plane_value(b.clip, plane);
    const double t = da / (da - db);

    ClipVertex r;
    r.clip = {a.clip.x + t * (b.clip.x - a.clip.x),
              a.clip.y + t * (b.clip.y - a.clip.y),
              a.clip.z + t * (b.clip.z - a.clip.z),
              a.clip.w + t * (b.clip.w - a.clip.w)};
    r.face = a.face;

    /* Perspective-correct attribute clipping: interpolate a/w, then multiply
     * by the new w so the rasterizer's perspective correction stays exact. */
    for(int i = 0; i < 3; i++)
    {
        const double attr = (1.0 - t) * a.bary[i] / a.clip.w + t * b.bary[i] / b.clip.w;
        r.bary[i] = attr * r.clip.w;
    }
    return r;
}

bool same_clip_point(const ClipVertex& a, const ClipVertex& b)
{
    const double scale = std::max(1.0, std::abs(a.clip.w));
    return std::abs(a.clip.x - b.clip.x) <= 1.0e-10 * scale &&
           std::abs(a.clip.y - b.clip.y) <= 1.0e-10 * scale &&
           std::abs(a.clip.z - b.clip.z) <= 1.0e-10 * scale &&
           std::abs(a.clip.w - b.clip.w) <= 1.0e-10 * scale;
}

std::vector<ClipVertex> clip_triangle(const std::array<ClipVertex, 3>& in)
{
    std::vector<ClipVertex> out(in.begin(), in.end());
    for(int plane = 0; plane < 6; plane++)
    {
        std::vector<ClipVertex> next;
        next.reserve(out.size() + 1);
        for(size_t i = 0; i < out.size(); i++)
        {
            const ClipVertex& cur = out[i];
            const ClipVertex& prev = out[(i + out.size() - 1) % out.size()];
            const bool cur_in = inside(cur.clip, plane);
            const bool prev_in = inside(prev.clip, plane);

            if(cur_in)
            {
                if(!prev_in) next.push_back(intersect_clip(prev, cur, plane));
                next.push_back(cur);
            }
            else if(prev_in)
            {
                next.push_back(intersect_clip(prev, cur, plane));
            }
        }
        out.swap(next);
        if(out.size() < 3) return {};
    }

    /* Drop duplicated boundary samples so no fan vertex is submitted twice. */
    std::vector<ClipVertex> unique;
    for(const ClipVertex& v : out)
    {
        if(unique.empty() || !same_clip_point(unique.back(), v))
        {
            if(unique.size() > 1 && same_clip_point(unique.front(), v)) continue;
            unique.push_back(v);
        }
    }
    return unique.size() >= 3 ? unique : std::vector<ClipVertex>{};
}

struct DrawVertex
{
    Vec4 position;
    float face;
    Vec3 bary;
};

struct DrawVarying
{
    Vec4 position;
    float face;
    Vec3 bary;
    VARYING(position, face, bary);
};

struct DrawUniforms
{
    const SurfaceLIC::Engine* engine = nullptr;
    double half_length = 0.0;
    double tolerance = 0.0;
    Vec3 light;
};

} // namespace

SurfaceLIC::SurfaceLIC(const Mesh& mesh)
    : m_engine(std::make_unique<Engine>(mesh))
{
}

SurfaceLIC::~SurfaceLIC() = default;

SurfaceLIC::SurfaceLIC(SurfaceLIC&&) noexcept = default;
SurfaceLIC& SurfaceLIC::operator =(SurfaceLIC&&) noexcept = default;

Evaluation SurfaceLIC::evaluate(uint32_t face, std::array<double, 3> bary,
                                double half_length, double tolerance) const
{
    if(!std::isfinite(half_length) || half_length < 0.0)
        throw std::invalid_argument("surface_lic: half_length must be finite and non-negative");
    if(!std::isfinite(tolerance) || tolerance <= 0.0)
        throw std::invalid_argument("surface_lic: tolerance must be a finite positive number");
    if(face >= m_engine->triangles.size())
        throw std::invalid_argument("surface_lic: face index out of range");
    validate_bary(bary);

    if(half_length == 0.0)
        return {m_engine->noise_at(face, bary), 0.0};

    return evaluate_walks(*m_engine, face, bary, half_length, tolerance);
}

std::vector<TraceRecord> SurfaceLIC::trace(uint32_t face, std::array<double, 3> bary,
                                           double signed_length, double tolerance) const
{
    if(!std::isfinite(signed_length))
        throw std::invalid_argument("surface_lic: signed_length must be finite");
    if(!std::isfinite(tolerance) || tolerance <= 0.0)
        throw std::invalid_argument("surface_lic: tolerance must be a finite positive number");
    if(face >= m_engine->triangles.size())
        throw std::invalid_argument("surface_lic: face index out of range");
    validate_bary(bary);

    if(signed_length == 0.0)
        return {{face, bary, 0.0}};

    Walker walker(*m_engine, face, bary, signed_length > 0.0 ? +1 : -1,
                  std::abs(signed_length), tolerance);
    return walker.run().records;
}

void SurfaceLIC::draw(Renderer& renderer, const Mat4& world_to_clip,
                      double half_length, double tolerance,
                      const Vec3& light_direction) const
{
    if(!std::isfinite(half_length) || half_length < 0.0)
        throw std::invalid_argument("surface_lic: half_length must be finite and non-negative");
    if(!std::isfinite(tolerance) || tolerance <= 0.0)
        throw std::invalid_argument("surface_lic: tolerance must be a finite positive number");
    if(!std::isfinite(light_direction.x) || !std::isfinite(light_direction.y) ||
       !std::isfinite(light_direction.z) ||
       lengthSquared(DVec3(light_direction)) == 0.0)
        throw std::invalid_argument("surface_lic: light_direction must be finite and non-zero");

    const Engine& eng = *m_engine;
    BufferIndexed<DrawVertex, uint32_t> buffer;
    buffer.primitive = ePrimitive::TRIANGLES;

    for(uint32_t f = 0; f < eng.triangles.size(); f++)
    {
        const auto& tri = eng.triangles[f];
        std::array<ClipVertex, 3> clip_in;
        const std::array<std::array<double, 3>, 3> corner_bary = {
            std::array<double, 3>{1.0, 0.0, 0.0},
            std::array<double, 3>{0.0, 1.0, 0.0},
            std::array<double, 3>{0.0, 0.0, 1.0}};

        for(int i = 0; i < 3; i++)
        {
            clip_in[i].clip = multiply(world_to_clip, eng.positions[tri[i]]);
            clip_in[i].face = f;
            clip_in[i].bary = corner_bary[i];
        }

        const std::vector<ClipVertex> polygon = clip_triangle(clip_in);
        if(polygon.size() < 3) continue;

        const uint32_t base = static_cast<uint32_t>(buffer.vertices.size());
        for(const ClipVertex& v : polygon)
        {
            buffer.vertices.push_back({
                Vec4(static_cast<float>(v.clip.x), static_cast<float>(v.clip.y),
                     static_cast<float>(v.clip.z), static_cast<float>(v.clip.w)),
                static_cast<float>(v.face),
                Vec3(static_cast<float>(v.bary[0]),
                     static_cast<float>(v.bary[1]),
                     static_cast<float>(v.bary[2]))});
        }
        for(size_t i = 1; i + 1 < polygon.size(); i++)
        {
            buffer.indices.push_back(base);
            buffer.indices.push_back(base + static_cast<uint32_t>(i));
            buffer.indices.push_back(base + static_cast<uint32_t>(i + 1));
        }
    }

    Program<DrawVertex, DrawVarying, DrawUniforms> program;
    program.uniforms() = {&eng, half_length, tolerance, normalize(light_direction)};

    program.onVertex([](const DrawUniforms&, const DrawVertex& in, DrawVarying& out)
    {
        out.position = in.position;
        out.face = in.face;
        out.bary = in.bary;
    });

    program.onFragment([](const DrawUniforms& u, const DrawVarying& in, Vec4& out)
    {
        const uint32_t face = static_cast<uint32_t>(std::lround(in.face));
        std::array<double, 3> bary = {in.bary.x, in.bary.y, in.bary.z};

        /* float interpolation can leave tiny negative residuals */
        for(double& x : bary) x = std::max(0.0, x);
        const double sum = bary[0] + bary[1] + bary[2];
        for(double& x : bary) x /= sum;

        const Evaluation lic =
            evaluate_walks(*u.engine, face, bary, u.half_length, u.tolerance);

        const DVec3 n = u.engine->face_normal[face];
        const DVec3 light(u.light);
        const double diffuse = std::max(0.0, dot(n, light));
        const double shade = lic.value * (0.1 + 0.9 * diffuse);
        out = Vec4(static_cast<float>(shade), static_cast<float>(shade),
                   static_cast<float>(shade), 1.0f);
    });

    /* One indexed submission for the whole mesh; clipping already happened. */
    renderer.draw(program, buffer);
}

} // namespace surface_lic
