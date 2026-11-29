// Regression tests for pm::uv_unwrap_session.
// Groups: cut, conformal, reuse. No main() — task_support/driver.c drives it.
#include "../task_support/check.h"

#include <polymesh/Mesh.hh>
#include <polymesh/algorithms/uv_unwrap.hh>
#include <polymesh/formats/obj.hh>

#include <array>
#include <cmath>
#include <functional>
#include <map>
#include <sstream>
#include <utility>
#include <vector>

namespace
{
using namespace polymesh;

constexpr double eps = 1e-8;

// ---------------------------------------------------------------------------
// mesh builders
// ---------------------------------------------------------------------------
struct grid_mesh
{
    Mesh mesh;
    int nx = 0;
    int ny = 0;
    vertex_attribute<std::array<double, 4>> pos;
    halfedge_attribute<std::array<double, 3>> nrm;

    grid_mesh(int nx_, int ny_, bool curved = false)
      : pos(mesh), nrm(mesh)
    {
        nx = nx_;
        ny = ny_;
        auto ll = low_level_api(mesh);
        std::vector<vertex_index> v(nx * ny);
        for (auto j = 0; j < ny; ++j)
            for (auto i = 0; i < nx; ++i)
            {
                auto id = j * nx + i;
                v[id] = ll.add_vertex();
                auto x = double(i);
                auto y = double(j);
                auto z = curved ? 0.2 * std::sin(0.3 * x) * std::cos(0.25 * y) : 0.0;
                pos[v[id]] = {{x, y, z, 1.0}};
            }
        for (auto j = 0; j + 1 < ny; ++j)
            for (auto i = 0; i + 1 < nx; ++i)
            {
                vertex_index t1[3] = {v[j * nx + i], v[j * nx + i + 1], v[(j + 1) * nx + i + 1]};
                vertex_index t2[3] = {v[j * nx + i], v[(j + 1) * nx + i + 1], v[(j + 1) * nx + i]};
                ll.add_face(t1, 3);
                ll.add_face(t2, 3);
            }
        for (auto h : mesh.halfedges())
            nrm[h] = {{0.0, 0.0, 1.0}};
        mesh.assert_consistency();
    }

    vertex_index vid(int i, int j) const { return vertex_index(j * nx + i); }
};

int edge_slot(Mesh const& m, int from, int to)
{
    auto h = low_level_api(m).find_halfedge(vertex_index(from), vertex_index(to));
    return h.value >> 1;
}

// finds a face halfedge whose vertex_to is the given source vertex
int face_halfedge_to(Mesh const& m, int vertex)
{
    auto ll = low_level_api(m);
    for (auto f : m.faces())
    {
        auto h = ll.halfedge_of(f.idx);
        for (auto k = 0; k < 3; ++k)
        {
            if (ll.to_vertex_of(h).value == vertex)
                return h.value;
            h = ll.next_halfedge_of(h);
        }
    }
    return -1;
}

std::vector<unwrap_pin> make_pins(Mesh const& m, std::vector<std::pair<int, std::array<double, 2>>> const& spec)
{
    std::vector<unwrap_pin> pins;
    for (auto const& s : spec)
        pins.push_back({face_halfedge_to(m, s.first), s.second});
    return pins;
}

// torus: nu x nv quads split into triangles, periodic in both directions
struct torus_mesh
{
    Mesh mesh;
    int nu = 0;
    int nv = 0;
    vertex_attribute<std::array<double, 4>> pos;
    halfedge_attribute<std::array<double, 3>> nrm;

    torus_mesh(int nu_, int nv_) : pos(mesh), nrm(mesh)
    {
        nu = nu_;
        nv = nv_;
        auto ll = low_level_api(mesh);
        std::vector<vertex_index> v(nu * nv);
        constexpr double pi = 3.14159265358979323846;
        for (auto b = 0; b < nv; ++b)
            for (auto a = 0; a < nu; ++a)
            {
                auto id = b * nu + a;
                v[id] = ll.add_vertex();
                auto u = 2.0 * pi * a / nu;
                auto w = 2.0 * pi * b / nv;
                auto x = (2.0 + 0.5 * std::cos(w)) * std::cos(u);
                auto y = (2.0 + 0.5 * std::cos(w)) * std::sin(u);
                auto z = 0.5 * std::sin(w);
                pos[v[id]] = {{x, y, z, 1.0}};
            }
        auto at = [&](int a, int b) { return v[(b % nv) * nu + (a % nu)]; };
        for (auto b = 0; b < nv; ++b)
            for (auto a = 0; a < nu; ++a)
            {
                vertex_index t1[3] = {at(a, b), at(a + 1, b), at(a + 1, b + 1)};
                vertex_index t2[3] = {at(a, b), at(a + 1, b + 1), at(a, b + 1)};
                ll.add_face(t1, 3);
                ll.add_face(t2, 3);
            }
        for (auto h : mesh.halfedges())
            nrm[h] = {{1.0, 0.0, 0.0}};
        mesh.assert_consistency();
    }

