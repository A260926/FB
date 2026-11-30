//
//  SoftwareRenderer
//

#ifndef SR_RENDERER_HPP
#define SR_RENDERER_HPP

#include <cassert>
#include <algorithm>
#include <array>
#include <limits>
#include "BlendState.hpp"
#include "Color.hpp"
#include "Constants.hpp"
#include "DepthState.hpp"
#include "Matrix.hpp"
#include "Rasterization.hpp"
#include "Rect.hpp"
#include "RenderError.hpp"
#include "Sampler.hpp"
#include "Shader.hpp"
#include "Texture.hpp"
#include "Vector.hpp"
#include "Vertex.hpp"

namespace sr
{
    inline void drawTriangles(Texture& frameBuffer,
                              Texture& depthBuffer,
                              VertexShader vertexShader,
                              FragmentShader fragmentShader,
                              const std::array<const Sampler*, 2>& samplers,
                              const std::array<const Texture*, 2>& textures,
                              const Rect<float>& viewport,
                              const Rect<float>& scissorRect,
                              const BlendState& blendState,
                              const DepthState& depthState,
                              const std::vector<std::size_t>& indices,
                              const std::vector<Vertex>& vertices,
                              const Matrix<float, 4>& modelViewProjection)
    {
        const auto frameBufferData = reinterpret_cast<std::uint32_t*>(frameBuffer.getData().data());
        const auto depthBufferData = reinterpret_cast<float*>(depthBuffer.getData().data());

        for (std::size_t i = 0; i + 2 < indices.size(); i += 3)
        {
            const std::array<VertexShaderOutput, 3> vsOutputs{
                vertexShader(modelViewProjection, vertices[indices[i + 0]]),
                vertexShader(modelViewProjection, vertices[indices[i + 1]]),
                vertexShader(modelViewProjection, vertices[indices[i + 2]])
            };

            std::array<Vector<float, 4>, 3> ndcPositions{
                vsOutputs[0].position,
                vsOutputs[1].position,
                vsOutputs[2].position
            };

            // transform to normalized device coordinates
            for (sr::Vector<float, 4>& ndcPosition : ndcPositions)
                ndcPosition /= ndcPosition.v[3];

            const auto setup = raster::makeSetup(ndcPositions, viewport);

            Vector<float, 2> screenMin;
            Vector<float, 2> screenMax;
            raster::computeScreenBounds(setup,
                                        frameBuffer.getWidth(),
                                        frameBuffer.getHeight(),
                                        scissorRect,
                                        screenMin,
                                        screenMax);

            for (auto screenY = static_cast<std::size_t>(screenMin.v[1]); screenY <= static_cast<std::size_t>(screenMax.v[1]); ++screenY)
                for (auto screenX = static_cast<std::size_t>(screenMin.v[0]); screenX <= static_cast<std::size_t>(screenMax.v[0]); ++screenX)
                {
                    const Vector<float, 2> p{
                        static_cast<float>(screenX),
                        static_cast<float>(screenY)
                    };

                    raster::Barycentric barycentric;
                    raster::computeBarycentric(p, setup, barycentric);

                    if (raster::covers(barycentric))
                    {
                        const auto clip = raster::perspectiveWeights(barycentric,
                            std::array<Vector<float, 4>, 3>{
                                vsOutputs[0].position,
                                vsOutputs[1].position,
                                vsOutputs[2].position
                            });

                        const auto depth = raster::interpolateDepth(clip, ndcPositions);

                        if (depthState.read && depthBufferData[screenY * depthBuffer.getWidth() + screenX] < depth)
                            continue; // discard the pixel

                        if (depthState.write)
                            depthBufferData[screenY * depthBuffer.getWidth() + screenX] = depth;

                        VertexShaderOutput psInput;
                        psInput.position = Vector<float, 4>{clip.v[0], clip.v[1], clip.v[2], 1.0F};
                        psInput.color = Color{
                            vsOutputs[0].color.r * clip.v[0] + vsOutputs[1].color.r * clip.v[1] + vsOutputs[2].color.r * clip.v[2],
                            vsOutputs[0].color.g * clip.v[0] + vsOutputs[1].color.g * clip.v[1] + vsOutputs[2].color.g * clip.v[2],
                            vsOutputs[0].color.b * clip.v[0] + vsOutputs[1].color.b * clip.v[1] + vsOutputs[2].color.b * clip.v[2],
                            vsOutputs[0].color.a * clip.v[0] + vsOutputs[1].color.a * clip.v[1] + vsOutputs[2].color.a * clip.v[2]
                        };

                        psInput.texCoords[0] = Vector<float, 2>{
                            vsOutputs[0].texCoords[0].v[0] * clip.v[0] + vsOutputs[1].texCoords[0].v[0] * clip.v[1] + vsOutputs[2].texCoords[0].v[0] * clip.v[2],
                            vsOutputs[0].texCoords[0].v[1] * clip.v[0] + vsOutputs[1].texCoords[0].v[1] * clip.v[1] + vsOutputs[2].texCoords[0].v[1] * clip.v[2]
                        };

                        psInput.texCoords[1] = Vector<float, 2>{
                            vsOutputs[0].texCoords[1].v[0] * clip.v[0] + vsOutputs[1].texCoords[1].v[0] * clip.v[1] + vsOutputs[2].texCoords[1].v[0] * clip.v[2],
                            vsOutputs[0].texCoords[1].v[1] * clip.v[0] + vsOutputs[1].texCoords[1].v[1] * clip.v[1] + vsOutputs[2].texCoords[1].v[1] * clip.v[2]
                        };

                        psInput.normal = vsOutputs[0].normal * clip.v[0] + vsOutputs[1].normal * clip.v[1] + vsOutputs[2].normal * clip.v[2];

                        const auto srcColor = fragmentShader(psInput, samplers, textures);

                        if (blendState.enabled)
                        {
                            const auto pixel = reinterpret_cast<std::uint8_t*>(&frameBufferData[screenY * frameBuffer.getWidth() + screenX]);
                            const Color destColor{pixel[0], pixel[1], pixel[2], pixel[3]};

                            // alpha blend
                            const Color resultColor{
                                getValue(blendState.colorOperation,
                                         srcColor.r * getValue(blendState.colorBlendSource, srcColor.r, srcColor.a, destColor.r, destColor.a, blendState.blendFactor.r),
                                         destColor.r * getValue(blendState.colorBlendDest, srcColor.r, srcColor.a, destColor.r, destColor.a, blendState.blendFactor.r)),
                                getValue(blendState.colorOperation,
                                         srcColor.g * getValue(blendState.colorBlendSource, srcColor.g, srcColor.a, destColor.g, destColor.a, blendState.blendFactor.g),
                                         destColor.g * getValue(blendState.colorBlendDest, srcColor.g, srcColor.a, destColor.g, destColor.a, blendState.blendFactor.g)),
                                getValue(blendState.colorOperation,
                                         srcColor.b * getValue(blendState.colorBlendSource, srcColor.b, srcColor.a, destColor.b, destColor.a, blendState.blendFactor.b),
                                         destColor.b * getValue(blendState.colorBlendDest, srcColor.b, srcColor.a, destColor.b, destColor.a, blendState.blendFactor.b)),
                                getValue(blendState.alphaOperation,
                                         srcColor.a * getValue(blendState.alphaBlendSource, srcColor.a, srcColor.a, destColor.a, destColor.a, blendState.blendFactor.a),
                                         destColor.a * getValue(blendState.alphaBlendDest, srcColor.a, srcColor.a, destColor.a, destColor.a, blendState.blendFactor.a))
                            };

                            frameBufferData[screenY * frameBuffer.getWidth() + screenX] = resultColor.getIntValueRaw();
                        }
                        else
                            frameBufferData[screenY * frameBuffer.getWidth() + screenX] = srcColor.getIntValueRaw();
                    }
                }
        }
    }
}

#endif
