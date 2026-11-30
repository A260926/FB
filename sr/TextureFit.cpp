//
//  SoftwareRenderer
//

#include "TextureFit.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <stdexcept>
#include <vector>

#include "Rasterization.hpp"
#include "Rect.hpp"

namespace sr
{
    namespace
    {
        constexpr double kLn2 = 0.693147180559945309417232121458176568;

        struct DoubleColor final
        {
            double r = 0.0;
            double g = 0.0;
            double b = 0.0;
            double a = 0.0;

            void add(const Color& color, const double scalar) noexcept
            {
                r += static_cast<double>(color.r) * scalar;
                g += static_cast<double>(color.g) * scalar;
                b += static_cast<double>(color.b) * scalar;
                a += static_cast<double>(color.a) * scalar;
            }
        };

        [[nodiscard]] inline double dot(const Color& lhs, const Color& rhs) noexcept
        {
            return static_cast<double>(lhs.r) * static_cast<double>(rhs.r) +
                   static_cast<double>(lhs.g) * static_cast<double>(rhs.g) +
                   static_cast<double>(lhs.b) * static_cast<double>(rhs.b) +
                   static_cast<double>(lhs.a) * static_cast<double>(rhs.a);
        }

        [[nodiscard]] inline Color mix(const Color& a, const Color& b, const float t) noexcept
        {
            return Color{
                a.r + (b.r - a.r) * t,
                a.g + (b.g - a.g) * t,
                a.b + (b.b - a.b) * t,
                a.a + (b.a - a.a) * t
            };
        }

        [[nodiscard]] inline Color difference(const Color& a, const Color& b) noexcept
        {
            return Color{a.r - b.r, a.g - b.g, a.b - b.b, a.a - b.a};
        }
    }

    void TextureFitFrame::Bilinear::resolve(const std::size_t levelWidth,
                                            const std::size_t levelHeight,
                                            const float u,
                                            const float v) noexcept
    {
        width = levelWidth;
        height = levelHeight;

        // Derivatives of the clamped coordinate are zero at/outside the
        // interval endpoints, so only the open interval carries gradient.
        uInterior = u > 0.0F && u < 1.0F;
        vInterior = v > 0.0F && v < 1.0F;

        const auto clampedU = std::clamp(u, 0.0F, 1.0F);
        const auto clampedV = std::clamp(v, 0.0F, 1.0F);

        const auto x = static_cast<double>(clampedU) * static_cast<double>(width - 1);
        const auto y = static_cast<double>(clampedV) * static_cast<double>(height - 1);

        x0 = static_cast<std::size_t>(std::floor(x));
        y0 = static_cast<std::size_t>(std::floor(y));
        x1 = std::min(x0 + 1, width - 1);
        y1 = std::min(y0 + 1, height - 1);

        tx = static_cast<float>(x - static_cast<double>(x0));
        ty = static_cast<float>(y - static_cast<double>(y0));

        w00 = (1.0F - tx) * (1.0F - ty);
        w10 = tx * (1.0F - ty);
        w01 = (1.0F - tx) * ty;
        w11 = tx * ty;
    }

    Color TextureFitFrame::Bilinear::sample(const std::vector<Color>& texels) const noexcept
    {
        const auto& c00 = texels[y0 * width + x0];
        const auto& c10 = texels[y0 * width + x1];
        const auto& c01 = texels[y1 * width + x0];
        const auto& c11 = texels[y1 * width + x1];

        return Color{
            c00.r * w00 + c10.r * w10 + c01.r * w01 + c11.r * w11,
            c00.g * w00 + c10.g * w10 + c01.g * w01 + c11.g * w11,
            c00.b * w00 + c10.b * w10 + c01.b * w01 + c11.b * w11,
            c00.a * w00 + c10.a * w10 + c01.a * w01 + c11.a * w11
        };
    }

    Color TextureFitFrame::Bilinear::derivativeU(const std::vector<Color>& texels) const noexcept
    {
        if (!uInterior || width < 2)
            return Color{};

        const auto scale = static_cast<float>(width - 1);
        const auto dRow0 = difference(texels[y0 * width + x1], texels[y0 * width + x0]);
        const auto dRow1 = difference(texels[y1 * width + x1], texels[y1 * width + x0]);

        return Color{
            scale * ((1.0F - ty) * dRow0.r + ty * dRow1.r),
            scale * ((1.0F - ty) * dRow0.g + ty * dRow1.g),
            scale * ((1.0F - ty) * dRow0.b + ty * dRow1.b),
            scale * ((1.0F - ty) * dRow0.a + ty * dRow1.a)
        };
    }

