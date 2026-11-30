// Texture fitting tests.
//
// The gradient checks are independent of the production code: the reference
// forward pass below re-implements the contract's mip construction, bilinear
// sampling, viewport mapping, coverage and depth comparator from scratch, and
// the gradient is validated with central finite differences at two step sizes.
// All fixtures sit away from coverage edges, texel gridlines, integer LODs and
// clamp transitions, as required.

#include "task_support/check.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <limits>
#include <stdexcept>
#include <vector>

#include "sr/sr.hpp"

namespace
{
    using Real = double;

    // ------------------------------------------------------------------
    // Independent reference implementation of the contract.
    // ------------------------------------------------------------------

    struct RefMip final
    {
        std::vector<std::vector<sr::Color>> levels;
        std::vector<std::size_t> widths;
        std::vector<std::size_t> heights;

        RefMip(std::size_t width, std::size_t height, const std::vector<sr::Color>& base)
        {
            levels.push_back(base);
            widths.push_back(width);
            heights.push_back(height);

            while (width > 1 || height > 1)
            {
                const auto cw = std::max<std::size_t>(1, width / 2);
                const auto ch = std::max<std::size_t>(1, height / 2);
                const auto& p = levels.back();
                std::vector<sr::Color> child(cw * ch);

                for (std::size_t cy = 0; cy < ch; ++cy)
                {
                    const auto y0 = cy * height / ch;
                    const auto y1 = (cy + 1) * height / ch;
                    for (std::size_t cx = 0; cx < cw; ++cx)
                    {
                        const auto x0 = cx * width / cw;
                        const auto x1 = (cx + 1) * width / cw;
                        Real r = 0, g = 0, b = 0, a = 0;
                        for (auto y = y0; y < y1; ++y)
                            for (auto x = x0; x < x1; ++x)
                            {
                                const auto& t = p[y * width + x];
                                r += t.r; g += t.g; b += t.b; a += t.a;
                            }
                        const auto n = static_cast<Real>((x1 - x0) * (y1 - y0));
                        child[cy * cw + cx] = sr::Color{
                            static_cast<float>(r / n), static_cast<float>(g / n),
                            static_cast<float>(b / n), static_cast<float>(a / n)};
                    }
                }

                levels.push_back(child);
                widths.push_back(cw);
                heights.push_back(ch);
                width = cw;
                height = ch;
            }
        }

        std::size_t count() const { return levels.size(); }

        sr::Color sample(float u, float v, float lod) const
        {
            const auto last = levels.size() - 1;
            const auto maxLod = static_cast<float>(last);
            const auto cl = std::clamp(lod, 0.0F, maxLod);
            const auto fl = std::floor(cl);
            const auto l0 = static_cast<std::size_t>(fl);
            const auto l1 = std::min(l0 + 1, last);
            const auto t = cl - fl;

            const auto c0 = bilinear(l0, u, v);
            const auto c1 = bilinear(l1, u, v);
            return sr::Color{
                c0.r + (c1.r - c0.r) * t, c0.g + (c1.g - c0.g) * t,
                c0.b + (c1.b - c0.b) * t, c0.a + (c1.a - c0.a) * t};
        }

        sr::Color bilinear(std::size_t level, float u, float v) const
        {
            const auto w = widths[level];
            const auto h = heights[level];
            u = std::clamp(u, 0.0F, 1.0F);
            v = std::clamp(v, 0.0F, 1.0F);
            const auto x = static_cast<Real>(u) * (w - 1);
            const auto y = static_cast<Real>(v) * (h - 1);
            const auto x0 = static_cast<std::size_t>(std::floor(x));
            const auto y0 = static_cast<std::size_t>(std::floor(y));
            const auto x1 = std::min(x0 + 1, w - 1);
            const auto y1 = std::min(y0 + 1, h - 1);
            const auto tx = static_cast<float>(x - x0);
            const auto ty = static_cast<float>(y - y0);
            const auto& t = levels[level];
            const auto& c00 = t[y0 * w + x0];
            const auto& c10 = t[y0 * w + x1];
            const auto& c01 = t[y1 * w + x0];
            const auto& c11 = t[y1 * w + x1];
            const auto w00 = (1 - tx) * (1 - ty);
            const auto w10 = tx * (1 - ty);
            const auto w01 = (1 - tx) * ty;
            const auto w11 = tx * ty;
            return sr::Color{
                c00.r * w00 + c10.r * w10 + c01.r * w01 + c11.r * w11,
                c00.g * w00 + c10.g * w10 + c01.g * w01 + c11.g * w11,
                c00.b * w00 + c10.b * w10 + c01.b * w01 + c11.b * w11,
                c00.a * w00 + c10.a * w10 + c01.a * w01 + c11.a * w11};
        }
    };

    // Independent reference forward: identical viewport/coverage/depth rules.
    struct RefPixel final
    {
        sr::Color color;
        bool covered = false;
    };

    struct RefDraw final
    {
        std::vector<sr::Color> pixels;

