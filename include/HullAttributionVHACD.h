/*
 * HullAttributionVHACD.h
 *
 * Glue between the V-HACD output types and the header-only reverse
 * attribution library in HullAttribution.h. Including this header does not
 * require ENABLE_VHACD_IMPLEMENTATION: only the interface declarations are
 * used.
 */
#pragma once
#ifndef HULL_ATTRIBUTION_VHACD_H
#define HULL_ATTRIBUTION_VHACD_H

#include "HullAttribution.h"
#include "VHACD.h"

#include <array>
#include <vector>

namespace hullattr {

inline Vec3 toVec3(const VHACD::Vertex& v)
{
    return Vec3(v.mX, v.mY, v.mZ);
}

/*
 * Converts one IVHACD convex hull (its triangle mesh) into the half-space
 * plane representation used for attribution clipping. The hull index passed
 * in must be the same index used with IVHACD::GetConvexHull().
 */
inline ConvexHullModel convertHull(
    uint32_t hullIndex,
    const VHACD::IVHACD::ConvexHull& hull,
    double sceneScale,
    const AttributionOptions& options = AttributionOptions())
{
    std::vector<Vec3> vertices;
    vertices.reserve(hull.m_points.size());
    for (const VHACD::Vertex& v : hull.m_points)
    {
        vertices.push_back(toVec3(v));
    }

    std::vector<std::array<uint32_t, 3>> triangles;
    triangles.reserve(hull.m_triangles.size());
    for (const VHACD::Triangle& t : hull.m_triangles)
    {
        triangles.push_back(std::array<uint32_t, 3>{ t.mI0, t.mI1, t.mI2 });
    }

    return buildHullFromTriangles(hullIndex,
                                  vertices,
                                  triangles.empty() ? nullptr : triangles.data(),
                                  triangles.size(),
                                  sceneScale,
                                  options);
}

/*
 * Pulls every hull of a completed V-HACD run out of the interface and converts
 * it. Hull ids in the returned vector equal the IVHACD hull indices.
 */
inline std::vector<ConvexHullModel> convertAllHulls(
    const VHACD::IVHACD& interface_,
    double sceneScale,
    const AttributionOptions& options = AttributionOptions())
{
    std::vector<ConvexHullModel> hulls;
    const uint32_t count = interface_.GetNConvexHulls();
    hulls.reserve(count);
    for (uint32_t i = 0; i < count; ++i)
    {
        VHACD::IVHACD::ConvexHull hull;
        if (interface_.GetConvexHull(i, hull))
        {
            hulls.push_back(convertHull(i, hull, sceneScale, options));
        }
    }
    return hulls;
}

} // namespace hullattr

#endif // HULL_ATTRIBUTION_VHACD_H