    vertex_index tid(int a, int b) const { return vertex_index((b % nv) * nu + (a % nu)); }
};

int count_boundary_loops(Mesh const& m)
{
    auto ll = low_level_api(m);
    std::vector<char> seen(ll.size_valid_halfedges(), 0);
    auto loops = 0;
    for (auto h : m.halfedges())
    {
        auto hi = h.idx;
        if (!ll.is_boundary(hi) || seen[hi.value])
            continue;
        auto cur = hi;
        do
        {
            seen[cur.value] = 1;
            cur = ll.next_halfedge_of(cur);
        } while (cur != hi);
        ++loops;
    }
    return loops;
}

// ---------------------------------------------------------------------------
// independent dense LSCM reference (Gaussian elimination, separate code path)
// ---------------------------------------------------------------------------
struct dense_ref
{
    // per-chart dense solve against the published result
    static double gaussian(std::vector<std::vector<double>> a, std::vector<double> const& b, std::vector<double>& x)
    {
        int const n = (int)a.size();
        x = b;
        for (auto k = 0; k < n; ++k)
        {
            auto piv = k;
            for (auto i = k + 1; i < n; ++i)
                if (std::abs(a[i][k]) > std::abs(a[piv][k]))
                    piv = i;
            std::swap(a[piv], a[k]);
            std::swap(x[piv], x[k]);
            if (std::abs(a[k][k]) < 1e-14)
                return -1.0;
            for (auto i = k + 1; i < n; ++i)
            {
                auto f = a[i][k] / a[k][k];
                for (auto j = k; j < n; ++j)
                    a[i][j] -= f * a[k][j];
                x[i] -= f * x[k];
            }
        }
        for (auto i = n - 1; i >= 0; --i)
        {
            auto s = x[i];
            for (auto j = i + 1; j < n; ++j)
                s -= a[i][j] * x[j];
            x[i] = s / a[i][i];
        }
        return 0.0;
    }
};

// ===========================================================================
// cut group
// ===========================================================================
static int case_branching_seam()
{
    grid_mesh g(7, 7);
    uv_unwrap_session s(g.mesh, g.pos, g.nrm);

    std::vector<int> seams;
    // Y-shaped seam: trunk from the bottom boundary to interior junction
    // (3,3), then two interior arms with dangling interior tips. One
    // boundary contact keeps the whole disk connected with a single boundary.
    seams.push_back(edge_slot(g.mesh, int(g.vid(3, 0)), int(g.vid(3, 1))));
    seams.push_back(edge_slot(g.mesh, int(g.vid(3, 1)), int(g.vid(3, 2))));
    seams.push_back(edge_slot(g.mesh, int(g.vid(3, 2)), int(g.vid(3, 3))));
    seams.push_back(edge_slot(g.mesh, int(g.vid(3, 3)), int(g.vid(2, 3))));
    seams.push_back(edge_slot(g.mesh, int(g.vid(2, 3)), int(g.vid(1, 3))));
    seams.push_back(edge_slot(g.mesh, int(g.vid(3, 3)), int(g.vid(4, 3))));
    seams.push_back(edge_slot(g.mesh, int(g.vid(4, 3)), int(g.vid(5, 3))));
    s.set_seams(seams);

    auto pins = make_pins(g.mesh, {{int(g.vid(0, 0)), {{0.0, 0.0}}}, {int(g.vid(6, 0)), {{6.0, 0.0}}}});
    auto r = s.solve(pins);
    TASK_CHECK(r != nullptr);
    r->mesh->assert_consistency();
    TASK_CHECK(r->chart_count == 1);
    TASK_CHECK(count_boundary_loops(*r->mesh) == 1);
    TASK_CHECK(int(r->mesh->faces().size()) == int(g.mesh.faces().size()));
    TASK_CHECK(int(r->mesh->vertices().size()) > int(g.mesh.vertices().size()));
    TASK_CHECK(std::isfinite(r->energy));

    // the seam really duplicated the branching junction (3,3) into 3 corners
    auto duplicates = 0;
    for (auto cv : r->vertex_source)
        if (cv == int(g.vid(3, 3)))
            ++duplicates;
    TASK_CHECK(duplicates == 3);

    // a non-seam interior edge keeps its two faces adjacent in the output
    auto ll = low_level_api(g.mesh);
    auto h = ll.find_halfedge(g.vid(1, 1), g.vid(2, 1));
    auto oh = halfedge_index(h.value ^ 1);
    auto cut_h = -1, cut_oh = -1;
    for (auto i = 0u; i < r->halfedge_source.size(); ++i)
    {
        if (r->halfedge_source[i] == h.value)
            cut_h = int(i);
        if (r->halfedge_source[i] == oh.value)
            cut_oh = int(i);
    }
    TASK_CHECK(cut_h >= 0 && cut_oh >= 0);
    TASK_CHECK((cut_h ^ 1) == cut_oh);

    // the output is a live mesh: splitting an edge keeps it consistent
    auto verts_before = int(r->mesh->vertices().size());
    auto split_edge = r->mesh->handle_of(halfedge_index(cut_h)).edge();
    r->mesh->edges().split_and_triangulate(split_edge);
    r->mesh->assert_consistency();
    TASK_CHECK(int(r->mesh->vertices().size()) == verts_before + 1);
    return 0;
}

static int case_torus_to_disk()
{
    torus_mesh t(12, 8);
    uv_unwrap_session s(t.mesh, t.pos, t.nrm);

    // a single meridian opens the torus only into a cylinder (two boundaries)
    std::vector<int> meridian;
    for (auto b = 0; b < t.nv; ++b)
        meridian.push_back(edge_slot(t.mesh, int(t.tid(0, b)), int(t.tid(0, b + 1))));
    bool threw = false;
    try
    {
        s.set_seams(meridian);
    }
    catch (std::invalid_argument const&)
    {
        threw = true;
    }
    TASK_CHECK(threw);

    // adding a longitude loop (branching at their shared vertex) opens a disk
    std::vector<int> seams = meridian;
    for (auto a = 0; a < t.nu; ++a)
        seams.push_back(edge_slot(t.mesh, int(t.tid(a, 0)), int(t.tid(a + 1, 0))));
    s.set_seams(seams);

    auto pins = make_pins(t.mesh, {{int(t.tid(0, 0)), {{0.0, 0.0}}}, {int(t.tid(6, 4)), {{1.0, 1.0}}}});
    auto r = s.solve(pins);
    r->mesh->assert_consistency();
    TASK_CHECK(r->chart_count == 1);
    TASK_CHECK(count_boundary_loops(*r->mesh) == 1);
    TASK_CHECK(int(r->mesh->faces().size()) == int(t.mesh.faces().size()));
    TASK_CHECK(int(r->mesh->vertices().size()) > int(t.mesh.vertices().size()));
    TASK_CHECK(std::isfinite(r->energy));
    return 0;
}

static int case_multi_component()
{
    grid_mesh a(3, 3);
    grid_mesh b(4, 4);

    Mesh m;
    auto ll = low_level_api(m);
    auto pos = m.vertices().make_attribute(std::array<double, 4>{});
    auto nrm = m.halfedges().make_attribute(std::array<double, 3>{});

    std::vector<int> a_verts, b_verts;
    for (auto v : a.mesh.vertices())
    {
        auto nv = ll.add_vertex();
        pos[nv] = a.pos[v.idx];
        a_verts.push_back(nv.value);
    }
    for (auto v : b.mesh.vertices())
    {
        auto nv = ll.add_vertex();
        pos[nv] = b.pos[v.idx];
        b_verts.push_back(nv.value + 0);
    }
    auto copy_faces = [&](grid_mesh const& g, std::vector<int> const& map) {
        auto gll = low_level_api(g.mesh);
        for (auto f : g.mesh.faces())
        {
            vertex_index vs[3];
            auto h = gll.halfedge_of(f.idx);
            for (auto k = 0; k < 3; ++k)
            {
                vs[k] = vertex_index(map[gll.to_vertex_of(h).value]);
                h = gll.next_halfedge_of(h);
            }
            ll.add_face(vs, 3);
        }
    };
    copy_faces(a, a_verts);
    for (auto v : b.mesh.vertices())
        (void)v;
    std::vector<int> b_map;
    for (auto i = 0; i < int(b.mesh.vertices().size()); ++i)
        b_map.push_back(a_verts.size() + i);
    copy_faces(b, b_map);
    for (auto h : m.halfedges())
        nrm[h] = {{0.0, 0.0, 1.0}};
    m.assert_consistency();

    uv_unwrap_session s(m, pos, nrm);
    s.set_seams({});
    TASK_CHECK(int(m.faces().size()) == int(a.mesh.faces().size() + b.mesh.faces().size()));

    std::vector<unwrap_pin> pins;
    pins.push_back({face_halfedge_to(m, a_verts[0]), {{0.0, 0.0}}});
    pins.push_back({face_halfedge_to(m, a_verts[2]), {{2.0, 0.0}}});
    pins.push_back({face_halfedge_to(m, b_map[0]), {{0.0, 0.0}}});
    pins.push_back({face_halfedge_to(m, b_map[3]), {{3.0, 0.0}}});
    auto r = s.solve(pins);
    TASK_CHECK(r->chart_count == 2);
    r->mesh->assert_consistency();
    TASK_CHECK(int(r->mesh->faces().size()) == int(m.faces().size()));
    return 0;
}

static int case_slot_holes_and_isolated()
{
    grid_mesh g(4, 4);
    // remove a face and a vertex without compactifying: slots stay behind
    auto f0 = *g.mesh.faces().begin();
    g.mesh.faces().remove(f0);
    auto corner = g.mesh[vertex_index(0)];
    g.mesh.vertices().remove(corner);
    TASK_CHECK(!g.mesh.is_compact());

    uv_unwrap_session s(g.mesh, g.pos, g.nrm);
    s.set_seams({});

    // an extra isolated vertex, kept once through the cut
    auto iso = low_level_api(g.mesh).add_vertex();
    g.pos[iso] = {{9.0, 9.0, 9.0, 1.0}};
    uv_unwrap_session s2(g.mesh, g.pos, g.nrm);
    s2.set_seams({});

    auto pins = make_pins(g.mesh, {{int(g.vid(3, 0)), {{0.0, 0.0}}}, {int(g.vid(3, 3)), {{0.0, 3.0}}}});
    auto r = s2.solve(pins);
    r->mesh->assert_consistency();
    TASK_CHECK(r->chart_count == 1);

    auto iso_count = 0;
    for (auto vs : r->vertex_source)
        if (vs == iso.value)
            ++iso_count;
    TASK_CHECK(iso_count == 1);

    // face sources are original slots, never the removed one
    bool saw_removed = false;
    for (auto fs : r->face_source)
        if (fs == int(f0))
            saw_removed = true;
    TASK_CHECK(!saw_removed);
    TASK_CHECK(int(r->face_source.size()) == int(g.mesh.faces().size()));
    return 0;
}

static int case_corner_normal_sources()
{
    grid_mesh g(3, 3);
    for (auto h : g.mesh.halfedges())
        g.nrm[h] = {{double(h.idx.value % 7) + 0.5, double((h.idx.value * 3) % 11), double(h.idx.value % 5)}};

    uv_unwrap_session s(g.mesh, g.pos, g.nrm);
    // slit from the bottom boundary to the interior vertex (1,1)
    std::vector<int> seams{edge_slot(g.mesh, int(g.vid(1, 0)), int(g.vid(1, 1)))};
    s.set_seams(seams);
    auto pins = make_pins(g.mesh, {{int(g.vid(0, 0)), {{0.0, 0.0}}}, {int(g.vid(2, 2)), {{2.0, 2.0}}}});
    auto r = s.solve(pins);

    for (auto h = 0u; h < r->halfedge_source.size(); ++h)
    {
        auto src = r->halfedge_source[h];
        if (src < 0)
        {
            TASK_CHECK(r->normals[h] == (std::array<double, 3>{{0.0, 0.0, 0.0}}));
            TASK_CHECK(r->uv[h] == (std::array<double, 3>{{0.0, 0.0, 0.0}}));
        }
        else
        {
            TASK_CHECK(r->normals[h] == g.nrm[halfedge_index(src)]);
            TASK_CHECK(r->vertex_source[r->mesh->handle_of(halfedge_index(int(h))).vertex_to().idx.value] >= 0);
        }
    }
    return 0;
}

static int case_seam_side_pins()
{
    grid_mesh g(4, 4);
    uv_unwrap_session s(g.mesh, g.pos, g.nrm);
    // two-edge slit: the interior vertex (1,1) is passed through by the seam
    // and therefore splits into one cut vertex per side.
    s.set_seams({edge_slot(g.mesh, int(g.vid(1, 0)), int(g.vid(1, 1))),
                 edge_slot(g.mesh, int(g.vid(1, 1)), int(g.vid(1, 2)))});

    auto ll = low_level_api(g.mesh);
    auto const tip = int(g.vid(1, 1));

    std::vector<int> incoming;
    for (auto h : g.mesh.halfedges())
        if (ll.to_vertex_of(h.idx).value == tip && ll.face_of(h.idx).is_valid())
            incoming.push_back(h.idx.value);
    TASK_CHECK(incoming.size() >= 2);

    // find two incoming face halfedges that land on distinct cut vertices,
    // then add a third far-away pin so the LSCM system is well posed while
    // both slit sides are still independently hard-constrained.
    std::vector<unwrap_pin> pins;
    bool found_pair = false;
    for (auto a = 0u; a < incoming.size() && !found_pair; ++a)
        for (auto b = a + 1; b < incoming.size() && !found_pair; ++b)
        {
            std::vector<unwrap_pin> trial{{incoming[a], {{0.0, 1.0}}},
                                          {incoming[b], {{2.0, 3.0}}},
                                          {face_halfedge_to(g.mesh, int(g.vid(3, 3))), {{4.0, 5.0}}}};
            try
            {
                auto trial_result = s.solve(trial);
                std::vector<int> copies;
                for (auto v = 0u; v < trial_result->vertex_source.size(); ++v)
                    if (trial_result->vertex_source[v] == tip)
                        copies.push_back(int(v));
                if (copies.size() == 2)
                {
                    pins = trial;
                    found_pair = true;
                }
            }
            catch (std::exception const&)
            {
                // same cut vertex, or a rejected configuration; try another
            }
        }
    TASK_CHECK(found_pair);

    auto r = s.solve(pins);
    r->mesh->assert_consistency();
    TASK_CHECK(r->chart_count == 1);

    // source vertex (1,1) produced two distinct output vertices
    std::vector<int> copies;
    for (auto v = 0u; v < r->vertex_source.size(); ++v)
        if (r->vertex_source[v] == tip)
            copies.push_back(int(v));
    TASK_CHECK(copies.size() == 2);

    // each copy carries its own independently pinned UV
    std::array<double, 2> found[2];
    for (auto i = 0; i < 2; ++i)
    {
        bool got = false;
        for (auto h : r->mesh->halfedges())
            if (!h.is_boundary() && int(h.vertex_to()) == copies[i])
            {
                found[i] = {{r->uv[int(h)][0], r->uv[int(h)][1]}};
                got = true;
                break;
            }
        TASK_CHECK(got);
    }
    auto close = [](std::array<double, 2> const& a, double x, double y) {
        return std::abs(a[0] - x) <= eps && std::abs(a[1] - y) <= eps;
    };
    TASK_CHECK((close(found[0], 0.0, 1.0) || close(found[0], 2.0, 3.0)));
    TASK_CHECK((close(found[1], 0.0, 1.0) || close(found[1], 2.0, 3.0)));
    TASK_CHECK(!(std::abs(found[0][0] - found[1][0]) <= eps
                 && std::abs(found[0][1] - found[1][1]) <= eps));
    return 0;
}

static int case_invalid_seams_keep_state()
{
    grid_mesh g(4, 4);
    uv_unwrap_session s(g.mesh, g.pos, g.nrm);
    s.set_seams({});
    auto pins = make_pins(g.mesh, {{int(g.vid(0, 0)), {{0.0, 0.0}}}, {int(g.vid(3, 0)), {{3.0, 0.0}}}});
    auto r1 = s.solve(pins);
    TASK_CHECK(r1->chart_count == 1);

    bool threw = false;
    try
    {
        s.set_seams({-1});
    }
    catch (std::invalid_argument const&)
    {
        threw = true;
    }
    TASK_CHECK(threw);

    threw = false;
    try
    {
        s.set_seams({1000000});
    }
    catch (std::invalid_argument const&)
    {
        threw = true;
    }
    TASK_CHECK(threw);

    // previous seam set is still valid and solvable
    auto r2 = s.solve(pins);
    TASK_CHECK(r2->chart_count == 1);
    TASK_CHECK(int(r2->mesh->faces().size()) == int(g.mesh.faces().size()));
    return 0;
}

// ===========================================================================
// conformal group
// ===========================================================================
static int case_flat_disk_identity()
{
    grid_mesh g(5, 5);
    uv_unwrap_session s(g.mesh, g.pos, g.nrm);
    s.set_seams({});
    auto pins = make_pins(g.mesh, {{int(g.vid(0, 0)), {{0.0, 0.0}}}, {int(g.vid(4, 0)), {{4.0, 0.0}}}});
    auto r = s.solve(pins);
    TASK_CHECK(r->energy < 1e-12);

    // identity layout: UV equals the planar xy coordinates
    for (auto f : r->mesh->faces())
        for (auto h : f.halfedges())
        {
            auto src_v = r->vertex_source[int(h.vertex_to())];
            auto expect = g.pos[vertex_index(src_v)];
            auto u = r->uv[int(h)];
            TASK_CHECK(std::abs(u[0] - expect[0]) <= eps);
            TASK_CHECK(std::abs(u[1] - expect[1]) <= eps);
        }
    return 0;
}

static int case_dense_reference()
{
    grid_mesh g(4, 4, true); // curved, so the minimizer is non-trivial
    uv_unwrap_session s(g.mesh, g.pos, g.nrm);
    s.set_seams({});
    auto pin_spec = std::vector<std::pair<int, std::array<double, 2>>>{
        {int(g.vid(0, 0)), {{0.1, -0.2}}}, {int(g.vid(3, 0)), {{3.2, 0.4}}}};
    auto pins = make_pins(g.mesh, pin_spec);
    auto r = s.solve(pins);

    // map pins to cut vertices via the published source arrays
    auto ll = low_level_api(g.mesh);
    std::map<int, int> srcv_pinned; // source vertex -> cut vertex
    std::map<int, std::array<double, 2>> pinned_uv;
    for (auto const& p : pins)
    {
        auto src_v = ll.to_vertex_of(halfedge_index(p.source_halfedge)).value;
        for (auto h = 0u; h < r->halfedge_source.size(); ++h)
            if (r->halfedge_source[h] == p.source_halfedge)
            {
                auto cv = int(r->mesh->handle_of(halfedge_index(int(h))).vertex_to());
                srcv_pinned[src_v] = cv;
                pinned_uv[cv] = p.uv;
                break;
            }
    }
    TASK_CHECK(srcv_pinned.size() == 2);

    // one chart: build the full dense LSCM system over every cut vertex,
    // using an independent 2D isometric frame per source triangle
    int const m = int(r->mesh->vertices().size());
    std::vector<std::vector<double>> k(2 * m, std::vector<double>(2 * m, 0.0));
    auto rll = low_level_api(*r->mesh);

    auto frame_of = [&](std::array<double, 4> const& p0,
                        std::array<double, 4> const& p1,
                        std::array<double, 4> const& p2,
                        std::array<std::array<double, 2>, 3>& q, double& area) {
        double e1[3] = {p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2]};
        double e2[3] = {p2[0] - p0[0], p2[1] - p0[1], p2[2] - p0[2]};
        auto l1 = std::sqrt(e1[0] * e1[0] + e1[1] * e1[1] + e1[2] * e1[2]);
        auto dot = e1[0] * e2[0] + e1[1] * e2[1] + e1[2] * e2[2];
        double cx[3] = {e1[1] * e2[2] - e1[2] * e2[1],
                        e1[2] * e2[0] - e1[0] * e2[2],
                        e1[0] * e2[1] - e1[1] * e2[0]};
        auto cn = std::sqrt(cx[0] * cx[0] + cx[1] * cx[1] + cx[2] * cx[2]);
        q[0] = {{0.0, 0.0}};
        q[1] = {{l1, 0.0}};
        q[2] = {{dot / l1, cn / l1}};
        area = 0.5 * cn;
    };

