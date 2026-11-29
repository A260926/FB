#pragma once

#include "rasterizer/renderer.h"
#include "rasterizer/math/matrix4.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

/*
 * Surface Line Integral Convolution (LIC) on an oriented triangle surface.
 *
 * The input mesh has no UV parameterization: every triangle corner carries a
 * world-space direction (a line field, i.e. sign is irrelevant) and a scalar
 * noise value in [0, 1]. Streamlines are integrated directly on the surface in
 * units of physical arc length, so the result is independent of the viewing
 * camera and never relies on a texture atlas or screen-space convolution.
 */
namespace surface_lic
{

struct Mesh
{
    std::vector<Vec3> positions;
    std::vector<std::array<uint32_t, 3>> triangles;
    std::vector<std::array<Vec3, 3>> directions;
    std::vector<std::array<double, 3>> noise;
};

/* One ordered sample of a traced surface streamline. */
struct TraceRecord
{
    uint32_t face;
    std::array<double, 3> bary;
    double s; /* non-negative accumulated arc length from the query point */
};

struct Evaluation
{
    double value;          /* renormalized, noise-weighted streamline average */
    double support_weight; /* denominator of the weighted average */
};

class SurfaceLIC
{
public:
    /* Takes ownership of an independent copy of the mesh data.
     * Throws std::invalid_argument for any topology or finite-value violation. */
    explicit SurfaceLIC(const Mesh& mesh);
    ~SurfaceLIC();

    SurfaceLIC(const SurfaceLIC&) = delete;
    SurfaceLIC& operator =(const SurfaceLIC&) = delete;
    SurfaceLIC(SurfaceLIC&&) noexcept;
    SurfaceLIC& operator =(SurfaceLIC&&) noexcept;

    /* LIC average at a surface point. half_length >= 0, tolerance > 0. */
    Evaluation evaluate(uint32_t face, std::array<double, 3> bary,
                        double half_length, double tolerance) const;

    /* Streamline walk. signed_length may be negative; record arc lengths are
     * always non-negative and grow along the walk. */
    std::vector<TraceRecord> trace(uint32_t face, std::array<double, 3> bary,
                                   double signed_length, double tolerance) const;

    /* Single indexed draw call through the existing Renderer/Program. The
     * mesh is clipped in homogeneous clip space before the perspective divide
     * and every clipped fan vertex keeps its original face id and barycentric
     * coordinates. light_direction must be finite and non-zero. */
    void draw(Renderer& renderer, const Mat4& world_to_clip,
              double half_length, double tolerance,
              const Vec3& light_direction) const;

    struct Engine;

private:
    std::unique_ptr<Engine> m_engine;
};

}
