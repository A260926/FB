/*
 * HullAttributionAsync.h
 *
 * Generation-aware runner that ties a VHACD::IVHACD decomposition to an
 * AttributionCache. It works with both the synchronous implementation
 * (CreateVHACD) and the asynchronous one (CreateVHACD_ASYNC).
 *
 * Lifecycle contract:
 *
 *  - start() snapshots the input mesh and opens a new cache generation. The
 *    returned id identifies this decomposition.
 *  - For the asynchronous solver, poll() is driven from the caller's thread.
 *    Once IVHACD::IsReady() reports completion, poll converts the hulls of
 *    *that* run, builds the attribution table and publishes it, but only if
 *    the generation is still the live one.
 *  - cancel() and clean() invalidate the cache immediately. A completion that
 *    arrives afterwards (or a stale poll) cannot publish old data because the
 *    generation is no longer valid.
 *  - A table retrieved through currentTable() is therefore always consistent
 *    with the hulls and input mesh held for the same generation.
 */
#pragma once
#ifndef HULL_ATTRIBUTION_ASYNC_H
#define HULL_ATTRIBUTION_ASYNC_H

#include "HullAttribution.h"
#include "HullAttributionVHACD.h"
#include "VHACD.h"

#include <array>
#include <chrono>
#include <memory>
#include <thread>
#include <utility>
#include <vector>

namespace hullattr {

class HullAttributionRunner
{
public:
    // Takes ownership of the solver; the destructor calls Release().
    explicit HullAttributionRunner(VHACD::IVHACD* solver)
        : m_solver(solver)
    {
    }

    ~HullAttributionRunner()
    {
        if (m_solver)
        {
            m_solver->Release();
        }
    }

    HullAttributionRunner(const HullAttributionRunner&) = delete;
    HullAttributionRunner& operator=(const HullAttributionRunner&) = delete;

    // Stores the mesh, opens a new generation and starts the decomposition.
    // Returns the generation id. The previous generation's table is dropped.
    uint64_t start(const double* points,
                   uint32_t pointCount,
                   const uint32_t* triangles,
                   uint32_t triangleCount,
                   const VHACD::IVHACD::Parameters& params)
    {
        m_vertices.clear();
        m_vertices.reserve(pointCount);
        for (uint32_t i = 0; i < pointCount; ++i)
        {
            m_vertices.emplace_back(points[3 * i],
                                    points[3 * i + 1],
                                    points[3 * i + 2]);
        }
        m_triangles.clear();
        m_triangles.reserve(triangleCount);
        for (uint32_t i = 0; i < triangleCount; ++i)
        {
            m_triangles.push_back(std::array<uint32_t, 3>{
                triangles[3 * i], triangles[3 * i + 1], triangles[3 * i + 2]
            });
        }
        m_hulls.clear();
        m_options = AttributionOptions();
        m_generation = m_cache.beginGeneration();
        m_solver->Compute(points, pointCount, triangles, triangleCount, params);
        return m_generation;
    }

    // Pumps the solver. When the current run is complete it builds the hull
    // planes and attribution table once and publishes them for the live
    // generation. Returns true when a table is available.
    bool poll()
    {
        if (m_cache.hasPublishedData())
        {
            return true;
        }
        if (!m_solver->IsReady() || m_solver->GetNConvexHulls() == 0)
        {
            return false;
        }

        const double sceneScale = computeSceneScale(m_vertices);
        m_hulls = convertAllHulls(*m_solver, sceneScale, m_options);
        auto table = std::make_shared<AttributionTable>(
            buildAttributionTable(m_vertices,
                                  m_triangles.data(),
                                  m_triangles.size(),
                                  m_hulls,
                                  m_generation,
                                  m_options));
        // Refused if cancel()/clean() ran, or a newer generation started.
        if (!m_cache.publish(m_generation, std::move(table)))
        {
            m_hulls.clear();
            return false;
        }
        return true;
    }

    // Blocks (by polling) until the current generation's table is published.
    std::shared_ptr<const AttributionTable> waitForTable()
    {
        while (!poll())
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        return m_cache.current();
    }

    // Cancels any running decomposition and retires its data.
    void cancel()
    {
        m_solver->Cancel();
        m_hulls.clear();
        m_cache.invalidate();
    }

    // Matches IVHACD::Clean(): cancels, frees solver memory, retires data.
    void clean()
    {
        m_solver->Clean();
        m_hulls.clear();
        m_cache.invalidate();
    }

    std::shared_ptr<const AttributionTable> currentTable(
        uint64_t* generationOut = nullptr) const
    {
        return m_cache.current(generationOut);
    }

    uint64_t generation() const
    {
        return m_cache.currentGeneration();
    }

    bool hasTable() const
    {
        return m_cache.hasPublishedData();
    }

    const AttributionCache& cache() const { return m_cache; }
    const std::vector<Vec3>& meshVertices() const { return m_vertices; }
    const std::vector<std::array<uint32_t, 3>>& meshTriangles() const
    {
        return m_triangles;
    }
    const std::vector<ConvexHullModel>& hulls() const { return m_hulls; }
    VHACD::IVHACD& solver() { return *m_solver; }

private:
    VHACD::IVHACD* m_solver{ nullptr };
    AttributionCache m_cache;
    uint64_t m_generation{ 0 };
    AttributionOptions m_options;
    std::vector<Vec3> m_vertices;
    std::vector<std::array<uint32_t, 3>> m_triangles;
    std::vector<ConvexHullModel> m_hulls;
};

} // namespace hullattr

#endif // HULL_ATTRIBUTION_ASYNC_H
