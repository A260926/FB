// Tests for agg::rasterizer_bezier_exact.
//
// Groups registered with the task driver:
//   integrals - analytic curve areas and exact linear/quadratic reductions
//   topology  - nested contours, holes, filling rules, grid-line contact
//   pipeline  - integer block stitching and a real RGB render
//
// References are independent of the implementation: closed-form Green
// integrals of the polynomial boundary computed here, and documented
// reference constants obtained from them with 80-digit decimal arithmetic.

#include "check.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

#include "agg_rasterizer_bezier_exact.h"
#include "agg_pixfmt_rgb.h"
#include "agg_renderer_base.h"

using namespace agg;

namespace
{
    //-------------------------------------------------------------- helpers
    double sum_values(const std::vector<double>& v)
    {
        double s = 0.0;
        for(std::size_t i = 0; i < v.size(); ++i) s += v[i];
        return s;
    }

    double abs_diff(double a, double b) { return std::fabs(a - b); }

    // Closed cubic boundary piece in polynomial form.
    struct poly_seg { double x[4]; double y[4]; };

    poly_seg cubic_poly(double x0, double y0, double x1, double y1,
                        double x2, double y2, double x3, double y3)
    {
        poly_seg s;
        s.x[0] = x0;
        s.x[1] = 3.0 * (x1 - x0);
        s.x[2] = 3.0 * (x0 - 2.0 * x1 + x2);
        s.x[3] = -x0 + 3.0 * x1 - 3.0 * x2 + x3;
        s.y[0] = y0;
        s.y[1] = 3.0 * (y1 - y0);
        s.y[2] = 3.0 * (y0 - 2.0 * y1 + y2);
        s.y[3] = -y0 + 3.0 * y1 - 3.0 * y2 + y3;
        return s;
    }

    poly_seg line_poly(double x0, double y0, double x1, double y1)
    {
        return cubic_poly(x0, y0,
                          x0 + (x1 - x0) / 3.0, y0 + (y1 - y0) / 3.0,
                          x0 + 2.0 * (x1 - x0) / 3.0, y0 + 2.0 * (y1 - y0) / 3.0,
                          x1, y1);
    }

    double seg_signed_area(const poly_seg& s)
    {
        // int_0^1 x(t) y'(t) dt
        double c[6] = {0, 0, 0, 0, 0, 0};
        for(int i = 0; i < 4; ++i)
            for(int j = 1; j < 4; ++j)
                c[i + j - 1] += s.x[i] * double(j) * s.y[j];
        double a = 0.0;
        for(int k = 0; k < 6; ++k) a += c[k] / double(k + 1);
        return a;
    }

    double contour_area(const std::vector<poly_seg>& segs)
    {
        double a = 0.0;
        for(std::size_t i = 0; i < segs.size(); ++i)
            a += seg_signed_area(segs[i]);
        return std::fabs(a);
    }

    void add_circle(path_storage& p, double cx, double cy, double r,
                    bool reverse = false)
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

    std::vector<poly_seg> circle_polys(double cx, double cy, double r,
                                       bool reverse = false)
    {
        const double k = 0.5522847498307936 * r;
        std::vector<poly_seg> v;
        if(!reverse)
        {
            v.push_back(cubic_poly(cx + r, cy, cx + r, cy + k,
                                   cx + k, cy + r, cx, cy + r));
            v.push_back(cubic_poly(cx, cy + r, cx - k, cy + r,
                                   cx - r, cy + k, cx - r, cy));
            v.push_back(cubic_poly(cx - r, cy, cx - r, cy - k,
                                   cx - k, cy - r, cx, cy - r));
            v.push_back(cubic_poly(cx, cy - r, cx + k, cy - r,
                                   cx + r, cy - k, cx + r, cy));
        }
        else
        {
            v.push_back(cubic_poly(cx + r, cy, cx + r, cy - k,
                                   cx + k, cy - r, cx, cy - r));
            v.push_back(cubic_poly(cx, cy - r, cx - k, cy - r,
                                   cx - r, cy - k, cx - r, cy));
            v.push_back(cubic_poly(cx - r, cy, cx - r, cy + k,
                                   cx - k, cy + r, cx, cy + r));
            v.push_back(cubic_poly(cx, cy + r, cx + k, cy + r,
                                   cx + r, cy + k, cx + r, cy));
        }
        return v;
    }

