/*
 * range_render.cpp - headless demo of the fixed 32-bit micro-gl 3D production
 * rasterizer.
 *
 * Draws a 640x480 triangle covered by an in-memory interleaved checker
 * texture through the CANVAS_OPT_32_BIT_FREE pipeline (the embedded default),
 * with perspective-correct UV interpolation and a 16-bit z buffer, and writes
 * a binary P6 PPM file to the path given on the command line
 * (default: range.ppm).
 *
 * Build (see task_support/run.sh):
 *   c++ -std=c++17 -O1 -Iinclude examples/range_render.cpp -o range-example
 *   ./range-example .task-build/range.ppm
 *
 * No windowing, no network and no dependencies beyond the C++17 standard
 * library and the bundled headers.
 */
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <vector>

#include <microgl/canvas.h>
#include <microgl/math/matrix_4x4.h>
#include <microgl/bitmaps/bitmap.h>
#include <microgl/pixel_coders/RGB888_PACKED_32.h>
#include <microgl/z_buffer.h>
#include <microgl/shaders/sampler_shader.h>
#include <microgl/samplers/texture.h>

using namespace microgl;

namespace {

using Coder = microgl::coder::RGB888_PACKED_32;
using Bmp = bitmap<Coder>;
using Canvas32 = canvas<Bmp, CANVAS_OPT_32_BIT_FREE>;

// Build a small in-memory checker bitmap; cellsX/cellsY split the texture into
// an interleaved two-color checkerboard.
Bmp makeCheckerTexture(int tw, int th, int cellsX, int cellsY) {
    Bmp tex(tw, th);
    const color_t light{236, 228, 198, 255};
    const color_t dark{26, 34, 92, 255};
    for (int y = 0; y < th; ++y) {
        for (int x = 0; x < tw; ++x) {
            int cx = (x * cellsX) / tw;
            int cy = (y * cellsY) / th;
            tex.writeColor(x, y, ((cx + cy) & 1) ? dark : light);
        }
    }
    return tex;
}

bool writeP6(const char *path, const Bmp &bmp, int w, int h) {
    FILE *f = std::fopen(path, "wb");
    if (!f) {
        std::fprintf(stderr, "range_render: cannot open '%s' for writing\n", path);
        return false;
    }
    std::fprintf(f, "P6\n%d %d\n255\n", w, h);
    std::vector<uint8_t> row(size_t(w) * 3);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            color_t c{};
            bmp.decode(x, y, c);
            row[size_t(x) * 3 + 0] = c.r;
            row[size_t(x) * 3 + 1] = c.g;
            row[size_t(x) * 3 + 2] = c.b;
        }
        if (std::fwrite(row.data(), 1, row.size(), f) != row.size()) {
            std::fclose(f);
            return false;
        }
    }
    if (std::fclose(f) != 0) return false;
    return true;
}

} // namespace

int main(int argc, char **argv) {
    const char *outPath = (argc > 1 && argv[1] && argv[1][0]) ? argv[1] : "range.ppm";

    constexpr int W = 640;
    constexpr int H = 480;

    Canvas32 canvas(W, H);
    z_buffer<16> zbuf(W, H);
    canvas.clear({8, 10, 22, 255});

    // 128x128 memory checker with 16x16 cells; Repeat sampling lets the UV
    // span below wrap to produce the dense interleaved pattern.
    Bmp textureBmp = makeCheckerTexture(128, 128, 16, 16);
    using Tex = sampling::texture<Bmp,
                                 sampling::texture_filter::NearestNeighboor,
                                 false,
                                 sampling::texture_wrap::Repeat,
                                 sampling::texture_wrap::Repeat>;
    Tex sampler(&textureBmp);

    using Shader = shading::sampler_shader<float, Tex>;
    Shader shader;
    shader.matrix.identity();
    shader.sampler = &sampler;

    // Full-frame triangle in clip space (w=1): (-1,-1),(1,-1),(0,1). The UVs
    // span 0..2 so the checker repeats across the face; perspective correction
    // is enabled (with w=1 here the weights reduce to screen affine, while the
    // same bounded contract handles varying w as exercised by the checks).
    Shader::vertex_attributes v0{}, v1{}, v2{};
    v0.point = vertex3<float>{-1.0f, -1.0f, 0.5f};
    v1.point = vertex3<float>{ 1.0f, -1.0f, 0.5f};
    v2.point = vertex3<float>{ 0.0f,  1.0f, 0.5f};
    v0.uv = vertex2<float>{0.0f, 0.0f};
    v1.uv = vertex2<float>{2.0f, 0.0f};
    v2.uv = vertex2<float>{0.0f, 2.0f};

    canvas.drawTriangle<blendmode::Normal, porterduff::None<>, false, true, true>(
        shader, W, H, v0, v1, v2, 255,
        microtess::triangles::face_culling::none, &zbuf);

    // Sanity report at the frame center and at a checker-covered sample.
    color_t center{};
    canvas.bitmapCanvas().decode(W / 2, H / 2, center);
    std::printf("range_render: 640x480 32-bit pipeline center=%u,%u,%u depth=%u\n",
                unsigned(center.r), unsigned(center.g), unsigned(center.b),
                unsigned(zbuf(W / 2, H / 2)));

    if (!writeP6(outPath, canvas.bitmapCanvas(), W, H)) return 1;
    std::printf("range_render: wrote P6 PPM '%s' (%d bytes payload)\n",
                outPath, W * H * 3 + 15);
    return 0;
}