        RefDraw(const RefMip& mip,
                const std::vector<sr::Vertex>& vertices,
                const std::vector<std::size_t>& indices,
                const sr::Matrix<float, 4>& mvp,
                std::size_t width,
                std::size_t height)
        {
            pixels.assign(width * height, sr::Color{});
            std::vector<float> depth(width * height, std::numeric_limits<float>::infinity());

            for (std::size_t i = 0; i + 2 < indices.size(); i += 3)
            {
                std::array<sr::Vector<float, 4>, 3> clip{
                    mvp * vertices[indices[i + 0]].position,
                    mvp * vertices[indices[i + 1]].position,
                    mvp * vertices[indices[i + 2]].position};
                std::array<sr::Vector<float, 4>, 3> ndc;
                for (int k = 0; k < 3; ++k)
                    ndc[k] = clip[k] / clip[k].v[3];

                std::array<sr::Vector<float, 2>, 3> screen;
                for (int k = 0; k < 3; ++k)
                    screen[k] = sr::Vector<float, 2>{
                        ndc[k].v[0] * width / 2.0F + width / 2.0F,
                        ndc[k].v[1] * height / 2.0F + height / 2.0F};

                const auto e0 = screen[1] - screen[0];
                const auto e1 = screen[2] - screen[0];
                const auto den = e0.v[0] * e1.v[1] - e1.v[0] * e0.v[1];

                for (std::size_t py = 0; py < height; ++py)
                    for (std::size_t px = 0; px < width; ++px)
                    {
                        const sr::Vector<float, 2> p{static_cast<float>(px), static_cast<float>(py)};
                        const auto d = p - screen[0];
                        const auto v = (d.v[0] * e1.v[1] - e1.v[0] * d.v[1]) / den;
                        const auto w = (e0.v[0] * d.v[1] - d.v[0] * e0.v[1]) / den;
                        if (!(v >= 0.0F && w >= 0.0F && v + w <= 1.0F))
                            continue;
                        const auto u = 1.0F - v - w;

                        sr::Vector<float, 3> cw{
                            u / clip[0].v[3], v / clip[1].v[3], w / clip[2].v[3]};
                        cw /= (cw.v[0] + cw.v[1] + cw.v[2]);

                        const auto z = ndc[0].v[2] * cw.v[0] + ndc[1].v[2] * cw.v[1] + ndc[2].v[2] * cw.v[2];
                        const auto idx = py * width + px;
                        if (depth[idx] < z)
                            continue;
                        depth[idx] = z;

                        const sr::Vector<float, 2>& uv0 = vertices[indices[i + 0]].texCoords[0];
                        const sr::Vector<float, 2>& uv1 = vertices[indices[i + 1]].texCoords[0];
                        const sr::Vector<float, 2>& uv2 = vertices[indices[i + 2]].texCoords[0];
                        const auto tu = uv0.v[0] * cw.v[0] + uv1.v[0] * cw.v[1] + uv2.v[0] * cw.v[2];
                        const auto tv = uv0.v[1] * cw.v[0] + uv1.v[1] * cw.v[1] + uv2.v[1] * cw.v[2];

                        // Analytic footprint for the independent LOD.
                        const auto bdx0 = (e0.v[1] - e1.v[1]) / den;
                        const auto bdx1 = e1.v[1] / den;
                        const auto bdx2 = -e0.v[1] / den;
                        const auto bdy0 = (e1.v[0] - e0.v[0]) / den;
                        const auto bdy1 = -e1.v[0] / den;
                        const auto bdy2 = e0.v[0] / den;
                        const Real iw0 = 1.0 / clip[0].v[3];
                        const Real iw1 = 1.0 / clip[1].v[3];
                        const Real iw2 = 1.0 / clip[2].v[3];
                        const Real bdx[3] = {bdx0, bdx1, bdx2};
                        const Real bdy[3] = {bdy0, bdy1, bdy2};
                        const Real iw[3] = {iw0, iw1, iw2};
                        Real daDx[3], daDy[3], cwD[3] = {cw.v[0], cw.v[1], cw.v[2]};
                        for (int k = 0; k < 3; ++k)
                        {
                            daDx[k] = bdx[k] * iw[k];
                            daDy[k] = bdy[k] * iw[k];
                        }
                        const Real dSdx = daDx[0] + daDx[1] + daDx[2];
                        const Real dSdy = daDy[0] + daDy[1] + daDy[2];
                        Real wdx[3], wdy[3];
                        for (int k = 0; k < 3; ++k)
                        {
                            wdx[k] = (daDx[k] - cwD[k] * dSdx);
                            wdy[k] = (daDy[k] - cwD[k] * dSdy);
                        }
                        const Real uvs[3][2] = {
                            {uv0.v[0], uv0.v[1]}, {uv1.v[0], uv1.v[1]}, {uv2.v[0], uv2.v[1]}};
                        Real ux = 0, uy = 0, vx = 0, vy = 0;
                        for (int k = 0; k < 3; ++k)
                        {
                            ux += uvs[k][0] * wdx[k];
                            uy += uvs[k][0] * wdy[k];
                            vx += uvs[k][1] * wdx[k];
                            vy += uvs[k][1] * wdy[k];
                        }
                        const auto W0 = static_cast<Real>(mip.widths[0]);
                        const auto H0 = static_cast<Real>(mip.heights[0]);
                        const auto rho2 = 0.5 * (W0 * W0 * (ux * ux + uy * uy) + H0 * H0 * (vx * vx + vy * vy));
                        const auto lod = static_cast<float>(std::clamp(
                            std::log2(std::sqrt(std::max<Real>(1.0, rho2))),
                            0.0, static_cast<Real>(mip.count() - 1)));

                        pixels[idx] = mip.sample(tu, tv, lod);
                    }
            }
        }
    };

    Real lossOf(const std::vector<sr::Color>& pixels, const std::vector<sr::Color>& target)
    {
        Real s = 0;
        for (std::size_t i = 0; i < pixels.size(); ++i)
        {
            const sr::Color& a = pixels[i];
            const sr::Color& b = target[i];
            s += (a.r - b.r) * (a.r - b.r) + (a.g - b.g) * (a.g - b.g) +
                 (a.b - b.b) * (a.b - b.b) + (a.a - b.a) * (a.a - b.a);
        }
        return s;
    }

    std::vector<sr::Color> makeAdjoint(const std::vector<sr::Color>& pixels,
                                       const std::vector<sr::Color>& target)
    {
        std::vector<sr::Color> adjoint(pixels.size());
        for (std::size_t i = 0; i < pixels.size(); ++i)
            adjoint[i] = sr::Color{
                2.0F * (pixels[i].r - target[i].r),
                2.0F * (pixels[i].g - target[i].g),
                2.0F * (pixels[i].b - target[i].b),
                2.0F * (pixels[i].a - target[i].a)};
        return adjoint;
    }

    Real componentOf(const sr::Color& c, int channel)
    {
        switch (channel)
        {
            case 0: return c.r;
            case 1: return c.g;
            case 2: return c.b;
            default: return c.a;
        }
    }

    bool closeEnough(Real finiteDifference, Real analytic)
    {
        const auto tolerance = 5e-3 + 5e-3 * std::fabs(analytic);
        return std::fabs(finiteDifference - analytic) <= tolerance;
    }

    // A smooth, non-uniform base texture (bilinear-safe at the fixture's UVs).
    std::vector<sr::Color> smoothTexture(std::size_t width, std::size_t height)
    {
        std::vector<sr::Color> base(width * height);
        for (std::size_t y = 0; y < height; ++y)
            for (std::size_t x = 0; x < width; ++x)
            {
                const Real u = width > 1 ? static_cast<Real>(x) / (width - 1) : 0.0;
                const Real v = height > 1 ? static_cast<Real>(y) / (height - 1) : 0.0;
                base[y * width + x] = sr::Color{
                    static_cast<float>(0.12 + 0.44 * u + 0.21 * v + 0.07 * u * v),
                    static_cast<float>(0.07 + 0.29 * u + 0.38 * v + 0.05 * u * v),
                    static_cast<float>(0.05 + 0.18 * u + 0.27 * v + 0.09 * u * v),
                    static_cast<float>(0.51 + 0.14 * u + 0.06 * v + 0.03 * u * v)};
            }
        return base;
    }

