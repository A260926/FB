#include "rasterizer/surface_lic.h"
#include "rasterizer/renderer.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "task_support/check.h"

namespace
{

using namespace surface_lic;

constexpr double PI = 3.14159265358979323846;

bool throws_invalid(const auto& fn)
{
    try { fn(); }
    catch(const std::invalid_argument&) { return true; }
    catch(...) { return false; }
    return false;
}

/* Oriented two-triangle band. Face A occupies intrinsic u in [0,4], face B
 * u in [-4,0]. With fold != 0 face B is rotated about the shared y-axis edge,
 * so the mesh is genuinely folded while staying intrinsically identical. */
Mesh make_band(double fold)
{
    const double c = std::cos(fold), s = std::sin(fold);
    Mesh m;
    m.positions = {
        Vec3(0, 0, 0), Vec3(4, 0, 0), Vec3(0, 2, 0),
        Vec3(float(-4.0 * c), 0.0f, float(4.0 * s))
    };
    m.triangles = {{{0, 1, 2}}, {{0, 2, 3}}};

    const Vec3 right(1, 0, 0);
    const Vec3 right_folded(float(c), 0.0f, float(-s));
    m.directions = {{{right, right, right}},
                    {{right_folded, right_folded, right_folded}}};

    /* affine noise n(u) = 0.5 + 0.05 u, attached per corner via its u coord */
    const auto nz = [](double u) { return 0.5 + 0.05 * u; };
    m.noise = {{{nz(0), nz(4), nz(0)}}, {{nz(0), nz(0), nz(-4)}}};
    return m;
}

/* Intrinsic band coordinates (u along the band axis, y across) of a point. */
void intrinsic(const Mesh&, uint32_t face, const std::array<double, 3>& b,
               double& u, double& y)
{
    if(face == 0)
    {
        u = 4.0 * b[1];
        y = 2.0 * b[2];
    }
    else
    {
        u = -4.0 * b[2];
        y = 2.0 * b[1];
    }
}

Vec3 world_point(const Mesh& m, uint32_t face, const std::array<double, 3>& b)
{
    const auto& t = m.triangles[face];
    Vec3 p(0, 0, 0);
    for(int i = 0; i < 3; i++) p = p + m.positions[t[i]] * float(b[i]);
    return p;
}

/* ---------------- topology ---------------- */

int topology_accepts_valid()
{
    Mesh m = make_band(0.3);
    m.positions.push_back(Vec3(9, 9, 0));
    m.positions.push_back(Vec3(11, 9, 0));
    m.positions.push_back(Vec3(9, 11, 0));
    m.triangles.push_back({{4, 5, 6}});
    m.directions.push_back({{Vec3(1, 0, 0), Vec3(1, 0, 0), Vec3(1, 0, 0)}});
    m.noise.push_back({{0.1, 0.2, 0.3}});

    bool ok = true;
    try { SurfaceLIC lic(m); (void)lic.evaluate(0, {0.5, 0.25, 0.25}, 1.0, 1e-7); }
    catch(...) { ok = false; }
    TASK_CHECK(ok);
    TASK_CHECK(m.triangles.size() == 3); /* boundaries + disconnected component kept */
    return 0;
}

int topology_rejects_nonfinite()
{
    Mesh m = make_band(0.0);
    Mesh bad = m; bad.positions[0].x = std::numeric_limits<float>::quiet_NaN();
    TASK_CHECK(throws_invalid([&] { SurfaceLIC x(bad); }));

    bad = m; bad.directions[1][2].z = std::numeric_limits<float>::infinity();
    TASK_CHECK(throws_invalid([&] { SurfaceLIC x(bad); }));

    bad = m; bad.noise[0][1] = std::nan("");
    TASK_CHECK(throws_invalid([&] { SurfaceLIC x(bad); }));

    bad = m; bad.noise[1][0] = 1.0001;
    TASK_CHECK(throws_invalid([&] { SurfaceLIC x(bad); }));

    bad = m; bad.noise[1][0] = -0.0001;
    TASK_CHECK(throws_invalid([&] { SurfaceLIC x(bad); }));
    return 0;
}

int topology_rejects_index_and_degenerate()
{
    Mesh m = make_band(0.0);
    Mesh bad = m; bad.triangles[0][0] = 42;
    TASK_CHECK(throws_invalid([&] { SurfaceLIC x(bad); }));

    bad = m; bad.triangles[0] = {{0, 1, 1}};
    TASK_CHECK(throws_invalid([&] { SurfaceLIC x(bad); }));

    bad = m;
    bad.positions.push_back(Vec3(8, 0, 0)); /* distinct, but collinear with 0,1 */
    bad.triangles[0] = {{0, 1, 4}};
    TASK_CHECK(throws_invalid([&] { SurfaceLIC x(bad); }));

    /* a distinct index sharing a position is not itself invalid: the face is
     * geometrically non-degenerate and the opened seam is just a boundary */
    Mesh seam = m;
    seam.positions.push_back(Vec3(0, 0, 0));
    seam.triangles[0][0] = 4;
    bool seam_ok = true;
    try { SurfaceLIC x(seam); } catch(...) { seam_ok = false; }
    TASK_CHECK(seam_ok);
    return 0;
}

int topology_rejects_duplicate()
{
    Mesh m = make_band(0.0);
    Mesh bad = m;
    bad.triangles.push_back({{2, 0, 1}}); /* same vertex set as face 0 */
    bad.directions.push_back(m.directions[0]);
    bad.noise.push_back(m.noise[0]);
    TASK_CHECK(throws_invalid([&] { SurfaceLIC x(bad); }));
    return 0;
}

int topology_rejects_nonmanifold_edge()
{
    Mesh m = make_band(0.0);
    m.positions.push_back(Vec3(2, 2, 0));
    m.triangles.push_back({{0, 2, 4}}); /* third face around edge (0,2) */
    m.directions.push_back(m.directions[0]);
    m.noise.push_back(m.noise[0]);
    TASK_CHECK(throws_invalid([&] { SurfaceLIC x(m); }));
    return 0;
}

int topology_rejects_wrong_orientation()
{
    Mesh m = make_band(0.0);
    m.triangles[1] = {{2, 0, 3}}; /* shared edge now traversed 0->2 in both */
    TASK_CHECK(throws_invalid([&] { SurfaceLIC x(m); }));
    return 0;
}

int topology_rejects_count_mismatch()
{
    Mesh m = make_band(0.0);
    Mesh bad = m; bad.directions.pop_back();
    TASK_CHECK(throws_invalid([&] { SurfaceLIC x(bad); }));
    bad = m; bad.noise.pop_back();
    TASK_CHECK(throws_invalid([&] { SurfaceLIC x(bad); }));
    return 0;
}

int topology_rejects_bad_queries()
{
    const SurfaceLIC lic(make_band(0.0));
    TASK_CHECK(throws_invalid([&] { lic.evaluate(9, {1, 0, 0}, 1.0, 1e-7); }));
    TASK_CHECK(throws_invalid([&] { lic.evaluate(0, {1, 0, 0}, -1.0, 1e-7); }));
    TASK_CHECK(throws_invalid([&] { lic.evaluate(0, {1, 0, 0},
                                                 std::numeric_limits<double>::infinity(), 1e-7); }));
    TASK_CHECK(throws_invalid([&] { lic.evaluate(0, {1, 0, 0}, 1.0, 0.0); }));
    TASK_CHECK(throws_invalid([&] { lic.evaluate(0, {1, 0, 0}, 1.0, -1e-7); }));
    TASK_CHECK(throws_invalid([&] { lic.evaluate(0, {-0.01, 0.5, 0.51}, 1.0, 1e-7); }));
    TASK_CHECK(throws_invalid([&] { lic.evaluate(0, {0.5, 0.5, std::nan("")}, 1.0, 1e-7); }));
    TASK_CHECK(throws_invalid([&] { lic.trace(0, {1, 0, 0}, std::nan(""), 1e-7); }));

    Renderer r(8, 8);
    Mat4 id; for(int i = 0; i < 4; ++i) id(i, i) = 1;
    TASK_CHECK(throws_invalid([&] { lic.draw(r, id, 1.0, 1e-7, Vec3(0, 0, 0)); }));
    TASK_CHECK(throws_invalid([&] { lic.draw(r, id, 1.0, 1e-7,
                                              Vec3(std::nan(""), 0, 1)); }));
    TASK_CHECK(throws_invalid([&] { lic.draw(r, id, -1.0, 1e-7, Vec3(0, 0, 1)); }));

    /* the 1e-12 bary tolerance: slightly negative is repaired, then normalized */
    bool ok = true;
    try { auto e = lic.evaluate(0, {-1e-13, 0.5, 0.5}, 0.0, 1e-7); (void)e; }
    catch(...) { ok = false; }
    TASK_CHECK(ok);
    return 0;
}

int topology_input_independence()
{
    Mesh m = make_band(0.2);
    SurfaceLIC lic(m);
    const Evaluation before = lic.evaluate(0, {0.5, 0.25, 0.25}, 1.2, 1e-8);

    m.positions[1].x = 12.0f;
    m.noise[0][1] = 0.0;
    m.triangles.clear();
    const Evaluation after = lic.evaluate(0, {0.5, 0.25, 0.25}, 1.2, 1e-8);
    TASK_CHECK(std::abs(before.value - after.value) < 1e-12);
    TASK_CHECK(std::abs(before.support_weight - after.support_weight) < 1e-12);

    SurfaceLIC moved = std::move(lic);
    const Evaluation again = moved.evaluate(0, {0.5, 0.25, 0.25}, 1.2, 1e-8);
    TASK_CHECK(std::abs(again.value - before.value) < 1e-12);
    return 0;
}

/* ---------------- transport ---------------- */

int transport_straight_arcs()
{
    const SurfaceLIC lic(make_band(0.0));
    const std::array<double, 3> q = {0.5, 0.25, 0.25}; /* intrinsic (1, .5) */

    for(double L : {0.5, 1.0, 1.5})
    {
        auto fwd = lic.trace(0, q, L, 1e-9);
        auto bwd = lic.trace(0, q, -L, 1e-9);
        TASK_CHECK(fwd.size() >= 2 && bwd.size() >= 2);
        TASK_CHECK(fwd.front().face == 0 && fwd.front().s == 0.0);
        TASK_CHECK(bwd.front().face == 0 && bwd.front().s == 0.0);
        TASK_CHECK(std::abs(fwd.back().s - L) < 1e-7);
        TASK_CHECK(std::abs(bwd.back().s - L) < 1e-7);
        for(size_t i = 1; i < fwd.size(); i++) TASK_CHECK(fwd[i].s >= fwd[i - 1].s);
        for(size_t i = 1; i < bwd.size(); i++) TASK_CHECK(bwd[i].s >= bwd[i - 1].s);
    }

    auto zero = lic.trace(0, q, 0.0, 1e-9);
    TASK_CHECK(zero.size() == 1 && zero[0].s == 0.0 && zero[0].face == 0);
    return 0;
}

int transport_edge_crossing_identity()
{
    const Mesh m = make_band(0.7);
    const SurfaceLIC lic(m);
    auto rec = lic.trace(0, {0.5, 0.25, 0.25}, -1.5, 1e-9);

    bool pair_found = false;
    for(size_t i = 0; i + 1 < rec.size(); i++)
    {
        if(rec[i].face == rec[i + 1].face) continue;
        pair_found = true;
        TASK_CHECK(rec[i].s == rec[i + 1].s);
        const Vec3 a = world_point(m, rec[i].face, rec[i].bary);
        const Vec3 b = world_point(m, rec[i + 1].face, rec[i + 1].bary);
        const double d = std::sqrt((a.x - b.x) * (a.x - b.x) +
                                   (a.y - b.y) * (a.y - b.y) +
                                   (a.z - b.z) * (a.z - b.z));
        TASK_CHECK(d < 1e-10);
    }
    TASK_CHECK(pair_found);
    return 0;
}

int transport_folded_unfolding()
{
    const SurfaceLIC flat(make_band(0.0));
    const SurfaceLIC folded(make_band(1.15));
    const std::array<double, 3> q = {0.5, 0.25, 0.25};

    auto tf = flat.trace(0, q, -1.5, 1e-10);
    auto td = folded.trace(0, q, -1.5, 1e-10);
    const Mesh mf = make_band(0.0), md = make_band(1.15);

    double uf, yf, ud, yd;
    intrinsic(mf, tf.back().face, tf.back().bary, uf, yf);
    intrinsic(md, td.back().face, td.back().bary, ud, yd);
    TASK_CHECK(std::abs(uf - ud) < 1e-7);
    TASK_CHECK(std::abs(yf - yd) < 1e-7);
    TASK_CHECK(std::abs(tf.back().s - td.back().s) < 1e-7);
    return 0;
}

int transport_varying_field_convergence()
{
    Mesh m = make_band(0.0);
    m.directions[0] = {{Vec3(1, 0, 0),
                        Vec3(float(std::cos(1.7)), float(std::sin(1.7)), 0),
                        Vec3(1, 0.4f, 0)}};
    const SurfaceLIC lic(m);
    const std::array<double, 3> q = {0.5, 0.25, 0.25};

    auto c1 = lic.trace(0, q, 1.0, 1e-4);
    auto c2 = lic.trace(0, q, 1.0, 1e-9);
    TASK_CHECK(c1.back().s == c2.back().s);
    double d = 0.0;
    for(int i = 0; i < 3; i++)
        d = std::max(d, std::abs(c1.back().bary[i] - c2.back().bary[i]));
    TASK_CHECK(d < 1e-4);
    return 0;
}

int transport_boundary_stop()
{
    const SurfaceLIC lic(make_band(0.0));
    /* forward from (1,.5) along +x leaves face A through the hypotenuse at
     * (3,.5): physical arc length 2, and the final point sits on edge v1-v2. */
    auto rec = lic.trace(0, {0.5, 0.25, 0.25}, 10.0, 1e-9);
    TASK_CHECK(std::abs(rec.back().s - 2.0) < 1e-7);
    TASK_CHECK(rec.back().face == 0);
    TASK_CHECK(rec.back().bary[0] < 1e-9);
    return 0;
}

int transport_zero_field_stop()
{
    Mesh m = make_band(0.0);
    for(auto& c : m.directions[0]) c = Vec3(0, 0, 0);
    const SurfaceLIC lic(m);
    auto rec = lic.trace(0, {0.5, 0.25, 0.25}, 3.0, 1e-8);
    TASK_CHECK(rec.size() == 1 && rec[0].s == 0.0);
    return 0;
}

int transport_vertex_stop()
{
    Mesh m;
    m.positions = {Vec3(0, 0, 0), Vec3(4, 0, 0), Vec3(0, 2, 0)};
    m.triangles = {{{0, 1, 2}}};
    const double l = std::sqrt(9.25);
    const Vec3 aim(float(-3.0 / l), float(-0.5 / l), 0);
    m.directions = {{{aim, aim, aim}}};
    m.noise = {{{0.2, 0.8, 0.5}}};
    const SurfaceLIC lic(m);

    /* the line field points along the chord; one of the two walk directions
     * must run straight into vertex 0 and stop there */
    bool reached = false;
    for(double signed_length : {10.0, -10.0})
    {
        auto rec = lic.trace(0, {0.0, 0.75, 0.25}, signed_length, 1e-9);
        const bool at_vertex = rec.back().bary[0] > 1.0 - 1e-8 &&
                               rec.back().bary[1] < 1e-8 && rec.back().bary[2] < 1e-8;
        if(at_vertex)
        {
            reached = true;
            TASK_CHECK(std::abs(rec.back().s - l) < 1e-6);
        }
    }
    TASK_CHECK(reached);
    return 0;
}

int transport_reversed_line_field()
{
    Mesh m = make_band(0.4);
    Mesh rev = m;
    for(auto& face : rev.directions)
        for(auto& d : face) d = -d;
    const SurfaceLIC a(m), b(rev);
    const std::array<double, 3> q = {0.5, 0.25, 0.25};

    for(int sign : {1, -1})
    {
        auto ra = a.trace(0, q, sign * 1.3, 1e-9);
        auto rb = b.trace(0, q, sign * 1.3, 1e-9);

        /* adaptive step boundaries may add a sample, so compare the distinct
         * face sequence, total arc and the physical endpoints */
        std::vector<uint32_t> fa, fb;
        for(const auto& r : ra) if(fa.empty() || fa.back() != r.face) fa.push_back(r.face);
        for(const auto& r : rb) if(fb.empty() || fb.back() != r.face) fb.push_back(r.face);
        TASK_CHECK(fa == fb);
        TASK_CHECK(std::abs(ra.back().s - rb.back().s) < 1e-8);
        const Vec3 pa = world_point(m, ra.back().face, ra.back().bary);
        const Vec3 pb = world_point(rev, rb.back().face, rb.back().bary);
        const double d = std::sqrt((pa.x - pb.x) * (pa.x - pb.x) +
                                   (pa.y - pb.y) * (pa.y - pb.y) +
                                   (pa.z - pb.z) * (pa.z - pb.z));
        TASK_CHECK(d < 1e-9);
    }
    return 0;
}

int transport_nonuniform_arc()
{
    /* planar fan of thin and wide triangles along x; straight x field */
    Mesh m;
    m.positions = {Vec3(0, 0, 0), Vec3(0, 1, 0),
                   Vec3(1, 0.02f, 0), Vec3(1, 0.98f, 0),
                   Vec3(4, 0, 0), Vec3(4, 1, 0)};
    m.triangles = {{{0, 2, 1}}, {{1, 2, 3}}, {{2, 4, 3}}, {{3, 4, 5}}};
    for(int f = 0; f < 4; f++)
        m.directions.push_back({{Vec3(1, 0, 0), Vec3(1, 0, 0), Vec3(1, 0, 0)}});
    for(int f = 0; f < 4; f++) m.noise.push_back({{0.3, 0.6, 0.9}});
    const SurfaceLIC lic(m);

    auto rec = lic.trace(0, {0.5, 0.0, 0.5}, 3.5, 1e-9); /* start (0,.5) */
    const Vec3 end = world_point(m, rec.back().face, rec.back().bary);
    TASK_CHECK(std::abs(end.x - 3.5) < 1e-6);
    TASK_CHECK(std::abs(rec.back().s - 3.5) < 1e-6);
    TASK_CHECK(rec.back().s > 0);
    return 0;
}

int transport_parallel_edge()
{
    /* field tangent to the shared edge (the y-axis): a walk launched exactly
     * on that edge must follow it on the starting face up to the endpoint
     * vertex, never jump across to the neighbor by arbitrary face id */
    Mesh m = make_band(0.5);
    for(auto& f : m.directions)
        for(auto& d : f) d = Vec3(0, 1, 0);
    const SurfaceLIC lic(m);
    const std::array<double, 3> q = {0.5, 0.0, 0.5}; /* midpoint of edge (0,2) */

    auto rec = lic.trace(0, q, 1.0, 1e-10);
    for(const auto& r : rec) TASK_CHECK(r.face == 0);
    TASK_CHECK(rec.back().bary[0] < 1e-8 && rec.back().bary[1] < 1e-8); /* vertex 2 */
    TASK_CHECK(std::abs(rec.back().s - 1.0) < 1e-7);

    /* launching into the face interior from the same edge point must not
     * produce a zero-length spurious crossing either */
    Mesh inward = make_band(0.5); /* +x field points into face A from the edge */
    const SurfaceLIC lic_in(inward);
    auto rec_in = lic_in.trace(0, q, 1.0, 1e-10);
    TASK_CHECK(rec_in.front().face == 0 && rec_in.front().s == 0.0);
    TASK_CHECK(rec_in[1].face == 0);
    return 0;
}

/* ---------------- convolution ---------------- */

int convolution_affine_exact()
{
    const SurfaceLIC lic(make_band(0.0));
    const std::array<double, 3> q = {0.5, 0.25, 0.25};
    const Evaluation e = lic.evaluate(0, q, 1.5, 1e-10);

    /* affine noise, symmetric full support -> weighted mean is local noise */
    TASK_CHECK(std::abs(e.value - 0.55) < 1e-7);
    TASK_CHECK(std::abs(e.support_weight - 1.5) < 1e-7);
    return 0;
}

int convolution_folded_planar_match()
{
    const SurfaceLIC flat(make_band(0.0));
    const SurfaceLIC folded(make_band(1.05));
    const std::array<double, 3> q = {0.5, 0.25, 0.25};

    for(double L : {0.5, 1.5, 3.0})
    {
        const Evaluation a = flat.evaluate(0, q, L, 1e-10);
        const Evaluation b = folded.evaluate(0, q, L, 1e-10);
        TASK_CHECK(std::abs(a.value - b.value) < 1e-8);
        TASK_CHECK(std::abs(a.support_weight - b.support_weight) < 1e-8);
    }
    return 0;
}

int convolution_constant_noise_invariance()
{
    Mesh m = make_band(0.6);
    for(auto& n : m.noise) n = {{0.37, 0.37, 0.37}};
    const SurfaceLIC lic(m);
    const Evaluation e = lic.evaluate(0, {0.5, 0.25, 0.25}, 3.0, 1e-8);
    TASK_CHECK(std::abs(e.value - 0.37) < 1e-9);
    TASK_CHECK(e.support_weight > 0.0); /* truncated but renormalized */
    return 0;
}

int convolution_boundary_renormalization()
{
    const SurfaceLIC lic(make_band(0.0));
    const Evaluation e = lic.evaluate(0, {0.5, 0.25, 0.25}, 3.0, 1e-10);

    /* support s in [-3, 2] with triangular weight w = 1 - |s|/3:
     * W = 17/6 and integral of w*s = -7/18 */
    const double wsum = 17.0 / 6.0;
    const double sw = -7.0 / 18.0;
    const double expected = 0.55 + 0.05 * (sw / wsum);
    TASK_CHECK(std::abs(e.support_weight - wsum) < 2e-6);
    TASK_CHECK(std::abs(e.value - expected) < 2e-6);
    TASK_CHECK(e.value >= 0.0 && e.value <= 1.0);
    return 0;
}

int convolution_zero_length_and_stop()
{
    const SurfaceLIC lic(make_band(0.0));
    const Evaluation e = lic.evaluate(0, {0.5, 0.25, 0.25}, 0.0, 1e-8);
    TASK_CHECK(e.support_weight == 0.0);
    TASK_CHECK(std::abs(e.value - 0.55) < 1e-12);

    Mesh z = make_band(0.0);
    for(auto& face : z.directions) for(auto& d : face) d = Vec3(0, 0, 0);
    const SurfaceLIC zero(z);
    const Evaluation ez = zero.evaluate(0, {0.5, 0.25, 0.25}, 2.0, 1e-8);
    TASK_CHECK(ez.support_weight == 0.0);
    TASK_CHECK(std::abs(ez.value - 0.55) < 1e-12);
    return 0;
}

int convolution_tolerance_convergence()
{
    Mesh m = make_band(0.0);
    m.directions[0] = {{Vec3(1, 0, 0),
                        Vec3(float(std::cos(1.3)), float(std::sin(1.3)), 0),
                        Vec3(1, 0.5f, 0)}};
    const SurfaceLIC lic(m);
    const std::array<double, 3> q = {0.5, 0.25, 0.25};

    const Evaluation coarse = lic.evaluate(0, q, 1.5, 1e-3);
    const Evaluation middle = lic.evaluate(0, q, 1.5, 1e-7);
    const Evaluation fine = lic.evaluate(0, q, 1.5, 1e-11);
    TASK_CHECK(std::abs(coarse.value - fine.value) < 1e-3);
    TASK_CHECK(std::abs(middle.value - fine.value) < 1e-7);
    TASK_CHECK(std::abs(middle.support_weight - fine.support_weight) < 1e-7);
    return 0;
}

/* ---------------- rendering ---------------- */

constexpr int RENDER_W = 24;
constexpr int RENDER_H = 24;

struct GrayImage
{
    std::vector<int> value;
    std::vector<float> depth;
};

GrayImage grab(Renderer& r, bool& grayscale)
{
    GrayImage img;
    img.value.assign(RENDER_W * RENDER_H, -1);
    img.depth.assign(RENDER_W * RENDER_H, 0.0f);
    grayscale = true;
    for(int y = 0; y < RENDER_H; y++)
        for(int x = 0; x < RENDER_W; x++)
        {
            const RGBA8 c = r.framebuffer().color()(x, y);
            if(c.x != c.y || c.y != c.z) grayscale = false;
            img.value[y * RENDER_W + x] = c.x;
            img.depth[y * RENDER_W + x] = r.framebuffer().depth()(x, y);
        }
    return img;
}

int rendering_basic_draw()
{
    const SurfaceLIC lic(make_band(0.0));
    Renderer r(RENDER_W, RENDER_H);
    r.options().culling = false;
    r.framebuffer().clear(Vec4(0, 0, 0, 1));
    Mat4 id; for(int i = 0; i < 4; ++i) id(i, i) = 1;
    lic.draw(r, id, 0.0, 1e-7, Vec3(0, 0, 1));

    bool gray = false;
    const GrayImage img = grab(r, gray);
    TASK_CHECK(gray);
    int lit = 0;
    for(int v : img.value) if(v > 0) lit++;
    TASK_CHECK(lit > 50);
    TASK_CHECK(std::abs(img.depth[RENDER_H / 2 * RENDER_W + RENDER_W / 2] - 0.5f) < 1e-6f);
    return 0;
}

int rendering_winding_invariance()
{
    Mesh a = make_band(0.3);
    Mesh b = a;
    for(size_t f = 0; f < b.triangles.size(); f++)
    {
        const auto t = b.triangles[f];
        const auto d = b.directions[f];
        const auto n = b.noise[f];
        b.triangles[f] = {{t[0], t[2], t[1]}};
        b.directions[f] = {{d[0], d[2], d[1]}};
        b.noise[f] = {{n[0], n[2], n[1]}};
    }
    const SurfaceLIC la(a), lb(b);
    Mat4 id; for(int i = 0; i < 4; ++i) id(i, i) = 1;

    Renderer ra(RENDER_W, RENDER_H), rb(RENDER_W, RENDER_H);
    ra.options().culling = false; rb.options().culling = false;
    ra.framebuffer().clear(Vec4(0, 0, 0, 1));
    rb.framebuffer().clear(Vec4(0, 0, 0, 1));
    la.draw(ra, id, 0.7, 1e-8, Vec3(0, 0, 1));
    lb.draw(rb, id, 0.7, 1e-8, Vec3(0, 0, 1));

    bool ga = false, gb = false;
    const GrayImage ia = grab(ra, ga), ib = grab(rb, gb);
    TASK_CHECK(ga && gb);
    /* culling off: reversed winding must leave the exact coverage mask
     * untouched (the oriented face normal legitimately flips shading) */
    for(size_t i = 0; i < ia.value.size(); i++)
        TASK_CHECK((ia.value[i] > 0) == (ib.value[i] > 0));
    return 0;
}

int rendering_camera_independence()
{
    const SurfaceLIC lic(make_band(0.0));

    Renderer ro(RENDER_W, RENDER_H);
    ro.options().culling = false;
    ro.framebuffer().clear(Vec4(0, 0, 0, 1));
    Mat4 id; for(int i = 0; i < 4; ++i) id(i, i) = 1;
    lic.draw(ro, id, 0.9, 1e-9, Vec3(0, 0, 1));

    /* perspective camera at distance d, chosen so x/y NDC match the ortho
     * view exactly, but every fragment now has w = d */
    const double d = 4.0;
    const float fov = float(2.0 * std::atan(1.0 / d));
    Mat4 persp = Mat4::perspective(fov, 1.0f, 0.1f, 50.0f) * Mat4::translation({0, 0, -float(d)});
    Renderer rp(RENDER_W, RENDER_H);
    rp.options().culling = false;
    rp.framebuffer().clear(Vec4(0, 0, 0, 1));
    lic.draw(rp, persp, 0.9, 1e-9, Vec3(0, 0, 1));

    bool go = false, gp = false;
    const GrayImage io = grab(ro, go), ip = grab(rp, gp);
    TASK_CHECK(go && gp);
    for(size_t i = 0; i < io.value.size(); i++)
        TASK_CHECK(std::abs(io.value[i] - ip.value[i]) <= 1);
    return 0;
}

/* six-plane homogeneous clip of one triangle, returning the clipped fan
 * polygon in normalized device coordinates */
std::vector<std::pair<double, double>> clipped_polygon_ndc(const std::array<Vec4, 3>& tri)
{
    struct P { double x, y, z, w; };
    auto clip_plane = [](std::vector<P> poly, int plane) {
        auto val = [&](const P& p) {
            switch(plane)
            {
            case 0: return p.w + p.x; case 1: return p.w - p.x;
            case 2: return p.w + p.y; case 3: return p.w - p.y;
            case 4: return p.w + p.z; default: return p.w - p.z;
            }
        };
        std::vector<P> out;
        for(size_t i = 0; i < poly.size(); i++)
        {
            const P& cur = poly[i];
            const P& prev = poly[(i + poly.size() - 1) % poly.size()];
            const double vc = val(cur), vp = val(prev);
            if(vc >= 0.0)
            {
                if(vp < 0.0)
                {
                    const double t = vp / (vp - vc);
                    out.push_back({prev.x + t * (cur.x - prev.x),
                                   prev.y + t * (cur.y - prev.y),
                                   prev.z + t * (cur.z - prev.z),
                                   prev.w + t * (cur.w - prev.w)});
                }
                out.push_back(cur);
            }
            else if(vp >= 0.0)
            {
                const double t = vp / (vp - vc);
                out.push_back({prev.x + t * (cur.x - prev.x),
                               prev.y + t * (cur.y - prev.y),
                               prev.z + t * (cur.z - prev.z),
                               prev.w + t * (cur.w - prev.w)});
            }
        }
        return out;
    };

    std::vector<P> poly;
    for(const auto& v : tri) poly.push_back({v.x, v.y, v.z, v.w});
    for(int plane = 0; plane < 6; plane++) poly = clip_plane(poly, plane);

    std::vector<std::pair<double, double>> ndc;
    for(const P& v : poly) ndc.push_back({v.x / v.w, v.y / v.w});
    return ndc;
}

/* distance from an NDC point to a clipped polygon edge set */
double distance_to_polygon(const std::vector<std::pair<double, double>>& ndc, double px, double py)
{
    double best = 1e9;
    for(size_t i = 0; i < ndc.size(); i++)
    {
        const auto [ax, ay] = ndc[i];
        const auto [bx, by] = ndc[(i + 1) % ndc.size()];
        const double dx = bx - ax, dy = by - ay;
        const double l2 = dx * dx + dy * dy;
        double t = l2 > 0.0 ? ((px - ax) * dx + (py - ay) * dy) / l2 : 0.0;
        t = std::clamp(t, 0.0, 1.0);
        const double qx = ax + t * dx, qy = ay + t * dy;
        best = std::min(best, std::hypot(px - qx, py - qy));
    }
    return best;
}

int rendering_near_clip_fan()
{
    /* two vertices in front of the camera, one behind it (negative w):
     * six-plane homogeneous clipping must produce a fan covering exactly the
     * analytically clipped, re-projected polygon */
    Mesh m;
    m.positions = {Vec3(-1.5f, -1.5f, -3.0f), Vec3(1.5f, -1.5f, -3.0f), Vec3(0.0f, 0.0f, 1.0f)};
    m.triangles = {{{0, 1, 2}}};
    m.directions = {{{Vec3(1, 0, 0), Vec3(1, 0, 0), Vec3(1, 0, 0)}}};
    m.noise = {{{0.7, 0.7, 0.7}}};
    const SurfaceLIC lic(m);

    Mat4 cam = Mat4::perspective(float(PI / 2.0), 1.0f, 0.5f, 50.0f);
    std::array<Vec4, 3> clip;
    for(int i = 0; i < 3; i++) clip[i] = cam * Vec4(m.positions[i], 1.0f);
    TASK_CHECK(clip[0].w > 0.0f && clip[1].w > 0.0f && clip[2].w < 0.0f);

    Renderer r(RENDER_W, RENDER_H);
    r.options().culling = false;
    r.framebuffer().clear(Vec4(0, 0, 0, 1));
    lic.draw(r, cam, 0.0, 1e-7, Vec3(0, 0, 1));
    bool gray = false;
    const GrayImage img = grab(r, gray);
    TASK_CHECK(gray);

    const auto ndc = clipped_polygon_ndc(clip);
    TASK_CHECK(ndc.size() >= 4); /* clipping a triangle produces a fan polygon */

    auto point_in_polygon = [&](double px, double py) {
        bool inside = false;
        for(size_t i = 0, j = ndc.size() - 1; i < ndc.size(); j = i++)
        {
            const double ax = ndc[i].first, ay = ndc[i].second;
            const double bx = ndc[j].first, by = ndc[j].second;
            if((ay > py) != (by > py) &&
               px < (bx - ax) * (py - ay) / (by - ay) + ax)
                inside = !inside;
        }
        return inside;
    };

    /* pixels strictly inside/outside the analytic clip polygon must agree
     * with the rasterized fan; only a thin boundary band is left unconstrained
     * to absorb the fill-rule difference of fan triangles vs. one polygon */
    const double pixel_span = 2.0 / RENDER_W;
    int inside_lit = 0, outside_unlit = 0, total_lit = 0;
    for(int y = 0; y < RENDER_H; y++)
        for(int x = 0; x < RENDER_W; x++)
        {
            const double px = (2.0 * (x + 0.5) / RENDER_W) - 1.0;
            const double py = (2.0 * (y + 0.5) / RENDER_H) - 1.0;
            const bool lit = img.value[y * RENDER_W + x] > 0;
            if(lit)
            {
                total_lit++;
                const float z = img.depth[y * RENDER_W + x];
                TASK_CHECK(std::isfinite(z) && z >= 0.0f && z <= 1.0f);
            }

            const double dist = distance_to_polygon(ndc, px, py);
            const bool in = point_in_polygon(px, py);
            if(dist > pixel_span)
            {
                if(in) { TASK_CHECK(lit); inside_lit++; }
                else { TASK_CHECK(!lit); outside_unlit++; }
            }
        }
    TASK_CHECK(inside_lit > 20 && outside_unlit > 20);
    TASK_CHECK(total_lit > 0);
    return 0;
}

int rendering_occlusion()
{
    Mesh m;
    m.positions = {Vec3(-0.8f, -0.8f, 0.2f), Vec3(0.8f, -0.8f, 0.2f), Vec3(0, 0.8f, 0.2f),
                   Vec3(-0.8f, -0.8f, 0.5f), Vec3(0.8f, -0.8f, 0.5f), Vec3(0, 0.8f, 0.5f)};
    m.triangles = {{{0, 1, 2}}, {{3, 4, 5}}};
    for(int f = 0; f < 2; f++)
        m.directions.push_back({{Vec3(1, 0, 0), Vec3(1, 0, 0), Vec3(1, 0, 0)}});
    m.noise = {{{0.9, 0.9, 0.9}}, {{0.1, 0.1, 0.1}}};
    const SurfaceLIC lic(m);

    Mat4 id; for(int i = 0; i < 4; ++i) id(i, i) = 1;
    Renderer r(RENDER_W, RENDER_H);
    r.options().culling = false;
    r.framebuffer().clear(Vec4(0, 0, 0, 1));
    lic.draw(r, id, 0.0, 1e-7, Vec3(0, 0, 1));

    const int center = r.framebuffer().color()(RENDER_W / 2, RENDER_H / 2).x;
    TASK_CHECK(center > 200); /* near, bright face wins */
    TASK_CHECK(std::abs(r.framebuffer().depth()(RENDER_W / 2, RENDER_H / 2) - 0.6f) < 1e-6f);
    return 0;
}

int rendering_perspective_center_query()
{
    /* triangle whose centroid lies on the view axis, so the center pixel
     * samples the original face at bary (1/3,1/3,1/3) under perspective.
     * Constant noise makes the LIC value uniform and the expected gray exact. */
    Mesh m;
    m.positions = {Vec3(-1.0f, -1.0f, 0), Vec3(1.0f, -1.0f, 0), Vec3(0.0f, 2.0f, 0)};
    m.triangles = {{{0, 1, 2}}};
    m.directions = {{{Vec3(1, 0, 0), Vec3(1, 0, 0), Vec3(1, 0, 0)}}};
    m.noise = {{{0.6, 0.6, 0.6}}};
    const SurfaceLIC lic(m);

    const double d = 3.0;
    const float fov = float(2.0 * std::atan(1.0 / d));
    const Mat4 cam = Mat4::perspective(fov, 1.0f, 0.1f, 50.0f) * Mat4::translation({0, 0, -float(d)});

    Renderer r(RENDER_W, RENDER_H);
    r.options().culling = false;
    r.framebuffer().clear(Vec4(0, 0, 0, 1));
    lic.draw(r, cam, 0.8, 1e-9, Vec3(0, 0, 1));

    const Evaluation e = lic.evaluate(0, {1.0 / 3.0, 1.0 / 3.0, 1.0 / 3.0}, 0.8, 1e-9);
    const int pixel = r.framebuffer().color()(RENDER_W / 2, RENDER_H / 2).x;
    TASK_CHECK(std::abs(e.value - 0.6) < 1e-9);
    TASK_CHECK(std::abs(pixel / 255.0 - e.value) < 2.0 / 255.0);

    /* angled light: gray = value * (0.1 + 0.9 / sqrt(2)) */
    Renderer r2(RENDER_W, RENDER_H);
    r2.options().culling = false;
    r2.framebuffer().clear(Vec4(0, 0, 0, 1));
    lic.draw(r2, cam, 0.8, 1e-9, Vec3(1, 0, 1));
    const int pixel2 = r2.framebuffer().color()(RENDER_W / 2, RENDER_H / 2).x;
    const double factor = 0.1 + 0.9 / std::sqrt(2.0);
    TASK_CHECK(std::abs(pixel2 / 255.0 - 0.6 * factor) < 2.0 / 255.0);

    /* non-constant noise: the center pixel must match the perspective-correct
     * centroid LIC query, not an affine (screen-space) interpolation */
    m.noise = {{{0.2, 0.8, 0.4}}};
    const SurfaceLIC lic2(m);
    Renderer r3(RENDER_W, RENDER_H);
    r3.options().culling = false;
    r3.framebuffer().clear(Vec4(0, 0, 0, 1));
    lic2.draw(r3, cam, 0.0, 1e-9, Vec3(0, 0, 1));
    const Evaluation ec = lic2.evaluate(0, {1.0 / 3.0, 1.0 / 3.0, 1.0 / 3.0}, 0.0, 1e-9);
    const int pixel3 = r3.framebuffer().color()(RENDER_W / 2, RENDER_H / 2).x;
    TASK_CHECK(std::abs(pixel3 / 255.0 - ec.value) < 2.0 / 255.0);
    return 0;
}

int rendering_custom_targets_preserved()
{
    /* SurfaceLIC must not interfere with the existing Program/custom-target
     * draw path or Buffer/BufferIndexed usage. */
    struct V { Vec4 p; };
    struct Out { Vec4 position; VARYING(position); };
    struct U {};
    Program<V, Out, U, Framebuffer<RGBAF, Depth>> program;
    program.onVertex([](const U&, const V& in, Out& o) { o.position = in.p; });
    program.onFragment([](const U&, const Out&, std::tuple<RGBAF&, Depth&> t)
    {
        std::get<0>(t) = RGBAF(0.1f, 0.2f, 0.3f, 1.0f);
        std::get<1>(t) = 0.42f;
    });

    BufferIndexed<V, unsigned> buffer;
    buffer.primitive = ePrimitive::TRIANGLES;
    buffer.vertices = {{{Vec4(-0.5f, -0.5f, 0, 1)}},
                       {{Vec4(0.5f, -0.5f, 0, 1)}},
                       {{Vec4(0, 0.5f, 0, 1)}}};
    buffer.indices = {0, 1, 2};

    Renderer r(RENDER_W, RENDER_H);
    r.options().culling = false;
    Framebuffer<RGBAF, Depth> custom(RENDER_W, RENDER_H);
    custom.clear();
    r.draw(program, buffer, custom);

    const RGBAF c = custom.target<0>()(RENDER_W / 2, RENDER_H / 2);
    TASK_CHECK(std::abs(c.x - 0.1f) < 1e-6f && std::abs(c.y - 0.2f) < 1e-6f &&
               std::abs(c.z - 0.3f) < 1e-6f);
    TASK_CHECK(std::abs(custom.depth()(RENDER_W / 2, RENDER_H / 2) - 0.42f) < 1e-6f);

    const SurfaceLIC lic(make_band(0.0));
    Mat4 id; for(int i = 0; i < 4; ++i) id(i, i) = 1;
    lic.draw(r, id, 0.5, 1e-8, Vec3(0, 0, 1));
    TASK_CHECK(r.framebuffer().color()(RENDER_W / 2, RENDER_H / 2).x > 0);
    return 0;
}

} // namespace

