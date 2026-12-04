// GRIN preview example.
//
// Loads the production OBJ scene (the fixture emitter quad), drives the
// original pinhole camera through Obj::samp and renders the same camera
// rays twice with traceGrin:
//   straight.ppm : k = 0, a uniform medium (ordinary straight transport)
//   bent.ppm     : a stratified exponential medium that bends every ray
// Both images contain foreground (emitter hit) and background (missed
// rays) pixels, and the GRIN bending visibly shifts the emitter silhouette
// so the two images differ.
#include "minpt_scene.h"
#include "minpt_grin.h"
#include <cstdio>
#include <cmath>
#include <string>
#include <vector>

static void writePPM(const std::string& path, int w, int h,
                     const std::vector<V>& img) {
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) { perror(path.c_str()); std::exit(1); }
    std::fprintf(f, "P3\n%d %d\n255\n", w, h);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const V& c = img[y * w + x];
            auto enc = [](double v) {
                v = 1.0 - std::exp(-v);                 // simple tone map
                v = std::pow(std::max(0.0, v), 1.0 / 2.2);
                return int(std::min(255.0, v * 255.0 + 0.5));
            };
            std::fprintf(f, "%d %d %d\n", enc(c.x), enc(c.y), enc(c.z));
        }
    fclose(f);
}

int main(int argc, char** argv) {
    if (argc != 2) {
        std::fprintf(stderr, "usage: %s output_dir\n", argv[0]);
        return 1;
    }
    const std::string out = argv[1];
    const int W = 48, H = 48, spp = 8;

    Scene sc;
    sc.load("task_support/fixtures/scene.obj", "", 0);
    sc.build();
    // Same pinhole parameters as the baseline fixture invocation.
    sc.E.initE("", V(0, 0, 0), V(0, 0, -1), V(0, 1, 0), 60, 0, 0, 1,
               double(W) / H);

    // Uniform medium (k = 0): straight path tracing baseline.
    const GrinConfig straight{-1.5, 0.9, 1.0, 0.0, 8.0};
    // Exponential layer inside the same bounds: nTop = exp(0.2*2.4) < 4.
    const GrinConfig bent{-1.5, 0.9, 1.0, 0.2, 8.0};
    grinCheckConfig(straight, Eps);
    grinCheckConfig(bent, Eps);

    std::vector<V> a(W * H), b(W * H);
    for (int i = 0; i < W * H; ++i) {
        Rng rng(42 + i);
        for (int j = 0; j < spp; ++j) {
            V uv((i % W + rng.u()) / W, (i / W + rng.u()) / H, 0);
            a[i] = a[i] + traceGrin(sc, rng, uv, straight, 6) / spp;
            b[i] = b[i] + traceGrin(sc, rng, uv, bent, 6) / spp;
        }
    }

    auto coverage = [&](const std::vector<V>& img) {
        int fg = 0;
        for (const V& c : img) if (c.m() > 0) ++fg;
        return fg;
    };
    int fgA = coverage(a), fgB = coverage(b);
    int differing = 0;
    for (int i = 0; i < W * H; ++i)
        if (std::fabs(a[i].x - b[i].x) + std::fabs(a[i].y - b[i].y) +
            std::fabs(a[i].z - b[i].z) > 1e-6)
            ++differing;
    std::printf("straight foreground=%d background=%d\n", fgA, W*H - fgA);
    std::printf("bent     foreground=%d background=%d\n", fgB, W*H - fgB);
    std::printf("differing pixels=%d / %d\n", differing, W * H);
    if (fgA == 0 || fgB == 0 || fgA == W*H || fgB == W*H || differing == 0) {
        std::fprintf(stderr, "example sanity check failed\n");
        return 1;
    }

    writePPM(out + "/straight.ppm", W, H, a);
    writePPM(out + "/bent.ppm", W, H, b);
    std::puts("wrote straight.ppm and bent.ppm");
    return 0;
}