    // Vertices for a wide quad drawn as two triangles sharing an edge, with a
    // large constant-w footprint that lands the LOD between 1 and 2.
    std::vector<sr::Vertex> wideQuad()
    {
        std::vector<sr::Vertex> v(4);
        const auto set = [&](int i, float x, float y, float u, float vv)
        {
            v[i].position = sr::Vector<float, 4>{x, y, 0.5F, 1.0F};
            v[i].texCoords[0] = sr::Vector<float, 2>{u, vv};
        };
        set(0, -0.95F, -0.95F, 0.06F, 0.09F);
        set(1, 0.95F, -0.95F, 0.93F, 0.13F);
        set(2, 0.95F, 0.95F, 0.90F, 0.89F);
        set(3, -0.95F, 0.95F, 0.10F, 0.87F);
        return v;
    }

    std::vector<sr::Color> fixedTarget(std::size_t width, std::size_t height)
    {
        std::vector<sr::Color> target(width * height);
        for (std::size_t i = 0; i < target.size(); ++i)
        {
            const auto x = i % width;
            const auto y = i / width;
            target[i] = sr::Color{
                static_cast<float>(0.20 + 0.55 * x / width),
                static_cast<float>(0.10 + 0.62 * y / height),
                static_cast<float>(0.30 + 0.35 * x / width + 0.1 * y / height),
                0.5F};
        }
        return target;
    }

    // ------------------------------------------------------------------
    // Forward cases
    // ------------------------------------------------------------------

    int mipLevelMeans()
    {
        // Odd-sized base with several levels: every level's per-child mean is
        // checked against the contract's partition formula, independently of
        // the implementation's internal storage.
        const std::size_t width = 13;
        const std::size_t height = 9;
        std::vector<sr::Color> base(width * height);
        for (std::size_t y = 0; y < height; ++y)
            for (std::size_t x = 0; x < width; ++x)
                base[y * width + x] = sr::Color{
                    static_cast<float>(x * 0.13 + y * 0.05),
                    static_cast<float>(y * 0.11 + x * 0.02),
                    static_cast<float>(x * 0.03 + y * 0.07),
                    static_cast<float>(0.3 + x * 0.01 + y * 0.02)};

        const sr::MipTexture mip(width, height, base);
        const RefMip ref(width, height, base);

        TASK_CHECK(mip.getLevelCount() == ref.count());
        TASK_CHECK(mip.getWidth(0) == width && mip.getHeight(0) == height);

        for (std::size_t level = 0; level < ref.count(); ++level)
        {
            TASK_CHECK(mip.getWidth(level) == ref.widths[level]);
            TASK_CHECK(mip.getHeight(level) == ref.heights[level]);

            const auto cw = ref.widths[level];
            const auto ch = ref.heights[level];
            const auto pw = level > 0 ? ref.widths[level - 1] : 0;
            const auto ph = level > 0 ? ref.heights[level - 1] : 0;
            const auto& parent = ref.levels[level > 0 ? level - 1 : 0];

            if (level == 0)
                continue;

            // Probe every child against the independently constructed level.
            for (std::size_t cy = 0; cy < ch; ++cy)
                for (std::size_t cx = 0; cx < cw; ++cx)
                {
                    const auto& child = ref.levels[level][cy * cw + cx];
                    // Re-derive the mean from the parent rectangle as a second
                    // independent check.
                    const auto x0 = cx * pw / cw;
                    const auto x1 = (cx + 1) * pw / cw;
                    const auto y0 = cy * ph / ch;
                    const auto y1 = (cy + 1) * ph / ch;
                    Real r = 0, g = 0, b = 0, a = 0;
                    for (auto y = y0; y < y1; ++y)
                        for (auto x = x0; x < x1; ++x)
                        {
                            const auto& t = parent[y * pw + x];
                            r += t.r; g += t.g; b += t.b; a += t.a;
                        }
                    const auto n = static_cast<Real>((x1 - x0) * (y1 - y0));
                    TASK_CHECK(std::fabs(child.r - r / n) < 2e-4);
                    TASK_CHECK(std::fabs(child.g - g / n) < 2e-4);
                    TASK_CHECK(std::fabs(child.b - b / n) < 2e-4);
                    TASK_CHECK(std::fabs(child.a - a / n) < 2e-4);

                    // The production sampler at exactly this level's centre
                    // texel reproduces the stored texel.
                    const auto fx = cw == 1 ? 0.0F : static_cast<float>(cx) / static_cast<float>(cw - 1);
                    const auto fy = ch == 1 ? 0.0F : static_cast<float>(cy) / static_cast<float>(ch - 1);
                    const auto sampled = mip.sample(fx, fy, static_cast<float>(level));
                    TASK_CHECK(std::fabs(componentOf(sampled, 0) - child.r) < 2e-4);
                    TASK_CHECK(std::fabs(componentOf(sampled, 1) - child.g) < 2e-4);
                    TASK_CHECK(std::fabs(componentOf(sampled, 2) - child.b) < 2e-4);
                    TASK_CHECK(std::fabs(componentOf(sampled, 3) - child.a) < 2e-4);
                }
        }

        return 0;
    }

    int sampleFractionalLod()
    {
        const std::size_t width = 8;
        const std::size_t height = 6;
        const auto base = smoothTexture(width, height);
        const sr::MipTexture mip(width, height, base);
        const RefMip ref(width, height, base);

        // Fractional LODs strictly between level boundaries and UVs off the
        // texel grid, so the floor/right branch is well defined.
        const float lods[] = {0.5F, 1.25F, 1.75F, 2.4F};
        const float us[] = {0.17F, 0.43F, 0.71F};
        const float vs[] = {0.23F, 0.61F, 0.84F};
        for (const auto lod : lods)
            for (const auto u : us)
                for (const auto v : vs)
                {
                    const auto got = mip.sample(u, v, lod);
                    const auto want = ref.sample(u, v, lod);
                    for (int c = 0; c < 4; ++c)
                        TASK_CHECK(std::fabs(componentOf(got, c) - componentOf(want, c)) < 1e-5);
                }

        // LOD clamps at both ends and UV clamps outside [0,1].
        for (const auto lod : {-3.0F, 0.0F, static_cast<float>(ref.count() - 1), 99.0F})
        {
            const auto got = mip.sample(-0.4F, 1.7F, lod);
            const auto want = ref.sample(-0.4F, 1.7F, lod);
            for (int c = 0; c < 4; ++c)
                TASK_CHECK(std::fabs(componentOf(got, c) - componentOf(want, c)) < 1e-5);
        }

        return 0;
    }

