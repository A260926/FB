/* Regression tests for HGrid::fill_box and the sparse HGrid overload of
 * HMesh::volume_polygonize. Registered through task_support/check.h;
 * this translation unit defines no main(). */

#include "task_support/check.h"

#include <GEL/Geometry/HGrid.h>
#include <GEL/Geometry/RGrid.h>
#include <GEL/Geometry/XForm.h>
#include <GEL/HMesh/Manifold.h>
#include <GEL/HMesh/polygonize.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <set>
#include <unordered_map>
#include <vector>

using namespace CGLA;
using namespace Geometry;
using namespace HMesh;

namespace {

int lin_idx(const Vec3i& p, const Vec3i& dims)
{
    return (p[2]*dims[1] + p[1])*dims[0] + p[0];
}

bool in_box(const Vec3i& p, const Vec3i& lo, const Vec3i& hi)
{
    return p[0] >= lo[0] && p[0] < hi[0] &&
           p[1] >= lo[1] && p[1] < hi[1] &&
           p[2] >= lo[2] && p[2] < hi[2];
}

template<class T>
bool grid_matches_array(const HGrid<T>& g, const std::vector<T>& ref)
{
    const Vec3i& dims = g.get_dims();
    for(int k=0;k<dims[2];++k)
        for(int j=0;j<dims[1];++j)
            for(int i=0;i<dims[0];++i) {
                Vec3i p(i,j,k);
                T a = g[p];
                T b = ref[lin_idx(p,dims)];
                if(!(a == b))
                    return false;
            }
    return true;
}

int count_coalesced(const HGrid<float>& g)
{
    int n = 0;
    const Vec3i& td = g.get_top_dims();
    for(int i=0;i<td[0]*td[1]*td[2];++i)
        if(g.get_cell(i).is_coalesced())
            ++n;
    return n;
}

struct MeshData {
    std::vector<Vec3d> verts;
    std::vector<std::vector<int>> faces;
};

MeshData extract_mesh(const Manifold& m)
{
    MeshData md;
    std::unordered_map<int,int> remap;
    for(VertexID v: m.vertices()) {
        remap[v.get_index()] = (int)md.verts.size();
        md.verts.push_back(m.pos(v));
    }
    for(FaceID f: m.faces()) {
        std::vector<int> ring;
        for(VertexID v: m.incident_vertices(f))
            ring.push_back(remap[v.get_index()]);
        md.faces.push_back(ring);
    }
    return md;
}

/* Compare oriented surfaces. Vertex numbering may differ: each sparse
 * vertex is matched to the unique dense vertex within 1e-6, then the
 * directed face rings must match (cyclic rotation allowed, reversal
 * not). Positions closer than the tolerance are treated as equal, but
 * distinct vertices are never merged, so the test does not depend on
 * the (order-sensitive) triangulation tie-breaks of coincident points.
 * A spatial hash keeps the matching linear in the number of vertices. */
bool same_surface(const MeshData& dense, const MeshData& sparse)
{
    if(dense.verts.size() != sparse.verts.size() ||
       dense.faces.size() != sparse.faces.size())
        return false;

    constexpr double tol = 1e-6;
    constexpr double bucket = 1e-5;
    struct KeyHash {
        size_t operator()(const std::array<long long,3>& k) const noexcept {
            size_t h = 0;
            for(long long x: k) {
                h ^= std::hash<long long>{}(x) + 0x9e3779b97f4a7c15ULL
                     + (h << 6) + (h >> 2);
            }
            return h;
        }
    };
    std::unordered_map<std::array<long long,3>, std::vector<int>, KeyHash> cells;
    auto cell_of = [&](const Vec3d& p) {
        return std::array<long long,3>{
            (long long)std::floor(p[0]/bucket),
            (long long)std::floor(p[1]/bucket),
            (long long)std::floor(p[2]/bucket)};
    };
    for(size_t j=0;j<dense.verts.size();++j)
        cells[cell_of(dense.verts[j])].push_back((int)j);

    std::vector<int> mapping(sparse.verts.size(), -1);
    std::vector<char> taken(dense.verts.size(), 0);
    for(size_t i=0;i<sparse.verts.size();++i) {
        auto center = cell_of(sparse.verts[i]);
        int best = -1;
        double best_dist = tol;
        for(int dz=-1; dz<=1; ++dz)
            for(int dy=-1; dy<=1; ++dy)
                for(int dx=-1; dx<=1; ++dx) {
                    auto it = cells.find({center[0]+dx,
                                          center[1]+dy,
                                          center[2]+dz});
                    if(it == cells.end())
                        continue;
                    for(int j: it->second)
                        if(!taken[j]) {
                            double dist = (sparse.verts[i]-dense.verts[j]).length();
                            if(dist < best_dist) {
                                best_dist = dist;
                                best = j;
                            }
                        }
                }
        if(best < 0)
            return false;
        mapping[i] = best;
        taken[best] = 1;
    }

    auto oriented_key = [](std::vector<int> ring) {
        int pos = 0;
        for(int i=1;i<(int)ring.size();++i)
            if(ring[i] < ring[pos])
                pos = i;
        std::rotate(ring.begin(), ring.begin()+pos, ring.end());
        return ring;
    };

    std::set<std::vector<int>> dense_faces;
    for(const auto& f: dense.faces)
        dense_faces.insert(oriented_key(f));
    for(const auto& f: sparse.faces) {
        std::vector<int> ring;
        for(int id: f)
            ring.push_back(mapping[id]);
        if(!dense_faces.count(oriented_key(ring)))
            return false;
    }
    return true;
}

bool compare_meshes(const Manifold& md, const Manifold& ms)
{
    if(!valid(md) || !valid(ms))
        return false;
    return same_surface(extract_mesh(md), extract_mesh(ms));
}

/* Build matching dense/sparse grids from a per-voxel function. */
template<class F>
void build_pair(const Vec3i& dims, float dflt, F func,
                RGrid<float>& rg, HGrid<float>& hg)
{
    for(int k=0;k<dims[2];++k)
        for(int j=0;j<dims[1];++j)
            for(int i=0;i<dims[0];++i) {
                Vec3i p(i,j,k);
                float v = func(i,j,k);
                rg.store(p, v);
                hg.store(p, v);
            }
    (void)dflt;
}

bool compare_all_options(const HGrid<float>& hg, const RGrid<float>& rg,
                         const XForm& xf)
{
    for(bool dual: {false, true})
        for(bool tris: {false, true})
            for(bool high: {false, true})
                for(float tau: {0.f, 0.25f}) {
                    Manifold md = volume_polygonize(xf, rg, tau, tris,
                                                    high, dual);
                    SparsePolygonizeStats st;
                    Manifold ms = volume_polygonize(xf, hg, tau, tris,
                                                    high, dual, &st);
                    if(!compare_meshes(md, ms))
                        return false;
                }
    return true;
}

/* ----------------------------- edits group ----------------------------- */

int run_clip_and_overlap()
{
    const Vec3i dims(9,10,11);
    const float dflt = -1.f;
    HGrid<float> g(dims, dflt);
    std::vector<float> ref(dims[0]*dims[1]*dims[2], dflt);

    // Box straddling the domain on all axes; half-open.
    const Vec3i lo(-5,-2,3), hi(4,12,9);
    g.fill_box(lo, hi, 2.f);
    for(int k=0;k<dims[2];++k)
        for(int j=0;j<dims[1];++j)
            for(int i=0;i<dims[0];++i) {
                Vec3i p(i,j,k);
                if(in_box(p,lo,hi))
                    ref[lin_idx(p,dims)] = 2.f;
            }
    TASK_CHECK(grid_matches_array(g, ref));
    // Cell (0,0,0) is only partially covered: it must be subdivided.
    TASK_CHECK(!g.get_cell(0).is_coalesced());

    // A box fully covering the corner end cell merges it directly,
    // padding voxels (indices >= dims) notwithstanding.
    g.fill_box(Vec3i(8,8,8), Vec3i(16,16,16), 4.f);
    for(int k=8;k<dims[2];++k)
        for(int j=8;j<dims[1];++j)
            for(int i=8;i<dims[0];++i) {
                Vec3i p(i,j,k);
                ref[lin_idx(p,dims)] = 4.f;
            }
    TASK_CHECK(grid_matches_array(g, ref));
    const Vec3i top(1,1,1);
    int corner = (top[2]*g.get_top_dims()[1]+top[1])*g.get_top_dims()[0]+top[0];
    TASK_CHECK(g.get_cell(corner).is_coalesced());
    TASK_CHECK(g[Vec3i(8,9,10)] == 4.f);

    // Empty intersections change nothing.
    HGrid<float> snapshot = g;
    g.fill_box(Vec3i(20,20,20), Vec3i(21,21,21), 9.f);
    g.fill_box(Vec3i(5,5,5), Vec3i(5,5,5), 9.f);
    TASK_CHECK(grid_matches_array(g, ref));
    for(int i=0;i<g.get_top_dims()[0]*g.get_top_dims()[1]*g.get_top_dims()[2];++i)
        TASK_CHECK(g.get_cell(i).is_coalesced() == snapshot.get_cell(i).is_coalesced());
    return 0;
}

int run_full_cover_merge()
{
    const Vec3i dims(16,16,16);
    HGrid<float> g(dims, 7.f);
    TASK_CHECK(count_coalesced(g) == 8);

    g.fill_box(Vec3i(0), dims, 3.f);
    TASK_CHECK(count_coalesced(g) == 8);
    for(int k=0;k<16;++k)
        for(int j=0;j<16;++j)
            for(int i=0;i<16;++i)
                TASK_CHECK(g[Vec3i(i,j,k)] == 3.f);

    // Filling the current value must not split a uniform cell.
    g.fill_box(Vec3i(1,1,1), Vec3i(2,2,2), 3.f);
    TASK_CHECK(g.get_cell(0).is_coalesced());

    // A different value splits the touched cell.
    g.fill_box(Vec3i(1,1,1), Vec3i(2,2,2), 5.f);
    TASK_CHECK(!g.get_cell(0).is_coalesced());
    TASK_CHECK(g[Vec3i(1,1,1)] == 5.f);
    TASK_CHECK(g[Vec3i(2,2,2)] == 3.f);

    // Filling that subdivided cell's whole valid extent with one value
    // re-merges it directly, without per-voxel writes.
    g.fill_box(Vec3i(0,0,0), Vec3i(8,8,8), 5.f);
    TASK_CHECK(g.get_cell(0).is_coalesced());
    for(int k=0;k<8;++k)
        for(int j=0;j<8;++j)
            for(int i=0;i<8;++i)
                TASK_CHECK(g[Vec3i(i,j,k)] == 5.f);
    // Neighboring cells are untouched.
    TASK_CHECK(g[Vec3i(8,0,0)] == 3.f);
    return 0;
}

int run_remerge_and_padding()
{
    const Vec3i dims(10,10,10);
    HGrid<float> g(dims, 0.f);

    // Partial cover of the corner end cell: it becomes subdivided.
    g.fill_box(Vec3i(8,8,8), Vec3i(9,10,10), 5.f);
    int corner = g.get_top_dims()[0]*g.get_top_dims()[1]*g.get_top_dims()[2]-1;
    TASK_CHECK(!g.get_cell(corner).is_coalesced());
    TASK_CHECK(g[Vec3i(8,8,8)] == 5.f);
    TASK_CHECK(g[Vec3i(9,9,9)] == 0.f);

    // Fill the rest of the valid extent. All valid voxels are now 5 and
    // the cell must re-coalesce; padding (indices 10..15) is irrelevant.
    g.fill_box(Vec3i(9,8,8), Vec3i(10,10,10), 5.f);
    TASK_CHECK(g.get_cell(corner).is_coalesced());
    TASK_CHECK(g[Vec3i(9,9,9)] == 5.f);

    // A box covering the whole valid extent of the end cell merges
    // directly without expanding.
    HGrid<float> g2(dims, 0.f);
    g2.fill_box(Vec3i(8,8,8), Vec3i(10,10,10), 6.f);
    TASK_CHECK(g2.get_cell(corner).is_coalesced());
    TASK_CHECK(g2[Vec3i(8,8,8)] == 6.f);
    TASK_CHECK(g2[Vec3i(9,9,9)] == 6.f);
    TASK_CHECK(g2[Vec3i(7,9,9)] == 0.f);

    // Independent array check of the whole domain.
    std::vector<float> ref(1000, 0.f);
    for(int k=8;k<10;++k)
        for(int j=8;j<10;++j)
            for(int i=8;i<10;++i)
                ref[lin_idx(Vec3i(i,j,k),dims)] = 6.f;
    TASK_CHECK(grid_matches_array(g2, ref));
    return 0;
}

int run_point_edit_clear_and_copies()
{
    const Vec3i dims(13,13,13);
    HGrid<float> a(dims, -1.f);
    a.fill_box(Vec3i(2,2,2), Vec3i(11,11,11), 1.f);

    // Single-point edit after a box fill.
    a.store(Vec3i(5,5,5), 8.f);
    TASK_CHECK(a[Vec3i(5,5,5)] == 8.f);
    TASK_CHECK(a[Vec3i(4,5,5)] == 1.f);
    TASK_CHECK(a[Vec3i(0,0,0)] == -1.f);
    TASK_CHECK(!a.get_cell(0).is_coalesced());

    // Copies are independent: stores, box fills and clear.
    HGrid<float> b = a;
    b.store(Vec3i(6,6,6), 9.f);
    b.fill_box(Vec3i(0,0,0), Vec3i(3,3,3), 4.f);
    TASK_CHECK(a[Vec3i(6,6,6)] == 1.f);
    TASK_CHECK(a[Vec3i(0,0,0)] == -1.f);
    TASK_CHECK(b[Vec3i(6,6,6)] == 9.f);
    TASK_CHECK(b[Vec3i(0,0,0)] == 4.f);
    b.clear();
    TASK_CHECK(b[Vec3i(5,5,5)] == -1.f);
    TASK_CHECK(count_coalesced(b) ==
               b.get_top_dims()[0]*b.get_top_dims()[1]*b.get_top_dims()[2]);
    TASK_CHECK(a[Vec3i(5,5,5)] == 8.f);

    // clear() on the original restores the default and coalesces.
    a.clear();
    TASK_CHECK(count_coalesced(a) ==
               a.get_top_dims()[0]*a.get_top_dims()[1]*a.get_top_dims()[2]);
    for(int k=0;k<13;++k)
        for(int j=0;j<13;++j)
            for(int i=0;i<13;++i)
                TASK_CHECK(a[Vec3i(i,j,k)] == -1.f);

    // The template still works for ordinary numeric types.
    HGrid<int> ig(dims, 0);
    ig.fill_box(Vec3i(1,2,3), Vec3i(12,12,12), 7);
    ig.store(Vec3i(0,0,0), -3);
    TASK_CHECK(ig[Vec3i(4,4,4)] == 7);
    TASK_CHECK(ig[Vec3i(0,0,0)] == -3);
    TASK_CHECK(ig[Vec3i(0,0,1)] == 0);
    HGrid<int> ic = ig;
    ic.fill_box(Vec3i(0,0,0), dims, 11);
    TASK_CHECK(ig[Vec3i(4,4,4)] == 7);
    TASK_CHECK(ic[Vec3i(4,4,4)] == 11);
    return 0;
}

/* ---------------------------- surface group ---------------------------- */

int run_asymmetric_field_match()
{
    const Vec3i dims(18,15,12);
    RGrid<float> rg(dims, 0.f);
    HGrid<float> hg(dims, 0.f);
    const float nan = std::numeric_limits<float>::quiet_NaN();
    // Asymmetric field with a sharp cross-brick step at i==8 and a
    // missing sample (NaN hole) at (4,5,6).
    build_pair(dims, 0.f, [&](int i,int j,int k) {
        if(i==4 && j==5 && k==6)
            return nan;
        float v = 0.03f*i - 0.05f*j + 0.04f*k - 0.4f;
        if(i >= 8)
            v += 2.0f;
        return v;
    }, rg, hg);

    XForm xf(dims);
    TASK_CHECK(compare_all_options(hg, rg, xf));

    // The NaN sample opens a hole: replacing it with a solid value must
    // produce a strictly larger surface.
    HGrid<float> hg2(dims, 0.f);
    RGrid<float> rg2(dims, 0.f);
    build_pair(dims, 0.f, [&](int i,int j,int k) {
        float v = 0.03f*i - 0.05f*j + 0.04f*k - 0.4f;
        if(i >= 8)
            v += 2.0f;
        if(i==4 && j==5 && k==6)
            v = 5.f;
        return v;
    }, rg2, hg2);
    Manifold hole = volume_polygonize(xf, hg, 0.f, true, true, false);
    Manifold full = volume_polygonize(xf, hg2, 0.f, true, true, false);
    TASK_CHECK(valid(hole) && valid(full));
    TASK_CHECK(full.no_faces() > hole.no_faces());
    TASK_CHECK(compare_meshes(volume_polygonize(xf, rg2, 0.f, true, true, false),
                              full));
    return 0;
}

int run_filled_box_match()
{
    // Geometry produced through fill_box on the sparse grid must match a
    // densely populated grid carrying exactly the same values. The box
    // straddles several 8-voxel brick boundaries.
    const Vec3i dims(20,20,20);
    const Vec3i lo(3,4,5), hi(15,16,17);
    HGrid<float> hg(dims, -1.f);
    hg.fill_box(lo, hi, 1.f);

    RGrid<float> rg(dims, -1.f);
    for(int k=0;k<dims[2];++k)
        for(int j=0;j<dims[1];++j)
            for(int i=0;i<dims[0];++i) {
                Vec3i p(i,j,k);
                rg.store(p, in_box(p,lo,hi) ? 1.f : -1.f);
            }

    XForm xf(dims);
    for(bool dual: {false, true})
        for(bool tris: {false, true}) {
            Manifold md = volume_polygonize(xf, rg, 0.f, tris, true, dual);
            Manifold ms = volume_polygonize(xf, hg, 0.f, tris, true, dual);
            TASK_CHECK(compare_meshes(md, ms));
        }
    return 0;
}

int run_non_unit_xform_match()
{
    const Vec3i dims(16,13,19);
    RGrid<float> rg(dims, 0.f);
    HGrid<float> hg(dims, 0.f);
    build_pair(dims, 0.f, [&](int i,int j,int k) {
        return 0.1f*i - 0.07f*j + 0.05f*k - 0.5f;
    }, rg, hg);

    XForm xf(dims, 2.0, Vec3d(1.0, 2.0, 3.0));
    for(bool dual: {false, true}) {
        Manifold md = volume_polygonize(xf, rg, 0.f, true, true, dual);
        SparsePolygonizeStats st;
        Manifold ms = volume_polygonize(xf, hg, 0.f, true, true, dual, &st);
        TASK_CHECK(compare_meshes(md, ms));
        // Projection really used the non-unit xform.
        Manifold unit = volume_polygonize(XForm(dims), hg, 0.f, true,
                                          true, dual);
        TASK_CHECK((ms.pos(*ms.vertices_begin()) -
                    unit.pos(*unit.vertices_begin())).length() > 0.5);
    }
    return 0;
}

/* -------------------------- sparse_work group -------------------------- */

int run_uniform_96_work()
{
    const int N = 96;
    const Vec3i dims(N,N,N);
    HGrid<float> hg(dims, 1.f);          // entirely coalesced
    RGrid<float> rg(dims, 1.f);
    TASK_CHECK(count_coalesced(hg) == 12*12*12);

    XForm xf(dims);
    SparsePolygonizeStats st;
    Manifold ms = volume_polygonize(xf, hg, 0.f, false, true, false, &st);
    Manifold md = volume_polygonize(xf, rg, 0.f, false, true, false);

    // Only boundary-plane voxels are visited; interiors of uniform
    // bricks are never scanned. Edge and corner voxels lie on several
    // planes but are voxel-tested exactly once.
    const size_t surface_voxels = (size_t)N*N*N - (size_t)(N-2)*(N-2)*(N-2);
    TASK_CHECK(st.visited_voxels <= (size_t)(6*N*N));
    TASK_CHECK(st.visited_voxels == surface_voxels);
    // One representative read per uniform brick, nothing per voxel.
    TASK_CHECK(st.sample_reads == (size_t)(12*12*12));
    TASK_CHECK(st.sample_reads < st.visited_voxels);

    // The full outer surface is still generated and matches the dense path.
    TASK_CHECK(valid(ms));
    TASK_CHECK(compare_meshes(md, ms));

    // Completeness: dual connectivity keeps the cuberille quads, one per
    // boundary voxel face, and triangulation doubles them exactly.
    Manifold ms_quad = volume_polygonize(xf, hg, 0.f, false, true, true);
    Manifold md_quad = volume_polygonize(xf, rg, 0.f, false, true, true);
    TASK_CHECK(valid(ms_quad));
    TASK_CHECK(ms_quad.no_faces() == (size_t)(6*N*N));
    TASK_CHECK(compare_meshes(md_quad, ms_quad));
    Manifold ms_tri = volume_polygonize(xf, hg, 0.f, true, true, true, &st);
    Manifold md_tri = volume_polygonize(xf, rg, 0.f, true, true, true);
    TASK_CHECK(valid(ms_tri));
    TASK_CHECK(ms_tri.no_faces() == (size_t)(12*N*N));
    TASK_CHECK(compare_meshes(md_tri, ms_tri));
    return 0;
}

int run_partial_fill_work()
{
    const Vec3i dims(24,24,24);
    HGrid<float> hg(dims, -1.f);
    hg.fill_box(Vec3i(4,4,4), Vec3i(20,20,20), 1.f);

    RGrid<float> rg(dims, -1.f);
    for(int k=0;k<24;++k)
        for(int j=0;j<24;++j)
            for(int i=0;i<24;++i) {
                Vec3i p(i,j,k);
                rg.store(p, in_box(p,Vec3i(4,4,4),Vec3i(20,20,20))
                              ? 1.f : -1.f);
            }

    XForm xf(dims);
    SparsePolygonizeStats st;
    Manifold ms = volume_polygonize(xf, hg, 0.f, true, true, false, &st);
    Manifold md = volume_polygonize(xf, rg, 0.f, true, true, false);
    TASK_CHECK(compare_meshes(md, ms));

    // The fully covered interior brick is uniform: its voxels are not
    // visited, so the count stays well below a full dense scan.
    TASK_CHECK(st.visited_voxels > 0);
    TASK_CHECK(st.sample_reads > 0);
    TASK_CHECK(st.visited_voxels < (size_t)(24*24*24));

    // Counters reset on every call, including a nullptr stats argument.
    SparsePolygonizeStats st2;
    volume_polygonize(xf, hg, 0.f, true, true, false, &st2);
    TASK_CHECK(st2.visited_voxels == st.visited_voxels);
    TASK_CHECK(st2.sample_reads == st.sample_reads);
    Manifold ok = volume_polygonize(xf, hg, 0.f, true, true, false, nullptr);
    TASK_CHECK(valid(ok));
    return 0;
}

} // namespace

const struct task_case task_cases[] = {
    {"edits", "clip_and_overlap", run_clip_and_overlap},
    {"edits", "full_cover_merge", run_full_cover_merge},
    {"edits", "remerge_and_padding", run_remerge_and_padding},
    {"edits", "point_edit_clear_and_copies", run_point_edit_clear_and_copies},
    {"surface", "asymmetric_field_match", run_asymmetric_field_match},
    {"surface", "filled_box_match", run_filled_box_match},
    {"surface", "non_unit_xform_match", run_non_unit_xform_match},
    {"sparse_work", "uniform_96_work", run_uniform_96_work},
    {"sparse_work", "partial_fill_work", run_partial_fill_work},
};
const size_t task_case_count = sizeof(task_cases)/sizeof(task_cases[0]);