    void add_rect_ccw(path_storage& p, double x1, double y1,
                      double x2, double y2)
    {
        p.move_to(x1, y1);
        p.line_to(x2, y1);
        p.line_to(x2, y2);
        p.line_to(x1, y2);
        p.close_polygon();
    }

    void add_rect_cw(path_storage& p, double x1, double y1,
                     double x2, double y2)
    {
        p.move_to(x1, y1);
        p.line_to(x1, y2);
        p.line_to(x2, y2);
        p.line_to(x2, y1);
        p.close_polygon();
    }

    //-------------------------------------------- independent converged
    // Test-side numerical reference: very fine horizontal strips.  It is a
    // check value only, not part of the production path.
    double raster_reference(const std::vector<poly_seg>& segs,
                            double x1, double y1, double x2, double y2,
                            int samples)
    {
        double total = 0.0;
        double dy = (y2 - y1) / double(samples);
        for(int j = 0; j < samples; ++j)
        {
            double yy = y1 + (j + 0.5) * dy;
            std::vector<double> xs;
            for(std::size_t si = 0; si < segs.size(); ++si)
            {
                const poly_seg& s = segs[si];
                double a = s.y[3], b = s.y[2], c = s.y[1], d = s.y[0] - yy;
                double roots[3];
                int n = 0;
                if(std::fabs(a) < 1e-14)
                {
                    if(std::fabs(b) > 1e-14)
                    {
                        double disc = c * c - 4.0 * b * d;
                        if(disc >= 0.0)
                        {
                            double sq = std::sqrt(disc);
                            roots[n++] = (-c + sq) / (2.0 * b);
                            roots[n++] = (-c - sq) / (2.0 * b);
                        }
                    }
                    else if(std::fabs(c) > 1e-14)
                    {
                        roots[n++] = -d / c;
                    }
                }
                else
                {
                    double knots[4]; int nk = 0;
                    knots[nk++] = 0.0;
                    double qa = 3.0 * a, qb = 2.0 * b, qc = c;
                    double disc = qb * qb - 4.0 * qa * qc;
                    if(disc > 0.0)
                    {
                        double sq = std::sqrt(disc);
                        double r1 = (-qb + sq) / (2.0 * qa);
                        double r2 = (-qb - sq) / (2.0 * qa);
                        if(r1 > 0.0 && r1 < 1.0) knots[nk++] = r1;
                        if(r2 > 0.0 && r2 < 1.0) knots[nk++] = r2;
                    }
                    knots[nk++] = 1.0;
                    std::sort(knots, knots + nk);
                    for(int i = 1; i < nk; ++i)
                    {
                        double lo = knots[i - 1], hi = knots[i];
                        double flo = ((a * lo + b) * lo + c) * lo + d;
                        double fhi = ((a * hi + b) * hi + c) * hi + d;
                        if(std::fabs(flo) < 1e-13)
                            roots[n++] = lo;
                        else if((flo < 0.0) != (fhi < 0.0))
                        {
                            for(int it = 0; it < 90; ++it)
                            {
                                double m = 0.5 * (lo + hi);
                                double fm = ((a * m + b) * m + c) * m + d;
                                if((fm < 0.0) == (flo < 0.0)) { lo = m; flo = fm; }
                                else hi = m;
                            }
                            roots[n++] = 0.5 * (lo + hi);
                        }
                    }
                }
                for(int i = 0; i < n; ++i)
                {
                    double t = roots[i];
                    if(t < 0.0 || t > 1.0) continue;
                    xs.push_back(((s.x[3] * t + s.x[2]) * t + s.x[1]) * t +
                                 s.x[0]);
                }
            }
            std::sort(xs.begin(), xs.end());
            double measure = 0.0;
            for(std::size_t i = 0; i + 1 < xs.size(); i += 2)
            {
                double lo = xs[i], hi = xs[i + 1];
                if(lo < x1) lo = x1;
                if(hi > x2) hi = x2;
                if(hi > lo) measure += hi - lo;
            }
            total += measure * dy;
        }
        return total;
    }

