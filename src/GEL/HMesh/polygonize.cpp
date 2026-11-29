//
//  polygonize.cpp
//  PointReconstruction
//
//  Created by J. Andreas Bærentzen on 16/03/13.
//  Copyright (c) 2013 J. Andreas Bærentzen. All rights reserved.
//

#include <GEL/Geometry/GridAlgorithm.h>
#include <GEL/Geometry/Implicit.h>
#include <GEL/Geometry/Neighbours.h>
#include <GEL/HMesh/polygonize.h>
#include <GEL/HMesh/mesh_optimization.h>
#include <GEL/HMesh/smooth.h>
#include <GEL/HMesh/cleanup.h>
#include <GEL/HMesh/triangulate.h>
#include <GEL/HMesh/dual.h>

#include <algorithm>
#include <climits>
#include <vector>

using namespace std;
using namespace CGLA;
using namespace Geometry;
using namespace HMesh;

namespace {
    const Vec3d hex_faces[6][4] = {
        {Vec3d(-0.5,-0.5,-0.5), Vec3d(-0.5,0.5,-0.5),   Vec3d(-0.5,0.5,0.5),    Vec3d(-0.5,-0.5,0.5)},
        {Vec3d(0.5, 0.5,-0.5),  Vec3d(0.5,-0.5,-0.5),   Vec3d(0.5,-0.5,0.5),    Vec3d(0.5,0.5,0.5)},
        {Vec3d( 0.5,-0.5, -0.5),Vec3d(-0.5,-0.5, -0.5), Vec3d(-0.5,-0.5, 0.5),  Vec3d(0.5,-0.5, 0.5)},
        {Vec3d(-0.5,0.5, -0.5), Vec3d(0.5,0.5, -0.5),   Vec3d(0.5,0.5, 0.5),    Vec3d(-0.5,0.5, 0.5)},
        {Vec3d(-0.5,-0.5,-0.5), Vec3d(0.5,-0.5,-0.5),   Vec3d(0.5,0.5,-0.5),    Vec3d(-0.5,0.5,-0.5)},
        {Vec3d( 0.5,-0.5,0.5),  Vec3d(-0.5,-0.5,0.5),   Vec3d(-0.5,0.5,0.5),    Vec3d(0.5,0.5,0.5)}
    };

    /// Classification of a scalar sample relative to the threshold.
    /// +1 inside, -1 outside, 0 neutral (NaN: the sample is missing).
    int classify_sample(float val, float tau, bool high_is_inside)
    {
        if (std::isnan(val))
            return 0;
        return (high_is_inside == (val > tau)) ? 1 : -1;
    }

    /// Append the cuberille face for inside voxel pi next to outside
    /// neighbor pni. t is the interpolation parameter for the edge
    /// intersection (0 when the neighbor is outside the domain).
    void emit_face(const Vec3i& pi, const Vec3i& pni, int nbr_idx, float t,
                   Manifold& mani, vector<Vec3d>& edge_intersections)
    {
        Vec3d p(pi);
        edge_intersections.push_back(p * (1-t) + Vec3d(pni) * t);
        std::array<Vec3d, 4> quad_vertices;
        for(int n=0;n<4;++n)
            quad_vertices[n] = p + hex_faces[nbr_idx][3-n];
        mani.add_face(quad_vertices);
    }