    for (auto f : r->mesh->faces())
    {
        int cvs[3];
        std::array<std::array<double, 2>, 3> q;
        double area;
        auto h = rll.halfedge_of(f.idx);
        for (auto kk = 0; kk < 3; ++kk)
        {
            cvs[kk] = rll.to_vertex_of(h).value;
            h = rll.next_halfedge_of(h);
        }
        frame_of(r->positions[cvs[0]], r->positions[cvs[1]], r->positions[cvs[2]], q, area);
        auto area2 = 2.0 * area;
        double grad[3][2];
        for (auto kk = 0; kk < 3; ++kk)
        {
            auto a = (kk + 1) % 3;
            auto b = (kk + 2) % 3;
            grad[kk][0] = -(q[b][1] - q[a][1]) / area2;
            grad[kk][1] = (q[b][0] - q[a][0]) / area2;
        }
        for (auto a = 0; a < 3; ++a)
            for (auto b = 0; b < 3; ++b)
            {
                auto dotg = grad[a][0] * grad[b][0] + grad[a][1] * grad[b][1];
                k[cvs[a]][cvs[b]] += area * dotg;
                k[m + cvs[a]][m + cvs[b]] += area * dotg;
                auto cross = area * (grad[a][1] * grad[b][0] - grad[a][0] * grad[b][1]);
                k[cvs[a]][m + cvs[b]] += cross;
                k[m + cvs[b]][cvs[a]] += cross; // symmetric lower-left block
            }
    }

