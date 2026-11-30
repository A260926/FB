// Offline texture fitting demo.
//
// Generates a non-uniform base texture and an oblique quad, draws it through
// drawTextureFit, then runs a few steps of gradient descent on the base texels
// and the vertex UVs to minimise the squared error against a fixed target
// image. Writes before.ppm, after.ppm and loss.csv into the output directory.
//
// Usage: texture_fit <output-directory>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <vector>

#include "sr/sr.hpp"

namespace
{
    constexpr std::size_t kTargetWidth = 64;
    constexpr std::size_t kTargetHeight = 64;
    constexpr std::size_t kTextureWidth = 48;
    constexpr std::size_t kTextureHeight = 40;

    struct DoubleColor final
    {
        double r = 0.0;
        double g = 0.0;
        double b = 0.0;
        double a = 0.0;
    };

    std::vector<sr::Color> makeNonUniformTexture()
    {
        std::vector<sr::Color> base(kTextureWidth * kTextureHeight);
        for (std::size_t y = 0; y < kTextureHeight; ++y)
            for (std::size_t x = 0; x < kTextureWidth; ++x)
            {
                const auto u = static_cast<double>(x) / (kTextureWidth - 1);
                const auto v = static_cast<double>(y) / (kTextureHeight - 1);
                base[y * kTextureWidth + x] = sr::Color{
                    static_cast<float>(0.35 + 0.30 * std::sin(u * 7.0) + 0.12 * v),
                    static_cast<float>(0.25 + 0.28 * std::cos(v * 6.0) + 0.10 * u * v),
                    static_cast<float>(0.45 + 0.20 * std::sin((u + v) * 9.0)),
                    static_cast<float>(0.60 + 0.12 * std::cos(u * 5.0))};
            }
        return base;
    }

    std::vector<sr::Vertex> makeObliqueQuad()
    {
        std::vector<sr::Vertex> vertices(4);
        const auto set = [&](int i, float x, float y, float z, float u, float v)
        {
            vertices[i].position = sr::Vector<float, 4>{x, y, z, 1.0F};
            vertices[i].texCoords[0] = sr::Vector<float, 2>{u, v};
        };
        // A tilted, perspective-skewed quad (uneven z but constant w).
        set(0, -0.90F, -0.85F, 0.10F, 0.05F, 0.08F);
        set(1, 0.88F, -0.92F, 0.25F, 0.95F, 0.12F);
        set(2, 0.82F, 0.90F, 0.30F, 0.90F, 0.92F);
        set(3, -0.93F, 0.86F, 0.15F, 0.08F, 0.88F);
        return vertices;
    }

    // Fixed target image: a strong, smooth pattern that the fit cannot match
    // exactly, so the loss has a meaningful gradient to descend.
    std::vector<sr::Color> makeTarget()
    {
        std::vector<sr::Color> target(kTargetWidth * kTargetHeight);
        for (std::size_t y = 0; y < kTargetHeight; ++y)
            for (std::size_t x = 0; x < kTargetWidth; ++x)
            {
                const auto u = static_cast<double>(x) / (kTargetWidth - 1);
                const auto v = static_cast<double>(y) / (kTargetHeight - 1);
                target[y * kTargetWidth + x] = sr::Color{
                    static_cast<float>(0.20 + 0.55 * u),
                    static_cast<float>(0.60 - 0.35 * v),
                    static_cast<float>(0.30 + 0.25 * (u * v)),
                    1.0F};
            }
        return target;
    }

    double lossOf(const std::vector<sr::Color>& pixels, const std::vector<sr::Color>& target)
    {
        double loss = 0.0;
        for (std::size_t i = 0; i < pixels.size(); ++i)
        {
            const auto& a = pixels[i];
            const auto& b = target[i];
            loss += (a.r - b.r) * (a.r - b.r) + (a.g - b.g) * (a.g - b.g) +
                    (a.b - b.b) * (a.b - b.b) + (a.a - b.a) * (a.a - b.a);
        }
        return loss / static_cast<double>(pixels.size());
    }

    void writePpm(const std::string& path, const std::vector<sr::Color>& pixels)
    {
        std::ofstream out(path, std::ios::binary);
        out << "P6\n" << kTargetWidth << ' ' << kTargetHeight << "\n255\n";
        for (const auto& c : pixels)
        {
            const auto r = static_cast<unsigned char>(std::clamp(c.r, 0.0F, 1.0F) * 255.0F + 0.5F);
            const auto g = static_cast<unsigned char>(std::clamp(c.g, 0.0F, 1.0F) * 255.0F + 0.5F);
            const auto b = static_cast<unsigned char>(std::clamp(c.b, 0.0F, 1.0F) * 255.0F + 0.5F);
            out.put(static_cast<char>(r));
            out.put(static_cast<char>(g));
            out.put(static_cast<char>(b));
        }
    }
}