    //---------------------------------------------------------- shapes
    void add_quad_arch(path_storage& p)
    {
        p.move_to(0.0, 0.0);
        p.curve3(0.5, 2.0, 1.0, 0.0);
        p.line_to(0.0, 0.0);
        p.close_polygon();
    }
    std::vector<poly_seg> quad_arch_polys()
    {
        // Degree-elevated: x(t)=t, y(t)=4t-4t^2.
        std::vector<poly_seg> v;
        v.push_back(cubic_poly(0.0, 0.0, 1.0 / 3.0, 4.0 / 3.0,
                               2.0 / 3.0, 4.0 / 3.0, 1.0, 0.0));
        v.push_back(line_poly(1.0, 0.0, 0.0, 0.0));
        return v;
    }

    void add_cubic_arch(path_storage& p)
    {
        p.move_to(0.0, 0.0);
        p.curve4(0.15, 2.0, 0.85, 0.5, 1.0, 0.0);
        p.line_to(0.0, 0.0);
        p.close_polygon();
    }
    std::vector<poly_seg> cubic_arch_polys()
    {
        std::vector<poly_seg> v;
        v.push_back(cubic_poly(0.0, 0.0, 0.15, 2.0, 0.85, 0.5, 1.0, 0.0));
        v.push_back(line_poly(1.0, 0.0, 0.0, 0.0));
        return v;
    }