    /** Shared post-processing: stitching, dual / marching cubes
        connectivity, xform projection and triangulation. Both the dense
        and the sparse entry produce the same cuberille mesh and hand it
        to this function, so the surface definition is maintained in one
        place. */
    Manifold finish_polygonize(Manifold mani, vector<Vec3d> edge_intersections,
                               const XForm& xform, bool make_triangles,
                               bool dual_connectivity)
    {
        stitch_mesh(mani, 1e-10);

        if (dual_connectivity) {
            for(auto v: mani.vertices()) {
                Vec3d p(0);
                int cnt = 0;
                for (auto f: mani.incident_faces(v))
                    if (mani.in_use(f)) {
                        auto id = f.get_index();
                        p += edge_intersections[id];
                        ++cnt;
                }
                mani.pos(v) = p/cnt;
            }
        }
        else {
            Manifold mc_mesh;
            VertexAttributeVector<int> cluster_id(-1);
            for (auto v: mani.vertices()) {
                vector<Vec3d> points;
                vector<int> ids;
                ids.reserve(20);
                for (auto f: mani.incident_faces(v))
                    if (mani.in_use(f)) {
                        auto id = f.get_index();
                        points.push_back(edge_intersections[id]);
                        ids.push_back(id);
                    }
                if(points.size()>2) {
                    FaceID f_mc = mc_mesh.add_face(points);
                    int i = 0;
                    for (auto vv: mc_mesh.incident_vertices(f_mc))
                        cluster_id[vv] = ids[i++];
                }
            }
            stitch_mesh(mc_mesh, cluster_id);
            mani = mc_mesh;
        }

        for(auto v: mani.vertices())
            mani.pos(v) = xform.inverse(mani.pos(v));

        if(make_triangles) {
            triangulate(mani, SHORTEST_EDGE);
            remove_needles(mani, 0.1, true);
        }

        mani.cleanup();

        return mani;
    }

    /** Cuberille face enumeration for an HGrid.

        The interior of a uniform (coalesced) brick is never scanned:
        such a brick only contributes the voxels on planes that can
        actually border the outside, and a uniformly classified neighbor
        brick settles a whole plane through one representative sample
        read. Subdivided bricks are visited voxel by voxel.

        All candidate voxels are sorted by their global linear index, so
        faces and edge intersections are emitted in exactly the same
        sequence as the dense RGrid loop (global x-fastest order, six
        neighbors per voxel). The shared post-processing therefore
        receives an identical cuberille mesh from both entries. */
    class SparseFaceEnumerator
    {
        const HGrid<float>& grid;
        SparsePolygonizeStats& stats;
        const float tau;
        const bool high_is_inside;
        const Vec3i dims;
        const Vec3i top_dims;
        const int D;
        const int n_cells;

        // Per-cell cached classification of coalesced bricks.
        std::vector<int> cell_class;
        std::vector<float> cell_value;
        static constexpr int unknown_class = INT_MIN;

        // Candidate voxel: global linear key plus the cell it belongs to.
        struct Candidate {
            int key;
            int ci;
        };
        std::vector<Candidate> candidates;

        int cell_linear(const Vec3i& cell_idx) const
        {
            return (cell_idx[2]*top_dims[1]+cell_idx[1])*top_dims[0]+cell_idx[0];
        }

        /// Classification of a coalesced brick from its representative
        /// value. Reading that value counts as one sample read.
        int classify_coalesced(int ci)
        {
            if(cell_class[ci] == unknown_class) {
                const Vec3i cell_idx(ci % top_dims[0],
                                     (ci / top_dims[0]) % top_dims[1],
                                     ci / (top_dims[0]*top_dims[1]));
                const Vec3i origin = cell_idx * D;
                ++stats.sample_reads;
                const float val = grid[origin];
                cell_value[ci] = val;
                cell_class[ci] = classify_sample(val, tau, high_is_inside);
            }
            return cell_class[ci];
        }

        /// For each of the six directions, can a voxel of this brick
        /// emit a face that way?
        void active_directions(const Vec3i& origin,
                               const Vec3i& valid_hi, bool active[6],
                               int neighbor_ci[6])
        {
            for(int nbr_idx=0; nbr_idx<6; ++nbr_idx) {
                const int axis = nbr_idx/2;
                const bool low_side = (nbr_idx == 2*axis);
                Vec3i probe(origin);
                probe[axis] = low_side ? origin[axis]-1 : valid_hi[axis];
                if(!grid.in_domain(probe)) {
                    active[nbr_idx] = true;   // neighbor outside the grid
                    neighbor_ci[nbr_idx] = -1;
                    continue;
                }
                const int nci = cell_linear(probe / D);
                neighbor_ci[nbr_idx] = nci;
                if(grid.get_cell(nci).is_coalesced()) {
                    // Uniform neighbor: one representative read settles
                    // the whole plane. Only an outside brick yields faces;
                    // uniform inside and NaN bricks never do.
                    active[nbr_idx] = (classify_coalesced(nci) == -1);
                }
                else
                    active[nbr_idx] = true;   // judged per voxel
            }
        }