int main(int argc, char** argv)
{
    const std::string outputDirectory = argc > 1 ? argv[1] : ".";
    const auto mvp = sr::Matrix<float, 4>::identity();
    const std::vector<std::size_t> indices{0, 1, 2, 0, 2, 3};

    auto base = makeNonUniformTexture();
    auto vertices = makeObliqueQuad();
    const auto target = makeTarget();

    // Forward + adjoint closure. Each step rebuilds the mip from the current
    // base and re-records the frame, so no stale state is reused.
    const auto evaluate = [&](std::vector<sr::Color>& texels,
                              std::vector<sr::Vertex>& mesh,
                              std::vector<sr::Color>& pixels)
    {
        const sr::MipTexture mip(kTextureWidth, kTextureHeight, texels);
        sr::TextureFitFrame frame = sr::drawTextureFit(
            mip, mesh, indices, mvp, kTargetWidth, kTargetHeight);
        pixels = frame.getPixels();

        std::vector<sr::Color> adjoint(pixels.size());
        for (std::size_t i = 0; i < pixels.size(); ++i)
            adjoint[i] = sr::Color{
                2.0F * (pixels[i].r - target[i].r),
                2.0F * (pixels[i].g - target[i].g),
                2.0F * (pixels[i].b - target[i].b),
                2.0F * (pixels[i].a - target[i].a)};

        return frame.backward(adjoint);
    };

    std::vector<sr::Color> before;
    evaluate(base, vertices, before);

    std::ofstream csv(outputDirectory + "/loss.csv");
    csv << "step,loss\n";

    std::vector<sr::Color> pixels;
    const auto gradient0 = evaluate(base, vertices, pixels);
    (void)gradient0;
    double currentLoss = lossOf(pixels, target);
    csv << 0 << ',' << currentLoss << '\n';

    const auto applyStep = [&](const sr::TextureFitGradient& gradient,
                               const double texelRate,
                               const double uvRate,
                               std::vector<sr::Color>& texels,
                               std::vector<sr::Vertex>& mesh)
    {
        for (std::size_t i = 0; i < texels.size(); ++i)
        {
            texels[i].r = static_cast<float>(texels[i].r - texelRate * gradient.baseTexels[i].r);
            texels[i].g = static_cast<float>(texels[i].g - texelRate * gradient.baseTexels[i].g);
            texels[i].b = static_cast<float>(texels[i].b - texelRate * gradient.baseTexels[i].b);
            texels[i].a = static_cast<float>(texels[i].a - texelRate * gradient.baseTexels[i].a);
        }
        for (std::size_t v = 0; v < mesh.size(); ++v)
        {
            mesh[v].texCoords[0].v[0] = static_cast<float>(
                mesh[v].texCoords[0].v[0] - uvRate * gradient.vertexUV[v].v[0]);
            mesh[v].texCoords[0].v[1] = static_cast<float>(
                mesh[v].texCoords[0].v[1] - uvRate * gradient.vertexUV[v].v[1]);
        }
    };

    const auto lossFor = [&](const std::vector<sr::Color>& texels, const std::vector<sr::Vertex>& mesh)
    {
        const sr::MipTexture mip(kTextureWidth, kTextureHeight, texels);
        return lossOf(sr::drawTextureFit(mip, mesh, indices, mvp, kTargetWidth, kTargetHeight).getPixels(),
                      target);
    };

    // Plain gradient descent with a backtracking line search on both parameter
    // blocks. The search keeps the fixed-target squared error strictly
    // decreasing, which also exercises the adjoint direction.
    constexpr int kSteps = 20;
    double texelRate = 0.5;
    double uvRate = 0.02;
    for (int step = 1; step <= kSteps; ++step)
    {
        const auto gradient = evaluate(base, vertices, pixels);

        double trialTexel = texelRate;
        double trialUv = uvRate;
        std::vector<sr::Color> trialTexels;
        std::vector<sr::Vertex> trialMesh;
        double trialLoss = currentLoss;
        for (int backtrack = 0; backtrack < 30; ++backtrack)
        {
            trialTexels = base;
            trialMesh = vertices;
            applyStep(gradient, trialTexel, trialUv, trialTexels, trialMesh);
            trialLoss = lossFor(trialTexels, trialMesh);
            if (trialLoss < currentLoss || backtrack == 29)
                break;
            trialTexel *= 0.5;
            trialUv *= 0.5;
        }

        base = std::move(trialTexels);
        vertices = std::move(trialMesh);
        currentLoss = trialLoss;
        csv << step << ',' << currentLoss << '\n';

        // Warm-start the next search from the accepted rate, mildly reduced.
        texelRate = trialTexel;
        uvRate = trialUv;
    }

    std::vector<sr::Color> after;
    evaluate(base, vertices, after);

    writePpm(outputDirectory + "/before.ppm", before);
    writePpm(outputDirectory + "/after.ppm", after);

    std::printf("texture_fit: initial loss %.6f, final loss %.6f\n",
                lossOf(before, target), lossOf(after, target));
    return 0;
}
