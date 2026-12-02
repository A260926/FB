//----------------------------------------------------------------------------
// Anti-Grain Geometry - Exact Bezier coverage rasterizer
//
// Analytic coverage of contours made of lines and quadratic / cubic Beziers.
//
// For a closed contour K the fill set is the region where the winding number
// (nonzero) or the crossing parity (even-odd) of K is non-trivial.  For a
// single simple contour the region is simply its interior.  Its area inside
// a pixel column and the pixel's vertical span is evaluated with Green's
// theorem using the potential
//
//   Q(x, y) = P(x) * 1_{y in [py, py+1]}
//   P(x)   = 0          for x <= px
//          = x - px     for px < x < px + 1
//          = 1          for x >= px + 1
//
// which is the clipped antiderivative (in x) of the pixel-column indicator.
// For a closed region the loop integral of Q dy is exactly the area of the
// region clipped to the pixel.  The potential is piecewise polynomial, so on
// every piece the integral is computed in closed form; the parameter domain
// is split at the roots of x(t) = px, x(t) = px+1, y(t) = py and
// y(t) = py+1.  No flattening, sampling, or numerical quadrature is used, and
// the single point where P jumps (the square corner px+1, py+1) has measure
// zero.  This formulation needs no border-crossing parity bookkeeping, so
// curves that cross a pixel many times, run along a grid line, or touch it
// tangentially are all handled by the same exact machinery.
//
// Multiple contours are combined by region decomposition: the nesting forest
// of the contours assigns every annular region between a contour and its
// children a fill bit derived from the winding number or from the nesting
// parity, and the per-pixel areas telescope to
//
//   coverage(pixel) = sum_i (c_i - c_parent(i)) * area(R_i intersected pixel)
//
// where R_i is the region bounded by contour i.  This reproduces nonzero and
// even-odd semantics for disjoint and strictly nested contours without either
// clipping per-contour areas or summing independent absolute areas.
//----------------------------------------------------------------------------

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <stdexcept>
#include <vector>

#include "agg_rasterizer_bezier_exact.h"

namespace agg
{
    namespace bezier_exact_detail
    {
        const double dbl_eps = std::numeric_limits<double>::epsilon();

        //-------------------------------------------------------------poly
        // Polynomial with degree <= 5 (products of cubic derivatives).
        enum { poly_degree = 5, poly_terms = poly_degree + 1 };

        struct poly
        {
            double c[poly_terms];

            double eval(double t) const
            {
                double v = c[poly_degree];
                for(int i = poly_degree - 1; i >= 0; --i) v = v * t + c[i];
                return v;
            }
            double derivative(double t) const
            {
                double v = double(poly_degree) * c[poly_degree];
                for(int i = poly_degree - 1; i >= 1; --i)
                    v = v * t + double(i) * c[i];
                return v;
            }
            double second(double t) const
            {
                double v = double(poly_degree) * double(poly_degree - 1) *
                           c[poly_degree];
                for(int i = poly_degree - 1; i >= 2; --i)
                    v = v * t + double(i) * double(i - 1) * c[i];
                return v;
            }
        };

        inline int sgn(double v) { return v > 0.0 ? 1 : (v < 0.0 ? -1 : 0); }

        inline poly zero_poly()
        {
            poly p;
            for(int i = 0; i < poly_terms; ++i) p.c[i] = 0.0;
            return p;
        }

        inline poly mul_poly(const poly& a, const poly& b)
        {
            poly r = zero_poly();
            for(int i = 0; i < poly_terms; ++i)
            {
                if(a.c[i] == 0.0) continue;
                for(int j = 0; i + j < poly_terms; ++j)
                    r.c[i + j] += a.c[i] * b.c[j];
            }
            return r;
        }

        inline poly deriv_poly(const poly& a)
        {
            poly r = zero_poly();
            for(int i = 1; i < poly_terms; ++i) r.c[i - 1] = double(i) * a.c[i];
            return r;
        }

