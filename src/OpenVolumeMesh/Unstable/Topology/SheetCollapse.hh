#pragma once
/*===========================================================================*\
 *                                                                           *
 *                            OpenVolumeMesh                                 *
 *        Copyright (C) 2011 by Computer Graphics Group, RWTH Aachen         *
 *                        www.openvolumemesh.org                             *
 *                                                                           *
 *---------------------------------------------------------------------------*
 *  This file is part of OpenVolumeMesh.                                     *
 *                                                                           *
 *  OpenVolumeMesh is free software: you can redistribute it and/or modify   *
 *  it under the terms of the GNU Lesser General Public License as           *
 *  published by the Free Software Foundation, either version 3 of           *
 *  the License, or (at your option) any later version with the              *
 *  following exceptions:                                                    *
 *                                                                           *
 *  If other files instantiate templates or use macros                       *
 *  or inline functions from this file, or you compile this file and         *
 *  link it with other files to produce an executable, this file does        *
 *  not by itself cause the resulting executable to be covered by the        *
 *  GNU Lesser General Public License. This exception does not however       *
 *  invalidate any other reasons why the executable file might be            *
 *  covered by the GNU Lesser General Public License.                        *
 *                                                                           *
 *  OpenVolumeMesh is distributed in the hope that it will be useful,        *
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of           *
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the            *
 *  GNU Lesser General Public License for more details.                      *
 *                                                                           *
 *  You should have received a copy of the GNU LesserGeneral Public          *
 *  License along with OpenVolumeMesh.  If not,                              *
 *  see <http://www.gnu.org/licenses/>.                                      *
 *                                                                           *
\*===========================================================================*/

#include <utility>
#include <vector>

#include <OpenVolumeMesh/Core/Handles.hh>
#include <OpenVolumeMesh/Mesh/HexahedralMesh.hh>

namespace OpenVolumeMesh {

/**
 * \brief Result record of a hexahedral sheet collapse.
 */
struct SheetCollapseResult {
    /// Cells eliminated by the collapse (valid old handles, ascending).
    std::vector<CellHandle> removed_cells;

    /// For every endpoint of every collapsed sheet edge: (old vertex handle,
    /// surviving vertex handle), ascending in the old handle.  Surviving
    /// vertices map to themselves.
    std::vector<std::pair<VertexHandle, VertexHandle> > vertex_map;
};

/**
 * \brief Collapse a complete hexahedral sheet onto its two cap surfaces.
 *
 * The sheet is found by flood fill starting from \p _seed, propagating over
 * the opposite-edge relation of quad faces.  Every hit hexahedron
 * contributes its four topologically parallel edges; "parallel" refers to
 * the intrinsic cell axes, never to world coordinates.  Embedded,
 * two-sided, orientation-consistent sheets are supported: each of the two
 * cap surfaces is adjacent to a retained cell, while the side boundary may
 * lie on the model boundary.  Sheets that hit one cell in two directions,
 * self-intersecting sheets and one-sided twists are rejected.
 *
 * The two endpoints of each sheet edge are identified at their midpoint;
 * the smaller vertex handle survives.  Sheet cells and degenerated side
 * faces are deleted (deferred), the two cap faces of each removed cell are
 * sewn into one shared face keeping the smaller face handle, and duplicate
 * edges keep the smaller old handle with half-edge properties following
 * the directed endpoint correspondence.  No surviving entity changes its
 * handle, no whole-mesh replacement is performed and no garbage collection
 * is triggered.
 *
 * Every affected retained hexahedron is certified against
 * \f$\det(DX) > \mathrm{min\_jacobian}\,L^3\f$ on the whole parameter cube
 * (trilinear map in OVM corner order, \f$L\f$ the longest pre-collapse
 * corner distance), using tensor Bernstein coefficient bounds with interval
 * subdivision.  Dense sampling is never used as a proof.
 *
 * On failure the mesh and \p _result are left completely untouched.
 *
 * \param _mesh         conforming, oriented, self-intersection-free hex mesh
 * \param _seed         an edge of the sheet to collapse
 * \param _result       output record
 * \param _min_jacobian positive, finite scaled-Jacobian threshold
 * \param _max_depth    maximum interval subdivision depth (at most 20)
 * \return \c true on success
 */
bool collapse_hex_sheet(GeometricHexahedralMeshV3d& _mesh,
                        EdgeHandle _seed,
                        SheetCollapseResult& _result,
                        double _min_jacobian = 1e-12,
                        unsigned _max_depth = 10);

} // namespace OpenVolumeMesh
