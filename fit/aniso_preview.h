// Headless preview: a material grid whose columns sweep either the brushed
// tangent direction or the view azimuth. Linear radiance is kept until the
// final display conversion in writePPM().
//
// Bands (rows), all sharing the same rect light in the material frame:
//   0: (0.2, 0.8), tangent rotation sweeps the full circle, fixed oblique view
//   1: (0.2, 0.8), fixed tangent, view azimuth sweeps the full circle
//      (crosses every quadrant boundary)
//   2: (0.2, 0.8), exact normal view (mu = 1): the band must be flat because
//      phi is meaningless head-on (verified at a table knot)
//   3: (0.5, 0.5) equal widths, view azimuth sweeps
//   4: swapped (0.8, 0.2) with the tangent pre-rotated 90 degrees: the
//      world-space result must match band 0 exactly
#ifndef ANISO_PREVIEW_H
#define ANISO_PREVIEW_H

#include <vector>
#include <string>
#include <cmath>
#include <fstream>
#include <glm/glm.hpp>
#include "aniso_table.h"
#include "aniso_area.h"

namespace aniso {

static const int PREVIEW_W = 128;
static const int PREVIEW_BANDS = 5;
static const int PREVIEW_BAND_H = 24;
static const int PREVIEW_H = PREVIEW_BANDS * PREVIEW_BAND_H;

struct MaterialGrid
{
    int width;
    int height;
    std::vector<float> linear; // width*height linear radiance values

    MaterialGrid() : width(PREVIEW_W), height(PREVIEW_H),
                     linear(size_t(PREVIEW_W) * PREVIEW_H, 0.0f) {}

    float at(int x, int band) const
    {
        return linear[size_t(band * PREVIEW_BAND_H) * PREVIEW_W + x];
    }
    void set(int x, int band, float v)
    {
        for (int r = 0; r < PREVIEW_BAND_H; ++r)
            linear[size_t(band * PREVIEW_BAND_H + r) * PREVIEW_W + x] = v;
    }
};

// Right-handed frame rotated about N by angle beta (N stays fixed).
inline void rotatedFrame(float beta, vec3& T, vec3& B, const vec3& N)
{
    T = rotZ(beta) * vec3(1.0f, 0.0f, 0.0f);
    B = rotZ(beta) * vec3(0.0f, 1.0f, 0.0f);
    (void)N;
}

inline MaterialGrid renderMaterialGrid(const AnisoTable& t)
{
    MaterialGrid grid;

    // Rect light, material-frame coordinates: center and half extents.
    const vec3 center(3.0f, 2.0f, 4.0f);
    const vec3 ex(2.5f, 0.0f, 0.0f);
    const vec3 ey(0.0f, 2.5f, 0.0f);
    vec3 points[4];
    points[0] = center - ex - ey;
    points[1] = center + ex - ey;
    points[2] = center + ex + ey;
    points[3] = center - ex + ey;

    const vec3 N(0.0f, 0.0f, 1.0f);
    const float muOblique = 0.6f;
    const float sOblique = std::sqrt(1.0f - muOblique * muOblique);
    const vec3 Voblique(sOblique * std::cos(0.3f), sOblique * std::sin(0.3f), muOblique);

    for (int x = 0; x < PREVIEW_W; ++x)
    {
        const float angle = 2.0f * PI * x / (PREVIEW_W - 1);

        // band 0: tangent sweeps, fixed view
        {
            vec3 T, B;
            rotatedFrame(angle, T, B, N);
            grid.set(x, 0, ltcRectShade(t, 0.2f, 0.8f, T, B, N,
                                        vec3(0.0f), Voblique, points));
        }
        // band 1: view azimuth sweeps, tangent fixed
        {
            const vec3 V(sOblique * std::cos(angle), sOblique * std::sin(angle), muOblique);
            grid.set(x, 1, ltcRectShade(t, 0.2f, 0.8f,
                                        vec3(1, 0, 0), vec3(0, 1, 0), N,
                                        vec3(0.0f), V, points));
        }
        // band 2: exact normal view (mu = 1): phi is meaningless, so the
        // whole band must be one flat value (demonstrated at a table knot,
        // where every phi cell stores the same density by construction)
        {
            const vec3 V(0.0f, 0.0f, 1.0f);
            grid.set(x, 2, ltcRectShade(t, 0.2f, 0.8f,
                                        vec3(1, 0, 0), vec3(0, 1, 0), N,
                                        vec3(0.0f), V, points));
        }
        // band 3: equal widths, view azimuth sweeps
        {
            const vec3 V(sOblique * std::cos(angle), sOblique * std::sin(angle), muOblique);
            grid.set(x, 3, ltcRectShade(t, 0.5f, 0.5f,
                                        vec3(1, 0, 0), vec3(0, 1, 0), N,
                                        vec3(0.0f), V, points));
        }
        // band 4: swapped widths and a 90 degree pre-rotation of the frame
        {
            vec3 T, B;
            rotatedFrame(angle + 0.5f * PI, T, B, N);
            grid.set(x, 4, ltcRectShade(t, 0.8f, 0.2f, T, B, N,
                                        vec3(0.0f), Voblique, points));
        }
    }
    return grid;
}

// Binary PPM (P6). Linear values are display-converted here (normalization +
// gamma 2.2); everything upstream stays linear.
inline bool writePPM(const MaterialGrid& grid, const std::string& path,
                     float* usedScale = 0)
{
    float maxv = 1e-8f;
    for (size_t i = 0; i < grid.linear.size(); ++i)
        maxv = std::max(maxv, grid.linear[i]);
    const float scale = 1.0f / maxv;
    if (usedScale) *usedScale = scale;

    std::ofstream f(path.c_str(), std::ios::binary);
    if (!f)
        return false;
    f << "P6\n" << grid.width << " " << grid.height << "\n255\n";
    std::vector<unsigned char> rgb(size_t(grid.width) * grid.height * 3);
    for (size_t i = 0; i < grid.linear.size(); ++i)
    {
        float v = clampf(grid.linear[i] * scale, 0.0f, 1.0f);
        v = std::pow(v, 1.0f / 2.2f);
        const unsigned char g = (unsigned char)std::lround(v * 255.0f);
        rgb[3 * i + 0] = g;
        rgb[3 * i + 1] = g;
        rgb[3 * i + 2] = g;
    }
    f.write(reinterpret_cast<const char*>(&rgb[0]),
            std::streamsize(rgb.size()));
    return bool(f);
}

} // namespace aniso

#endif
