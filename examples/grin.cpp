// GRIN preview example.
//
// Builds a small production scene (a textured foreground panel and an
// emissive background), then renders it twice through the same camera and
// materials:
//   straight.ppm : k = 0, i.e. a uniform medium (ordinary straight rays),
//   bent.ppm     : a stratified exponential GRIN layer that bends the rays.
// Both images contain foreground and background and differ visibly because
// the index gradient displaces the panel through continuous refraction.
//
// Usage: grin-example <output_directory>
#include "minpt_scene.h"
#include "minpt_grin.h"

#include <cstdio>
#include <string>

namespace {

// Appends one triangle (with texture coordinates) to an object.
void tri(Scene& sc, int oi, V a, V b, V c, V ta, V tb, V tc) {
    Ind ia, ib, ic;
    ia.p = (int)sc.G.ps.size(); sc.G.ps.push_back(a);
    ib.p = (int)sc.G.ps.size(); sc.G.ps.push_back(b);
    ic.p = (int)sc.G.ps.size(); sc.G.ps.push_back(c);
    ia.t = (int)sc.G.ts.size(); sc.G.ts.push_back(ta);
    ib.t = (int)sc.G.ts.size(); sc.G.ts.push_back(tb);
    ic.t = (int)sc.G.ts.size(); sc.G.ts.push_back(tc);
    auto& fs = sc.os[oi].fs;
    fs.push_back(ia); fs.push_back(ib); fs.push_back(ic);
}

Scene buildScene() {
    Scene sc;
    // Reserve so the Mat*/Obj* references handed to objects are never
    // invalidated by vector reallocation while the scene is assembled.
    sc.ms.reserve(8);
    sc.os.reserve(8);

    // Foreground panel split into two emissive bands. Direct camera rays hit
    // one band or the other; the GRIN bend shifts which band a pixel sees, so
    // straight and bent images differ while both contain foreground color.
    sc.ms.push_back(Mat());
    Mat& red = sc.ms.back();
    red.t = T::AreaL; red.Ke = V(0.9, 0.15, 0.12);
    sc.os.push_back(Obj());
    sc.os.back().t = T::AreaL; sc.os.back().M = &red;
    int redObj = (int)sc.os.size() - 1;
    tri(sc, redObj,
        V(2, -3, -2), V(2, -3, 2), V(2, 0, 2),
        V(0, 0, 0), V(1, 0, 0), V(1, 1, 0));
    tri(sc, redObj,
        V(2, -3, -2), V(2, 0, 2), V(2, 0, -2),
        V(0, 0, 0), V(1, 1, 0), V(0, 1, 0));

    sc.ms.push_back(Mat());
    Mat& blue = sc.ms.back();
    blue.t = T::AreaL; blue.Ke = V(0.2, 0.35, 0.95);
    sc.os.push_back(Obj());
    sc.os.back().t = T::AreaL; sc.os.back().M = &blue;
    int blueObj = (int)sc.os.size() - 1;
    tri(sc, blueObj,
        V(2, 0, -2), V(2, 0, 2), V(2, 3, 2),
        V(0, 0, 0), V(1, 0, 0), V(1, 1, 0));
    tri(sc, blueObj,
        V(2, 0, -2), V(2, 3, 2), V(2, 3, -2),
        V(0, 0, 0), V(1, 1, 0), V(0, 1, 0));

    // Background emissive wall guarantees non-black background pixels too.
    sc.ms.push_back(Mat());
    Mat& glow = sc.ms.back();
    glow.t = T::AreaL; glow.Ke = V(0.55, 0.7, 0.95);
    sc.os.push_back(Obj());
    sc.os.back().t = T::AreaL; sc.os.back().M = &glow;
    int lightObj = (int)sc.os.size() - 1;
    tri(sc, lightObj,
        V(8, -6, -6), V(8, -6, 6), V(8, 6, 6),
        V(0, 0, 0), V(1, 0, 0), V(1, 1, 0));
    tri(sc, lightObj,
        V(8, -6, -6), V(8, 6, 6), V(8, 6, -6),
        V(0, 0, 0), V(1, 1, 0), V(0, 1, 0));

    // Pinhole camera looking along +x; center pixel shoots along +x.
    sc.E.E.p = V(0, 0, 0);
    sc.E.E.w = V(-1, 0, 0);
    sc.E.E.v = V(0, 1, 0);
    sc.E.E.u = cross(sc.E.E.v, sc.E.E.w);
    sc.E.E.tf = 1.0;
    sc.E.E.a = 1.0;
    sc.build();
    return sc;
}

void writePfm(const string& path, const vector<V>& img, int w, int h) {
    FILE* f = fopen(path.c_str(), "wb");
    fprintf(f, "PF\n%d %d\n-1\n", w, h);
    vector<float> d((size_t)w * h * 3);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            for (int i = 0; i < 3; ++i)
                d[3 * (y * w + x) + i] = float(img[(h - 1 - y) * w + (w - 1 - x)][i]);
    fwrite(d.data(), 4, d.size(), f);
    fclose(f);
}

vector<V> render(Scene& sc, const GrinConfig& cfg, int w, int h, int spp,
                 int maxBounces) {
    vector<V> img((size_t)w * h, V());
    for (int i = 0; i < w * h; ++i) {
        Rng rn(42 + i);
        for (int j = 0; j < spp; ++j) {
            V uv((i % w + rn.u()) / w, (i / w + rn.u()) / h, 0);
            img[i] = img[i] + traceGrin(sc, rn, uv, cfg, maxBounces) / spp;
        }
    }
    return img;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        fprintf(stderr, "usage: %s <output_directory>\n", argv[0]);
        return 1;
    }
    const string out = argv[1];
    const int w = 32, h = 32, spp = 8, bounces = 4;

    // Uniform medium: straight rays, reference appearance of the panel.
    {
        Scene sc = buildScene();
        GrinConfig straight{-2, 3, 1.0, 0.0, 12.0};  // k = 0.
        vector<V> img = render(sc, straight, w, h, spp, bounces);
        writePfm(out + "/straight.ppm", img, w, h);
        V c = img[(h / 2) * w + w / 2];
        printf("straight center=(%.4f,%.4f,%.4f)\n", c.x, c.y, c.z);
    }

    // Graded layer: rays bend, shifting where the panel is seen.
    {
        Scene sc = buildScene();
        GrinConfig bent{-2, 3, 1.0, 0.25, 12.0};  // k > 0: rays curve upward.
        vector<V> img = render(sc, bent, w, h, spp, bounces);
        writePfm(out + "/bent.ppm", img, w, h);
        V c = img[(h / 2) * w + w / 2];
        printf("bent center=(%.4f,%.4f,%.4f)\n", c.x, c.y, c.z);
    }
    return 0;
}