        //------------------------------------------------------------------
        // Exact integral of a polynomial over [a, b].  The factor (b - a) is
        // factored out explicitly so short intervals do not lose the
        // significant digits of the result to cancellation between the
        // values of the antiderivative at the two ends.
        //------------------------------------------------------------------
        inline double definite_integral(const poly& p, double a, double b)
        {
            double d = b - a;
            if(d == 0.0) return 0.0;

            // Integral = (b-a) * sum_k c_k * S_k(a,b), where
            // S_k = (b^(k+1) - a^(k+1)) / ((k+1)(b-a))
            //     = (1/(k+1)) * sum_{j=0}^{k} a^(k-j) * b^j.
            double acc = 0.0;
            for(int k = poly_degree; k >= 0; --k)
            {
                if(p.c[k] == 0.0) continue;
                double sk = 0.0;
                for(int j = 0; j <= k; ++j)
                    sk += std::pow(a, double(k - j)) * std::pow(b, double(j));
                acc += p.c[k] * sk / double(k + 1);
            }
            return acc * d;
        }

        inline poly xpoly_of(const bezier_exact_segment& s)
        {
            poly p = zero_poly();
            p.c[0] = s.x[0]; p.c[1] = s.x[1];
            p.c[2] = s.x[2]; p.c[3] = s.x[3];
            return p;
        }

        inline poly ypoly_of(const bezier_exact_segment& s)
        {
            poly p = zero_poly();
            p.c[0] = s.y[0]; p.c[1] = s.y[1];
            p.c[2] = s.y[2]; p.c[3] = s.y[3];
            return p;
        }

        //--------------------------------------------------------- sorting
        inline void sort_unique(std::vector<double>& v, double absolute_eps)
        {
            std::sort(v.begin(), v.end());
            std::size_t w = 0;
            for(std::size_t i = 0; i < v.size(); ++i)
            {
                if(w == 0 || v[i] - v[w - 1] > absolute_eps) v[w++] = v[i];
            }
            v.resize(w);
        }

        //------------------------------------------------- compensated sum
        struct kahan_sum
        {
            double sum;
            double correction;
            kahan_sum() : sum(0.0), correction(0.0) {}
            void add(double v)
            {
                double t = sum + v;
                if(std::fabs(sum) >= std::fabs(v))
                    correction += (sum - t) + v;
                else
                    correction += (v - t) + sum;
                sum = t;
            }
            double value() const { return sum + correction; }
        };

        //----------------------------------------- critical points (p' = 0)
        // Real roots in the open unit interval of the derivative of a
        // polynomial.  Only the cubic prefix of the coordinate polynomials
        // matters here.
        inline void derivative_roots(const poly& p, std::vector<double>& out)
        {
            out.clear();
            double a = 3.0 * p.c[3];
            double b = 2.0 * p.c[2];
            double c = p.c[1];
            double m = std::fabs(a);
            if(std::fabs(b) > m) m = std::fabs(b);
            if(std::fabs(c) > m) m = std::fabs(c);
            if(m == 0.0) return;

            a /= m; b /= m; c /= m;
            if(std::fabs(a) < 1e-12)
            {
                double r = (std::fabs(b) > 0.0) ? -c / b : 0.0;
                if(r > 0.0 && r < 1.0) out.push_back(r);
                return;
            }
            double disc = b * b - 4.0 * a * c;
            if(disc < 0.0) return;
            double s = std::sqrt(disc);
            double q = -0.5 * (b + (b >= 0.0 ? s : -s));
            double r1 = q / a;
            double r2 = (q != 0.0) ? c / q : r1;
            if(r1 > 0.0 && r1 < 1.0) out.push_back(r1);
            if(disc > 0.0 && r1 != r2 && r2 > 0.0 && r2 < 1.0)
                out.push_back(r2);
        }

        // Side sign immediately to the right/left of a root at t0.
        inline int sign_right_of_root(const poly& p, double t0)
        {
            double f1 = p.derivative(t0);
            if(f1 != 0.0) return sgn(f1);
            double f2 = p.second(t0);
            if(f2 != 0.0) return sgn(f2);
            double f3 = 6.0 * p.c[3];
            return sgn(f3);
        }

        inline int sign_left_of_root(const poly& p, double t0)
        {
            double f1 = p.derivative(t0);
            if(f1 != 0.0) return -sgn(f1);
            double f2 = p.second(t0);
            if(f2 != 0.0) return sgn(f2);
            double f3 = 6.0 * p.c[3];
            return -sgn(f3);
        }