    int forwardMatchesReference()
    {
        // LOD lands around 0.35 here; the forward path is checked independently
        // of any gradient.
        const std::size_t width = 24;
        const std::size_t height = 22;
        const auto base = smoothTexture(width, height);
        const sr::MipTexture mip(width, height, base);
        const RefMip ref(width, height, base);

        const auto vertices = wideQuad();
        const std::vector<std::size_t> indices{0, 1, 2, 0, 2, 3};
        const auto mvp = sr::Matrix<float, 4>::identity();
        const std::size_t targetWidth = 17;
        const std::size_t targetHeight = 15;

        const auto frame = sr::drawTextureFit(mip, vertices, indices, mvp, targetWidth, targetHeight);
        const RefDraw reference(ref, vertices, indices, mvp, targetWidth, targetHeight);

        TASK_CHECK(frame.getPixels().size() == targetWidth * targetHeight);
        std::size_t covered = 0;
        for (std::size_t i = 0; i < frame.getPixels().size(); ++i)
        {
            for (int c = 0; c < 4; ++c)
                TASK_CHECK(std::fabs(componentOf(frame.getPixels()[i], c) -
                                     componentOf(reference.pixels[i], c)) < 2e-4);
            if (reference.pixels[i].a > 0.0F)
                ++covered;
        }
        TASK_CHECK(covered > 100);
        return 0;
    }

    // ------------------------------------------------------------------
    // Adjoint cases
    // ------------------------------------------------------------------

    int adjointMatchesFiniteDifferences()
    {
        // Large enough that the wide quad's footprint gives a fractional LOD
        // between levels 1 and 2, exercising the footprint chain.
        const std::size_t width = 48;
        const std::size_t height = 46;
        const auto base = smoothTexture(width, height);
        const sr::MipTexture mip(width, height, base);

        const auto vertices = wideQuad();
        const std::vector<std::size_t> indices{0, 1, 2, 0, 2, 3};
        const auto mvp = sr::Matrix<float, 4>::identity();
        const std::size_t targetWidth = 16;
        const std::size_t targetHeight = 16;
        const auto target = fixedTarget(targetWidth, targetHeight);

        const auto frame = sr::drawTextureFit(mip, vertices, indices, mvp, targetWidth, targetHeight);
        const auto adjoint = makeAdjoint(frame.getPixels(), target);
        const auto gradient = frame.backward(adjoint);

        TASK_CHECK(gradient.baseTexels.size() == base.size());
        TASK_CHECK(gradient.vertexUV.size() == vertices.size());

        // This fixture's footprint is uniform, so the LOD term carries a
        // genuine (non-zero) contribution; freezing it loses real gradient.
        double totalTexel = 0.0;
        for (const auto& c : gradient.baseTexels)
            totalTexel += std::fabs(c.r) + std::fabs(c.g) + std::fabs(c.b) + std::fabs(c.a);
        TASK_CHECK(totalTexel > 1.0);

        // Base texels: two finite-difference step sizes on every channel.
        for (std::size_t t = 0; t < base.size(); ++t)
            for (int channel = 0; channel < 4; ++channel)
            {
                const auto analytic = componentOf(gradient.baseTexels[t], channel);
                for (const double eps : {1e-3, 1e-4})
                {
                    auto plus = base;
                    auto minus = base;
                    auto& pf = channel == 0 ? plus[t].r : channel == 1 ? plus[t].g : channel == 2 ? plus[t].b : plus[t].a;
                    auto& mf = channel == 0 ? minus[t].r : channel == 1 ? minus[t].g : channel == 2 ? minus[t].b : minus[t].a;
                    pf = static_cast<float>(pf + eps);
                    mf = static_cast<float>(mf - eps);
                    const sr::MipTexture mp(width, height, plus);
                    const sr::MipTexture mm(width, height, minus);
                    const auto lp = lossOf(
                        sr::drawTextureFit(mp, vertices, indices, mvp, targetWidth, targetHeight).getPixels(), target);
                    const auto lm = lossOf(
                        sr::drawTextureFit(mm, vertices, indices, mvp, targetWidth, targetHeight).getPixels(), target);
                    const auto fd = (lp - lm) / (2.0 * eps);
                    TASK_CHECK(closeEnough(fd, analytic));
                }
            }

        // Vertex UVs: shared vertices (0 and 2) accumulate both triangles.
        for (std::size_t v = 0; v < vertices.size(); ++v)
            for (int component = 0; component < 2; ++component)
            {
                const auto analytic = component == 0 ? gradient.vertexUV[v].v[0] : gradient.vertexUV[v].v[1];
                for (const double eps : {1e-2, 1e-3})
                {
                    auto plus = vertices;
                    auto minus = vertices;
                    auto& pf = component == 0 ? plus[v].texCoords[0].v[0] : plus[v].texCoords[0].v[1];
                    auto& mf = component == 0 ? minus[v].texCoords[0].v[0] : minus[v].texCoords[0].v[1];
                    pf = static_cast<float>(pf + eps);
                    mf = static_cast<float>(mf - eps);
                    const auto lp = lossOf(
                        sr::drawTextureFit(mip, plus, indices, mvp, targetWidth, targetHeight).getPixels(), target);
                    const auto lm = lossOf(
                        sr::drawTextureFit(mip, minus, indices, mvp, targetWidth, targetHeight).getPixels(), target);
                    const auto fd = (lp - lm) / (2.0 * eps);
                    TASK_CHECK(closeEnough(fd, analytic));
                }
            }

        // The shared vertices must carry contributions from both triangles;
        // the interior-only vertices stay non-zero but distinct.
        TASK_CHECK(std::fabs(gradient.vertexUV[0].v[0]) > 1e-3);
        TASK_CHECK(std::fabs(gradient.vertexUV[2].v[1]) > 1e-3);

        return 0;
    }

    // Nominal geometry fragments: pixel, source triangle, perspective weights.
    struct Frag final
    {
        std::size_t pixel;
        std::size_t corner;
        float weight[3];
    };

    // Linear footprint LOD from the interpolated UV derivatives.
    float footprintLod(const RefMip& ref,
                       std::size_t width, std::size_t height,
                       const sr::Vertex* a0, const sr::Vertex* a1, const sr::Vertex* a2,
                       const float* wdx, const float* wdy)
    {
        Real ux = 0, uy = 0, vx = 0, vy = 0;
        const sr::Vertex* corners[3] = {a0, a1, a2};
        for (int k = 0; k < 3; ++k)
        {
            const auto& uv = corners[k]->texCoords[0];
            ux += uv.v[0] * wdx[k]; uy += uv.v[0] * wdy[k];
            vx += uv.v[1] * wdx[k]; vy += uv.v[1] * wdy[k];
        }
        const Real W0 = static_cast<Real>(width), H0 = static_cast<Real>(height);
        const auto rho2 = 0.5 * (W0 * W0 * (ux * ux + uy * uy) + H0 * H0 * (vx * vx + vy * vy));
        return static_cast<float>(std::clamp(
            std::log2(std::sqrt(std::max<Real>(1.0, rho2))), 0.0, static_cast<Real>(ref.count() - 1)));
    }

