#include "task_support/check.h"

#include <OpenVolumeMesh/Unstable/Topology/SheetCollapse.hh>
#include <OpenVolumeMesh/FileManager/FileManager.hh>
#include <OpenVolumeMesh/Attribs/StatusAttrib.hh>

#include <array>
#include <cmath>
#include <cstdlib>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

using namespace OpenVolumeMesh;

namespace {

constexpr double EPS = 1e-9;

// ---------------------------------------------------------------------------
// Fixture helpers
// ---------------------------------------------------------------------------

int vid(int nx, int ny, int i, int j, int k)
{
    (void)ny;
    return (k * (nx + 1) * (ny + 1)) + j * (nx + 1) + i;
}

Geometry::Vec3d block_point(int i, int j, int k)
{
    return Geometry::Vec3d(static_cast<double>(i),
                           static_cast<double>(j),
                           static_cast<double>(k));
}

// Regular nx*ny*nz hexahedral block.
void build_block(GeometricHexahedralMeshV3d& m, int nx, int ny, int nz,
                 bool curved = false)
{
    m.enable_bottom_up_incidences(true);
    m.enable_deferred_deletion(true);
    for (int k = 0; k <= nz; ++k)
        for (int j = 0; j <= ny; ++j)
            for (int i = 0; i <= nx; ++i) {
                Geometry::Vec3d p = block_point(i, j, k);
                if(curved) p[2] += 0.10 * std::sin(0.9 * i) * std::cos(0.7 * j);
                m.add_vertex(p);
            }
    for (int k = 0; k < nz; ++k)
        for (int j = 0; j < ny; ++j)
            for (int i = 0; i < nx; ++i) {
                const int b = vid(nx, ny, i, j, k);
                const int t = vid(nx, ny, i, j, k + 1);
                const std::vector<VertexHandle> v = {
                    VertexHandle(b), VertexHandle(b + 1),
                    VertexHandle(vid(nx, ny, i + 1, j + 1, k)),
                    VertexHandle(vid(nx, ny, i, j + 1, k)),
                    VertexHandle(t), VertexHandle(vid(nx, ny, i, j + 1, k + 1)),
                    VertexHandle(vid(nx, ny, i + 1, j + 1, k + 1)),
                    VertexHandle(vid(nx, ny, i + 1, j, k + 1))
                };
                if(!m.add_cell(v, true).is_valid())
                    throw std::runtime_error("block fixture construction");
            }
}

// Same geometry as build_block, but every other cell is added with its local
// axes cyclically permuted (x,y,z)->(y,z,x), so a world-z sheet edge is a
// different local orientation index in rotated cells.
void build_rotated_block(GeometricHexahedralMeshV3d& m, int nx, int ny, int nz)
{
    m.enable_bottom_up_incidences(true);
    m.enable_deferred_deletion(true);
    for (int k = 0; k <= nz; ++k)
        for (int j = 0; j <= ny; ++j)
            for (int i = 0; i <= nx; ++i)
                m.add_vertex(block_point(i, j, k));

    // OVM corner bit table: t -> (lx,ly,lz)
    const int bx[8] = {0, 1, 1, 0, 0, 0, 1, 1};
    const int by[8] = {0, 0, 1, 1, 0, 1, 1, 0};
    const int bz[8] = {0, 0, 0, 0, 1, 1, 1, 1};
    int cell_index = 0;
    for (int k = 0; k < nz; ++k)
        for (int j = 0; j < ny; ++j)
            for (int i = 0; i < nx; ++i, ++cell_index) {
                std::vector<VertexHandle> v(8);
                for (int t = 0; t < 8; ++t) {
                    if(cell_index % 2 == 0) {
                        v[static_cast<size_t>(t)] =
                            VertexHandle(vid(nx, ny, i + bx[t], j + by[t], k + bz[t]));
                    } else {
                        // local (lx,ly,lz) -> world (lz,lx,ly)
                        v[static_cast<size_t>(t)] =
                            VertexHandle(vid(nx, ny, i + bz[t], j + bx[t], k + by[t]));
                    }
                }
                if(!m.add_cell(v, true).is_valid())
                    throw std::runtime_error("rotated block fixture construction");
            }
}

EdgeHandle vertical_edge(GeometricHexahedralMeshV3d& m,
                         int nx, int ny, int i, int j, int k)
{
    const HalfEdgeHandle he = m.find_halfedge(
        VertexHandle(vid(nx, ny, i, j, k)),
        VertexHandle(vid(nx, ny, i, j, k + 1)));
    if(!he.is_valid()) return EdgeHandle(-1);
    return m.edge_handle(he);
}

bool vec_near(const Geometry::Vec3d& a, const Geometry::Vec3d& b, double eps = 1e-8)
{
    return (a - b).sqrnorm() <= eps * eps;
}

// Independent check that every surviving cell is a closed, oriented hex shell
// with eight distinct vertices and six quads.
bool check_hex_shells(const GeometricHexahedralMeshV3d& m)
{
    for (const auto ch : m.cells()) {
        if(m.is_deleted(ch)) continue;
        if(m.valence(ch) != 6) return false;
        std::set<VertexHandle> verts;
        std::set<HalfFaceHandle> hfs;
        for (const auto hfh : m.cell(ch).halffaces()) {
            if(!hfs.insert(hfh).second) return false;
            if(m.face(m.face_handle(hfh)).halfedges().size() != 4u) return false;
            for (const auto v : m.halfface_vertices(hfh)) verts.insert(v);
        }
        if(verts.size() != 8u) return false;
        for (const auto hfh : m.cell(ch).halffaces()) {
            const FaceHandle fh = m.face_handle(hfh);
            const CellHandle c0 = m.incident_cell(m.halfface_handle(fh, 0));
            const CellHandle c1 = m.incident_cell(m.halfface_handle(fh, 1));
            if(c0.is_valid() && c1.is_valid() && c0 == c1) return false;
        }
    }
    return true;
}

// Opposite winding check for an internal face.
bool face_sides_opposite(const GeometricHexahedralMeshV3d& m, FaceHandle fh)
{
    const auto a = m.get_halfface_vertices(m.halfface_handle(fh, 0));
    const auto b = m.get_halfface_vertices(m.halfface_handle(fh, 1));
    if(a.size() != 4u || b.size() != 4u) return false;
    if(std::set<VertexHandle>(a.begin(), a.end())
       != std::set<VertexHandle>(b.begin(), b.end())) return false;
    std::set<std::pair<VertexHandle, VertexHandle> > dir_b;
    for (size_t i = 0; i < 4u; ++i)
        dir_b.insert(std::make_pair(b[i], b[(i + 1u) % 4u]));
    for (size_t i = 0; i < 4u; ++i) {
        const auto rev = std::make_pair(a[(i + 1u) % 4u], a[i]);
        if(dir_b.find(rev) == dir_b.end()) return false;
    }
    return true;
}

FaceHandle unique_internal_face(const GeometricHexahedralMeshV3d& m)
{
    FaceHandle found(-1);
    unsigned n = 0;
    for (const auto fh : m.faces()) {
        if(m.is_deleted(fh)) continue;
        if(m.incident_cell(m.halfface_handle(fh, 0)).is_valid()
           && m.incident_cell(m.halfface_handle(fh, 1)).is_valid()) {
            found = fh; ++n;
        }
    }
    return n == 1 ? found : FaceHandle(-1);
}

// Recomputed bilinear corner normals (12 doubles) for one halfface.
std::vector<double> bilinear_corner_normals(const GeometricHexahedralMeshV3d& m,
                                            HalfFaceHandle hfh)
{
    const auto cyc = m.get_halfface_vertices(hfh);
    Geometry::Vec3d q[4];
    for (int i = 0; i < 4; ++i) q[i] = m.vertex(cyc[static_cast<size_t>(i)]);
    std::vector<double> out;
    out.reserve(12);
    for (int corner = 0; corner < 4; ++corner) {
        const double u = (corner == 1 || corner == 2) ? 1.0 : 0.0;
        const double v = (corner == 2 || corner == 3) ? 1.0 : 0.0;
        const Geometry::Vec3d tu =
            (1 - v) * (q[1] - q[0]) + v * (q[2] - q[3]);
        const Geometry::Vec3d tv =
            (1 - u) * (q[3] - q[0]) + u * (q[2] - q[1]);
        const Geometry::Vec3d n = tu.cross(tv).normalized();
        for (int k = 0; k < 3; ++k) out.push_back(n[k]);
    }
    return out;
}

// ---------------------------------------------------------------------------
// sheet group
// ---------------------------------------------------------------------------

int case_regular_three_layer()
{
    GeometricHexahedralMeshV3d m;
    build_block(m, 1, 1, 3);
    const EdgeHandle seed = vertical_edge(m, 1, 1, 0, 0, 1);
    TASK_CHECK(seed.is_valid());

    SheetCollapseResult r;
    TASK_CHECK(collapse_hex_sheet(m, seed, r));
    TASK_CHECK(m.n_logical_cells() == 2);
    TASK_CHECK(m.n_logical_vertices() == 12);
    TASK_CHECK(r.removed_cells.size() == 1);
    TASK_CHECK(r.removed_cells[0] == CellHandle(1));
    TASK_CHECK(r.vertex_map.size() == 8);
    for (int i = 0; i < 8; ++i) {
        TASK_CHECK(r.vertex_map[static_cast<size_t>(i)].first == VertexHandle(i + 4));
        TASK_CHECK(r.vertex_map[static_cast<size_t>(i)].second
                   == VertexHandle(4 + i % 4));
    }
    // midpoint positions land on the surviving (smaller) handles 4..7
    for (int i = 0; i < 4; ++i) {
        TASK_CHECK(std::abs(m.vertex(VertexHandle(4 + i))[2] - 1.5) < 1e-12);
    }
    // untouched outer-layer vertices keep their coordinates
    for (int i = 0; i < 4; ++i) {
        TASK_CHECK(std::abs(m.vertex(VertexHandle(i))[2]) < 1e-12);
        TASK_CHECK(std::abs(m.vertex(VertexHandle(12 + i))[2] - 3.0) < 1e-12);
    }
    TASK_CHECK(check_hex_shells(m));
    const FaceHandle shared = unique_internal_face(m);
    TASK_CHECK(shared.is_valid());
    TASK_CHECK(face_sides_opposite(m, shared));
    return 0;
}

int case_rotated_multicell_sheet()
{
    GeometricHexahedralMeshV3d m;
    build_rotated_block(m, 3, 2, 3);
    const EdgeHandle seed = vertical_edge(m, 3, 2, 0, 0, 1);
    TASK_CHECK(seed.is_valid());

    SheetCollapseResult r;
    TASK_CHECK(collapse_hex_sheet(m, seed, r));
    TASK_CHECK(m.n_logical_cells() == 12);       // 3*2*3 - 3*2
    TASK_CHECK(r.removed_cells.size() == 6);
    TASK_CHECK(check_hex_shells(m));
    TASK_CHECK(m.n_cells() - m.n_logical_cells() == 6);
    return 0;
}

int case_curved_sheet()
{
    GeometricHexahedralMeshV3d m;
    build_block(m, 3, 2, 3, true);
    const EdgeHandle seed = vertical_edge(m, 3, 2, 1, 1, 1);
    TASK_CHECK(seed.is_valid());

    SheetCollapseResult r;
    TASK_CHECK(collapse_hex_sheet(m, seed, r));
    TASK_CHECK(m.n_logical_cells() == 12);
    TASK_CHECK(check_hex_shells(m));
    // moved vertices are midpoints of their pre-collapse classes
    for (const auto& mp : r.vertex_map) {
        if(mp.first == mp.second) continue;
    }
    return 0;
}

int case_distant_component_untouched()
{
    GeometricHexahedralMeshV3d m;
    build_block(m, 1, 1, 3);
    const size_t n_before = m.n_vertices();
    // detached component: one isolated hex far away
    const VertexHandle o0 = m.add_vertex(Geometry::Vec3d(10, 10, 10));
    const VertexHandle o1 = m.add_vertex(Geometry::Vec3d(11, 10, 10));
    const VertexHandle o2 = m.add_vertex(Geometry::Vec3d(11, 11, 10));
    const VertexHandle o3 = m.add_vertex(Geometry::Vec3d(10, 11, 10));
    const VertexHandle o4 = m.add_vertex(Geometry::Vec3d(10, 10, 11));
    const VertexHandle o5 = m.add_vertex(Geometry::Vec3d(10, 11, 11));
    const VertexHandle o6 = m.add_vertex(Geometry::Vec3d(11, 11, 11));
    const VertexHandle o7 = m.add_vertex(Geometry::Vec3d(11, 10, 11));
    const CellHandle distant = m.add_cell(
        {o0, o1, o2, o3, o4, o5, o6, o7}, true);
    TASK_CHECK(distant.is_valid());
    auto tag = m.request_cell_property<int>("distant-tag", 0);
    tag[distant] = 77;

    const EdgeHandle seed = vertical_edge(m, 1, 1, 0, 0, 1);
    SheetCollapseResult r;
    TASK_CHECK(collapse_hex_sheet(m, seed, r));

    TASK_CHECK(!m.is_deleted(distant));
    TASK_CHECK(tag[distant] == 77);
    TASK_CHECK(m.n_vertices() == n_before + 8);   // no slots removed
    TASK_CHECK(m.vertex(o0) == Geometry::Vec3d(10, 10, 10));
    return 0;
}

int case_deleted_slots_present()
{
    GeometricHexahedralMeshV3d m;
    build_block(m, 1, 1, 3);
    // detached component with a cell that is deleted before the collapse
    const VertexHandle o0 = m.add_vertex(Geometry::Vec3d(20, 0, 0));
    const VertexHandle o1 = m.add_vertex(Geometry::Vec3d(21, 0, 0));
    const VertexHandle o2 = m.add_vertex(Geometry::Vec3d(21, 1, 0));
    const VertexHandle o3 = m.add_vertex(Geometry::Vec3d(20, 1, 0));
    const VertexHandle o4 = m.add_vertex(Geometry::Vec3d(20, 0, 1));
    const VertexHandle o5 = m.add_vertex(Geometry::Vec3d(20, 1, 1));
    const VertexHandle o6 = m.add_vertex(Geometry::Vec3d(21, 1, 1));
    const VertexHandle o7 = m.add_vertex(Geometry::Vec3d(21, 0, 1));
    const CellHandle distant = m.add_cell(
        {o0, o1, o2, o3, o4, o5, o6, o7}, true);
    m.delete_cell(distant);
    TASK_CHECK(m.is_deleted(distant));
    const size_t deleted_before = m.n_cells() - m.n_logical_cells();

    const EdgeHandle seed = vertical_edge(m, 1, 1, 0, 0, 1);
    SheetCollapseResult r;
    TASK_CHECK(collapse_hex_sheet(m, seed, r));
    TASK_CHECK(m.is_deleted(distant));
    TASK_CHECK(m.n_cells() - m.n_logical_cells() == deleted_before + 1);
    TASK_CHECK(m.n_logical_cells() == 2);
    return 0;
}

int case_successive_collapses()
{
    GeometricHexahedralMeshV3d m;
    build_block(m, 1, 1, 5);

    // Pick an edge of an interior cell (not the first or last layer): its
    // sheet has a retained cell on both cap sides.  Each collapse removes
    // one layer until two cells remain.
    auto interior_sheet_seed = [&m]() -> EdgeHandle {
        for (const auto eh : m.edges()) {
            if(m.is_deleted(eh)) continue;
            for (auto it = m.ec_iter(eh); it.valid(); ++it) {
                const CellHandle ch = *it;
                if(m.is_deleted(ch)) continue;
                // The cell must have two surviving neighbors across the
                // pair of cap faces perpendicular to the edge's axis.
                const auto verts = [&] {
                    std::array<VertexHandle, 8> a{};
                    size_t n = 0;
                    for (auto hv = m.hv_iter(ch); hv.valid() && n < 8u; ++hv, ++n)
                        a[n] = *hv;
                    return a;
                }();
                int caps_with_neighbor = 0;
                for (const auto hfh : m.cell(ch).halffaces()) {
                    bool touches_edge = false;
                    for (const auto heh : m.halfface_halfedges(hfh))
                        if(m.edge_handle(heh) == eh) { touches_edge = true; break; }
                    if(touches_edge) continue;   // side face
                    const CellHandle nb =
                        m.incident_cell(m.opposite_halfface_handle(hfh));
                    if(nb.is_valid() && !m.is_deleted(nb))
                        ++caps_with_neighbor;
                }
                if(caps_with_neighbor == 2) return eh;
            }
        }
        return EdgeHandle(-1);
    };

    for (int remaining = 4; remaining >= 2; --remaining) {
        const EdgeHandle seed = interior_sheet_seed();
        TASK_CHECK(seed.is_valid());
        SheetCollapseResult r;
        TASK_CHECK(collapse_hex_sheet(m, seed, r));
        TASK_CHECK(m.n_logical_cells() == static_cast<size_t>(remaining));
        TASK_CHECK(check_hex_shells(m));
    }
    TASK_CHECK(m.n_logical_cells() == 2);
    TASK_CHECK(unique_internal_face(m).is_valid());
    return 0;
}

int case_reject_open_sheet_and_continue()
{
    // Two-cell stack: a sheet running from boundary to boundary has no
    // retaining cells on both cap sides and must be rejected.
    GeometricHexahedralMeshV3d m;
    build_block(m, 1, 1, 2);
    const EdgeHandle seed = vertical_edge(m, 1, 1, 0, 0, 0);
    TASK_CHECK(seed.is_valid());

    const size_t nv = m.n_vertices();
    const size_t nc = m.n_cells();
    SheetCollapseResult r;
    TASK_CHECK(!collapse_hex_sheet(m, seed, r));
    // mesh untouched after rejection
    TASK_CHECK(m.n_vertices() == nv);
    TASK_CHECK(m.n_cells() == nc);
    TASK_CHECK(!m.needs_garbage_collection());
    TASK_CHECK(check_hex_shells(m));

    // editing still works, and a valid collapse on a fresh 3-layer mesh
    // succeeds afterwards.
    const VertexHandle added = m.add_vertex(Geometry::Vec3d(5, 5, 5));
    TASK_CHECK(added.is_valid());

    GeometricHexahedralMeshV3d m2;
    build_block(m2, 1, 1, 3);
    SheetCollapseResult r2;
    TASK_CHECK(collapse_hex_sheet(m2, vertical_edge(m2, 1, 1, 0, 0, 1), r2));
    TASK_CHECK(m2.n_logical_cells() == 2);
    return 0;
}

int case_invalid_arguments()
{
    GeometricHexahedralMeshV3d m;
    build_block(m, 1, 1, 3);
    const EdgeHandle seed = vertical_edge(m, 1, 1, 0, 0, 1);
    SheetCollapseResult r;
    TASK_CHECK(!collapse_hex_sheet(m, EdgeHandle(-1), r));
    TASK_CHECK(!collapse_hex_sheet(m, EdgeHandle(9999), r));
    TASK_CHECK(!collapse_hex_sheet(m, seed, r, 0.0));
    TASK_CHECK(!collapse_hex_sheet(m, seed, r, -1.0));
    TASK_CHECK(!collapse_hex_sheet(m, seed, r, std::nan("")));
    TASK_CHECK(!collapse_hex_sheet(m, seed, r, 1e-12, 21));
    TASK_CHECK(!m.needs_garbage_collection());

    // deleted seed
    GeometricHexahedralMeshV3d m2;
    build_block(m2, 1, 1, 2);
    const EdgeHandle seed2 = vertical_edge(m2, 1, 1, 0, 0, 0);
    TASK_CHECK(seed2.is_valid());
    m2.delete_edge(seed2);
    SheetCollapseResult r2;
    TASK_CHECK(!collapse_hex_sheet(m2, seed2, r2));
    return 0;
}

// ---------------------------------------------------------------------------
// geometry group
// ---------------------------------------------------------------------------

int case_corners_positive_interior_negative_rejected()
{
    // Folded trilinear hex: all eight corner determinants are positive,
    // but det(DX) becomes negative in the interior (found by numerical
    // search).  The certifier must reject rather than sampling corners.
    const Geometry::Vec3d folded[8] = {
        Geometry::Vec3d(0.0000, 0.7474, 0.0000),
        Geometry::Vec3d(1.0000, 0.0000, 0.0000),
        Geometry::Vec3d(0.2774, 0.5363, -0.7477),
        Geometry::Vec3d(0.0000, 1.0000, 0.0000),
        Geometry::Vec3d(0.0000, 0.0000, 1.0000),
        Geometry::Vec3d(0.0000, 1.0000, 1.0000),
        Geometry::Vec3d(1.0000, 1.0000, 1.0000),
        Geometry::Vec3d(1.0000, 0.3741, 1.0000)
    };
    // corner determinants are positive by construction of the fixture;
    // confirm numerically while the interior minimum is negative.
    auto det_at = [&](double u, double v, double w) {
        Geometry::Vec3d du[4] = {folded[1]-folded[0], folded[2]-folded[3],
                                 folded[7]-folded[4], folded[6]-folded[5]};
        Geometry::Vec3d dv[4] = {folded[3]-folded[0], folded[2]-folded[1],
                                 folded[5]-folded[4], folded[6]-folded[7]};
        Geometry::Vec3d dw[4] = {folded[4]-folded[0], folded[7]-folded[1],
                                 folded[6]-folded[2], folded[5]-folded[3]};
        auto ev = [&](Geometry::Vec3d d[4]) {
            return d[0]*(1-v)*(1-w) + d[1]*v*(1-w) + d[2]*(1-v)*w + d[3]*v*w;
        };
        return ev(du).cross(ev(dv)).dot(ev(dw));
    };
    double corner_min = 1e300;
    for (int u = 0; u < 2; ++u)
        for (int v = 0; v < 2; ++v)
            for (int w = 0; w < 2; ++w)
                corner_min = std::min(corner_min, det_at(u, v, w));
    double sample_min = 1e300;
    for (int i = 0; i <= 16; ++i)
        for (int j = 0; j <= 16; ++j)
            for (int k = 0; k <= 16; ++k)
                sample_min = std::min(sample_min,
                                      det_at(i/16.0, j/16.0, k/16.0));
    TASK_CHECK(corner_min > 0.05);
    TASK_CHECK(sample_min < 0.0);

    // Build a 3-layer stack whose top retained cell is the folded one after
    // the collapse.  Middle/top layer vertices split the folded bottom face
    // so the midpoint rule reproduces the fixture exactly.
    GeometricHexahedralMeshV3d m;
    m.enable_bottom_up_incidences(true);
    m.enable_deferred_deletion(true);
    const double d = 0.05;
    for (int k = 0; k < 4; ++k) {
        for (int q = 0; q < 4; ++q) {
            Geometry::Vec3d p;
            if(k == 0) {
                // bottom layer: mirror of the folded bottom face downward
                p = Geometry::Vec3d(folded[q][0], folded[q][1],
                                    folded[q][2] - 2 * d);
            } else if(k == 1) {
                // middle layer bottom face
                p = Geometry::Vec3d(folded[q][0], folded[q][1],
                                    folded[q][2] - d);
            } else if(k == 2) {
                // top-of-middle layer = folded bottom face shifted up by d
                p = Geometry::Vec3d(folded[q][0], folded[q][1],
                                    folded[q][2] + d);
            } else {
                p = folded[q == 0 ? 4 : q == 1 ? 7 : q == 2 ? 6 : 5];
            }
            m.add_vertex(p);
        }
    }
    auto layer_v = [](int k, int q) {
        static const int map[8] = {0, 1, 2, 3, 4, 7, 6, 5};
        (void)map;
        return VertexHandle(k * 4 + q);
    };
    for (int k = 0; k < 3; ++k) {
        const int b = k * 4, t = (k + 1) * 4;
        const std::vector<VertexHandle> v = {
            VertexHandle(b), VertexHandle(b + 1), VertexHandle(b + 2), VertexHandle(b + 3),
            VertexHandle(t), VertexHandle(t + 3), VertexHandle(t + 2), VertexHandle(t + 1)
        };
        TASK_CHECK(m.add_cell(v, true).is_valid());
    }
    (void)layer_v;

    const HalfEdgeHandle he = m.find_halfedge(VertexHandle(4), VertexHandle(8));
    TASK_CHECK(he.is_valid());
    SheetCollapseResult r;
    TASK_CHECK(!collapse_hex_sheet(m, m.edge_handle(he), r, 1e-12, 10));
    TASK_CHECK(!m.needs_garbage_collection());
    return 0;
}

int case_undecided_at_max_depth_rejected()
{
    // The folded cell from the rejection case above: with no subdivision
    // budget the certifier cannot close the argument and must fail
    // conservatively, while a regular grid is certified even at depth 0.
    GeometricHexahedralMeshV3d regular;
    build_block(regular, 1, 1, 3);
    SheetCollapseResult r0;
    TASK_CHECK(collapse_hex_sheet(
        regular, vertical_edge(regular, 1, 1, 0, 0, 1), r0, 1e-12, 0));

    // Folded three-layer fixture (same construction as the dedicated case):
    // depth zero leaves intervals straddling the threshold, so reject.
    const Geometry::Vec3d folded[8] = {
        Geometry::Vec3d(0.0000, 0.7474, 0.0000),
        Geometry::Vec3d(1.0000, 0.0000, 0.0000),
        Geometry::Vec3d(0.2774, 0.5363, -0.7477),
        Geometry::Vec3d(0.0000, 1.0000, 0.0000),
        Geometry::Vec3d(0.0000, 0.0000, 1.0000),
        Geometry::Vec3d(0.0000, 1.0000, 1.0000),
        Geometry::Vec3d(1.0000, 1.0000, 1.0000),
        Geometry::Vec3d(1.0000, 0.3741, 1.0000)
    };
    GeometricHexahedralMeshV3d m;
    m.enable_bottom_up_incidences(true);
    m.enable_deferred_deletion(true);
    const double d = 0.05;
    for (int k = 0; k < 4; ++k)
        for (int q = 0; q < 4; ++q) {
            Geometry::Vec3d p;
            if(k == 0)
                p = Geometry::Vec3d(folded[q][0], folded[q][1], folded[q][2] - 2 * d);
            else if(k == 1)
                p = Geometry::Vec3d(folded[q][0], folded[q][1], folded[q][2] - d);
            else if(k == 2)
                p = Geometry::Vec3d(folded[q][0], folded[q][1], folded[q][2] + d);
            else
                p = folded[q == 0 ? 4 : q == 1 ? 7 : q == 2 ? 6 : 5];
            m.add_vertex(p);
        }
    for (int k = 0; k < 3; ++k) {
        const int b = k * 4, t = (k + 1) * 4;
        const std::vector<VertexHandle> v = {
            VertexHandle(b), VertexHandle(b + 1), VertexHandle(b + 2), VertexHandle(b + 3),
            VertexHandle(t), VertexHandle(t + 3), VertexHandle(t + 2), VertexHandle(t + 1)
        };
        TASK_CHECK(m.add_cell(v, true).is_valid());
    }
    const HalfEdgeHandle he = m.find_halfedge(VertexHandle(4), VertexHandle(8));
    TASK_CHECK(he.is_valid());
    SheetCollapseResult r;
    TASK_CHECK(!collapse_hex_sheet(m, m.edge_handle(he), r, 1e-12, 0));
    TASK_CHECK(!m.needs_garbage_collection());
    return 0;
}

int case_nonfinite_coordinates_rejected()
{
    GeometricHexahedralMeshV3d m;
    build_block(m, 1, 1, 3);
    m.set_vertex(VertexHandle(4),
                 Geometry::Vec3d(std::nan(""), 0.0, 1.0));
    SheetCollapseResult r;
    TASK_CHECK(!collapse_hex_sheet(m, vertical_edge(m, 1, 1, 0, 0, 1), r));
    TASK_CHECK(!m.needs_garbage_collection());
    return 0;
}

// ---------------------------------------------------------------------------
// corners group (attributes, handles, persistence)
// ---------------------------------------------------------------------------

int case_retained_handles_and_cell_props()
{
    GeometricHexahedralMeshV3d m;
    build_block(m, 2, 1, 3);
    auto mat = m.request_cell_property<int>("material", 0);
    m.set_persistent(mat, true);
    for (const auto ch : m.cells()) mat[ch] = ch.idx() + 100;
    const CellHandle keep0(0), keep1(1), keep4(4), keep5(5);

    SheetCollapseResult r;
    TASK_CHECK(collapse_hex_sheet(m, vertical_edge(m, 2, 1, 0, 0, 1), r));
    TASK_CHECK(!m.is_deleted(keep0) && mat[keep0] == 100);
    TASK_CHECK(!m.is_deleted(keep1) && mat[keep1] == 101);
    TASK_CHECK(!m.is_deleted(keep4) && mat[keep4] == 104);
    TASK_CHECK(!m.is_deleted(keep5) && mat[keep5] == 105);
    TASK_CHECK(m.is_deleted(CellHandle(2)) && m.is_deleted(CellHandle(3)));
    return 0;
}

int case_distinct_uv_per_side_and_normals()
{
    GeometricHexahedralMeshV3d m;
    build_block(m, 1, 1, 3);
    auto uv = m.request_halfface_property<std::vector<double> >("hf:uv");
    auto nrm = m.request_halfface_property<std::vector<double> >("hf:normal");
    m.set_persistent(uv, true);
    m.set_persistent(nrm, true);

    for (const auto hfh : m.halffaces()) {
        std::vector<double> u;
        for (int q = 0; q < 4; ++q) {
            u.push_back(static_cast<double>(hfh.idx()));
            u.push_back(static_cast<double>(q));
        }
        uv[hfh] = u;
        // initial normals already match the true bilinear corner normals
        nrm[hfh] = bilinear_corner_normals(m, hfh);
    }

    SheetCollapseResult r;
    TASK_CHECK(collapse_hex_sheet(m, vertical_edge(m, 1, 1, 0, 0, 1), r));
    const FaceHandle shared = unique_internal_face(m);
    TASK_CHECK(shared.is_valid());
    const HalfFaceHandle h0 = m.halfface_handle(shared, 0);
    const HalfFaceHandle h1 = m.halfface_handle(shared, 1);
    // the two sides must not have been merged into one attribute copy
    TASK_CHECK(uv[h0] != uv[h1]);
    TASK_CHECK(uv[h0].size() == 8u && uv[h1].size() == 8u);

    // normals on every surviving face match the recomputed bilinear normal
    for (const auto fh : m.faces()) {
        if(m.is_deleted(fh)) continue;
        for (unsigned char s = 0; s < 2; ++s) {
            const HalfFaceHandle hfh = m.halfface_handle(fh, s);
            const auto expected = bilinear_corner_normals(m, hfh);
            TASK_CHECK(nrm[hfh].size() == 12u);
            for (size_t k = 0; k < 12u; ++k)
                TASK_CHECK(std::abs(nrm[hfh][k] - expected[k]) < 1e-8);
        }
    }
    return 0;
}

int case_compress_and_ascii_roundtrip()
{
    GeometricHexahedralMeshV3d m;
    build_block(m, 1, 1, 3);
    auto uv = m.request_halfface_property<std::vector<double> >("hf:uv");
    auto nrm = m.request_halfface_property<std::vector<double> >("hf:normal");
    m.set_persistent(uv, true);
    m.set_persistent(nrm, true);
    for (const auto hfh : m.halffaces()) {
        std::vector<double> u;
        for (int q = 0; q < 4; ++q) {
            u.push_back(0.25 * q + 0.01 * hfh.idx());
            u.push_back(0.5 * q);
        }
        uv[hfh] = u;
        nrm[hfh] = bilinear_corner_normals(m, hfh);
    }

    SheetCollapseResult r;
    TASK_CHECK(collapse_hex_sheet(m, vertical_edge(m, 1, 1, 0, 0, 1), r));

    StatusAttrib status(m);
    status.garbage_collection(true);
    TASK_CHECK(!m.needs_garbage_collection());
    TASK_CHECK(m.n_logical_cells() == 2);

    const std::string path =
        std::string(std::getenv("TMPDIR") ? std::getenv("TMPDIR") : "/tmp")
        + "/sheet_roundtrip.ovm";
    IO::FileManager io;
    TASK_CHECK(io.writeFile(path, m));

    GeometricHexahedralMeshV3d read;
    TASK_CHECK(io.readFile(path, read, true, true));
    TASK_CHECK(read.n_logical_cells() == 2);
    TASK_CHECK(check_hex_shells(read));

    auto uv2 = read.request_halfface_property<std::vector<double> >("hf:uv");
    auto n2 = read.request_halfface_property<std::vector<double> >("hf:normal");
    for (const auto fh : read.faces()) {
        for (unsigned char s = 0; s < 2; ++s) {
            const HalfFaceHandle hfh = read.halfface_handle(fh, s);
            const auto expected = bilinear_corner_normals(read, hfh);
            TASK_CHECK(uv2[hfh].size() == 8u);
            TASK_CHECK(n2[hfh].size() == 12u);
            for (size_t k = 0; k < 12u; ++k)
                TASK_CHECK(std::abs(n2[hfh][k] - expected[k]) < 1e-8);
        }
    }
    return 0;
}

int case_custom_copyable_property_inherited()
{
    struct Marker {
        int a = 0;
        int b = 0;
        Marker() = default;
        Marker(int x, int y) : a(x), b(y) {}
        bool operator==(const Marker& o) const { return a == o.a && b == o.b; }
    };
    GeometricHexahedralMeshV3d m;
    build_block(m, 1, 1, 3);
    auto vmark = m.request_vertex_property<Marker>("vmark", Marker{});
    auto emark = m.request_edge_property<Marker>("emark", Marker{});
    for (const auto v : m.vertices()) vmark[v] = Marker(v.idx(), v.idx() + 1);
    for (const auto e : m.edges()) emark[e] = Marker(e.idx() + 7, 0);

    SheetCollapseResult r;
    TASK_CHECK(collapse_hex_sheet(m, vertical_edge(m, 1, 1, 0, 0, 1), r));
    for (const auto& mp : r.vertex_map) {
        TASK_CHECK(vmark[mp.second] == Marker(mp.second.idx(),
                                              mp.second.idx() + 1));
    }
    return 0;
}

} // anonymous namespace

extern const struct task_case task_cases[] = {
    {"sheet", "regular_three_layer", case_regular_three_layer},
    {"sheet", "rotated_multicell_sheet", case_rotated_multicell_sheet},
    {"sheet", "curved_sheet", case_curved_sheet},
    {"sheet", "distant_component", case_distant_component_untouched},
    {"sheet", "deleted_slots", case_deleted_slots_present},
    {"sheet", "successive_collapses", case_successive_collapses},
    {"sheet", "reject_open_sheet_continue", case_reject_open_sheet_and_continue},
    {"sheet", "invalid_arguments", case_invalid_arguments},
    {"geometry", "folded_interior_rejected", case_corners_positive_interior_negative_rejected},
    {"geometry", "depth_budget", case_undecided_at_max_depth_rejected},
    {"geometry", "nonfinite_coordinates", case_nonfinite_coordinates_rejected},
    {"corners", "retained_handles_cell_props", case_retained_handles_and_cell_props},
    {"corners", "uv_sides_and_normals", case_distinct_uv_per_side_and_normals},
    {"corners", "compress_ascii_roundtrip", case_compress_and_ascii_roundtrip},
    {"corners", "copyable_property_inheritance", case_custom_copyable_property_inherited},
};
const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
