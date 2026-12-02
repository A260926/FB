//----------------------------------------------------------------------------
// Anti-Grain Geometry - Exact Bezier coverage rasterizer
//
// Analytic (non-sampled) coverage of filled contours defined by the original
// line / quadratic / cubic Bezier commands of an agg::path_storage.
//
// The implementation integrates the closed polynomial boundary analytically:
// area(interior of contour K intersected with an integer pixel box) is
// obtained from Green's theorem with the clamped antiderivative of the pixel
// indicator.  No finite super-sampling and no flattening of the curves is used.
//----------------------------------------------------------------------------

#ifndef AGG_RASTERIZER_BEZIER_EXACT_INCLUDED
#define AGG_RASTERIZER_BEZIER_EXACT_INCLUDED

#include <cmath>
#include <cstddef>
#include <vector>

#include "agg_basics.h"
#include "agg_path_storage.h"

namespace agg
{

    //--------------------------------------------------bezier_exact_segment
    // A single boundary piece stored as a polynomial in its parameter t:
    //   x(t) = x[0] + x[1]*t + x[2]*t^2 + x[3]*t^3
    //   y(t) = y[0] + y[1]*t + y[2]*t^2 + y[3]*t^3
    // degree is the degree of the original command (1, 2 or 3); trailing
    // coefficients are zero when the curve degenerates.
    struct bezier_exact_segment
    {
        unsigned degree;
        double   x[4];
        double   y[4];
        double   ex;     // exact end point (not reconstructed from x[0..3])
        double   ey;
        double   minx;
        double   miny;
        double   maxx;
        double   maxy;
    };

    //--------------------------------------------------bezier_exact_contour
    // A simple closed contour: the segments include the implicit closing
    // line back to the start point.
    struct bezier_exact_contour
    {
        std::vector<bezier_exact_segment> segments;
        double signed_area;  // Green integral of x dy, CCW is positive
        double minx;
        double miny;
        double maxx;
        double maxy;
    };

    //--------------------------------------------rasterizer_bezier_exact
    // Stores snapshots of paths and answers exact per-pixel coverage queries.
    class rasterizer_bezier_exact
    {
    public:
        rasterizer_bezier_exact();

        // Remove all stored geometry, keep the current filling rule.
        void reset();

        // Only fill_non_zero and fill_even_odd are accepted.
        void filling_rule(filling_rule_e rule);

        // Append a snapshot of the path selected by path_id (the path runs
        // from path_id up to the next path_cmd_stop).  The source path is
        // only read, never referenced afterwards.
        void add_path(path_storage& path, unsigned path_id = 0);

        // Row-major [x1,x2) x [y1,y2) coverage values in [0,1].
        std::vector<double> coverage(const rect_i& box) const;

    private:
        filling_rule_e                    m_filling_rule;
        std::vector<bezier_exact_contour> m_contours;
    };


    //----------------------------------------------render_bezier_exact
    // Convert the analytic coverage of a rectangle to 8-bit covers and hand
    // them to the existing renderer_base::blend_pixel.  Clamping, cover
    // conversion and clipping are all delegated exactly as requested.
    template<class Renderer>
    void render_bezier_exact(const rasterizer_bezier_exact& ras,
                             Renderer& ren,
                             const typename Renderer::color_type& color,
                             const rect_i& box)
    {
        const int w = box.x2 - box.x1;
        if(w <= 0 || box.y2 <= box.y1) return;

        std::vector<double> area = ras.coverage(box);
        for(int y = box.y1; y < box.y2; ++y)
        {
            const std::size_t row =
                std::size_t(y - box.y1) * std::size_t(w);
            for(int x = box.x1; x < box.x2; ++x)
            {
                double a = area[row + std::size_t(x - box.x1)];
                if(a <= 0.0) continue;
                if(a > 1.0) a = 1.0;
                cover_type cover =
                    cover_type(std::floor(255.0 * a + 0.5));
                if(cover == 0) continue;
                ren.blend_pixel(x, y, color, cover);
            }
        }
    }

}

#endif