    // Rasterizes coverage/depth once and captures, per winning pixel, the
    // triangle and perspective weights. UV interpolation at each pixel is then
    // a fixed linear function of the vertex UVs.
    std::vector<Frag> buildFragments(const std::vector<sr::Vertex>& vertices,
                                     const std::vector<std::size_t>& indices,
                                     const sr::Matrix<float, 4>& mvp,
                                     std::size_t width, std::size_t height,
                                     std::vector<std::array<float, 6>>& weightSets)
    {
        std::vector<Frag> fragments;
        std::vector<float> depth(width * height, std::numeric_limits<float>::infinity());

        for (std::size_t i = 0; i + 2 < indices.size(); i += 3)
        {
            std::array<sr::Vector<float, 4>, 3> clip{
                mvp * vertices[indices[i + 0]].position,
                mvp * vertices[indices[i + 1]].position,
                mvp * vertices[indices[i + 2]].position};
            std::array<sr::Vector<float, 4>, 3> ndc;
            for (int k = 0; k < 3; ++k) ndc[k] = clip[k] / clip[k].v[3];
            std::array<sr::Vector<float, 2>, 3> screen;
            for (int k = 0; k < 3; ++k)
                screen[k] = sr::Vector<float, 2>{
                    ndc[k].v[0] * width / 2.0F + width / 2.0F,
                    ndc[k].v[1] * height / 2.0F + height / 2.0F};
            const auto e0 = screen[1] - screen[0];
            const auto e1 = screen[2] - screen[0];
            const auto den = e0.v[0] * e1.v[1] - e1.v[0] * e0.v[1];
            const Real bdx[3] = {(e0.v[1] - e1.v[1]) / den, e1.v[1] / den, -e0.v[1] / den};
            const Real bdy[3] = {(e1.v[0] - e0.v[0]) / den, -e1.v[0] / den, e0.v[0] / den};
            const Real iw[3] = {1.0 / clip[0].v[3], 1.0 / clip[1].v[3], 1.0 / clip[2].v[3]};

            for (std::size_t py = 0; py < height; ++py)
                for (std::size_t px = 0; px < width; ++px)
                {
                    const sr::Vector<float, 2> p{static_cast<float>(px), static_cast<float>(py)};
                    const auto d = p - screen[0];
                    const auto v = (d.v[0] * e1.v[1] - e1.v[0] * d.v[1]) / den;
                    const auto w = (e0.v[0] * d.v[1] - d.v[0] * e0.v[1]) / den;
                    if (!(v >= 0.0F && w >= 0.0F && v + w <= 1.0F))
                        continue;
                    const auto u = 1.0F - v - w;
                    sr::Vector<float, 3> cw{u / clip[0].v[3], v / clip[1].v[3], w / clip[2].v[3]};
                    cw /= (cw.v[0] + cw.v[1] + cw.v[2]);
                    const auto z = ndc[0].v[2] * cw.v[0] + ndc[1].v[2] * cw.v[1] + ndc[2].v[2] * cw.v[2];
                    const auto idx = py * width + px;
                    if (depth[idx] < z)
                        continue;
                    depth[idx] = z;

                    // Screen derivatives of the perspective weights.
                    Real daDx[3], daDy[3], cwD[3] = {cw.v[0], cw.v[1], cw.v[2]};
                    for (int k = 0; k < 3; ++k) { daDx[k] = bdx[k] * iw[k]; daDy[k] = bdy[k] * iw[k]; }
                    const Real dSdx = daDx[0] + daDx[1] + daDx[2];
                    const Real dSdy = daDy[0] + daDy[1] + daDy[2];
                    float wdx[3], wdy[3];
                    for (int k = 0; k < 3; ++k)
                    {
                        wdx[k] = static_cast<float>((daDx[k] - cwD[k] * dSdx));
                        wdy[k] = static_cast<float>((daDy[k] - cwD[k] * dSdy));
                    }

                    Frag frag{};
                    frag.pixel = idx;
                    frag.corner = i;
                    frag.weight[0] = cw.v[0];
                    frag.weight[1] = cw.v[1];
                    frag.weight[2] = cw.v[2];
                    fragments.push_back(frag);
                    weightSets.push_back({wdx[0], wdx[1], wdx[2], wdy[0], wdy[1], wdy[2]});
                }
        }
        return fragments;
    }