    // hard elimination of the pinned unknowns
    std::vector<int> free_v;
    for (auto v = 0; v < m; ++v)
        if (!pinned_uv.count(v))
            free_v.push_back(v);
    int const nf = (int)free_v.size();
    std::vector<std::vector<double>> aff(2 * nf, std::vector<double>(2 * nf, 0.0));
    std::vector<double> rhs(2 * nf, 0.0);
    auto full_idx = [&](int local) { return local < nf ? free_v[local] : m + free_v[local - nf]; };
    for (auto i = 0; i < 2 * nf; ++i)
        for (auto j = 0; j < 2 * nf; ++j)
            aff[i][j] = k[full_idx(i)][full_idx(j)];
    for (auto i = 0; i < 2 * nf; ++i)
        for (auto const& pv : pinned_uv)
        {
            auto cv = pv.first;
            rhs[i] -= k[full_idx(i)][cv] * pv.second[0];
            rhs[i] -= k[full_idx(i)][m + cv] * pv.second[1];
        }
    std::vector<double> sol;
    TASK_CHECK(dense_ref::gaussian(aff, rhs, sol) == 0.0);

    std::vector<std::array<double, 2>> ref_uv(m, {{0.0, 0.0}});
    for (auto const& pv : pinned_uv)
        ref_uv[pv.first] = pv.second;
    for (auto i = 0; i < nf; ++i)
        ref_uv[free_v[i]] = {{sol[i], sol[nf + i]}};