        //-------------------------------------------------- root refinement
        inline double refine_root(const poly& p, double a, double b)
        {
            double fa = p.eval(a);
            for(int i = 0; i < 200; ++i)
            {
                double m = 0.5 * (a + b);
                if(m == a || m == b) break;
                double fm = p.eval(m);
                if(fm == 0.0) return m;
                if((fm < 0.0) == (fa < 0.0)) { a = m; fa = fm; }
                else                          { b = m; }
                if(b - a <= 1e-16 * (1.0 + std::fabs(m))) break;
            }
            return 0.5 * (a + b);
        }

        //------------------------------------------ sign-changing roots
        // Distinct roots in (0,1) where the polynomial changes sign (odd
        // multiplicity, including a flat triple crossing that sits on a
        // critical point).  Even multiplicity roots do not change the sign,
        // so they never change interior membership or crossing parity, and
        // are deliberately omitted here.
        inline void collect_sign_changes(const poly& p,
                                         std::vector<double>& out,
                                         bool& identically_zero)
        {
            out.clear();
            double scale = 0.0;
            bool any = false;
            for(int i = 0; i < 4; ++i)
            {
                double v = std::fabs(p.c[i]);
                if(v != 0.0) { any = true; if(v > scale) scale = v; }
            }
            identically_zero = !any;
            if(identically_zero) return;

            double th = 64.0 * dbl_eps * scale;

            std::vector<double> crit;
            derivative_roots(p, crit);

            std::vector<double> knots;
            knots.push_back(0.0);
            for(std::size_t i = 0; i < crit.size(); ++i)
                if(crit[i] > 0.0 && crit[i] < 1.0) knots.push_back(crit[i]);
            knots.push_back(1.0);
            sort_unique(knots, 1e-14);

            std::vector<double> vals(knots.size());
            for(std::size_t i = 0; i < knots.size(); ++i)
                vals[i] = p.eval(knots[i]);

            for(std::size_t i = 0; i + 1 < knots.size(); ++i)
            {
                double fa = vals[i];
                double fb = vals[i + 1];
                if(std::fabs(fa) <= th || std::fabs(fb) <= th) continue;
                if((fa < 0.0) != (fb < 0.0))
                    out.push_back(refine_root(p, knots[i], knots[i + 1]));
            }

            for(std::size_t i = 1; i + 1 < knots.size(); ++i)
            {
                if(std::fabs(vals[i]) > th) continue;
                int left  = sign_left_of_root(p, knots[i]);
                int right = sign_right_of_root(p, knots[i]);
                if(left != 0 && right != 0 && left != right)
                    out.push_back(knots[i]);
            }

            sort_unique(out, 1e-13);
        }

        inline void append_boundary_roots(const poly& g, std::vector<double>& ts)
        {
            std::vector<double> r;
            bool ident = false;
            collect_sign_changes(g, r, ident);
            for(std::size_t i = 0; i < r.size(); ++i) ts.push_back(r[i]);

            // Also split at every interior critical point of the coordinate,
            // whether or not it is a root.  Each resulting piece is then
            // monotone, so its interior/exterior classification can be taken
            // from a single interior sample without ambiguity even when the
            // boundary is tangential (or nearly so) to a pixel line.
            if(ident) return;
            std::vector<double> crit;
            derivative_roots(g, crit);
            for(std::size_t i = 0; i < crit.size(); ++i)
                if(crit[i] > 0.0 && crit[i] < 1.0) ts.push_back(crit[i]);
        }