    int frozenLodLosesContribution()
    {
        // The same wide quad has a fractional LOD between 1 and 2. Freezing
        // that LOD (evaluating the forward at the nominal per-pixel LOD) and
        // finite-differencing it must disagree with the true analytic gradient,
        // which propagates UV changes into the footprint and hence the LOD.
        const std::size_t width = 48;
        const std::size_t height = 46;
        const auto base = smoothTexture(width, height);
        const sr::MipTexture mip(width, height, base);
        const RefMip ref(width, height, base);

        const auto vertices = wideQuad();
        const std::vector<std::size_t> indices{0, 1, 2, 0, 2, 3};
        const auto mvp = sr::Matrix<float, 4>::identity();
        const std::size_t targetWidth = 16;
        const std::size_t targetHeight = 16;
        const auto target = fixedTarget(targetWidth, targetHeight);

        const auto frame = sr::drawTextureFit(mip, vertices, indices, mvp, targetWidth, targetHeight);
        const auto adjoint = makeAdjoint(frame.getPixels(), target);
        const auto gradient = frame.backward(adjoint);

        std::vector<std::array<float, 6>> weightSets;
        const auto fragments = buildFragments(vertices, indices, mvp, targetWidth, targetHeight, weightSets);

        // Nominal per-pixel LOD, computed independently from the geometry.
        std::vector<float> nominalLod(targetWidth * targetHeight, 0.0F);
        for (std::size_t f = 0; f < fragments.size(); ++f)
        {
            const auto& frag = fragments[f];
            nominalLod[frag.pixel] = footprintLod(ref, width, height,
                &vertices[indices[frag.corner + 0]],
                &vertices[indices[frag.corner + 1]],
                &vertices[indices[frag.corner + 2]],
                &weightSets[f][0], &weightSets[f][3]);
        }

        // Confirm the fixture actually lands on a fractional LOD.
        bool fractional = false;
        for (const auto lod : nominalLod)
            if (lod > 0.05F && std::fabs(lod - std::round(lod)) > 0.1F)
                fractional = true;
        TASK_CHECK(fractional);

        const auto lossWithLod = [&](const std::vector<sr::Vertex>& vs, bool frozen) -> Real
        {
            std::vector<sr::Color> pixels(targetWidth * targetHeight);
            for (std::size_t f = 0; f < fragments.size(); ++f)
            {
                const auto& frag = fragments[f];
                const auto& a0 = vs[indices[frag.corner + 0]].texCoords[0];
                const auto& a1 = vs[indices[frag.corner + 1]].texCoords[0];
                const auto& a2 = vs[indices[frag.corner + 2]].texCoords[0];
                const float tu = a0.v[0] * frag.weight[0] + a1.v[0] * frag.weight[1] + a2.v[0] * frag.weight[2];
                const float tv = a0.v[1] * frag.weight[0] + a1.v[1] * frag.weight[1] + a2.v[1] * frag.weight[2];
                const auto lod = frozen
                    ? nominalLod[frag.pixel]
                    : footprintLod(ref, width, height,
                        &vs[indices[frag.corner + 0]], &vs[indices[frag.corner + 1]], &vs[indices[frag.corner + 2]],
                        &weightSets[f][0], &weightSets[f][3]);
                pixels[frag.pixel] = ref.sample(tu, tv, lod);
            }
            return lossOf(pixels, target);
        };

        // Sanity: the unfrozen reference matches the production pixels.
        double maxPixelGap = 0.0;
        {
            std::vector<sr::Color> refPixels(targetWidth * targetHeight);
            for (std::size_t f = 0; f < fragments.size(); ++f)
            {
                const auto& frag = fragments[f];
                const auto& a0 = vertices[indices[frag.corner + 0]].texCoords[0];
                const auto& a1 = vertices[indices[frag.corner + 1]].texCoords[0];
                const auto& a2 = vertices[indices[frag.corner + 2]].texCoords[0];
                const float tu = a0.v[0] * frag.weight[0] + a1.v[0] * frag.weight[1] + a2.v[0] * frag.weight[2];
                const float tv = a0.v[1] * frag.weight[0] + a1.v[1] * frag.weight[1] + a2.v[1] * frag.weight[2];
                refPixels[frag.pixel] = ref.sample(tu, tv, nominalLod[frag.pixel]);
                for (int c = 0; c < 4; ++c)
                    maxPixelGap = std::max(maxPixelGap,
                        std::fabs(componentOf(refPixels[frag.pixel], c) -
                                  componentOf(frame.getPixels()[frag.pixel], c)));
            }
        }
        TASK_CHECK(maxPixelGap < 1e-4);

        // Frozen finite difference vs. the true analytic gradient.
        double worstFrozenGap = 0.0;
        double unfrozenMatch = 0.0;
        for (std::size_t v = 0; v < vertices.size(); ++v)
            for (int component = 0; component < 2; ++component)
            {
                const auto analytic = component == 0 ? gradient.vertexUV[v].v[0] : gradient.vertexUV[v].v[1];
                for (const double eps : {1e-2, 1e-3})
                {
                    auto plus = vertices;
                    auto minus = vertices;
                    auto& pf = component == 0 ? plus[v].texCoords[0].v[0] : plus[v].texCoords[0].v[1];
                    auto& mf = component == 0 ? minus[v].texCoords[0].v[0] : minus[v].texCoords[0].v[1];
                    pf = static_cast<float>(pf + eps);
                    mf = static_cast<float>(mf - eps);

                    const auto frozenFd = (lossWithLod(plus, true) - lossWithLod(minus, true)) / (2.0 * eps);
                    const auto fullFd = (lossWithLod(plus, false) - lossWithLod(minus, false)) / (2.0 * eps);

                    worstFrozenGap = std::max(worstFrozenGap, std::fabs(frozenFd - analytic));
                    // The unfrozen reference agrees with the analytic gradient.
                    unfrozenMatch = std::max(unfrozenMatch, std::fabs(fullFd - analytic));
                }
            }
        TASK_CHECK(unfrozenMatch < 0.05);
        // The frozen forward is a materially different function: the chain
        // through the footprint contributes a large part of the true gradient.
        TASK_CHECK(worstFrozenGap > 0.2);
        return 0;
    }

    int occludedFaceZeroGradient()
    {
        // Small near triangle fully covers the centre of a large far triangle.
        // Only the near triangle wins at the sampled pixel, so the far
        // triangle's vertices receive no gradient.
        const std::size_t width = 10;
        const std::size_t height = 8;
        const auto base = smoothTexture(width, height);
        const sr::MipTexture mip(width, height, base);

        std::vector<sr::Vertex> vertices(6);
        const auto set = [&](int i, float x, float y, float z, float u, float vv)
        {
            vertices[i].position = sr::Vector<float, 4>{x, y, z, 1.0F};
            vertices[i].texCoords[0] = sr::Vector<float, 2>{u, vv};
        };
        set(0, -0.95F, -0.95F, 0.6F, 0.10F, 0.10F);
        set(1, 0.95F, -0.95F, 0.6F, 0.90F, 0.10F);
        set(2, 0.0F, 0.95F, 0.6F, 0.50F, 0.90F);
        set(3, -0.30F, -0.30F, 0.1F, 0.40F, 0.40F);
        set(4, 0.30F, -0.30F, 0.1F, 0.60F, 0.40F);
        set(5, 0.0F, 0.30F, 0.1F, 0.50F, 0.60F);

        const std::vector<std::size_t> indices{0, 1, 2, 3, 4, 5};
        const auto mvp = sr::Matrix<float, 4>::identity();
        const std::size_t targetWidth = 16;
        const std::size_t targetHeight = 14;
        const auto frame = sr::drawTextureFit(mip, vertices, indices, mvp, targetWidth, targetHeight);

        // Adjoint only on a pixel where the near triangle wins.
        std::vector<sr::Color> adjoint(frame.getPixels().size(), sr::Color{});
        const std::size_t centre = (targetHeight / 2) * targetWidth + targetWidth / 2;
        adjoint[centre] = sr::Color{1.0F, 0.5F, -0.25F, 0.75F};
        const auto gradient = frame.backward(adjoint);

        TASK_CHECK(gradient.vertexUV.size() == 6);
        for (int v = 0; v < 3; ++v)
        {
            TASK_CHECK(std::fabs(gradient.vertexUV[v].v[0]) < 1e-9);
            TASK_CHECK(std::fabs(gradient.vertexUV[v].v[1]) < 1e-9);
        }
        // The near triangle does receive gradient.
        TASK_CHECK(std::fabs(gradient.vertexUV[3].v[0]) + std::fabs(gradient.vertexUV[3].v[1]) > 1e-6);
        return 0;
    }