    Color TextureFitFrame::Bilinear::derivativeV(const std::vector<Color>& texels) const noexcept
    {
        if (!vInterior || height < 2)
            return Color{};

        const auto scale = static_cast<float>(height - 1);
        const auto dCol0 = difference(texels[y1 * width + x0], texels[y0 * width + x0]);
        const auto dCol1 = difference(texels[y1 * width + x1], texels[y0 * width + x1]);

        return Color{
            scale * ((1.0F - tx) * dCol0.r + tx * dCol1.r),
            scale * ((1.0F - tx) * dCol0.g + tx * dCol1.g),
            scale * ((1.0F - tx) * dCol0.b + tx * dCol1.b),
            scale * ((1.0F - tx) * dCol0.a + tx * dCol1.a)
        };
    }

    TextureFitFrame drawTextureFit(const MipTexture& texture,
                                   const std::vector<Vertex>& vertices,
                                   const std::vector<std::size_t>& indices,
                                   const Matrix<float, 4>& mvp,
                                   const std::size_t width,
                                   const std::size_t height)
    {
        if (width == 0 || height == 0)
            throw std::invalid_argument{"drawTextureFit dimensions must be positive"};

        for (const auto index : indices)
            if (index >= vertices.size())
                throw std::invalid_argument{"drawTextureFit index out of range"};

        TextureFitFrame frame;
        frame.pixels.assign(width * height, Color{});
        frame.vertexCount = vertices.size();
        frame.baseWidth = texture.getWidth(0);
        frame.baseHeight = texture.getHeight(0);
        frame.levelCount = texture.getLevelCount();
        frame.levelWidths.resize(frame.levelCount);
        frame.levelHeights.resize(frame.levelCount);
        for (std::size_t level = 0; level < frame.levelCount; ++level)
        {
            frame.levelWidths[level] = texture.getWidth(level);
            frame.levelHeights[level] = texture.getHeight(level);
        }

        std::vector<float> depthBuffer(width * height,
                                       std::numeric_limits<float>::infinity());

        constexpr auto noRecord = std::numeric_limits<std::size_t>::max();
        frame.pixelRecord.assign(width * height, noRecord);

        // The contract fixes the viewport to the full target and the scissor
        // to [0, 1]^2, which routes through the same bound computation the
        // regular renderer uses.
        const Rect<float> viewport{0.0F, 0.0F, static_cast<float>(width), static_cast<float>(height)};
        const Rect<float> scissorRect{0.0F, 0.0F, 1.0F, 1.0F};

        const auto baseWidth = static_cast<double>(frame.baseWidth);
        const auto baseHeight = static_cast<double>(frame.baseHeight);
        const auto maxLevel = static_cast<float>(frame.levelCount - 1);

        std::vector<const std::vector<Color>*> levelData(frame.levelCount);
        for (std::size_t level = 0; level < frame.levelCount; ++level)
            levelData[level] = &texture.getLevelData(level);

        for (std::size_t i = 0; i + 2 < indices.size(); i += 3)
        {
            std::array<Vector<float, 4>, 3> clipPositions{
                mvp * vertices[indices[i + 0]].position,
                mvp * vertices[indices[i + 1]].position,
                mvp * vertices[indices[i + 2]].position
            };

            bool valid = true;
            std::array<Vector<float, 4>, 3> ndcPositions{};
            for (std::size_t corner = 0; corner < 3; ++corner)
            {
                const auto clipW = clipPositions[corner].v[3];
                if (!std::isfinite(clipW) || clipW <= 0.0F)
                {
                    valid = false;
                    break;
                }

                ndcPositions[corner] = clipPositions[corner] / clipW;
            }
            if (!valid)
                continue;

            const auto setup = raster::makeSetup(ndcPositions, viewport);
            if (!std::isfinite(setup.den) || setup.den == 0.0F)
                continue;

            Vector<float, 2> screenMin;
            Vector<float, 2> screenMax;
            raster::computeScreenBounds(setup, width, height, scissorRect, screenMin, screenMax);

            // Screen-space derivatives of the affine barycentrics.
            const std::array<double, 3> dbdx{
                static_cast<double>(setup.edge0.v[1] - setup.edge1.v[1]) / setup.den,
                static_cast<double>(setup.edge1.v[1]) / setup.den,
                static_cast<double>(-setup.edge0.v[1]) / setup.den
            };
            const std::array<double, 3> dbdy{
                static_cast<double>(setup.edge1.v[0] - setup.edge0.v[0]) / setup.den,
                static_cast<double>(-setup.edge1.v[0]) / setup.den,
                static_cast<double>(setup.edge0.v[0]) / setup.den
            };

            const std::array<double, 3> inverseW{
                1.0 / static_cast<double>(clipPositions[0].v[3]),
                1.0 / static_cast<double>(clipPositions[1].v[3]),
                1.0 / static_cast<double>(clipPositions[2].v[3])
            };

            for (auto screenY = static_cast<std::size_t>(screenMin.v[1]); screenY <= static_cast<std::size_t>(screenMax.v[1]); ++screenY)
                for (auto screenX = static_cast<std::size_t>(screenMin.v[0]); screenX <= static_cast<std::size_t>(screenMax.v[0]); ++screenX)
                {
                    const Vector<float, 2> point{
                        static_cast<float>(screenX),
                        static_cast<float>(screenY)
                    };

                    raster::Barycentric barycentric;
                    raster::computeBarycentric(point, setup, barycentric);
                    if (!raster::covers(barycentric))
                        continue;

                    const auto weights = raster::perspectiveWeights(barycentric, clipPositions);
                    const auto depth = raster::interpolateDepth(weights, ndcPositions);

                    const auto pixelIndex = screenY * width + screenX;
                    if (!raster::depthPasses(depthBuffer[pixelIndex], depth))
                        continue;

                    depthBuffer[pixelIndex] = depth;

                    // Screen derivatives of the perspective weights.
                    const auto sum = static_cast<double>(weights.v[0]) +
                                     static_cast<double>(weights.v[1]) +
                                     static_cast<double>(weights.v[2]);
                    if (sum == 0.0)
                        continue;

                    std::array<double, 3> weightDx{};
                    std::array<double, 3> weightDy{};
                    std::array<double, 3> daDx{};
                    std::array<double, 3> daDy{};
                    for (std::size_t corner = 0; corner < 3; ++corner)
                    {
                        daDx[corner] = dbdx[corner] * inverseW[corner];
                        daDy[corner] = dbdy[corner] * inverseW[corner];
                    }
                    const auto dSdx = daDx[0] + daDx[1] + daDx[2];
                    const auto dSdy = daDy[0] + daDy[1] + daDy[2];
                    for (std::size_t corner = 0; corner < 3; ++corner)
                    {
                        const auto c = static_cast<double>(weights.v[corner]);
                        weightDx[corner] = (daDx[corner] - c * dSdx) / sum;
                        weightDy[corner] = (daDy[corner] - c * dSdy) / sum;
                    }

                    const auto& uv0 = vertices[indices[i + 0]].texCoords[0];
                    const auto& uv1 = vertices[indices[i + 1]].texCoords[0];
                    const auto& uv2 = vertices[indices[i + 2]].texCoords[0];
                    const std::array<Vector<float, 2>, 3> uv{uv0, uv1, uv2};

                    const auto u = static_cast<double>(uv[0].v[0]) * weights.v[0] +
                                   static_cast<double>(uv[1].v[0]) * weights.v[1] +
                                   static_cast<double>(uv[2].v[0]) * weights.v[2];
                    const auto v = static_cast<double>(uv[0].v[1]) * weights.v[0] +
                                   static_cast<double>(uv[1].v[1]) * weights.v[1] +
                                   static_cast<double>(uv[2].v[1]) * weights.v[2];

                    double ux = 0.0;
                    double uy = 0.0;
                    double vx = 0.0;
                    double vy = 0.0;
                    for (std::size_t corner = 0; corner < 3; ++corner)
                    {
                        ux += static_cast<double>(uv[corner].v[0]) * weightDx[corner];
                        uy += static_cast<double>(uv[corner].v[0]) * weightDy[corner];
                        vx += static_cast<double>(uv[corner].v[1]) * weightDx[corner];
                        vy += static_cast<double>(uv[corner].v[1]) * weightDy[corner];
                    }

                    const auto rhoSquared =
                        0.5 * (baseWidth * baseWidth * (ux * ux + uy * uy) +
                               baseHeight * baseHeight * (vx * vx + vy * vy));

                    double lodRaw = 0.0;
                    if (rhoSquared > 1.0)
                        lodRaw = std::log(std::sqrt(rhoSquared)) / kLn2;

                    const auto lod = static_cast<float>(std::clamp(lodRaw, 0.0, static_cast<double>(maxLevel)));
                    const auto lodFloor = std::floor(lod);
                    const auto level0 = static_cast<std::size_t>(lodFloor);
                    const auto level1 = std::min(level0 + 1, frame.levelCount - 1);
                    const auto fraction = lod - static_cast<float>(lodFloor);

                    TextureFitFrame::Record record;
                    record.pixelIndex = pixelIndex;
                    record.level0 = level0;
                    record.level1 = level1;
                    record.fraction = fraction;
                    record.vertexIndices[0] = indices[i + 0];
                    record.vertexIndices[1] = indices[i + 1];
                    record.vertexIndices[2] = indices[i + 2];

                    record.bilinear0.resolve(frame.levelWidths[level0], frame.levelHeights[level0],
                                             static_cast<float>(u), static_cast<float>(v));
                    record.bilinear1.resolve(frame.levelWidths[level1], frame.levelHeights[level1],
                                             static_cast<float>(u), static_cast<float>(v));

                    const auto& level0Texels = *levelData[level0];
                    const auto color0 = record.bilinear0.sample(level0Texels);
                    const auto& level1Texels = *levelData[level1];
                    const auto color1 = record.bilinear1.sample(level1Texels);

                    record.colorDiff = difference(color1, color0);

                    const auto dU0 = record.bilinear0.derivativeU(level0Texels);
                    const auto dU1 = record.bilinear1.derivativeU(level1Texels);
                    const auto dV0 = record.bilinear0.derivativeV(level0Texels);
                    const auto dV1 = record.bilinear1.derivativeV(level1Texels);
                    record.colorDU = mix(dU0, dU1, fraction);
                    record.colorDV = mix(dV0, dV1, fraction);

                    record.lodActive = rhoSquared > 1.0 && lodRaw < static_cast<double>(maxLevel);
                    if (record.lodActive)
                    {
                        const auto factor = 1.0 / (2.0 * rhoSquared * kLn2);
                        record.dLodDUx = factor * baseWidth * baseWidth * ux;
                        record.dLodDUy = factor * baseWidth * baseWidth * uy;
                        record.dLodDVx = factor * baseHeight * baseHeight * vx;
                        record.dLodDVy = factor * baseHeight * baseHeight * vy;
                    }
                    else
                    {
                        record.dLodDUx = 0.0;
                        record.dLodDUy = 0.0;
                        record.dLodDVx = 0.0;
                        record.dLodDVy = 0.0;
                    }

                    for (std::size_t corner = 0; corner < 3; ++corner)
                    {
                        record.weightDx[corner] = weightDx[corner];
                        record.weightDy[corner] = weightDy[corner];
                        record.perspectiveWeight[corner] = weights.v[corner];
                    }

                    frame.pixels[pixelIndex] = mix(color0, color1, fraction);
                    if (frame.pixelRecord[pixelIndex] != noRecord)
                        frame.records[frame.pixelRecord[pixelIndex]].active = false;
                    frame.pixelRecord[pixelIndex] = frame.records.size();
                    frame.records.push_back(record);
                }
        }

        return frame;
    }