        //------------------------------------------------- pixel clip integral
        // Exact  int_a^b  P(x(t)) * 1_{y(t) in (lo,hi)}  dy(t)  for a
        // polynomial segment, where
        //
        //   P(x) = 0            for x <= px
        //   P(x) = x - px       for px < x < px + 1
        //   P(x) = 1            for x >= px + 1
        //
        // is the antiderivative of the pixel-column indicator clamped to the
        // pixel, computed through a fully expanded polynomial.  For a closed
        // region this loop integral is the area of the region intersected
        // with the pixel column and its vertical span (Green's theorem with
        // Q = P(x) * 1_{y in strip}).  It needs no border pairing, no crossing
        // parity and no sampling.  The square corner (px+1, py+1) is the only
        // point where P jumps; it has measure zero and contributes nothing.
        //
        // The parameter is split at the roots of x(t) = px, x(t) = px+1,
        // y(t) = lo and y(t) = hi.  On each resulting piece P is one fixed
        // polynomial and the vertical indicator is constant, so the piece
        // integral is closed-form.
        inline double segment_pixel_potential(const bezier_exact_segment& seg,
                                              double px, double lo, double hi)
        {
            poly xp = xpoly_of(seg);
            poly yp = ypoly_of(seg);
            poly dy = deriv_poly(yp);

            std::vector<double> ts;
            ts.push_back(0.0);
            ts.push_back(1.0);

            poly g = xp; g.c[0] -= px;  append_boundary_roots(g, ts);
            g.c[0] -= 1.0;              append_boundary_roots(g, ts);
            g = yp; g.c[0] -= lo;       append_boundary_roots(g, ts);
            g.c[0] -= (hi - lo);        append_boundary_roots(g, ts);
            sort_unique(ts, 1e-13);

            kahan_sum acc;
            for(std::size_t i = 0; i + 1 < ts.size(); ++i)
            {
                double a = ts[i];
                double b = ts[i + 1];
                if(!(b > a)) continue;

                double mid = 0.5 * (a + b);
                double xm = xp.eval(mid);
                double ym = yp.eval(mid);
                if(!(ym > lo && ym < hi)) continue;

                if(xm <= px)
                {
                    // P is identically zero on this piece.
                }
                else if(xm < px + 1.0)
                {
                    poly off = xp;
                    off.c[0] -= px;
                    acc.add(definite_integral(mul_poly(off, dy), a, b));
                }
                else
                {
                    acc.add(definite_integral(dy, a, b));
                }
            }
            return acc.value();
        }

        //----------------------------------------- nesting and containment
        // True when the point (px,py) is strictly inside the region bounded
        // by the contour.  A horizontal ray to +x is traced; if it happens to
        // pass through a vertex the ray is nudged and retried.
        inline bool point_inside(const bezier_exact_contour& contour,
                                 double px, double py, bool& resolved)
        {
            resolved = false;
            static const double nudges[] = {
                0.0, 1e-9, -1e-9, 1e-7, -1e-7, 1e-5, -1e-5, 1e-3, -1e-3
            };
            const std::size_t nudge_count = sizeof(nudges) / sizeof(nudges[0]);

            for(std::size_t attempt = 0; attempt < nudge_count; ++attempt)
            {
                double ray_y = py + nudges[attempt];
                bool degenerate = false;
                for(std::size_t i = 0; i < contour.segments.size() && !degenerate; ++i)
                {
                    if(std::fabs(contour.segments[i].y[0] - ray_y) <= 1e-13)
                        degenerate = true;
                }
                if(degenerate) continue;

                int parity = 0;
                for(std::size_t i = 0; i < contour.segments.size(); ++i)
                {
                    poly g = ypoly_of(contour.segments[i]);
                    g.c[0] -= ray_y;
                    std::vector<double> roots;
                    bool ident = false;
                    collect_sign_changes(g, roots, ident);
                    poly xp = xpoly_of(contour.segments[i]);
                    for(std::size_t k = 0; k < roots.size(); ++k)
                        if(xp.eval(roots[k]) > px) parity ^= 1;
                }
                resolved = true;
                return parity != 0;
            }
            return false;
        }

    } // namespace bezier_exact_detail

    using namespace bezier_exact_detail;

    //------------------------------------------------------ construction
    namespace
    {
        bezier_exact_segment make_line_segment(double x0, double y0,
                                               double x1, double y1)
        {
            bezier_exact_segment s;
            s.degree = 1;
            s.x[0] = x0; s.x[1] = x1 - x0; s.x[2] = 0.0; s.x[3] = 0.0;
            s.y[0] = y0; s.y[1] = y1 - y0; s.y[2] = 0.0; s.y[3] = 0.0;
            s.ex = x1; s.ey = y1;
            s.minx = std::min(x0, x1); s.maxx = std::max(x0, x1);
            s.miny = std::min(y0, y1); s.maxy = std::max(y0, y1);
            return s;
        }