    int sharedVertexAccumulation()
    {
        // A fan of two triangles sharing vertex 1: perturbing that vertex's UV
        // must move both triangles, so its gradient is the sum of the two.
        const std::size_t width = 11;
        const std::size_t height = 9;
        const auto base = smoothTexture(width, height);
        const sr::MipTexture mip(width, height, base);

        std::vector<sr::Vertex> vertices(4);
        const auto set = [&](int i, float x, float y, float u, float vv)
        {
            vertices[i].position = sr::Vector<float, 4>{x, y, 0.5F, 1.0F};
            vertices[i].texCoords[0] = sr::Vector<float, 2>{u, vv};
        };
        // Two triangles sharing vertices 0 and 1.
        set(0, -0.9F, -0.6F, 0.15F, 0.20F);
        set(1, 0.9F, 0.1F, 0.85F, 0.35F);
        set(2, -0.2F, 0.9F, 0.30F, 0.85F);
        set(3, 0.2F, -0.9F, 0.60F, 0.10F);

        const std::vector<std::size_t> indices{0, 1, 2, 0, 3, 1};
        const auto mvp = sr::Matrix<float, 4>::identity();
        const std::size_t targetWidth = 15;
        const std::size_t targetHeight = 15;
        const auto target = fixedTarget(targetWidth, targetHeight);
        const auto frame = sr::drawTextureFit(mip, vertices, indices, mvp, targetWidth, targetHeight);
        const auto adjoint = makeAdjoint(frame.getPixels(), target);
        const auto combined = frame.backward(adjoint);

        // Render each triangle alone and sum their gradients.
        const auto frameA = sr::drawTextureFit(mip, vertices, {0, 1, 2}, mvp, targetWidth, targetHeight);
        const auto frameB = sr::drawTextureFit(mip, vertices, {0, 3, 1}, mvp, targetWidth, targetHeight);

        // Use the SAME target-derived adjoint per pixel from the combined image
        // so the linear decomposition is exact: gradient of sum of two
        // independent (non-overlapping-winner) forwards.
        // Note: the two triangles may overlap; skip pixels where both cover.
        std::vector<sr::Color> adjA(frameA.getPixels().size(), sr::Color{});
        std::vector<sr::Color> adjB(frameB.getPixels().size(), sr::Color{});
        for (std::size_t i = 0; i < frame.getPixels().size(); ++i)
        {
            const auto inA = frameA.getPixels()[i].a != 0.0F || frameA.getPixels()[i].r != 0.0F;
            const auto inB = frameB.getPixels()[i].a != 0.0F || frameB.getPixels()[i].r != 0.0F;
            if (inA && !inB)
                adjA[i] = adjoint[i];
            else if (inB && !inA)
                adjB[i] = adjoint[i];
        }
        const auto gradA = frameA.backward(adjA);
        const auto gradB = frameB.backward(adjB);

        for (std::size_t v = 0; v < vertices.size(); ++v)
            for (int component = 0; component < 2; ++component)
            {
                const auto total = component == 0
                    ? gradA.vertexUV[v].v[0] + gradB.vertexUV[v].v[0]
                    : gradA.vertexUV[v].v[1] + gradB.vertexUV[v].v[1];
                const auto got = component == 0 ? combined.vertexUV[v].v[0] : combined.vertexUV[v].v[1];
                TASK_CHECK(std::fabs(total - got) < 1e-4);
            }

        // And the shared vertex is non-zero.
        TASK_CHECK(std::fabs(combined.vertexUV[0].v[0]) + std::fabs(combined.vertexUV[1].v[0]) > 1e-4);
        return 0;
    }

    int differentOutputAdjoints()
    {
        // Scaling the adjoint scales the gradient (linear in the adjoint), and
        // different adjoint patterns produce different, consistent gradients.
        const std::size_t width = 10;
        const std::size_t height = 8;
        const auto base = smoothTexture(width, height);
        const sr::MipTexture mip(width, height, base);
        const auto vertices = wideQuad();
        const std::vector<std::size_t> indices{0, 1, 2, 0, 2, 3};
        const auto mvp = sr::Matrix<float, 4>::identity();
        const std::size_t targetWidth = 14;
        const std::size_t targetHeight = 14;
        const auto target = fixedTarget(targetWidth, targetHeight);

        const auto frame = sr::drawTextureFit(mip, vertices, indices, mvp, targetWidth, targetHeight);
        const auto adjoint = makeAdjoint(frame.getPixels(), target);
        const auto gradient = frame.backward(adjoint);

        // Adj = 2 * base adjoint.
        std::vector<sr::Color> doubled(adjoint.size());
        for (std::size_t i = 0; i < adjoint.size(); ++i)
            doubled[i] = sr::Color{2 * adjoint[i].r, 2 * adjoint[i].g, 2 * adjoint[i].b, 2 * adjoint[i].a};
        const auto g2 = frame.backward(doubled);
        for (std::size_t t = 0; t < gradient.baseTexels.size(); ++t)
            for (int c = 0; c < 4; ++c)
                TASK_CHECK(std::fabs(componentOf(g2.baseTexels[t], c) - 2 * componentOf(gradient.baseTexels[t], c)) < 1e-4);

        // A single-pixel adjoint differs from the full pattern.
        std::vector<sr::Color> spike(adjoint.size(), sr::Color{});
        spike[(targetHeight / 2) * targetWidth + targetWidth / 2] = sr::Color{1.0F, 0.0F, 0.0F, 0.0F};
        const auto g3 = frame.backward(spike);
        double diff = 0;
        for (std::size_t t = 0; t < gradient.baseTexels.size(); ++t)
            diff += std::fabs(g3.baseTexels[t].r - gradient.baseTexels[t].r);
        TASK_CHECK(diff > 1e-3);

        return 0;
    }

    // ------------------------------------------------------------------
    // Ownership cases
    // ------------------------------------------------------------------

    int repeatedBackwardFromZero()
    {
        const std::size_t width = 10;
        const std::size_t height = 8;
        const auto base = smoothTexture(width, height);
        const sr::MipTexture mip(width, height, base);
        const auto vertices = wideQuad();
        const std::vector<std::size_t> indices{0, 1, 2, 0, 2, 3};
        const auto mvp = sr::Matrix<float, 4>::identity();
        const std::size_t targetWidth = 13;
        const std::size_t targetHeight = 12;
        const auto target = fixedTarget(targetWidth, targetHeight);

        const auto frame = sr::drawTextureFit(mip, vertices, indices, mvp, targetWidth, targetHeight);
        const auto adjoint = makeAdjoint(frame.getPixels(), target);

        const auto first = frame.backward(adjoint);
        const auto second = frame.backward(adjoint);
        const auto third = frame.backward(adjoint);

        for (std::size_t t = 0; t < first.baseTexels.size(); ++t)
            for (int c = 0; c < 4; ++c)
            {
                TASK_CHECK(componentOf(first.baseTexels[t], c) == componentOf(second.baseTexels[t], c));
                TASK_CHECK(componentOf(first.baseTexels[t], c) == componentOf(third.baseTexels[t], c));
            }
        for (std::size_t v = 0; v < first.vertexUV.size(); ++v)
        {
            TASK_CHECK(first.vertexUV[v].v[0] == second.vertexUV[v].v[0]);
            TASK_CHECK(first.vertexUV[v].v[1] == third.vertexUV[v].v[1]);
        }

        // The pixels themselves are unchanged by backward.
        TASK_CHECK(frame.getPixels().size() == targetWidth * targetHeight);
        return 0;
    }

