/*
 * HullAttribution.h
 *
 * Reverse attribution table for V-HACD style convex decompositions.
 *
 * Given the source triangle mesh and the convex hulls produced for the same
 * generation of a decomposition, this header-only library clips every source
 * triangle against the *actual* half-space planes of the output hulls and
 * reports, for each input triangle, which hulls cover positive area of its
 * surface and how large that overlap is relative to the triangle area.
 *
 * Design rules (see README_ATTRIBUTION.md for the full rationale):
 *
 *  - Hull membership is decided exclusively by clipping against the real hull
 *    planes. There is deliberately no nearest-point / nearest-hull fallback:
 *    a triangle that no hull covers with positive area is reported as
 *    unattributed.
 *  - Contact that degenerates to a point or an edge never counts as positive
 *    area, regardless of how close it is to a hull.
 *  - When several hulls overlap the same triangle region every positive-area
 *    overlap is returned. A deterministic primary hull (largest overlap, ties
 *    broken by the lowest hull index) is always provided, together with a
 *    conflict flag marking genuine multi-coverage.
 *  - Degenerate (zero area) input triangles get their own status and are never
 *    clipped.
 *  - All tolerances are relative to a single scene scale so that a common
 *    translation or uniform scale leaves the attribution and all area ratios
 *    unchanged within floating point precision.
 *
 * The library is independent of VHACD.h: callers convert their hull triangle
 * meshes into ConvexHullModel instances with the provided builder helpers.
 */
#pragma once
#ifndef HULL_ATTRIBUTION_H
#define HULL_ATTRIBUTION_H

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <mutex>
#include <vector>

namespace hullattr {

struct Vec3
{
    double x{ 0.0 };
    double y{ 0.0 };
    double z{ 0.0 };

    Vec3() = default;
    Vec3(double x_, double y_, double z_) : x(x_), y(y_), z(z_) {}

    double& operator[](size_t i) { return (&x)[i]; }
    double operator[](size_t i) const { return (&x)[i]; }
};

inline Vec3 operator+(const Vec3& a, const Vec3& b)
{
    return Vec3(a.x + b.x, a.y + b.y, a.z + b.z);
}

inline Vec3 operator-(const Vec3& a, const Vec3& b)
{
    return Vec3(a.x - b.x, a.y - b.y, a.z - b.z);
}

inline Vec3 operator*(const Vec3& a, double s)
{
    return Vec3(a.x * s, a.y * s, a.z * s);
}

inline double dot(const Vec3& a, const Vec3& b)
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

inline Vec3 cross(const Vec3& a, const Vec3& b)
{
    return Vec3(a.y * b.z - a.z * b.y,
                a.z * b.x - a.x * b.z,
                a.x * b.y - a.y * b.x);
}

inline double length(const Vec3& a)
{
    return std::sqrt(dot(a, a));
}

/*
 * A half-space. The interior of the convex hull satisfies n.p + d >= 0.
 * Normals are unit length, so d and the signed evaluation value are lengths.
 */
struct Plane
{
    Vec3 n{ 0.0, 0.0, 1.0 };
    double d{ 0.0 };
};

/*
 * One convex hull expressed as the intersection of its boundary half-spaces.
 * The hull id is the index of the hull in the decomposition that produced it,
 * so overlap records can be read back using the same hull numbering that
 * IVHACD::GetConvexHull() uses.
 */
struct ConvexHullModel
{
    uint32_t hullId{ 0 };
    std::vector<Plane> planes;
};

struct HullOverlap
{
    uint32_t hullId{ 0 };
    double area{ 0.0 };    // absolute overlap area in input mesh units
    double ratio{ 0.0 };   // area / source triangle area
};

enum class TriangleStatus : uint8_t
{
    PositiveArea,   // at least one hull covers positive area
    Unattributed,   // no hull covers positive area (no nearest-point fill-in)
    Degenerate      // source triangle has no positive area itself
};

struct TriangleAttribution
{
    uint32_t triangleIndex{ 0 };          // index in the input triangle array
    TriangleStatus status{ TriangleStatus::Unattributed };
    double sourceArea{ 0.0 };
    std::vector<HullOverlap> overlaps;    // positive area only, hull id order
    int32_t primaryHull{ -1 };            // deterministic owner, -1 if none
    bool conflict{ false };               // same region covered by >1 hull
};

struct AttributionOptions
{
    // Signed plane distances within linearEpsRel * sceneScale are treated as
    // "on the plane". This is the coplanar / grazing-contact tolerance.
    double linearEpsRel{ 1.0e-9 };

    // An overlap polygon counts as positive area only above
    // areaEpsRel * sceneScale^2. The same threshold flags degenerate input.
    double areaEpsRel{ 1.0e-14 };