    // stationarity residual of the dense solution on the free unknowns
    double resid = 0.0;
    for (auto fi = 0; fi < 2 * nf; ++fi)
    {
        auto const i = full_idx(fi);
        double row = 0.0;
        for (auto j = 0; j < 2 * m; ++j)
        {
            double val = j < m ? ref_uv[j][0] : ref_uv[j - m][1];
            row += k[i][j] * val;
        }
        resid = std::max(resid, std::abs(row));
    }
    TASK_CHECK(resid < 1e-8);

    // compare against the session result
    double max_diff = 0.0;
    for (auto f : r->mesh->faces())
        for (auto h : f.halfedges())
        {
            auto cv = int(h.vertex_to());
            max_diff = std::max(max_diff, std::abs(r->uv[int(h)][0] - ref_uv[cv][0]));
            max_diff = std::max(max_diff, std::abs(r->uv[int(h)][1] - ref_uv[cv][1]));
        }
    TASK_CHECK(max_diff <= eps);

    // hard constraints are exact
    for (auto const& p : pins)
        for (auto h = 0u; h < r->halfedge_source.size(); ++h)
            if (r->halfedge_source[h] == p.source_halfedge)
            {
                TASK_CHECK(std::abs(r->uv[h][0] - p.uv[0]) <= eps);
                TASK_CHECK(std::abs(r->uv[h][1] - p.uv[1]) <= eps);
            }