        bezier_exact_segment make_quadratic_segment(double x0, double y0,
                                                    double x1, double y1,
                                                    double x2, double y2)
        {
            bezier_exact_segment s;
            s.degree = 2;
            s.x[0] = x0;
            s.x[1] = 2.0 * (x1 - x0);
            s.x[2] = x0 - 2.0 * x1 + x2;
            s.x[3] = 0.0;
            s.y[0] = y0;
            s.y[1] = 2.0 * (y1 - y0);
            s.y[2] = y0 - 2.0 * y1 + y2;
            s.y[3] = 0.0;
            s.ex = x2; s.ey = y2;
            s.minx = std::min(x0, std::min(x1, x2));
            s.maxx = std::max(x0, std::max(x1, x2));
            s.miny = std::min(y0, std::min(y1, y2));
            s.maxy = std::max(y0, std::max(y1, y2));
            return s;
        }

        bezier_exact_segment make_cubic_segment(double x0, double y0,
                                                double x1, double y1,
                                                double x2, double y2,
                                                double x3, double y3)
        {
            bezier_exact_segment s;
            s.degree = 3;
            s.x[0] = x0;
            s.x[1] = 3.0 * (x1 - x0);
            s.x[2] = 3.0 * (x0 - 2.0 * x1 + x2);
            s.x[3] = -x0 + 3.0 * x1 - 3.0 * x2 + x3;
            s.y[0] = y0;
            s.y[1] = 3.0 * (y1 - y0);
            s.y[2] = 3.0 * (y0 - 2.0 * y1 + y2);
            s.y[3] = -y0 + 3.0 * y1 - 3.0 * y2 + y3;
            s.ex = x3; s.ey = y3;
            s.minx = std::min(std::min(x0, x1), std::min(x2, x3));
            s.maxx = std::max(std::max(x0, x1), std::max(x2, x3));
            s.miny = std::min(std::min(y0, y1), std::min(y2, y3));
            s.maxy = std::max(std::max(y0, y1), std::max(y2, y3));
            return s;
        }

        void finalize_contour(bezier_exact_contour& c)
        {
            if(c.segments.empty()) return;

            const bezier_exact_segment& last = c.segments.back();
            double fx = c.segments.front().x[0];
            double fy = c.segments.front().y[0];
            if(!(last.ex == fx && last.ey == fy))
                c.segments.push_back(make_line_segment(last.ex, last.ey,
                                                       fx, fy));

            c.minx = c.maxx = c.segments[0].minx;
            c.miny = c.maxy = c.segments[0].miny;
            kahan_sum area;
            for(std::size_t i = 0; i < c.segments.size(); ++i)
            {
                const bezier_exact_segment& s = c.segments[i];
                if(s.minx < c.minx) c.minx = s.minx;
                if(s.maxx > c.maxx) c.maxx = s.maxx;
                if(s.miny < c.miny) c.miny = s.miny;
                if(s.maxy > c.maxy) c.maxy = s.maxy;
                poly xp = xpoly_of(s);
                poly yp = ypoly_of(s);
                area.add(definite_integral(
                    mul_poly(xp, deriv_poly(yp)), 0.0, 1.0));
            }
            c.signed_area = area.value();
        }

        double contour_pixel_area(const bezier_exact_contour& c,
                                  double ox, double oy)
        {
            // Conservative control-hull bounding boxes; safe for rejection.
            if(c.maxx - ox <= 0.0 || c.minx - ox >= 1.0 ||
               c.maxy - oy <= 0.0 || c.miny - oy >= 1.0) return 0.0;

            kahan_sum ksum;
            for(std::size_t i = 0; i < c.segments.size(); ++i)
            {
                const bezier_exact_segment& s = c.segments[i];
                // P(x) is identically zero for x <= px, so a piece entirely
                // left of the pixel contributes nothing.  Pieces at or right
                // of px+1 are kept: their constant P flux cancels over the
                // closed loop and is part of Green's identity.
                if(s.maxx - ox <= 0.0) continue;
                if(s.maxy - oy <= 0.0 || s.miny - oy >= 1.0) continue;
                ksum.add(segment_pixel_potential(s, ox, oy, oy + 1.0));
            }
            double total = ksum.value();
            return std::fabs(total);
        }
    } // anonymous namespace

    //--------------------------------------------------------------- ctor
    rasterizer_bezier_exact::rasterizer_bezier_exact() :
        m_filling_rule(fill_non_zero)
    {
    }

    //-------------------------------------------------------------- reset
    void rasterizer_bezier_exact::reset()
    {
        m_contours.clear();
    }