    // Hull plane de-duplication thresholds when extracting planes from a hull
    // triangle mesh (relative to scene scale for the distance component).
    double planeMergeNormalEps{ 1.0e-7 };
    double planeMergeDistanceEpsRel{ 1.0e-7 };
};

/*
 * Bounding-box diagonal of the input, used as the common scene scale.
 * Translation and uniform scale propagate into every tolerance through this
 * single number.
 */
inline double computeSceneScale(const std::vector<Vec3>& vertices)
{
    if (vertices.empty())
    {
        return 1.0;
    }
    Vec3 lo = vertices[0];
    Vec3 hi = vertices[0];
    for (const Vec3& v : vertices)
    {
        lo.x = std::min(lo.x, v.x);
        lo.y = std::min(lo.y, v.y);
        lo.z = std::min(lo.z, v.z);
        hi.x = std::max(hi.x, v.x);
        hi.y = std::max(hi.y, v.y);
        hi.z = std::max(hi.z, v.z);
    }
    double diag = length(hi - lo);
    return diag > 0.0 ? diag : 1.0;
}

inline double triangleArea(const Vec3& a, const Vec3& b, const Vec3& c)
{
    return 0.5 * length(cross(b - a, c - a));
}

/*
 * Signed area of a planar polygon embedded in 3D. All vertices produced by
 * clipping a planar triangle stay in the triangle plane, so the standard
 * cross-product sum applies.
 */
inline double polygonArea(const std::vector<Vec3>& polygon)
{
    if (polygon.size() < 3)
    {
        return 0.0;
    }
    Vec3 accum(0.0, 0.0, 0.0);
    for (size_t i = 0; i < polygon.size(); ++i)
    {
        const Vec3& a = polygon[i];
        const Vec3& b = polygon[(i + 1) % polygon.size()];
        accum = accum + cross(a, b);
    }
    return 0.5 * length(accum);
}

inline double planeEvaluate(const Plane& plane, const Vec3& p)
{
    return dot(plane.n, p) + plane.d;
}

/*
 * Sutherland-Hodgman clipping of a convex polygon by one half-space.
 * Vertices within +/- linearEps of the plane count as on-plane (inside).
 */
inline std::vector<Vec3> clipPolygonByPlane(std::vector<Vec3> polygon,
                                            const Plane& plane,
                                            double linearEps)
{
    std::vector<Vec3> out;
    if (polygon.empty())
    {
        return out;
    }
    out.reserve(polygon.size() + 1);
    for (size_t i = 0; i < polygon.size(); ++i)
    {
        const Vec3& s = polygon[i];
        const Vec3& e = polygon[(i + 1) % polygon.size()];
        const double ds = planeEvaluate(plane, s);
        const double de = planeEvaluate(plane, e);
        const bool sInside = ds >= -linearEps;
        const bool eInside = de >= -linearEps;

        if (sInside && eInside)
        {
            out.push_back(e);
        }
        else if (sInside && !eInside)
        {
            const double t = ds / (ds - de); // exiting edge
            out.push_back(s + (e - s) * t);
        }
        else if (!sInside && eInside)
        {
            const double t = ds / (ds - de); // entering edge
            out.push_back(s + (e - s) * t);
            out.push_back(e);
        }
    }
    return out;
}

/*
 * Builds a normalized boundary plane from a hull triangle. Triangles whose
 * normal is too short to define a plane are skipped.
 */
inline bool planeFromTriangle(const Vec3& a, const Vec3& b, const Vec3& c,
                              Plane& plane)
{
    const Vec3 normal = cross(b - a, c - a);
    const double nlen = length(normal);
    if (nlen <= 0.0)
    {
        return false;
    }
    plane.n = normal * (1.0 / nlen);
    plane.d = -dot(plane.n, a);
    return true;
}

/*
 * Extracts the unique boundary planes of one hull from its triangle mesh.
 * Coplanar hull faces are merged with explicit, scale-relative tolerances,
 * so one ConvexHullModel holds one plane per physical hull face.
 *
 * Plane orientation does not rely on triangle winding: the average of the
 * hull vertices is an interior reference point for a convex body, and every
 * plane is oriented so that point (and the whole interior) satisfies
 * n.p + d >= 0.
 */
inline ConvexHullModel buildHullFromTriangles(
    uint32_t hullId,
    const std::vector<Vec3>& hullVertices,
    const std::array<uint32_t, 3>* triangles,
    size_t triangleCount,
    double sceneScale,
    const AttributionOptions& options = AttributionOptions())
{
    ConvexHullModel hull;
    hull.hullId = hullId;

    Vec3 interior(0.0, 0.0, 0.0);
    if (!hullVertices.empty())
    {
        for (const Vec3& v : hullVertices)
        {
            interior = interior + v;
        }
        interior = interior * (1.0 / static_cast<double>(hullVertices.size()));
    }

    const double distanceEps = options.planeMergeDistanceEpsRel * sceneScale;
    for (size_t i = 0; i < triangleCount; ++i)
    {
        const Vec3& a = hullVertices[triangles[i][0]];
        const Vec3& b = hullVertices[triangles[i][1]];
        const Vec3& c = hullVertices[triangles[i][2]];

        Plane plane;
        if (!planeFromTriangle(a, b, c, plane))
        {
            continue;
        }
        // Force the interior reference onto the positive side.
        if (planeEvaluate(plane, interior) < 0.0)
        {
            plane.n = plane.n * -1.0;
            plane.d = -plane.d;
        }

        bool duplicate = false;
        for (const Plane& kept : hull.planes)
        {
            const double normalAgreement = std::abs(dot(kept.n, plane.n));
            if (normalAgreement >= 1.0 - options.planeMergeNormalEps &&
                std::abs(kept.d - plane.d) <= distanceEps)
            {
                duplicate = true;
                break;
            }
        }
        if (!duplicate)
        {
            hull.planes.push_back(plane);
        }
    }
    return hull;
}

/*
 * Immutable result of one attribution pass. Instances are published through
 * AttributionCache and are safe to share across threads once built.
 */
class AttributionTable
{
public:
    AttributionTable() = default;