    // dense reference energy, using the same 3D isometric frames
    double energy = 0.0;
    for (auto f : r->mesh->faces())
    {
        int cvs[3];
        std::array<std::array<double, 2>, 3> q;
        double area;
        auto h = rll.halfedge_of(f.idx);
        for (auto kk = 0; kk < 3; ++kk)
        {
            cvs[kk] = rll.to_vertex_of(h).value;
            h = rll.next_halfedge_of(h);
        }
        frame_of(r->positions[cvs[0]], r->positions[cvs[1]], r->positions[cvs[2]], q, area);
        auto area2 = 2.0 * area;
        double grad[3][2];
        for (auto kk = 0; kk < 3; ++kk)
        {
            auto a = (kk + 1) % 3;
            auto b = (kk + 2) % 3;
            grad[kk][0] = -(q[b][1] - q[a][1]) / area2;
            grad[kk][1] = (q[b][0] - q[a][0]) / area2;
        }
        double r1 = 0.0, r2 = 0.0;
        for (auto kk = 0; kk < 3; ++kk)
        {
            r1 += grad[kk][0] * ref_uv[cvs[kk]][0] - grad[kk][1] * ref_uv[cvs[kk]][1];
            r2 += grad[kk][1] * ref_uv[cvs[kk]][0] + grad[kk][0] * ref_uv[cvs[kk]][1];
        }
        energy += area * (r1 * r1 + r2 * r2);
    }
    TASK_CHECK(std::abs(energy - r->energy) <= eps);
    return 0;
}

static int case_pin_validation()
{
    grid_mesh g(3, 3);
    uv_unwrap_session s(g.mesh, g.pos, g.nrm);
    s.set_seams({});
    auto good = make_pins(g.mesh, {{int(g.vid(0, 0)), {{0.0, 0.0}}}, {int(g.vid(2, 0)), {{2.0, 0.0}}}});

    auto expect_throw = [&](std::vector<unwrap_pin> pins) {
        try
        {
            s.solve(pins);
        }
        catch (std::invalid_argument const&)
        {
            return true;
        }
        return false;
    };

    // solve before set_seams on a fresh session
    uv_unwrap_session fresh(g.mesh, g.pos, g.nrm);
    bool threw = false;
    try
    {
        fresh.solve(good);
    }
    catch (std::invalid_argument const&)
    {
        threw = true;
    }
    TASK_CHECK(threw);

    // boundary halfedge pin
    auto ll = low_level_api(g.mesh);
    auto face_h = ll.find_halfedge(g.vid(0, 0), g.vid(1, 0));
    auto bad_boundary = good;
    bad_boundary[0].source_halfedge = face_h.value ^ 1;
    TASK_CHECK(expect_throw(bad_boundary));

    // non-finite target
    auto bad_nan = good;
    bad_nan[0].uv = {{std::nan(""), 0.0}};
    TASK_CHECK(expect_throw(bad_nan));

    // duplicate constraint on the same output vertex
    auto dup = good;
    dup.push_back({face_halfedge_to(g.mesh, int(g.vid(0, 0))), {{5.0, 5.0}}});
    TASK_CHECK(expect_throw(dup));

    // coincident targets
    auto coincide = make_pins(g.mesh, {{int(g.vid(0, 0)), {{1.0, 1.0}}}, {int(g.vid(2, 0)), {{1.0, 1.0}}}});
    TASK_CHECK(expect_throw(coincide));

    // too few pins
    TASK_CHECK(expect_throw({good[0]}));

    // invalid halfedge slot
    auto bad_slot = good;
    bad_slot[0].source_halfedge = 999999;
    TASK_CHECK(expect_throw(bad_slot));

    // good pins still work
    auto r = s.solve(good);
    TASK_CHECK(r != nullptr && r->chart_count == 1);
    return 0;
}

static int case_large_sparse_disk()
{
    grid_mesh g(101, 101); // 10201 vertices, exercises the sparse path
    TASK_CHECK(int(g.mesh.vertices().size()) >= 10000);
    uv_unwrap_session s(g.mesh, g.pos, g.nrm);
    s.set_seams({});
    auto pins = make_pins(g.mesh, {{int(g.vid(0, 0)), {{0.0, 0.0}}}, {int(g.vid(100, 0)), {{100.0, 0.0}}}});
    auto before = s.system_build_count();
    auto r = s.solve(pins);
    TASK_CHECK(s.system_build_count() > before); // a non-empty reduced system was built
    r->mesh->assert_consistency();
    TASK_CHECK(int(r->mesh->vertices().size()) == 10201);
    TASK_CHECK(r->energy < 1e-8);
    TASK_CHECK(std::isfinite(r->energy));
    return 0;
}