    //--------------------------------------------------------- integrals
    int integrals_curves_and_reductions(void)
    {
        // Quadratic arch: exactly 2/3, confined to the lower pixel row.
        {
            path_storage p;
            add_quad_arch(p);
            rasterizer_bezier_exact r;
            r.add_path(p);

            std::vector<double> a = r.coverage(rect_i(0, 0, 1, 1));
            TASK_CHECK(a.size() == 1);
            TASK_CHECK(abs_diff(a[0], 2.0 / 3.0) <= 1e-9);

            // Independent converged strip reference.
            double ref = raster_reference(quad_arch_polys(), 0, 0, 1, 1,
                                          4096);
            TASK_CHECK(abs_diff(a[0], ref) <= 1e-6);  // strip reference converges
        }

        // Cubic arch: analytic closed form and per-pixel reference values
        // (arch occupies y in [0,1] entirely; pixel (0,1) holds 0.00078467).
        {
            path_storage p;
            add_cubic_arch(p);
            rasterizer_bezier_exact r;
            r.add_path(p);

            double ref = contour_area(cubic_arch_polys());
            TASK_CHECK(abs_diff(ref, 0.69375) <= 1e-12);

            std::vector<double> a = r.coverage(rect_i(0, 0, 1, 2));
            TASK_CHECK(a.size() == 2);
            TASK_CHECK(abs_diff(a[0], 0.6929653265879504) <= 1e-8);
            TASK_CHECK(abs_diff(a[1], 0.0007846734120496404) <= 1e-8);
            TASK_CHECK(abs_diff(sum_values(a), ref) <= 1e-8);

            std::vector<double> wide = r.coverage(rect_i(-2, -2, 3, 3));
            TASK_CHECK(abs_diff(sum_values(wide), ref) <= 1e-9);

            double conv = raster_reference(cubic_arch_polys(), 0, 0, 1, 2,
                                           4096);
            TASK_CHECK(abs_diff(sum_values(a), conv) <= 1e-6);
        }

        // Cubic equal to a quadratic (exact degree elevation).
        {
            path_storage p;
            p.move_to(0.0, 0.0);
            p.curve4(1.0 / 3.0, 4.0 / 3.0, 2.0 / 3.0, 4.0 / 3.0, 1.0, 0.0);
            p.line_to(0.0, 0.0);
            p.close_polygon();
            rasterizer_bezier_exact r;
            r.add_path(p);
            std::vector<double> a = r.coverage(rect_i(0, 0, 1, 2));
            TASK_CHECK(abs_diff(sum_values(a), 2.0 / 3.0) <= 1e-9);
            TASK_CHECK(abs_diff(a[0], 2.0 / 3.0) <= 1e-9);
            TASK_CHECK(abs_diff(a[1], 0.0) <= 1e-9);
        }

        // Cubic equal to a straight line: no enclosed area.
        {
            path_storage p;
            p.move_to(0.0, 0.0);
            p.curve4(1.0 / 3.0, 0.0, 2.0 / 3.0, 0.0, 1.0, 0.0);
            p.line_to(0.0, 0.0);
            p.close_polygon();
            rasterizer_bezier_exact r;
            r.add_path(p);
            std::vector<double> a = r.coverage(rect_i(0, 0, 2, 1));
            TASK_CHECK(abs_diff(sum_values(a), 0.0) <= 1e-12);
        }

        // Quadratic with control point at the start (tangent start).
        {
            path_storage p;
            p.move_to(0.0, 0.0);
            p.curve3(0.0, 0.0, 1.0, 0.0);
            p.line_to(1.0, 1.0);
            p.line_to(0.0, 1.0);
            p.close_polygon();
            rasterizer_bezier_exact r;
            r.add_path(p);
            std::vector<double> a = r.coverage(rect_i(0, 0, 1, 1));
            TASK_CHECK(abs_diff(a[0], 1.0) <= 1e-9);
        }

        // General cubic contour with irrational result: analytic area
        // 0.4245, matched within the contract tolerance.
        {
            path_storage p;
            p.move_to(0.1, 0.2);
            p.curve4(0.5, 1.7, 1.3, -0.4, 1.9, 0.6);
            p.curve4(0.9, 1.1, 0.2, 0.9, 0.1, 0.2);
            p.close_polygon();
            rasterizer_bezier_exact r;
            r.add_path(p);

            std::vector<poly_seg> polys;
            polys.push_back(cubic_poly(0.1, 0.2, 0.5, 1.7, 1.3, -0.4,
                                       1.9, 0.6));
            polys.push_back(cubic_poly(1.9, 0.6, 0.9, 1.1, 0.2, 0.9,
                                       0.1, 0.2));
            double ref = contour_area(polys);
            TASK_CHECK(abs_diff(ref, 0.4245) <= 1e-12);

            std::vector<double> a = r.coverage(rect_i(-1, -1, 3, 3));
            TASK_CHECK(abs_diff(sum_values(a), ref) <= 1e-9);

            // A curvy boundary is not a bbox test: single-pixel values
            // match an independent high-precision (80 digit) reference of
            // the same clipped polynomial boundary.
            std::vector<double> row = r.coverage(rect_i(0, 0, 2, 1));
            TASK_CHECK(row.size() == 2);
            TASK_CHECK(abs_diff(row[0], 0.094125434153) <= 1e-9);
            TASK_CHECK(abs_diff(row[1], 0.330374565846) <= 1e-9);
        }
        return 0;
    }

