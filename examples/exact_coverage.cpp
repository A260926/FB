// Exact Bezier coverage example.
//
// Renders a curved blob with a curved hole using rasterizer_bezier_exact
// and the render_bezier_exact adapter, then writes a binary P6 PPM.
// Usage: exact_coverage <output.ppm>

#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <vector>

#include "agg_rasterizer_bezier_exact.h"
#include "agg_pixfmt_rgb.h"
#include "agg_renderer_base.h"
#include "agg_color_rgba.h"

using namespace agg;

namespace
{
    void add_circle(path_storage& p, double cx, double cy, double r,
                    bool reverse)
    {
        const double k = 0.5522847498307936 * r;
        if(!reverse)
        {
            p.move_to(cx + r, cy);
            p.curve4(cx + r, cy + k, cx + k, cy + r, cx, cy + r);
            p.curve4(cx - k, cy + r, cx - r, cy + k, cx - r, cy);
            p.curve4(cx - r, cy - k, cx - k, cy - r, cx, cy - r);
            p.curve4(cx + k, cy - r, cx + r, cy - k, cx + r, cy);
        }
        else
        {
            p.move_to(cx + r, cy);
            p.curve4(cx + r, cy - k, cx + k, cy - r, cx, cy - r);
            p.curve4(cx - k, cy - r, cx - r, cy - k, cx - r, cy);
            p.curve4(cx - r, cy + k, cx - k, cy + r, cx, cy + r);
            p.curve4(cx + k, cy + r, cx + r, cy + k, cx + r, cy);
        }
        p.close_polygon();
    }
}

int main(int argc, char** argv)
{
    if(argc != 2)
    {
        std::fprintf(stderr, "usage: %s <output.ppm>\n", argv[0]);
        return 2;
    }

    const int width = 160;
    const int height = 120;
    std::vector<unsigned char> pixels(std::size_t(width) * height * 3, 255);

    rendering_buffer rb(pixels.data(), width, height, width * 3);
    pixfmt_rgb24 pixf(rb);
    renderer_base<pixfmt_rgb24> ren(pixf);

    // Outer curved blob: a circle, plus an inner curved hole.
    path_storage path;
    add_circle(path, 60.0, 60.0, 40.0, false);

    // A second, disjoint filled contour (a closed cubic loop) to exercise
    // multiple independent contours in one snapshot.
    path.move_to(138.0, 30.0);
    path.curve4(155.0, 55.0, 150.0, 85.0, 130.0, 88.0);
    path.curve4(112.0, 90.0, 118.0, 40.0, 138.0, 30.0);
    path.close_polygon();

    // Curved hole nested inside the big circle.  Even-odd makes its
    // direction irrelevant, but reverse orientation keeps nonzero
    // consistent too.
    add_circle(path, 62.0, 62.0, 14.0, true);

    rasterizer_bezier_exact ras;
    ras.add_path(path);
    ras.filling_rule(fill_even_odd);

    render_bezier_exact(ras, ren, rgba8(24, 96, 200), rect_i(0, 0, width, height));

    // A second pass with a translucent warm colour, clipped by renderer_base,
    // to show the adapter cooperates with the existing clip box.
    ren.clip_box(width / 2, height / 2, width - 1, height - 1);
    render_bezier_exact(ras, ren, rgba8(255, 170, 40), rect_i(0, 0, width, height));

    FILE* f = std::fopen(argv[1], "wb");
    if(!f)
    {
        std::fprintf(stderr, "cannot open %s\n", argv[1]);
        return 1;
    }
    std::fprintf(f, "P6\n%d %d\n255\n", width, height);
    if(std::fwrite(pixels.data(), 1, pixels.size(), f) != pixels.size() ||
       std::fclose(f) != 0)
    {
        std::fprintf(stderr, "write failed\n");
        return 1;
    }

    // Sanity report: the image must contain both background and filled
    // pixels (it is a non-empty render).
    unsigned non_white = 0;
    for(std::size_t i = 0; i < pixels.size(); i += 3)
    {
        if(pixels[i] != 255 || pixels[i + 1] != 255 || pixels[i + 2] != 255)
            ++non_white;
    }
    std::printf("wrote %s (%dx%d), %u non-white pixels\n",
                argv[1], width, height, non_white);
    return 0;
}