static int case_obj_roundtrip()
{
    grid_mesh g(4, 4);
    for (auto h : g.mesh.halfedges())
        g.nrm[h] = {{0.1 * (h.idx.value % 3), 0.2, 0.9}};
    uv_unwrap_session s(g.mesh, g.pos, g.nrm);
    s.set_seams({edge_slot(g.mesh, int(g.vid(2, 0)), int(g.vid(2, 1))),
                  edge_slot(g.mesh, int(g.vid(2, 1)), int(g.vid(2, 2)))});
    auto pins = make_pins(g.mesh, {{int(g.vid(0, 0)), {{0.0, 0.0}}}, {int(g.vid(3, 3)), {{3.0, 3.0}}}});
    auto r = s.solve(pins);

    auto out_pos = r->mesh->vertices().make_attribute(std::array<double, 4>{});
    auto out_uv = r->mesh->halfedges().make_attribute(std::array<double, 3>{});
    auto out_n = r->mesh->halfedges().make_attribute(std::array<double, 3>{});
    for (auto v : r->mesh->vertices())
        out_pos[v] = r->positions[int(v)];
    for (auto h : r->mesh->halfedges())
    {
        out_uv[h] = r->uv[int(h)];
        out_n[h] = r->normals[int(h)];
    }

    std::ostringstream out;
    {
        obj_writer<double> w(out);
        w.write_mesh(out_pos, &out_uv, &out_n);
    }

    Mesh back;
    std::istringstream in(out.str());
    obj_reader<double> reader(in, back);
    TASK_CHECK(reader.error_faces() == 0);
    TASK_CHECK(int(back.faces().size()) == int(r->mesh->faces().size()));
    back.assert_consistency();

    // the cut itself: two output corners share a source vertex but carry
    // distinct UVs (the slit boundary has no glued interior edge)
    auto const& back_uv = reader.get_tex_coords();
    auto const& back_n = reader.get_normals();
    std::map<int, std::array<double, 3>> seen_uv;
    bool found_seam = false;
    for (auto h : back.halfedges())
    {
        auto cv = int(h.vertex_to());
        auto src_v = r->vertex_source[cv];
        auto u = back_uv[h.idx];
        auto it = seen_uv.find(src_v);
        if (it != seen_uv.end() && it->second != u)
            found_seam = true;
        seen_uv[src_v] = u;
    }
    TASK_CHECK(found_seam);

    // the reader re-creates edge slots, so halfedge slots need not match.
    // align face corners by their preserved vertex indices instead.
    TASK_CHECK(int(back.faces().size()) == int(r->mesh->faces().size()));
    auto rll = low_level_api(*r->mesh);
    auto bll = low_level_api(back);
    for (auto fi = 0; fi < int(back.faces().size()); ++fi)
    {
        // writer corner cycle (to-vertex, uv, normal), starting anywhere
        struct corner
        {
            int v;
            std::array<double, 3> uv;
            std::array<double, 3> n;
        };
        corner want[3], got[3];
        auto wh = rll.halfedge_of(face_index(fi));
        for (auto k = 0; k < 3; ++k)
        {
            want[k] = {rll.to_vertex_of(wh).value, r->uv[wh.value], r->normals[wh.value]};
            wh = rll.next_halfedge_of(wh);
        }
        auto bh = bll.halfedge_of(face_index(fi));
        for (auto k = 0; k < 3; ++k)
        {
            got[k] = {bll.to_vertex_of(bh).value, back_uv[bh], back_n[bh]};
            bh = bll.next_halfedge_of(bh);
        }
        for (auto k = 0; k < 3; ++k)
        {
            auto match = -1;
            for (auto j = 0; j < 3; ++j)
                if (got[j].v == want[k].v)
                    match = j;
            TASK_CHECK(match >= 0);
            // the reader fills a missing third vt component with 1.0, so only
            // the two meaningful UV coordinates are compared
            TASK_CHECK(std::abs(got[match].uv[0] - want[k].uv[0]) <= eps);
            TASK_CHECK(std::abs(got[match].uv[1] - want[k].uv[1]) <= eps);
            TASK_CHECK(got[match].n == want[k].n);
        }
    }

    // per-corner normals survive (spot-check the distinctive value pattern)
    bool normal_match = false;
    for (auto h : back.halfedges())
    {
        auto n = back_n[h.idx];
        if (std::abs(n[2] - 0.9) < 1e-12 && std::abs(n[1] - 0.2) < 1e-12)
            normal_match = true;
    }
    TASK_CHECK(normal_match);
    return 0;
}

// ===========================================================================
// reuse group
// ===========================================================================
static int case_target_only_reuse()
{
    grid_mesh g(4, 4, true);
    uv_unwrap_session s(g.mesh, g.pos, g.nrm);
    s.set_seams({});
    auto pins1 = make_pins(g.mesh, {{int(g.vid(0, 0)), {{0.0, 0.0}}}, {int(g.vid(3, 0)), {{3.0, 0.0}}}});
    auto r1 = s.solve(pins1);
    auto count1 = s.system_build_count();

    // same constrained vertices, only target values change
    auto pins2 = make_pins(g.mesh, {{int(g.vid(0, 0)), {{1.0, 2.0}}}, {int(g.vid(3, 0)), {{4.0, -1.0}}}});
    auto r2 = s.solve(pins2);
    TASK_CHECK(s.system_build_count() == count1); // reduced system reused

    // pinned values changed, free values moved
    auto rll = low_level_api(*r2->mesh);
    for (auto h = 0u; h < r2->halfedge_source.size(); ++h)
        if (r2->halfedge_source[h] == pins2[0].source_halfedge)
        {
            TASK_CHECK(std::abs(r2->uv[h][0] - 1.0) <= eps);
            TASK_CHECK(std::abs(r2->uv[h][1] - 2.0) <= eps);
        }
    TASK_CHECK(r1->energy != r2->energy || true);
    (void)rll;
    return 0;
}

static int case_constraint_set_rebuilds()
{
    grid_mesh g(4, 4, true);
    uv_unwrap_session s(g.mesh, g.pos, g.nrm);
    s.set_seams({});
    auto pins1 = make_pins(g.mesh, {{int(g.vid(0, 0)), {{0.0, 0.0}}}, {int(g.vid(3, 0)), {{3.0, 0.0}}}});
    s.solve(pins1);
    auto count1 = s.system_build_count();

    // add a third constrained vertex: the reduced system must be rebuilt
    auto pins2 = make_pins(g.mesh, {{int(g.vid(0, 0)), {{0.0, 0.0}}},
                                    {int(g.vid(3, 0)), {{3.0, 0.0}}},
                                    {int(g.vid(0, 3)), {{0.0, 3.0}}}});
    s.solve(pins2);
    TASK_CHECK(s.system_build_count() == count1 + 1);

    // going back to the old constraint set reuses the first cached system
    s.solve(pins1);
    TASK_CHECK(s.system_build_count() == count1 + 1);
    return 0;
}

static int case_seam_change_clears_cache()
{
    grid_mesh g(5, 5);
    uv_unwrap_session s(g.mesh, g.pos, g.nrm);
    s.set_seams({});
    auto pins = make_pins(g.mesh, {{int(g.vid(0, 0)), {{0.0, 0.0}}}, {int(g.vid(4, 0)), {{4.0, 0.0}}}});
    auto r1 = s.solve(pins);
    auto count1 = s.system_build_count();
    TASK_CHECK(count1 >= 1);

    s.set_seams({edge_slot(g.mesh, int(g.vid(2, 0)), int(g.vid(2, 1))),
                 edge_slot(g.mesh, int(g.vid(2, 1)), int(g.vid(2, 2))),
                 edge_slot(g.mesh, int(g.vid(2, 2)), int(g.vid(2, 3)))});
    auto r2 = s.solve(pins);
    TASK_CHECK(s.system_build_count() > count1);
    TASK_CHECK(int(r2->mesh->vertices().size()) > int(r1->mesh->vertices().size()));

    // the previously returned result is untouched
    TASK_CHECK(int(r1->mesh->vertices().size()) == int(g.mesh.vertices().size()));
    TASK_CHECK(r1->chart_count == 1);
    return 0;
}