const task_case task_cases[] = {
    {"topology", "accepts_valid_mesh", topology_accepts_valid},
    {"topology", "rejects_nonfinite", topology_rejects_nonfinite},
    {"topology", "rejects_bad_index_and_degenerate", topology_rejects_index_and_degenerate},
    {"topology", "rejects_duplicate_face", topology_rejects_duplicate},
    {"topology", "rejects_nonmanifold_edge", topology_rejects_nonmanifold_edge},
    {"topology", "rejects_inconsistent_orientation", topology_rejects_wrong_orientation},
    {"topology", "rejects_array_size_mismatch", topology_rejects_count_mismatch},
    {"topology", "rejects_invalid_queries", topology_rejects_bad_queries},
    {"topology", "owns_independent_input_copy", topology_input_independence},

    {"transport", "straight_field_arc_lengths", transport_straight_arcs},
    {"transport", "edge_crossing_identity", transport_edge_crossing_identity},
    {"transport", "folded_band_unfolds_like_plane", transport_folded_unfolding},
    {"transport", "varying_field_converges", transport_varying_field_convergence},
    {"transport", "boundary_termination", transport_boundary_stop},
    {"transport", "zero_field_termination", transport_zero_field_stop},
    {"transport", "vertex_termination", transport_vertex_stop},
    {"transport", "reversed_directions_are_same_line_field", transport_reversed_line_field},
    {"transport", "nonuniform_triangles_physical_arc", transport_nonuniform_arc},
    {"transport", "parallel_edge_stays_on_face", transport_parallel_edge},

    {"convolution", "affine_noise_exact_average", convolution_affine_exact},
    {"convolution", "folded_matches_planar", convolution_folded_planar_match},
    {"convolution", "constant_noise_renormalization", convolution_constant_noise_invariance},
    {"convolution", "boundary_truncation_analytic", convolution_boundary_renormalization},
    {"convolution", "zero_length_and_immediate_stop", convolution_zero_length_and_stop},
    {"convolution", "tolerance_driven_convergence", convolution_tolerance_convergence},

    {"rendering", "indexed_draw_pixels_and_depth", rendering_basic_draw},
    {"rendering", "culling_off_winding_invariant", rendering_winding_invariance},
    {"rendering", "view_independent_grayscale", rendering_camera_independence},
    {"rendering", "homogeneous_near_clip_fan", rendering_near_clip_fan},
    {"rendering", "depth_occlusion_preserved", rendering_occlusion},
    {"rendering", "perspective_barycentric_query", rendering_perspective_center_query},
    {"rendering", "custom_framebuffer_path_preserved", rendering_custom_targets_preserved},
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