    //------------------------------------------------------ filling_rule
    void rasterizer_bezier_exact::filling_rule(filling_rule_e rule)
    {
        if(rule != fill_non_zero && rule != fill_even_odd)
            throw std::invalid_argument(
                "rasterizer_bezier_exact: unsupported filling rule");
        m_filling_rule = rule;
    }

    //------------------------------------------------------------ add_path
    void rasterizer_bezier_exact::add_path(path_storage& path,
                                           unsigned path_id)
    {
        auto check_value = [](double v)
        {
            if(!std::isfinite(v) || std::fabs(v) > 4096.0)
                throw std::invalid_argument(
                    "rasterizer_bezier_exact: non-finite or out-of-range "
                    "coordinate");
        };

        std::vector<bezier_exact_contour> staged;
        std::vector<bezier_exact_segment> segments;
        bool open = false;
        double cx = 0.0, cy = 0.0;   // current point

        auto flush = [&]()
        {
            if(open && !segments.empty())
            {
                bezier_exact_contour contour;
                contour.segments.swap(segments);
                finalize_contour(contour);
                staged.push_back(contour);
            }
            segments.clear();
            open = false;
        };

        path.rewind(path_id);
        double x = 0.0, y = 0.0;
        unsigned cmd;
        while(!is_stop(cmd = path.vertex(&x, &y)))
        {
            check_value(x);
            check_value(y);

            if(is_move_to(cmd))
            {
                flush();
                open = true;
                cx = x;
                cy = y;
            }
            else if(is_line_to(cmd))
            {
                if(!open) throw std::invalid_argument(
                    "rasterizer_bezier_exact: line_to without move_to");
                if(!(x == cx && y == cy))
                    segments.push_back(make_line_segment(cx, cy, x, y));
                cx = x;
                cy = y;
            }
            else if(is_curve3(cmd))
            {
                if(!open) throw std::invalid_argument(
                    "rasterizer_bezier_exact: curve3 without move_to");
                double x1, y1;
                unsigned next = path.vertex(&x1, &y1);
                if(!is_curve3(next)) throw std::invalid_argument(
                    "rasterizer_bezier_exact: truncated curve3 sequence");
                check_value(x1);
                check_value(y1);
                if(!(cx == x && cy == y && x == x1 && y == y1))
                    segments.push_back(make_quadratic_segment(cx, cy, x, y,
                                                              x1, y1));
                cx = x1;
                cy = y1;
            }
            else if(is_curve4(cmd))
            {
                if(!open) throw std::invalid_argument(
                    "rasterizer_bezier_exact: curve4 without move_to");
                double x1, y1, x2, y2;
                unsigned next1 = path.vertex(&x1, &y1);
                unsigned next2 = path.vertex(&x2, &y2);
                if(!is_curve4(next1) || !is_curve4(next2))
                    throw std::invalid_argument(
                        "rasterizer_bezier_exact: truncated curve4 sequence");
                check_value(x1);
                check_value(y1);
                check_value(x2);
                check_value(y2);
                if(!(cx == x && cy == y && x == x1 && y == y1 &&
                     x1 == x2 && y1 == y2))
                    segments.push_back(make_cubic_segment(cx, cy, x, y,
                                                          x1, y1, x2, y2));
                cx = x2;
                cy = y2;
            }
            else if(is_end_poly(cmd))
            {
                if(!open) throw std::invalid_argument(
                    "rasterizer_bezier_exact: end_poly without move_to");
                flush();
            }
            else
            {
                throw std::invalid_argument(
                    "rasterizer_bezier_exact: unsupported path command");
            }
        }
        flush();

        // Commit only after the whole path validated successfully.
        for(std::size_t i = 0; i < staged.size(); ++i)
            m_contours.push_back(staged[i]);
    }

