/*
 * surface_sampling.cpp - Example: direct NURBS area-light sampling.
 *
 * A curved (arched) rational NURBS surface acts as an area light with a
 * rectangular hole in its parameter domain.  The production
 * nurb_sampling::Sampler supplies surface points, oriented unit normals
 * and the area measure pdf_area.  For every pixel of a planar receiver
 * screen we Monte-Carlo estimate the direct irradiance
 *
 *     E(x) = E[ L * cos(theta_l) cos(theta_r) / (dist^2 * pdf_area) ]
 *
 * using only the two [0,1) uniforms each sample requires.  Dividing the
 * cosine-over-squared-distance geometry term by the returned area density
 * makes the estimator unbiased for the surface-area measure.  The result
 * is tone-mapped to a non-constant P6 PPM at argv[1].  Everything is
 * generated in memory; only C++17, C and the standard library are used.
 */

#include "task_support/sampling.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <vector>

using namespace nurb_sampling;

namespace {

constexpr double kPi = 3.14159265358979323846;

struct V3 {
    double x, y, z;
};
V3 sub(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
double dot(V3 a, V3 b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

/* Deterministic Kronecker low-discrepancy uniforms (two streams). */
struct Ld {
    unsigned long long k = 0;
    double alpha;
    explicit Ld(double a) : alpha(a) {}
    double next() {
        ++k;
        double z = static_cast<double>(k) * alpha;
        return z - std::floor(z);
    }
};

/* Arched area light: quadratic in u (a circular-ish arch), linear in v,
 * all weights positive and finite. */
NurbSurface makeLight() {
    NurbSurface n{};
    n.numU = 3;
    n.numV = 2;
    n.orderU = 3;
    n.orderV = 2;
    AllocNurb(&n, nullptr, nullptr);
    n.kvU[0] = n.kvU[1] = n.kvU[2] = 0.0;
    n.kvU[3] = n.kvU[4] = n.kvU[5] = 1.0;
    n.kvV[0] = n.kvV[1] = 0.0;
    n.kvV[2] = n.kvV[3] = 1.0;
    const double w = std::cos(kPi / 6.0);
    /* Three arch stations in x/z, extruded along y for the two v rows. */
    const double xs[3] = {-2.0, 0.0, 2.0};
    const double zs[3] = {2.0, 3.2, 2.0};
    const double ws[3] = {1.0, w, 1.0};
    const double ys[2] = {-1.2, 1.2};
    for (long j = 0; j < 2; ++j)
        for (long i = 0; i < 3; ++i) {
            /* Premultiplied homogeneous coordinates as the model expects. */
            n.points[j][i] = Point4{xs[i] * ws[i], ys[j] * ws[i],
                                    zs[i] * ws[i], ws[i]};
        }
    return n;
}

uint8_t toByte(double v) {
    v = std::min(1.0, std::max(0.0, v));
    /* Simple gamma to keep mid-tones visible. */
    v = std::pow(v, 1.0 / 2.2);
    return static_cast<uint8_t>(std::lround(v * 255.0));
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: " << argv[0] << " output.ppm\n";
        return 2;
    }

    NurbSurface light = makeLight();
    /* Outer parameter rectangle and one disjoint interior hole. */
    std::vector<std::vector<UV>> rings = {
        {{0.0, 0.0}, {1.0, 0.0}, {1.0, 1.0}, {0.0, 1.0}},
        {{0.38, 0.38}, {0.62, 0.38}, {0.62, 0.62}, {0.38, 0.62}}};
    Sampler sampler(light, rings);
    FreeNurb(&light);  /* snapshots its own read-only distribution */

    const int W = 96, H = 72;
    /* Receiver lies on the side the oriented normal points toward: the
     * arch normal has +z, so the screen is placed above the light and
     * faces back down (-z). */
    const double screenZ = 5.0;
    const double xMin = -3.0, xMax = 3.0;
    const double yMin = -2.0, yMax = 2.0;
    const V3 screenNormal{0.0, 0.0, -1.0};
    const long samplesPerPixel = 64;
    const double radiance = 6.0;

    std::vector<uint8_t> pixels(static_cast<size_t>(W) * H * 3);

    for (int py = 0; py < H; ++py) {
        for (int px = 0; px < W; ++px) {
            double fx = (px + 0.5) / W;
            double fy = (py + 0.5) / H;
            V3 receiver{xMin + fx * (xMax - xMin),
                        yMax - fy * (yMax - yMin), screenZ};
            Ld ux(0.6180339887498948), uy(0.4142135623730951);
            double irradiance = 0.0;
            for (long s = 0; s < samplesPerPixel; ++s) {
                Sample sm = sampler.sample(ux.next(), uy.next());
                V3 lp{sm.point.x, sm.point.y, sm.point.z};
                V3 ln{sm.normal.x, sm.normal.y, sm.normal.z};
                V3 w = sub(lp, receiver);
                double d2 = dot(w, w);
                if (!(d2 > 1e-9)) continue;
                double d = std::sqrt(d2);
                V3 wn{w.x / d, w.y / d, w.z / d};
                double cosReceiver = dot(screenNormal, wn);
                V3 toReceiver{-wn.x, -wn.y, -wn.z};
                double cosLight = dot(ln, toReceiver);
                if (cosReceiver <= 0.0 || cosLight <= 0.0) continue;
                irradiance += radiance * cosReceiver * cosLight /
                              (d2 * sm.pdf_area);
            }
            irradiance /= static_cast<double>(samplesPerPixel);

            /* Tone map to a warm gradient that clearly varies in space. */
            double e = 1.0 - std::exp(-irradiance * 0.9);
            size_t idx = (static_cast<size_t>(py) * W + px) * 3;
            pixels[idx + 0] = toByte(e * 1.05);
            pixels[idx + 1] = toByte(e * 0.82);
            pixels[idx + 2] = toByte(e * 0.55 + 0.08 * (1.0 - e));
        }
    }

    std::ofstream out(argv[1], std::ios::binary);
    if (!out) {
        std::cerr << "cannot open " << argv[1] << "\n";
        return 2;
    }
    out << "P6\n" << W << " " << H << "\n255\n";
    out.write(reinterpret_cast<const char*>(pixels.data()),
              static_cast<std::streamsize>(pixels.size()));
    if (!out) {
        std::cerr << "write failed\n";
        return 2;
    }
    std::cout << "SURFACE_LIGHT_PPM width=" << W << " height=" << H
              << " samples_per_pixel=" << samplesPerPixel
              << " mass=" << sampler.mass() << " COMPLETE\n";
    return 0;
}
