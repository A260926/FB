//
//  polygonize.h
//  PointReconstruction
//
//  Created by J. Andreas Bærentzen on 16/03/13.
//  Copyright (c) 2013 J. Andreas Bærentzen. All rights reserved.
//

#ifndef __PointReconstruction__polygonize__
#define __PointReconstruction__polygonize__

#include <cstddef>
#include <iostream>

#include <GEL/Geometry/XForm.h>
#include <GEL/Geometry/RGrid.h>
#include <GEL/Geometry/HGrid.h>
#include <GEL/HMesh/Manifold.h>

namespace HMesh
{
    /** @brief Work counters for the sparse HGrid polygonizer.
        Each call to volume_polygonize() starts from zero. */
    struct SparsePolygonizeStats {
        /// Number of voxels that actually went through per-voxel face
        /// testing. Voxels hidden inside a uniform (coalesced) brick are
        /// not counted.
        std::size_t visited_voxels = 0;

        /// Number of scalar samples actually read from the grid. Reading
        /// the representative value of a coalesced brick counts as one
        /// sample read.
        std::size_t sample_reads = 0;
    };

    /**
     @brief Computes a polygonal mesh from a volumetric isocontour
     @param xform is the transformation from voxel indices back to the domain of the implicit being polygonized.
     @param grid is the voxel grid.
     @param tau is the threshold (or isovalue)
     @param make_triangles tells whether we output triangles (default: true) or quads (false)
     @param high_is_inside tells whether values greater than @c tau (defalut: true) are interior or exterior
     @param dual_connectivity should be true if you want dual contouring and fals for marching cubes connectivity
     @returns HMesh::Manifold - the resulting mesh.

     This function computes an iso surface using the method of dual contouring. For each voxel that is inside,
     it visits the six neighbors and outputs a quad if that neighbor is outside. This leads to a cuberille mesh.
     Afterwards, vertices are  placed on the isocontour by taking the average of the intersections of each of the four
     cube diagonals with the isosurface (approximated via linear interpolation). Dual contouring is very simple and leads
     to bette triangles than marching cubes. On the flip side, vertex placement is arguably a bit more ad hoc.
    */
    HMesh::Manifold volume_polygonize(const Geometry::XForm& xform,
                                      const Geometry::RGrid<float>& grid,
                                      float tau=0,
                                      bool make_triangles=true,
                                      bool high_is_inside=true,
                                      bool dual_connectivity=false);

    /**
     @brief Sparse overload: polygonize a hierarchical voxel grid directly.

     @param stats optional counters, reset on every call. May be nullptr.

     Behaves exactly as the RGrid overload for identical scalar values:
     the same threshold polarity, NaN holes, connectivity, projection and
     triangulation rules apply, because both entries share the code after
     cuberille face generation. The grid is never expanded into a dense
     RGrid and the interiors of uniform bricks are never scanned: only
     top-level bricks and the brick boundaries that can actually produce
     faces are visited.
    */
    HMesh::Manifold volume_polygonize(const Geometry::XForm& xform,
                                      const Geometry::HGrid<float>& grid,
                                      float tau=0,
                                      bool make_triangles=true,
                                      bool high_is_inside=true,
                                      bool dual_connectivity=false,
                                      SparsePolygonizeStats* stats=nullptr);
}

#endif /* defined(__PointReconstruction__polygonize__) */