    TextureFitGradient TextureFitFrame::backward(const std::vector<Color>& outputAdjoint) const
    {
        if (outputAdjoint.size() != pixels.size())
            throw std::invalid_argument{"TextureFitFrame::backward adjoint length mismatch"};

        TextureFitGradient gradient;
        gradient.baseTexels.assign(baseWidth * baseHeight, Color{});
        gradient.vertexUV.assign(vertexCount, Vector<float, 2>{});

        if (levelCount == 0)
            return gradient;

        if (records.empty())
            return gradient;

        std::vector<std::vector<DoubleColor>> levelGradients(levelCount);
        for (std::size_t level = 0; level < levelCount; ++level)
            levelGradients[level].assign(levelWidths[level] * levelHeights[level], DoubleColor{});

        std::vector<DoubleColor> uvGradient(vertexCount);

        for (const auto& record : records)
        {
            if (!record.active)
                continue;

            const auto& adjoint = outputAdjoint[record.pixelIndex];

            // Every level texel of both sampled levels picks up the adjoint
            // scaled by its bilinear weight and the level mix weight.
            const auto weight0 = 1.0F - record.fraction;
            const auto weight1 = record.fraction;
            auto& level0Grad = levelGradients[record.level0];
            const auto& b0 = record.bilinear0;
            level0Grad[b0.y0 * b0.width + b0.x0].add(adjoint, weight0 * b0.w00);
            level0Grad[b0.y0 * b0.width + b0.x1].add(adjoint, weight0 * b0.w10);
            level0Grad[b0.y1 * b0.width + b0.x0].add(adjoint, weight0 * b0.w01);
            level0Grad[b0.y1 * b0.width + b0.x1].add(adjoint, weight0 * b0.w11);

            auto& level1Grad = levelGradients[record.level1];
            const auto& b1 = record.bilinear1;
            level1Grad[b1.y0 * b1.width + b1.x0].add(adjoint, weight1 * b1.w00);
            level1Grad[b1.y0 * b1.width + b1.x1].add(adjoint, weight1 * b1.w10);
            level1Grad[b1.y1 * b1.width + b1.x0].add(adjoint, weight1 * b1.w01);
            level1Grad[b1.y1 * b1.width + b1.x1].add(adjoint, weight1 * b1.w11);

            const auto adjointDU = dot(adjoint, record.colorDU);
            const auto adjointDV = dot(adjoint, record.colorDV);
            const auto adjointLod = record.lodActive ? dot(adjoint, record.colorDiff) : 0.0;

            for (std::size_t corner = 0; corner < 3; ++corner)
            {
                // Direct interpolation route plus the chain through the screen
                // footprint that drives the LOD.
                const auto dU = adjointDU * record.perspectiveWeight[corner] +
                                adjointLod * (record.dLodDUx * record.weightDx[corner] +
                                              record.dLodDUy * record.weightDy[corner]);
                const auto dV = adjointDV * record.perspectiveWeight[corner] +
                                adjointLod * (record.dLodDVx * record.weightDx[corner] +
                                              record.dLodDVy * record.weightDy[corner]);

                auto& target = uvGradient[record.vertexIndices[corner]];
                target.r += dU;
                target.g += dV;
            }
        }

        // Backpropagate every level through the box reductions to the base.
        for (std::size_t level = levelCount - 1; level > 0; --level)
        {
            const auto childWidth = levelWidths[level];
            const auto childHeight = levelHeights[level];
            const auto parentWidth = levelWidths[level - 1];
            const auto parentHeight = levelHeights[level - 1];
            const auto& childGrad = levelGradients[level];
            auto& parentGrad = levelGradients[level - 1];

            for (std::size_t childY = 0; childY < childHeight; ++childY)
            {
                const auto y0 = childY * parentHeight / childHeight;
                const auto y1 = (childY + 1) * parentHeight / childHeight;

                for (std::size_t childX = 0; childX < childWidth; ++childX)
                {
                    const auto x0 = childX * parentWidth / childWidth;
                    const auto x1 = (childX + 1) * parentWidth / childWidth;

                    const auto& child = childGrad[childY * childWidth + childX];
                    const auto count = static_cast<double>((x1 - x0) * (y1 - y0));
                    if (count == 0.0)
                        continue;

                    for (auto y = y0; y < y1; ++y)
                        for (auto x = x0; x < x1; ++x)
                        {
                            auto& parent = parentGrad[y * parentWidth + x];
                            parent.r += child.r / count;
                            parent.g += child.g / count;
                            parent.b += child.b / count;
                            parent.a += child.a / count;
                        }
                }
            }
        }

        const auto& base = levelGradients[0];
        for (std::size_t texel = 0; texel < base.size(); ++texel)
        {
            gradient.baseTexels[texel] = Color{
                static_cast<float>(base[texel].r),
                static_cast<float>(base[texel].g),
                static_cast<float>(base[texel].b),
                static_cast<float>(base[texel].a)
            };
        }

        for (std::size_t vertex = 0; vertex < vertexCount; ++vertex)
        {
            gradient.vertexUV[vertex] = Vector<float, 2>{
                static_cast<float>(uvGradient[vertex].r),
                static_cast<float>(uvGradient[vertex].g)
            };
        }

        return gradient;
    }
}
