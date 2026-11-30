//
//  SoftwareRenderer
//

#ifndef SR_MIPTEXTURE_HPP
#define SR_MIPTEXTURE_HPP

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <stdexcept>
#include <vector>
#include "Color.hpp"

namespace sr
{
    namespace detail
    {
        // Bilinear lookup at an integer level. u and v are clamped to [0, 1],
        // mapped to the [0, side - 1] integer grid and interpolated between the
        // floor texel and its right/bottom neighbour (the latter capped to the
        // last texel). A one-texel axis is constant.
        inline Color sampleMipLevel(const std::vector<Color>& texels,
                                    const std::size_t width,
                                    const std::size_t height,
                                    const float u,
                                    const float v)
        {
            const auto clampedU = std::clamp(u, 0.0F, 1.0F);
            const auto clampedV = std::clamp(v, 0.0F, 1.0F);

            const auto x = clampedU * static_cast<float>(width - 1);
            const auto y = clampedV * static_cast<float>(height - 1);

            const auto x0 = static_cast<std::size_t>(std::floor(x));
            const auto y0 = static_cast<std::size_t>(std::floor(y));
            const auto x1 = std::min(x0 + 1, width - 1);
            const auto y1 = std::min(y0 + 1, height - 1);

            const auto tx = x - static_cast<float>(x0);
            const auto ty = y - static_cast<float>(y0);

            const auto& c00 = texels[y0 * width + x0];
            const auto& c10 = texels[y0 * width + x1];
            const auto& c01 = texels[y1 * width + x0];
            const auto& c11 = texels[y1 * width + x1];

            const auto w00 = (1.0F - tx) * (1.0F - ty);
            const auto w10 = tx * (1.0F - ty);
            const auto w01 = (1.0F - tx) * ty;
            const auto w11 = tx * ty;

            return Color{
                c00.r * w00 + c10.r * w10 + c01.r * w01 + c11.r * w11,
                c00.g * w00 + c10.g * w10 + c01.g * w01 + c11.g * w11,
                c00.b * w00 + c10.b * w10 + c01.b * w01 + c11.b * w11,
                c00.a * w00 + c10.a * w10 + c01.a * w01 + c11.a * w11
            };
        }
    }

    class MipTexture final
    {
    public:
        MipTexture(const std::size_t width,
                   const std::size_t height,
                   const std::vector<Color>& base)
        {
            if (width == 0 || height == 0)
                throw std::invalid_argument{"MipTexture dimensions must be positive"};

            if (base.size() != width * height)
                throw std::invalid_argument{"MipTexture base length must equal width * height"};

            levels.push_back(base);
            levelWidths.push_back(width);
            levelHeights.push_back(height);

            auto currentWidth = width;
            auto currentHeight = height;

            while (currentWidth > 1 || currentHeight > 1)
            {
                const auto nextWidth = std::max<std::size_t>(1, currentWidth / 2);
                const auto nextHeight = std::max<std::size_t>(1, currentHeight / 2);

                // The parent is partitioned into nextWidth * nextHeight integer
                // rectangles; every parent row/column belongs to exactly one
                // child even for odd parent sizes.
                const auto& parent = levels.back();
                std::vector<Color> child(nextWidth * nextHeight);

                for (std::size_t childY = 0; childY < nextHeight; ++childY)
                {
                    const auto y0 = childY * currentHeight / nextHeight;
                    const auto y1 = (childY + 1) * currentHeight / nextHeight;

                    for (std::size_t childX = 0; childX < nextWidth; ++childX)
                    {
                        const auto x0 = childX * currentWidth / nextWidth;
                        const auto x1 = (childX + 1) * currentWidth / nextWidth;

                        double r = 0.0;
                        double g = 0.0;
                        double b = 0.0;
                        double a = 0.0;

                        for (auto y = y0; y < y1; ++y)
                            for (auto x = x0; x < x1; ++x)
                            {
                                const auto& texel = parent[y * currentWidth + x];
                                r += texel.r;
                                g += texel.g;
                                b += texel.b;
                                a += texel.a;
                            }

                        const auto count = static_cast<double>((x1 - x0) * (y1 - y0));
                        child[childY * nextWidth + childX] = Color{
                            static_cast<float>(r / count),
                            static_cast<float>(g / count),
                            static_cast<float>(b / count),
                            static_cast<float>(a / count)
                        };
                    }
                }

                levels.push_back(std::move(child));
                levelWidths.push_back(nextWidth);
                levelHeights.push_back(nextHeight);

                currentWidth = nextWidth;
                currentHeight = nextHeight;
            }
        }

        [[nodiscard]] std::size_t getWidth(const std::size_t level = 0) const
        {
            return levelWidths.at(level);
        }

        [[nodiscard]] std::size_t getHeight(const std::size_t level = 0) const
        {
            return levelHeights.at(level);
        }

        [[nodiscard]] std::size_t getLevelCount() const noexcept
        {
            return levels.size();
        }

        // The texels of an individual level, used by the fitting path to
        // differentiate the same bilinear interpolation that sample() performs.
        [[nodiscard]] const std::vector<Color>& getLevelData(const std::size_t level = 0) const
        {
            return levels.at(level);
        }

        [[nodiscard]] Color sample(const float u, const float v, const float lod) const
        {
            const auto lastLevel = levels.size() - 1;
            const auto lastLevelFloat = static_cast<float>(lastLevel);

            const auto clampedLod = std::clamp(lod, 0.0F, lastLevelFloat);
            const auto lodFloor = std::floor(clampedLod);
            const auto level0 = static_cast<std::size_t>(lodFloor);
            const auto level1 = std::min(level0 + 1, lastLevel);
            const auto fraction = clampedLod - lodFloor;

            const auto color0 = detail::sampleMipLevel(levels[level0], levelWidths[level0], levelHeights[level0], u, v);
            const auto color1 = detail::sampleMipLevel(levels[level1], levelWidths[level1], levelHeights[level1], u, v);

            return Color{
                color0.r + (color1.r - color0.r) * fraction,
                color0.g + (color1.g - color0.g) * fraction,
                color0.b + (color1.b - color0.b) * fraction,
                color0.a + (color1.a - color0.a) * fraction
            };
        }

    private:
        std::vector<std::vector<Color>> levels;
        std::vector<std::size_t> levelWidths;
        std::vector<std::size_t> levelHeights;
    };
}

#endif
