//
//  SoftwareRenderer
//

#ifndef SR_RASTERIZATION_HPP
#define SR_RASTERIZATION_HPP

#include <algorithm>
#include <array>
#include <limits>
#include "Rect.hpp"
#include "Vector.hpp"

namespace sr
{
    namespace raster
    {
        // Geometry shared by the triangle rasterizer and the differentiable
        // fitting path. All of the expressions here mirror the original
        // drawTriangles implementation so both paths agree bit-for-bit on the
        // viewport mapping, coverage test and depth selection.
        struct Setup final
        {
            std::array<Vector<float, 2>, 3> viewportPositions;
            Vector<float, 2> edge0;
            Vector<float, 2> edge1;
            float den = 0.0F;
        };

        struct Barycentric final
        {
            float u = 0.0F;
            float v = 0.0F;
            float w = 0.0F;
        };

        [[nodiscard]] inline Setup makeSetup(const std::array<Vector<float, 4>, 3>& ndcPositions,
                                             const Rect<float>& viewport) noexcept
        {
            Setup setup{};

            for (std::size_t i = 0; i < 3; ++i)
            {
                // xndc * width / 2 + x + width / 2
                setup.viewportPositions[i].v[0] =
                    ndcPositions[i].v[0] * viewport.size.v[0] / 2.0F + viewport.position.v[0] + viewport.size.v[0] / 2.0F;
                // yndc * height / 2 + y + height / 2
                setup.viewportPositions[i].v[1] =
                    ndcPositions[i].v[1] * viewport.size.v[1] / 2.0F + viewport.position.v[1] + viewport.size.v[1] / 2.0F;
            }

            setup.edge0 = setup.viewportPositions[1] - setup.viewportPositions[0];
            setup.edge1 = setup.viewportPositions[2] - setup.viewportPositions[0];
            setup.den = setup.edge0.v[0] * setup.edge1.v[1] - setup.edge1.v[0] * setup.edge0.v[1];

            return setup;
        }

        inline void computeScreenBounds(const Setup& setup,
                                        const std::size_t framebufferWidth,
                                        const std::size_t framebufferHeight,
                                        const Rect<float>& scissorRect,
                                        Vector<float, 2>& screenMin,
                                        Vector<float, 2>& screenMax) noexcept
        {
            screenMin = Vector<float, 2>{
                std::numeric_limits<float>::infinity(),
                std::numeric_limits<float>::infinity()
            };
            screenMax = Vector<float, 2>{
                -std::numeric_limits<float>::infinity(),
                -std::numeric_limits<float>::infinity()
            };

            for (const auto& viewportPosition : setup.viewportPositions)
            {
                if (viewportPosition.v[0] < screenMin.v[0]) screenMin.v[0] = viewportPosition.v[0];
                if (viewportPosition.v[0] > screenMax.v[0]) screenMax.v[0] = viewportPosition.v[0];
                if (viewportPosition.v[1] < screenMin.v[1]) screenMin.v[1] = viewportPosition.v[1];
                if (viewportPosition.v[1] > screenMax.v[1]) screenMax.v[1] = viewportPosition.v[1];
            }

            screenMin.v[0] = std::clamp(screenMin.v[0], 0.0F, static_cast<float>(framebufferWidth - 1) * scissorRect.position.v[0]);
            screenMax.v[0] = std::clamp(screenMax.v[0], 0.0F, static_cast<float>(framebufferWidth - 1) * (scissorRect.position.v[0] + scissorRect.size.v[0]));
            screenMin.v[1] = std::clamp(screenMin.v[1], 0.0F, static_cast<float>(framebufferHeight - 1) * scissorRect.position.v[1]);
            screenMax.v[1] = std::clamp(screenMax.v[1], 0.0F, static_cast<float>(framebufferHeight - 1) * (scissorRect.position.v[1] + scissorRect.size.v[1]));
        }

        inline void computeBarycentric(const Vector<float, 2>& point,
                                       const Setup& setup,
                                       Barycentric& barycentric) noexcept
        {
            const auto v2 = point - setup.viewportPositions[0];

            barycentric.v = (v2.v[0] * setup.edge1.v[1] - setup.edge1.v[0] * v2.v[1]) / setup.den;
            barycentric.w = (setup.edge0.v[0] * v2.v[1] - v2.v[0] * setup.edge0.v[1]) / setup.den;
            barycentric.u = 1.0F - barycentric.v - barycentric.w;
        }

        [[nodiscard]] inline bool covers(const Barycentric& barycentric) noexcept
        {
            return barycentric.v >= 0.0F && barycentric.w >= 0.0F && barycentric.v + barycentric.w <= 1.0F;
        }

        [[nodiscard]] inline Vector<float, 3> perspectiveWeights(const Barycentric& barycentric,
                                                                 const std::array<Vector<float, 4>, 3>& clipPositions) noexcept
        {
            Vector<float, 3> weights{
                barycentric.u / clipPositions[0].v[3],
                barycentric.v / clipPositions[1].v[3],
                barycentric.w / clipPositions[2].v[3]
            };

            weights /= (weights.v[0] + weights.v[1] + weights.v[2]);
            return weights;
        }

        [[nodiscard]] inline float interpolateDepth(const Vector<float, 3>& weights,
                                                    const std::array<Vector<float, 4>, 3>& ndcPositions) noexcept
        {
            return ndcPositions[0].v[2] * weights.v[0] +
                   ndcPositions[1].v[2] * weights.v[1] +
                   ndcPositions[2].v[2] * weights.v[2];
        }

        // The old comparator keeps a smaller depth and lets the later triangle
        // win ties: stored < incoming discards.
        [[nodiscard]] inline bool depthPasses(const float storedDepth, const float incomingDepth) noexcept
        {
            return !(storedDepth < incomingDepth);
        }
    }
}

#endif
