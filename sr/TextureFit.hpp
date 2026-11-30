//
//  SoftwareRenderer
//

#ifndef SR_TEXTUREFIT_HPP
#define SR_TEXTUREFIT_HPP

#include <cstddef>
#include <vector>
#include "Color.hpp"
#include "Constants.hpp"
#include "Matrix.hpp"
#include "MipTexture.hpp"
#include "Vector.hpp"
#include "Vertex.hpp"

namespace sr
{
    struct TextureFitGradient final
    {
        std::vector<Color> baseTexels;
        std::vector<Vector<float, 2>> vertexUV;
    };

    class TextureFitFrame final
    {
    public:
        TextureFitFrame() = default;

        [[nodiscard]] const std::vector<Color>& getPixels() const noexcept
        {
            return pixels;
        }

        // Recomputes the gradient from scratch on every call. The frame owns an
        // immutable copy of everything the reverse pass needs; the source
        // texture, mesh or mvp may be gone or changed by then.
        [[nodiscard]] TextureFitGradient backward(const std::vector<Color>& outputAdjoint) const;

    private:
        friend TextureFitFrame drawTextureFit(const MipTexture& texture,
                                              const std::vector<Vertex>& vertices,
                                              const std::vector<std::size_t>& indices,
                                              const Matrix<float, 4>& mvp,
                                              std::size_t width,
                                              std::size_t height);

        // Bilinear lookup state at one mip level. Resolved forward so the
        // reverse pass never needs the source texels: the value-dependent
        // derivative of the sampled colour is baked into Record::colorDU /
        // colorDV, while these weights are enough to route gradient back to
        // every level texel.
        struct Bilinear final
        {
            std::size_t x0 = 0;
            std::size_t y0 = 0;
            std::size_t x1 = 0;
            std::size_t y1 = 0;
            std::size_t width = 0;
            std::size_t height = 0;
            float tx = 0.0F;
            float ty = 0.0F;
            float w00 = 0.0F;
            float w10 = 0.0F;
            float w01 = 0.0F;
            float w11 = 0.0F;
            bool uInterior = false;
            bool vInterior = false;

            void resolve(std::size_t levelWidth, std::size_t levelHeight, float u, float v) noexcept;
            [[nodiscard]] Color sample(const std::vector<Color>& texels) const noexcept;
            [[nodiscard]] Color derivativeU(const std::vector<Color>& texels) const noexcept;
            [[nodiscard]] Color derivativeV(const std::vector<Color>& texels) const noexcept;
        };

        struct Record final
        {
            std::size_t pixelIndex = 0;
            bool active = true;
            std::size_t level0 = 0;
            std::size_t level1 = 0;
            float fraction = 0.0F;

            Bilinear bilinear0;
            Bilinear bilinear1;

            // Derivative of the mixed sampled colour with respect to the
            // interpolated u, v and the LOD.
            Color colorDU;
            Color colorDV;
            Color colorDiff;

            bool lodActive = false;
            double dLodDUx = 0.0;
            double dLodDUy = 0.0;
            double dLodDVx = 0.0;
            double dLodDVy = 0.0;

            // Footprint chain. ux/uy/vx/vy are the perspective-correct screen
            // derivatives of the interpolated UVs; weightDx/weightDy are their
            // sensitivities to each of the three input UVs (the chain the LOD
            // depends on). perspectiveWeight is the direct interpolation route.
            double ux = 0.0;
            double uy = 0.0;
            double vx = 0.0;
            double vy = 0.0;
            double weightDx[3] = {0.0, 0.0, 0.0};
            double weightDy[3] = {0.0, 0.0, 0.0};
            float perspectiveWeight[3] = {0.0F, 0.0F, 0.0F};
            std::size_t vertexIndices[3] = {0, 0, 0};
        };

        std::vector<Color> pixels;
        std::vector<Record> records;
        std::vector<std::size_t> pixelRecord;
        std::vector<std::size_t> levelWidths;
        std::vector<std::size_t> levelHeights;
        std::size_t vertexCount = 0;
        std::size_t baseWidth = 0;
        std::size_t baseHeight = 0;
        std::size_t levelCount = 0;
    };

    // Rasterizes the indexed triangles exactly like drawTriangles (same
    // viewport mapping, inclusive coverage, perspective weights and depth
    // comparator), but samples a float mip texture with a per-fragment LOD and
    // returns a record that can be differentiated repeatedly.
    TextureFitFrame drawTextureFit(const MipTexture& texture,
                                   const std::vector<Vertex>& vertices,
                                   const std::vector<std::size_t>& indices,
                                   const Matrix<float, 4>& mvp,
                                   std::size_t width,
                                   std::size_t height);
}

#endif