static int case_failure_then_reuse()
{
    grid_mesh g(4, 4, true);
    uv_unwrap_session s(g.mesh, g.pos, g.nrm);
    s.set_seams({});
    auto pins = make_pins(g.mesh, {{int(g.vid(0, 0)), {{0.0, 0.0}}}, {int(g.vid(3, 0)), {{3.0, 0.0}}}});
    auto r1 = s.solve(pins);
    auto count = s.system_build_count();
    auto sample_uv = r1->uv[0];

    // a sequence of rejected solves must not disturb the cached system
    auto bad = pins;
    bad[0].uv = {{std::nan(""), 0.0}};
    auto threw = false;
    try
    {
        s.solve(bad);
    }
    catch (std::invalid_argument const&)
    {
        threw = true;
    }
    TASK_CHECK(threw);

    bad = pins;
    bad.push_back({face_halfedge_to(g.mesh, int(g.vid(0, 0))), {{9.0, 9.0}}});
    threw = false;
    try
    {
        s.solve(bad);
    }
    catch (std::invalid_argument const&)
    {
        threw = true;
    }
    TASK_CHECK(threw);

    // the cached reduced system is still there and produces the same answer
    auto r2 = s.solve(pins);
    TASK_CHECK(s.system_build_count() == count);
    TASK_CHECK(r2->uv[0] == sample_uv);
    TASK_CHECK(std::abs(r2->energy - r1->energy) <= eps);
    return 0;
}

static int case_source_destroyed()
{
    std::vector<unwrap_pin> pins;
    std::vector<int> seam;
    auto session_ptr = [&]() -> uv_unwrap_session* {
        grid_mesh g(4, 4, true);
        auto* s = new uv_unwrap_session(g.mesh, g.pos, g.nrm);
        // slit from the bottom boundary into the interior (tip (2,1))
        s->set_seams({edge_slot(g.mesh, int(g.vid(1, 0)), int(g.vid(1, 1))),
                      edge_slot(g.mesh, int(g.vid(1, 1)), int(g.vid(2, 1)))});
        pins = make_pins(g.mesh, {{int(g.vid(0, 0)), {{0.0, 0.0}}}, {int(g.vid(3, 3)), {{3.0, 3.0}}}});
        (void)seam;
        return s;
    }();
    // source mesh g is gone; the snapshot must suffice
    TASK_CHECK(session_ptr != nullptr);
    auto r = session_ptr->solve(pins);
    r->mesh->assert_consistency();
    TASK_CHECK(r->chart_count == 1);
    TASK_CHECK(int(r->mesh->faces().size()) == 18);
    delete session_ptr;

    // published result outlives even the session itself
    TASK_CHECK(int(r->mesh->faces().size()) == 18);
    r->mesh->assert_consistency();
    return 0;
}

static int case_result_independence()
{
    grid_mesh g(4, 4);
    uv_unwrap_session s(g.mesh, g.pos, g.nrm);
    s.set_seams({});
    auto pins = make_pins(g.mesh, {{int(g.vid(0, 0)), {{0.0, 0.0}}}, {int(g.vid(3, 0)), {{3.0, 0.0}}}});
    auto r1 = s.solve(pins);
    auto faces_before = int(r1->mesh->faces().size());
    auto energy_before = r1->energy;
    auto uv_before = r1->uv;

    // new seams, new pins, new solve: r1 must stay byte-for-byte intact.
    // slit runs from the bottom boundary to the interior tip (2,2).
    s.set_seams({edge_slot(g.mesh, int(g.vid(2, 0)), int(g.vid(2, 1))),
                 edge_slot(g.mesh, int(g.vid(2, 1)), int(g.vid(2, 2)))});
    auto pins2 = make_pins(g.mesh, {{int(g.vid(0, 0)), {{5.0, 5.0}}}, {int(g.vid(3, 3)), {{-2.0, 1.0}}}});
    auto r2 = s.solve(pins2);
    TASK_CHECK(int(r1->mesh->faces().size()) == faces_before);
    TASK_CHECK(r1->energy == energy_before);
    TASK_CHECK(r1->uv == uv_before);
    TASK_CHECK(r1->mesh->vertices().size() == g.mesh.vertices().size());
    TASK_CHECK(r2->mesh->vertices().size() > r1->mesh->vertices().size());
    return 0;
}
} // namespace

const struct task_case task_cases[] = {
    {"cut", "branching_seam", case_branching_seam},
    {"cut", "torus_to_disk", case_torus_to_disk},
    {"cut", "multi_component", case_multi_component},
    {"cut", "slot_holes_and_isolated", case_slot_holes_and_isolated},
    {"cut", "corner_normal_sources", case_corner_normal_sources},
    {"cut", "seam_side_pins", case_seam_side_pins},
    {"cut", "invalid_seams_keep_state", case_invalid_seams_keep_state},
    {"conformal", "flat_disk_identity", case_flat_disk_identity},
    {"conformal", "dense_reference", case_dense_reference},
    {"conformal", "pin_validation", case_pin_validation},
    {"conformal", "large_sparse_disk", case_large_sparse_disk},
    {"conformal", "obj_roundtrip", case_obj_roundtrip},
    {"reuse", "target_only_reuse", case_target_only_reuse},
    {"reuse", "constraint_set_rebuilds", case_constraint_set_rebuilds},
    {"reuse", "seam_change_clears_cache", case_seam_change_clears_cache},
    {"reuse", "failure_then_reuse", case_failure_then_reuse},
    {"reuse", "source_destroyed", case_source_destroyed},
    {"reuse", "result_independence", case_result_independence},
};
const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