        /// Collect the candidate voxels of one coalesced inside brick:
        /// only voxels lying on an active boundary plane.
        void collect_coalesced(int ci, const Vec3i& origin,
                               const Vec3i& valid_hi)
        {
            bool active[6];
            int neighbor_ci[6];
            active_directions(origin, valid_hi, active, neighbor_ci);
            const Vec3i n_valid = valid_hi - origin;
            for(int lz=0; lz<n_valid[2]; ++lz)
                for(int ly=0; ly<n_valid[1]; ++ly)
                    for(int lx=0; lx<n_valid[0]; ++lx) {
                        bool keep = false;
                        for(int nbr_idx=0; nbr_idx<6 && !keep; ++nbr_idx) {
                            if(!active[nbr_idx])
                                continue;
                            const int axis = nbr_idx/2;
                            const int local = (axis==0 ? lx :
                                               axis==1 ? ly : lz);
                            const bool low_side = (nbr_idx == 2*axis);
                            keep = low_side ? (local == 0)
                                            : (local == n_valid[axis]-1);
                        }
                        if(keep) {
                            const Vec3i p = origin + Vec3i(lx,ly,lz);
                            candidates.push_back(
                                {(p[2]*dims[1]+p[1])*dims[0]+p[0], ci});
                        }
                    }
        }

        /// Collect every valid voxel of a subdivided brick.
        void collect_subdivided(const Vec3i& origin, const Vec3i& valid_hi,
                                int ci)
        {
            for(Vec3i p(origin); p[2]<valid_hi[2]; ++p[2])
                for(p[1]=origin[1]; p[1]<valid_hi[1]; ++p[1])
                    for(p[0]=origin[0]; p[0]<valid_hi[0]; ++p[0])
                        candidates.push_back(
                            {(p[2]*dims[1]+p[1])*dims[0]+p[0], ci});
        }

        /// Emit the faces of one candidate voxel, neighbor order 0..5,
        /// exactly like the dense loop.
        void process_candidate(const Candidate& cand, Manifold& mani,
                               vector<Vec3d>& edge_intersections)
        {
            const int key = cand.key;
            const Vec3i p(key % dims[0],
                          (key / dims[0]) % dims[1],
                          key / (dims[0]*dims[1]));
            ++stats.visited_voxels;

            float va;
            if(grid.get_cell(cand.ci).is_coalesced())
                va = cell_value[cand.ci];
            else {
                ++stats.sample_reads;
                va = grid[p];
            }
            if(classify_sample(va, tau, high_is_inside) != 1)
                return;

            for(int nbr_idx=0; nbr_idx<6; ++nbr_idx) {
                const Vec3i pni = p + N6i[nbr_idx];
                if(!grid.in_domain(pni)) {
                    emit_face(p, pni, nbr_idx, 0.f,
                              mani, edge_intersections);
                    continue;
                }
                const int nci = cell_linear(pni / D);
                float vb;
                if(grid.get_cell(nci).is_coalesced()) {
                    // Representative value; the read was (or will be)
                    // counted when the brick was first classified.
                    classify_coalesced(nci);
                    if(cell_class[nci] != -1)
                        continue;   // uniform inside or NaN: no face
                    vb = cell_value[nci];
                }
                else {
                    ++stats.sample_reads;
                    vb = grid[pni];
                    if(classify_sample(vb, tau, high_is_inside) != -1)
                        continue;
                }
                const float t = (tau-va)/(vb - va);
                emit_face(p, pni, nbr_idx, t, mani, edge_intersections);
            }
        }