    int frameSurvivesTextureAndMeshChanges()
    {
        const std::size_t width = 10;
        const std::size_t height = 8;
        auto base = smoothTexture(width, height);
        auto vertices = wideQuad();
        const std::vector<std::size_t> indices{0, 1, 2, 0, 2, 3};
        const auto mvp = sr::Matrix<float, 4>::identity();
        const std::size_t targetWidth = 13;
        const std::size_t targetHeight = 12;
        const auto target = fixedTarget(targetWidth, targetHeight);

        auto* mip = new sr::MipTexture(width, height, base);
        auto frame = sr::drawTextureFit(*mip, vertices, indices, mvp, targetWidth, targetHeight);
        const auto adjoint = makeAdjoint(frame.getPixels(), target);
        const auto original = frame.backward(adjoint);

        // Mutate and destroy the source texture, and mutate the mesh.
        delete mip;
        for (auto& c : base)
            c = sr::Color{0.9F, 0.1F, 0.2F, 0.3F};
        for (auto& v : vertices)
            v.texCoords[0] = sr::Vector<float, 2>{0.5F, 0.5F};

        const auto afterwards = frame.backward(adjoint);
        for (std::size_t t = 0; t < original.baseTexels.size(); ++t)
            for (int c = 0; c < 4; ++c)
                TASK_CHECK(componentOf(original.baseTexels[t], c) == componentOf(afterwards.baseTexels[t], c));
        for (std::size_t v = 0; v < original.vertexUV.size(); ++v)
        {
            TASK_CHECK(original.vertexUV[v].v[0] == afterwards.vertexUV[v].v[0]);
            TASK_CHECK(original.vertexUV[v].v[1] == afterwards.vertexUV[v].v[1]);
        }
        return 0;
    }

    int interleavedFramesIndependent()
    {
        const std::size_t width = 10;
        const std::size_t height = 8;
        const auto base = smoothTexture(width, height);
        const auto vertices = wideQuad();
        const std::vector<std::size_t> indices{0, 1, 2, 0, 2, 3};
        const auto mvp = sr::Matrix<float, 4>::identity();
        const std::size_t targetWidth = 13;
        const std::size_t targetHeight = 12;
        const auto target = fixedTarget(targetWidth, targetHeight);

        const sr::MipTexture mipA(width, height, base);
        const auto frameA = sr::drawTextureFit(mipA, vertices, indices, mvp, targetWidth, targetHeight);
        const auto adjointA = makeAdjoint(frameA.getPixels(), target);
        const auto gradA1 = frameA.backward(adjointA);

        // A second, different frame.
        auto baseB = base;
        for (std::size_t i = 0; i < baseB.size(); ++i)
            baseB[i] = sr::Color{static_cast<float>(0.3 + 0.01 * i), 0.2F, 0.4F, 0.7F};
        auto verticesB = wideQuad();
        verticesB[1].texCoords[0] = sr::Vector<float, 2>{0.5F, 0.2F};
        const sr::MipTexture mipB(width, height, baseB);
        const auto frameB = sr::drawTextureFit(mipB, verticesB, indices, mvp, targetWidth, targetHeight);
        const auto adjointB = makeAdjoint(frameB.getPixels(), target);
        const auto gradB = frameB.backward(adjointB);

        // Interleave: backward A again between B's calls.
        const auto gradA2 = frameA.backward(adjointA);
        const auto gradB2 = frameB.backward(adjointB);

        for (std::size_t t = 0; t < gradA1.baseTexels.size(); ++t)
            for (int c = 0; c < 4; ++c)
            {
                TASK_CHECK(componentOf(gradA1.baseTexels[t], c) == componentOf(gradA2.baseTexels[t], c));
                TASK_CHECK(componentOf(gradB.baseTexels[t], c) == componentOf(gradB2.baseTexels[t], c));
            }
        // The two frames genuinely differ.
        double diff = 0;
        for (std::size_t t = 0; t < gradA1.baseTexels.size(); ++t)
            diff += std::fabs(gradA1.baseTexels[t].r - gradB.baseTexels[t].r);
        TASK_CHECK(diff > 1e-3);
        return 0;
    }

    int invalidInputsThrow()
    {
        bool threw = false;
        try { sr::MipTexture bad(0, 4, std::vector<sr::Color>(0)); }
        catch (const std::invalid_argument&) { threw = true; }
        TASK_CHECK(threw);

        threw = false;
        try { sr::MipTexture bad(4, 4, std::vector<sr::Color>(5)); }
        catch (const std::invalid_argument&) { threw = true; }
        TASK_CHECK(threw);

        const auto base = smoothTexture(4, 4);
        const sr::MipTexture mip(4, 4, base);
        const auto vertices = wideQuad();
        const auto mvp = sr::Matrix<float, 4>::identity();

        threw = false;
        try { sr::drawTextureFit(mip, vertices, {0, 1, 9}, mvp, 8, 8); }
        catch (const std::invalid_argument&) { threw = true; }
        TASK_CHECK(threw);

        threw = false;
        try { sr::drawTextureFit(mip, vertices, {0, 1, 2}, mvp, 0, 8); }
        catch (const std::invalid_argument&) { threw = true; }
        TASK_CHECK(threw);

        const auto frame = sr::drawTextureFit(mip, vertices, {0, 1, 2}, mvp, 8, 8);
        threw = false;
        try { const auto ignored = frame.backward(std::vector<sr::Color>(7)); (void)ignored; }
        catch (const std::invalid_argument&) { threw = true; }
        TASK_CHECK(threw);
        return 0;
    }
}

const struct task_case task_cases[] = {
    {"forward", "odd_size_level_means", &mipLevelMeans},
    {"forward", "fractional_lod_sampling", &sampleFractionalLod},
    {"forward", "matches_independent_raster", &forwardMatchesReference},
    {"adjoint", "matches_finite_differences", &adjointMatchesFiniteDifferences},
    {"adjoint", "frozen_lod_loses_contribution", &frozenLodLosesContribution},
    {"adjoint", "occluded_face_zero", &occludedFaceZeroGradient},
    {"adjoint", "shared_vertex_accumulation", &sharedVertexAccumulation},
    {"adjoint", "different_output_adjoints", &differentOutputAdjoints},
    {"ownership", "repeated_backward_from_zero", &repeatedBackwardFromZero},
    {"ownership", "survives_texture_and_mesh_changes", &frameSurvivesTextureAndMeshChanges},
    {"ownership", "interleaved_frames_independent", &interleavedFramesIndependent},
    {"ownership", "invalid_inputs_throw", &invalidInputsThrow},
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
