// Renders the same production scene twice through traceGrin: once with a
// uniform medium (k = 0, straight lines) and once with the exponential layer
// (bent lines).  Both images keep the original emitter and background.
//
// usage: grin-example <output-directory>

#include "minpt_grin.h"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace {

void writePPM(const std::string& path, int w, int h,
              const std::vector<V>& image) {
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", w, h);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            V c = image[(h - 1 - y) * w + (w - 1 - x)];
            unsigned char rgb[3];
            for (int i = 0; i < 3; ++i) {
                double v = std::pow(std::max(0.0, c[i]), 1.0 / 2.2);
                rgb[i] = (unsigned char)std::min(255.0, 255.0 * v + 0.5);
            }
            fwrite(rgb, 1, 3, f);
        }
    }
    fclose(f);
}

std::vector<V> render(Scene& scene, const GrinConfig& cfg, int w, int h,
                      int samples) {
    std::vector<V> image(w * h, V());
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            Rng rng(7 + 31 * y + x);
            V sum;
            for (int s = 0; s < samples; ++s) {
                V uv((x + rng.u()) / w, (y + rng.u()) / h, 0);
                sum = sum + traceGrin(scene, rng, uv, cfg, 8);
            }
            image[y * w + x] = sum / samples;
        }
    return image;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        fprintf(stderr, "usage: %s <output-directory>\n", argv[0]);
        return 2;
    }
    const std::string dir = argv[1];

    // The fixture lives next to this source tree; accept a few common
    // working directories so the example is runnable from the repo root or
    // from a build directory.
    const char* candidates[] = {"task_support/fixtures/scene.obj",
                                "../task_support/fixtures/scene.obj",
                                "fixtures/scene.obj"};
    std::string scenePath;
    for (const char* c : candidates) {
        FILE* probe = fopen(c, "rb");
        if (probe) {
            fclose(probe);
            scenePath = c;
            break;
        }
    }
    if (scenePath.empty()) {
        fprintf(stderr, "grin-example: cannot find scene.obj\n");
        return 2;
    }
    Scene scene;
    scene.load(scenePath, "", 0);
    scene.build();
    scene.E.initE("", V(0, 0, 0.5), V(0, 0, -3), V(0, 1, 0), 55, 3, 36, 1,
                  1.0);

    // The camera sits inside the layer.  With k > 0 the index grows with y so
    // the rays bend upward; with k = 0 the exact same code follows straight
    // lines through a uniform medium.
    const GrinConfig straight{0.0, 1.5, 1.0, 0.0, 8.0};
    const GrinConfig bent{0.0, 1.5, 1.0, 0.7, 8.0};

    const int w = 24, h = 24, samples = 6;
    std::vector<V> a = render(scene, straight, w, h, samples);
    std::vector<V> b = render(scene, bent, w, h, samples);

    writePPM(dir + "/straight.ppm", w, h, a);
    writePPM(dir + "/bent.ppm", w, h, b);

    int fgA = 0, bgA = 0, fgB = 0, bgB = 0;
    for (size_t i = 0; i < a.size(); ++i) {
        if (a[i].m() > 0) ++fgA; else ++bgA;
        if (b[i].m() > 0) ++fgB; else ++bgB;
    }
    printf("straight: foreground=%d background=%d\n", fgA, bgA);
    printf("bent: foreground=%d background=%d\n", fgB, bgB);
    return (fgA && bgA && fgB && bgB) ? 0 : 1;
}