    public:
        SparseFaceEnumerator(const HGrid<float>& g,
                             SparsePolygonizeStats& s,
                             float t, bool high):
            grid(g), stats(s), tau(t), high_is_inside(high),
            dims(g.get_dims()), top_dims(g.get_top_dims()),
            D(g.get_bottom_dim()),
            n_cells(top_dims[0]*top_dims[1]*top_dims[2]),
            cell_class(n_cells, unknown_class),
            cell_value(n_cells, 0.f)
        {}

        void run(Manifold& mani, vector<Vec3d>& edge_intersections)
        {
            for(Vec3i cell_idx(0);
                cell_idx[2]<top_dims[2]; ++cell_idx[2])
                for(cell_idx[1]=0; cell_idx[1]<top_dims[1]; ++cell_idx[1])
                    for(cell_idx[0]=0; cell_idx[0]<top_dims[0]; ++cell_idx[0]) {
                        const int ci = cell_linear(cell_idx);
                        const Vec3i origin = cell_idx * D;
                        const Vec3i valid_hi = v_min(origin + Vec3i(D), dims);
                        if(grid.get_cell(ci).is_coalesced()) {
                            if(classify_coalesced(ci) == 1)
                                collect_coalesced(ci, origin, valid_hi);
                        }
                        else
                            collect_subdivided(origin, valid_hi, ci);
                    }

            std::sort(candidates.begin(), candidates.end(),
                      [](const Candidate& a, const Candidate& b) {
                          return a.key < b.key;
                      });
            for(const Candidate& cand: candidates)
                process_candidate(cand, mani, edge_intersections);
        }
    };
}

namespace  HMesh {

    HMesh::Manifold volume_polygonize(const XForm& xform, const Geometry::RGrid<float>& grid,
                                      float tau, bool make_triangles, bool high_is_inside,
                                      bool dual_connectivity)
    {
        Manifold mani;

        auto is_inside = [&](const Vec3i& pi) {
            float val = grid[pi];
            return !std::isnan(val) && (high_is_inside == (val > tau));
        };

        auto is_outside = [&](const Vec3i& pi) {
            if (grid.in_domain(pi)) {
                float val = grid[pi];
                return !std::isnan(val) && (high_is_inside == (val <= tau));
            }
            return true;

        };

        vector<Vec3d> edge_intersections;
        for(Vec3i pi: Range3D(grid.get_dims()))
            if(is_inside(pi)) {
                Vec3d p(pi);
                for (int nbr_idx = 0; nbr_idx < 6 ; ++ nbr_idx) {
                    Vec3i pni = pi + N6i[nbr_idx];
                    if(is_outside(pni)) {
                        float t = 0;
                        if (grid.in_domain(pni)) {
                            float va = grid[pi];
                            float vb = grid[pni];
                            t = (tau-va)/(vb - va);
                        }
                        edge_intersections.push_back(p * (1-t) + Vec3d(pni) * t);
                        std::array<Vec3d, 4> quad_vertices;
                        for(int n=0;n<4;++n)
                            quad_vertices[n] = p + hex_faces[nbr_idx][3-n];
                        mani.add_face(quad_vertices);

                    }
                }
            }

        return finish_polygonize(std::move(mani), std::move(edge_intersections),
                                 xform, make_triangles, dual_connectivity);
    }

    HMesh::Manifold volume_polygonize(const XForm& xform,
                                      const Geometry::HGrid<float>& grid,
                                      float tau, bool make_triangles,
                                      bool high_is_inside,
                                      bool dual_connectivity,
                                      SparsePolygonizeStats* stats)
    {
        SparsePolygonizeStats local_stats;
        SparsePolygonizeStats& use_stats = stats ? *stats : local_stats;
        use_stats = SparsePolygonizeStats();

        Manifold mani;
        vector<Vec3d> edge_intersections;
        SparseFaceEnumerator enumerator(grid, use_stats, tau, high_is_inside);
        enumerator.run(mani, edge_intersections);

        return finish_polygonize(std::move(mani), std::move(edge_intersections),
                                 xform, make_triangles, dual_connectivity);
    }

}