    //------------------------------------------------------------ coverage
    std::vector<double> rasterizer_bezier_exact::coverage(
        const rect_i& box) const
    {
        int w = box.x2 - box.x1;
        int h = box.y2 - box.y1;
        if(w < 0 || h < 0) throw std::invalid_argument(
            "rasterizer_bezier_exact: negative coverage box size");
        if(w == 0 || h == 0) return std::vector<double>();

        std::vector<double> result(std::size_t(w) * std::size_t(h), 0.0);
        if(m_contours.empty()) return result;

        const std::size_t n = m_contours.size();

        // Region weights from the nesting forest.
        std::vector<int> parent(n, -1);
        std::vector<double> weights(n, 0.0);
        std::vector<double> region_fill(n, 0.0);

        for(std::size_t i = 0; i < n; ++i)
        {
            // A point of the child's boundary is used: it is strictly
            // inside all of its ancestors and strictly outside its siblings
            // and descendants, so the immediate parent is never skipped.
            double px = m_contours[i].segments.empty()
                            ? 0.0 : m_contours[i].segments[0].x[0];
            double py = m_contours[i].segments.empty()
                            ? 0.0 : m_contours[i].segments[0].y[0];
            int best = -1;
            double best_area = 0.0;
            for(std::size_t j = 0; j < n; ++j)
            {
                if(i == j) continue;
                bool resolved = false;
                if(!point_inside(m_contours[j], px, py, resolved))
                {
                    if(!resolved) throw std::runtime_error(
                        "rasterizer_bezier_exact: contour containment is "
                        "numerically ambiguous");
                    continue;
                }
                double area = std::fabs(m_contours[j].signed_area);
                // A parent must enclose strictly more area than the child;
                // this keeps duplicate/zero-area boundaries from forming a
                // nesting cycle and matches the geometry of containment.
                double own = std::fabs(m_contours[i].signed_area);
                if(area <= own) continue;
                if(best < 0 || area < best_area)
                {
                    best = int(j);
                    best_area = area;
                }
            }
            parent[i] = best;
        }

        // Fill bit of the annular region just inside each contour.
        for(std::size_t i = 0; i < n; ++i)
        {
            int depth = 0;
            int k = int(i);
            while(parent[k] >= 0)
            {
                ++depth;
                k = parent[k];
                if(depth > int(n)) throw std::runtime_error(
                    "rasterizer_bezier_exact: cyclic contour nesting");
            }

            if(m_filling_rule == fill_even_odd)
            {
                region_fill[i] = ((depth + 1) % 2 == 1) ? 1.0 : 0.0;
            }
            else
            {
                int winding = 0;
                int a = int(i);
                while(a >= 0)
                {
                    winding += (m_contours[a].signed_area < 0.0) ? -1 : 1;
                    a = parent[a];
                }
                region_fill[i] = (winding != 0) ? 1.0 : 0.0;
            }
        }

        for(std::size_t i = 0; i < n; ++i)
        {
            double outside = (parent[i] >= 0) ? region_fill[parent[i]] : 0.0;
            weights[i] = region_fill[i] - outside;
        }

        // Accumulate per-pixel signed region areas.
        for(std::size_t i = 0; i < n; ++i)
        {
            if(weights[i] == 0.0) continue;
            const bezier_exact_contour& c = m_contours[i];
            double wgt = weights[i];

            if(c.minx > double(box.x2)) continue;
            if(c.maxx < double(box.x1)) continue;

            // A point x belongs to the pixel column [floor(x), floor(x)+1).
            int cx1 = int(std::floor(c.minx));
            int cx2 = int(std::floor(c.maxx)) + 1;
            if(cx1 < box.x1) cx1 = box.x1;
            if(cx2 > box.x2) cx2 = box.x2;

            int cy1 = int(std::floor(c.miny));
            int cy2 = int(std::floor(c.maxy)) + 1;
            if(cy1 < box.y1) cy1 = box.y1;
            if(cy2 > box.y2) cy2 = box.y2;

            for(int py = cy1; py < cy2; ++py)
            {
                std::size_t row = std::size_t(py - box.y1) * std::size_t(w);
                for(int px = cx1; px < cx2; ++px)
                {
                    double a = contour_pixel_area(c, double(px), double(py));
                    if(a != 0.0)
                        result[row + std::size_t(px - box.x1)] += wgt * a;
                }
            }
        }

        for(std::size_t k = 0; k < result.size(); ++k)
        {
            double v = result[k];
            if(!std::isfinite(v)) throw std::runtime_error(
                "rasterizer_bezier_exact: non-finite coverage value");
            if(v < 0.0) v = 0.0;
            if(v > 1.0) v = 1.0;
            result[k] = v;
        }
        return result;
    }

} // namespace agg