    //---------------------------------------------------------- topology
    int topology_nesting_and_contact(void)
    {
        // Concentric holes: outer CCW, inner CW.  Both rules yield a ring.
        {
            path_storage p;
            add_rect_ccw(p, 0, 0, 2, 2);
            add_rect_cw(p, 0.5, 0.5, 1.5, 1.5);
            rasterizer_bezier_exact r;
            r.add_path(p);

            r.filling_rule(fill_non_zero);
            TASK_CHECK(abs_diff(sum_values(r.coverage(rect_i(0, 0, 2, 2))) ,
                                3.0) <= 1e-9);

            r.filling_rule(fill_even_odd);
            TASK_CHECK(abs_diff(sum_values(r.coverage(rect_i(0, 0, 2, 2))) ,
                                3.0) <= 1e-9);
        }

        // Same orientation nesting: nonzero keeps the interior filled,
        // even-odd cuts it out.
        {
            path_storage p;
            add_rect_ccw(p, 0, 0, 2, 2);
            add_rect_ccw(p, 0.5, 0.5, 1.5, 1.5);
            rasterizer_bezier_exact r;
            r.add_path(p);

            r.filling_rule(fill_non_zero);
            TASK_CHECK(abs_diff(sum_values(r.coverage(rect_i(0, 0, 2, 2))) ,
                                4.0) <= 1e-9);

            r.filling_rule(fill_even_odd);
            TASK_CHECK(abs_diff(sum_values(r.coverage(rect_i(0, 0, 2, 2))) ,
                                3.0) <= 1e-9);
        }

        // Two disjoint holes inside a rectangle.
        {
            path_storage p;
            add_rect_ccw(p, 0, 0, 4, 2);
            add_rect_cw(p, 0.5, 0.5, 1.5, 1.5);
            add_rect_cw(p, 2.5, 0.5, 3.5, 1.5);
            rasterizer_bezier_exact r;
            r.add_path(p);
            r.filling_rule(fill_non_zero);
            TASK_CHECK(abs_diff(sum_values(r.coverage(rect_i(0, 0, 4, 2))) ,
                                6.0) <= 1e-9);
            r.filling_rule(fill_even_odd);
            TASK_CHECK(abs_diff(sum_values(r.coverage(rect_i(0, 0, 4, 2))) ,
                                6.0) <= 1e-9);
        }

        // Three levels, alternating orientation: ring of ring.
        {
            path_storage p;
            add_rect_ccw(p, 0, 0, 4, 4);
            add_rect_cw(p, 1, 1, 3, 3);
            add_rect_ccw(p, 1.5, 1.5, 2.5, 2.5);
            rasterizer_bezier_exact r;
            r.add_path(p);

            r.filling_rule(fill_non_zero);
            TASK_CHECK(abs_diff(sum_values(r.coverage(rect_i(0, 0, 4, 4))) ,
                                13.0) <= 1e-9);
            r.filling_rule(fill_even_odd);
            TASK_CHECK(abs_diff(sum_values(r.coverage(rect_i(0, 0, 4, 4))) ,
                                13.0) <= 1e-9);
        }

        // Curved ring: two Bezier circles of opposite orientation.
        // Areas: outer 12.569889330626..., inner 3.1424723326565...
        {
            path_storage p;
            add_circle(p, 0.0, 0.0, 2.0, false);
            add_circle(p, 0.0, 0.0, 1.0, true);
            rasterizer_bezier_exact r;
            r.add_path(p);

            double outer = contour_area(circle_polys(0, 0, 2, false));
            double inner = contour_area(circle_polys(0, 0, 1, true));
            TASK_CHECK(abs_diff(outer, 12.569889330626029) <= 1e-8);
            TASK_CHECK(abs_diff(inner, 3.1424723326565073) <= 1e-8);
            double ref = outer - inner;
            TASK_CHECK(abs_diff(ref, 9.427416997969522) <= 1e-8);

            r.filling_rule(fill_even_odd);
            TASK_CHECK(abs_diff(sum_values(r.coverage(rect_i(-3, -3, 3, 3))) ,
                                ref) <= 1e-9);
            r.filling_rule(fill_non_zero);
            TASK_CHECK(abs_diff(sum_values(r.coverage(rect_i(-3, -3, 3, 3))) ,
                                ref) <= 1e-9);
        }

        // Tangency with a grid line from outside: no leakage into the
        // neighbouring pixel; the touched pixel holds its quarter area.
        {
            path_storage p;
            add_circle(p, 2.0, 0.5, 1.0, false);
            rasterizer_bezier_exact r;
            r.add_path(p);
            std::vector<double> a = r.coverage(rect_i(0, 0, 2, 1));
            TASK_CHECK(a.size() == 2);
            TASK_CHECK(abs_diff(a[0], 0.0) <= 1e-9);
            TASK_CHECK(abs_diff(a[1], 0.9567991019195521) <= 1e-8);
        }

        // A boundary curve running exactly along a grid line still bounds
        // the rectangle on its other side, and the box spanning the line
        // sees the same area.
        {
            path_storage p;
            p.move_to(1.0, 0.0);
            p.curve3(1.0, 0.5, 1.0, 1.0);
            p.line_to(2.0, 1.0);
            p.line_to(2.0, 0.0);
            p.close_polygon();
            rasterizer_bezier_exact r;
            r.add_path(p);
            std::vector<double> a = r.coverage(rect_i(1, 0, 2, 1));
            TASK_CHECK(abs_diff(a[0], 1.0) <= 1e-9);
            std::vector<double> b = r.coverage(rect_i(0, 0, 2, 1));
            TASK_CHECK(abs_diff(sum_values(b), 1.0) <= 1e-9);
        }

        // Zero-area tangential contact: a curve touching a grid line
        // contributes no spurious fill.
        {
            path_storage p;
            add_quad_arch(p);              // apex touches y = 1 at one point
            rasterizer_bezier_exact r;
            r.add_path(p);
            std::vector<double> a = r.coverage(rect_i(0, 0, 1, 2));
            TASK_CHECK(abs_diff(sum_values(a), 2.0 / 3.0) <= 1e-9);
            TASK_CHECK(abs_diff(a[0], 2.0 / 3.0) <= 1e-9);
            TASK_CHECK(abs_diff(a[1], 0.0) <= 1e-9);
            TASK_CHECK(abs_diff(r.coverage(rect_i(0, 1, 1, 2))[0], 0.0) <= 1e-9);
        }

        // Even-odd is orientation independent; nonzero follows real winding.
        {
            path_storage p;
            add_rect_ccw(p, 0, 0, 4, 4);
            add_rect_cw(p, 1, 1, 3, 3);
            rasterizer_bezier_exact r;
            r.add_path(p);
            std::vector<double> eo = r.coverage(rect_i(0, 0, 4, 4));
            r.filling_rule(fill_even_odd);
            TASK_CHECK(abs_diff(sum_values(eo), 12.0) <= 1e-9);

            // Point sample at the hole centre must be zero.
            TASK_CHECK(abs_diff(r.coverage(rect_i(2, 2, 3, 3))[0], 0.0) <=
                       1e-9);
        }
        return 0;
    }