    AttributionTable(std::vector<TriangleAttribution> rows,
                     double sceneScale,
                     uint64_t decompositionGeneration)
        : m_rows(std::move(rows))
        , m_sceneScale(sceneScale)
        , m_generation(decompositionGeneration)
    {
    }

    size_t size() const { return m_rows.size(); }

    const TriangleAttribution& at(size_t i) const { return m_rows[i]; }

    const std::vector<TriangleAttribution>& rows() const { return m_rows; }

    double sceneScale() const { return m_sceneScale; }

    uint64_t generation() const { return m_generation; }

private:
    std::vector<TriangleAttribution> m_rows;
    double m_sceneScale{ 1.0 };
    uint64_t m_generation{ 0 };
};

namespace detail {

// Clips one triangle against one hull and returns the surviving polygon.
// Exposed through the public wrapper below so exporters can emit the actual
// clipped surface patches rather than whole source triangles.
inline std::vector<Vec3> overlapPolygon(
    const Vec3& a,
    const Vec3& b,
    const Vec3& c,
    const ConvexHullModel& hull,
    double sceneScale,
    const AttributionOptions& options)
{
    const double linearEps = options.linearEpsRel * sceneScale;
    std::vector<Vec3> polygon{ a, b, c };
    for (const Plane& plane : hull.planes)
    {
        polygon = clipPolygonByPlane(std::move(polygon), plane, linearEps);
        if (polygon.empty())
        {
            break;
        }
    }
    return polygon;
}

inline TriangleAttribution attributeOneTriangle(
    uint32_t triangleIndex,
    const Vec3& a,
    const Vec3& b,
    const Vec3& c,
    const std::vector<ConvexHullModel>& hulls,
    double sceneScale,
    const AttributionOptions& options)
{
    TriangleAttribution row;
    row.triangleIndex = triangleIndex;
    row.sourceArea = triangleArea(a, b, c);

    const double linearEps = options.linearEpsRel * sceneScale;
    const double areaEps = options.areaEpsRel * sceneScale * sceneScale;

    // Rule: degenerate source faces are flagged independently and never take
    // part in clipping.
    if (row.sourceArea <= areaEps)
    {
        row.status = TriangleStatus::Degenerate;
        row.primaryHull = -1;
        return row;
    }

    double coveredAreaSum = 0.0;
    for (const ConvexHullModel& hull : hulls)
    {
        std::vector<Vec3> polygon{ a, b, c };
        for (const Plane& plane : hull.planes)
        {
            polygon = clipPolygonByPlane(std::move(polygon), plane, linearEps);
            if (polygon.empty())
            {
                break;
            }
        }

        const double overlapArea = polygonArea(polygon);

        // Rule: point/edge-only contact produces no positive area overlap.
        if (overlapArea <= areaEps)
        {
            continue;
        }

        HullOverlap overlap;
        overlap.hullId = hull.hullId;
        overlap.area = overlapArea;
        overlap.ratio = overlapArea / row.sourceArea;
        row.overlaps.push_back(overlap);
        coveredAreaSum += overlapArea;
    }

    if (row.overlaps.empty())
    {
        // Rule: report unattributed, never assign a nearest hull by proximity.
        row.status = TriangleStatus::Unattributed;
        row.primaryHull = -1;
        return row;
    }

    row.status = TriangleStatus::PositiveArea;

    // Deterministic primary: largest overlap; strict comparison keeps the
    // lowest hull id on exact ties because hulls are visited in id order.
    uint32_t best = 0;
    for (uint32_t i = 1; i < row.overlaps.size(); ++i)
    {
        if (row.overlaps[i].area > row.overlaps[best].area)
        {
            best = i;
        }
    }
    row.primaryHull = static_cast<int32_t>(row.overlaps[best].hullId);

    // Multi-coverage (same surface region inside several hulls) makes the
    // overlap area sum exceed the source area. Disjoint partitioning of the
    // triangle across several hulls stays conflict-free.
    row.conflict = (coveredAreaSum - row.sourceArea) > areaEps;
    return row;
}

} // namespace detail

/*
 * Runs the reverse attribution for one decomposition generation.
 *
 * Vertex/triangle arrays use the exact same layout and ordering as the mesh
 * handed to V-HACD, so result rows follow the input triangle order. Hull ids
 * inside the returned records match the indices of hulls[].
 */
inline AttributionTable buildAttributionTable(
    const std::vector<Vec3>& vertices,
    const std::array<uint32_t, 3>* triangles,
    size_t triangleCount,
    const std::vector<ConvexHullModel>& hulls,
    uint64_t decompositionGeneration,
    const AttributionOptions& options = AttributionOptions())
{
    const double sceneScale = computeSceneScale(vertices);
    std::vector<TriangleAttribution> rows;
    rows.reserve(triangleCount);
    for (size_t i = 0; i < triangleCount; ++i)
    {
        const Vec3& a = vertices[triangles[i][0]];
        const Vec3& b = vertices[triangles[i][1]];
        const Vec3& c = vertices[triangles[i][2]];
        rows.push_back(detail::attributeOneTriangle(
            static_cast<uint32_t>(i), a, b, c, hulls,
            sceneScale, options));
    }
    return AttributionTable(std::move(rows), sceneScale,
                            decompositionGeneration);
}

/*
 * Returns the positive-area clipping polygon of one source triangle inside one
 * hull. An empty result means the triangle does not meet that hull with
 * positive area (point/edge contact included). Useful for exporters that draw
 * the actual attributed surface patches.
 */
inline std::vector<Vec3> queryOverlapPolygon(
    const std::vector<Vec3>& vertices,
    const std::array<uint32_t, 3>& triangle,
    const ConvexHullModel& hull,
    const AttributionOptions& options = AttributionOptions())
{
    const double sceneScale = computeSceneScale(vertices);
    const double areaEps = options.areaEpsRel * sceneScale * sceneScale;
    std::vector<Vec3> polygon = detail::overlapPolygon(
        vertices[triangle[0]], vertices[triangle[1]], vertices[triangle[2]],
        hull, sceneScale, options);
    if (polygonArea(polygon) <= areaEps)
    {
        polygon.clear();
    }
    return polygon;
}

/*
 * Generation guarded cache for attribution results.
 *
 * Every decomposition start opens a new generation. A table is published only
 * while its generation is still current, i.e. the caller is still holding the
 * exact hulls the table was built from. Cancel()/Clean() invalidate the
 * published data immediately; a completion arriving for a superseded or
 * canceled generation cannot publish.
 */
class AttributionCache
{
public:
    // Opens a new live decomposition generation and drops any published table.
    // Returns the new generation id.
    uint64_t beginGeneration()
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        ++m_generation;
        m_table.reset();
        m_valid = true;
        return m_generation;
    }

    // Cancels and Clean() both retire the current generation's data.
    void invalidate()
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_table.reset();
        m_valid = false;
    }

    // Publishes a table only when it belongs to the current, still valid
    // generation. Returns false for stale/canceled publications.
    bool publish(uint64_t generation,
                 std::shared_ptr<const AttributionTable> table)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (!m_valid || generation != m_generation || !table)
        {
            return false;
        }
        m_table = std::move(table);
        return true;
    }

    // Returns the published table for the current generation, or null when
    // nothing valid is available. The generation id is written out so callers
    // can confirm the table matches the hulls they hold.
    std::shared_ptr<const AttributionTable> current(
        uint64_t* generationOut = nullptr) const
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (generationOut)
        {
            *generationOut = m_generation;
        }
        return m_table;
    }

    uint64_t currentGeneration() const
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_generation;
    }

    bool hasPublishedData() const
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        return static_cast<bool>(m_table);
    }

private:
    mutable std::mutex m_mutex;
    uint64_t m_generation{ 0 };
    bool m_valid{ false };
    std::shared_ptr<const AttributionTable> m_table;
};

} // namespace hullattr

#endif // HULL_ATTRIBUTION_H