    //---------------------------------------------------------- pipeline
    int pipeline_blocks_and_rgb(void)
    {
        // Curved contour with a curved hole.
        path_storage p;
        add_circle(p, 0.0, 0.0, 3.0, false);
        add_circle(p, 0.5, 0.2, 1.5, true);
        rasterizer_bezier_exact r;
        r.add_path(p);
        r.filling_rule(fill_even_odd);

        rect_i full(-4, -4, 4, 4);
        double whole = sum_values(r.coverage(full));
        TASK_CHECK(whole > 0.0);
        TASK_CHECK(abs_diff(whole, 21.21168824543142) <= 1e-8);

        // Every integer partition stitches back to the whole area.
        const int bx_list[] = {1, 2, 3, 4, 5, 8};
        const int by_list[] = {1, 3, 4, 7, 8};
        for(std::size_t bx_i = 0; bx_i < sizeof(bx_list) / sizeof(int); ++bx_i)
        {
            for(std::size_t by_i = 0; by_i < sizeof(by_list) / sizeof(int);
                ++by_i)
            {
                int bx = bx_list[bx_i];
                int by = by_list[by_i];
                double total = 0.0;
                for(int y = full.y1; y < full.y2; y += by)
                {
                    for(int x = full.x1; x < full.x2; x += bx)
                    {
                        int x2 = x + bx < full.x2 ? x + bx : full.x2;
                        int y2 = y + by < full.y2 ? y + by : full.y2;
                        total += sum_values(r.coverage(rect_i(x, y, x2, y2)));
                    }
                }
                TASK_CHECK(abs_diff(total, whole) <= 1e-9);
            }
        }

        // Non-uniform partition boundaries, evaluated out of row order.
        {
            const int nx = 5, ny = 4;
            int xs[] = { -4, -2, 0, 1, 3, 4 };
            int ys[] = { -4, -1, 0, 2, 4 };
            double total = 0.0;
            for(int j = 0; j < ny; ++j)
            {
                for(int i = 0; i < nx; ++i)
                {
                    total += sum_values(r.coverage(
                        rect_i(xs[i], ys[j], xs[i + 1], ys[j + 1])));
                }
            }
            TASK_CHECK(abs_diff(total, whole) <= 1e-9);
        }

        // Alternating boxes and rules do not share state: a same-direction
        // nested circle is filled under nonzero but is a ring under
        // even-odd.
        {
            path_storage q;
            add_circle(q, 0.0, 0.0, 3.0, false);
            add_circle(q, 0.5, 0.2, 1.5, false);
            rasterizer_bezier_exact rr;
            rr.add_path(q);

            rr.filling_rule(fill_non_zero);
            double nz = sum_values(rr.coverage(rect_i(-4, -4, 4, 4)));
            rr.filling_rule(fill_even_odd);
            double eo = sum_values(rr.coverage(rect_i(-4, -4, 4, 4)));
            TASK_CHECK(nz > eo + 1.0);        // nonzero keeps inner filled
            TASK_CHECK(eo > 0.0);
        }

        // Real RGB rendering through the renderer_base adapter.
        {
            const int w = 32, h = 24;
            std::vector<unsigned char> pixels(std::size_t(w) * h * 3, 255);
            rendering_buffer rb(pixels.data(), w, h, w * 3);
            pixfmt_rgb24 pf(rb);
            renderer_base<pixfmt_rgb24> ren(pf);

            path_storage shape;
            shape.move_to(3.5, 3.5);
            shape.curve4(3.5, 20.5, 28.5, 20.5, 28.5, 3.5);  // arch top
            shape.curve4(22.0, 12.0, 10.0, 12.0, 3.5, 3.5);  // curved bottom
            shape.close_polygon();

            rasterizer_bezier_exact rr;
            rr.add_path(shape);

            rect_i box(0, 0, w, h);
            rgba8 black(0, 0, 0);
            render_bezier_exact(rr, ren, black, box);

            std::vector<double> cov = rr.coverage(box);
            int mismatches = 0;
            int partial = 0;
            int full_black = 0;
            for(int y = 0; y < h; ++y)
            {
                for(int x = 0; x < w; ++x)
                {
                    std::size_t idx = std::size_t(y) * w + x;
                    double a = cov[idx];
                    if(a < 0.0) a = 0.0;
                    if(a > 1.0) a = 1.0;
                    cover_type cover =
                        cover_type(std::floor(255.0 * a + 0.5));
                    int expect = int(rgba8::lerp(255, 0, cover));
                    int got = int(pixels[idx * 3]);
                    if(expect != got) ++mismatches;
                    if(cover > 0 && cover < 255) ++partial;
                    if(cover == 255) ++full_black;
                }
            }
            TASK_CHECK(mismatches == 0);
            TASK_CHECK(partial > 10);
            TASK_CHECK(full_black > 50);

            // Solid interior and untouched exterior.
            TASK_CHECK(pixels[(12 * w + 16) * 3] == 0);
            TASK_CHECK(pixels[(2 * w + 2) * 3] == 255);

            // Re-rendering with a clip box leaves the outside untouched but
            // delegates clipping to renderer_base.
            for(std::size_t i = 0; i < pixels.size(); ++i)
                pixels[i] = 255;
            ren.clip_box(0, 0, w / 2 - 1, h - 1);
            render_bezier_exact(rr, ren, rgba8(255, 0, 0), box);
            TASK_CHECK(pixels[(12 * w + 8) * 3 + 0] == 255);    // red channel
            TASK_CHECK(pixels[(12 * w + 8) * 3 + 2] == 0);      // red pixel
            TASK_CHECK(pixels[(12 * w + (w / 2)) * 3] == 255);  // clipped side
        }
        return 0;
    }

} // namespace

const struct task_case task_cases[] = {
    {"integrals", "curves_and_reductions", integrals_curves_and_reductions},
    {"topology",  "nesting_and_contact",   topology_nesting_and_contact},
    {"pipeline",  "blocks_and_rgb",        pipeline_blocks_and_rgb},
};
const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
