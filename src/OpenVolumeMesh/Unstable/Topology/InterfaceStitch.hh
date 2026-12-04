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

#include <vector>

#include <OpenVolumeMesh/Config/Export.hh>
#include <OpenVolumeMesh/Core/Handles.hh>
#include <OpenVolumeMesh/Mesh/PolyhedralMesh.hh>

namespace OpenVolumeMesh {
namespace unstable {

/**
 * \brief Record of one interface polygon created by stitch_interfaces().
 *
 * - \c face:     the new shared face owned jointly by the two adjacent cells.
 * - \c source_a / \c source_b: the boundary half-faces from the input sets
 *                whose positive-area intersection produced this polygon.
 *                They refer to the state of the mesh *before* the call;
 *                the corresponding faces are marked deleted afterwards and
 *                the handles only stay valid as source identifiers until the
 *                next garbage collection.
 * - \c side_a / \c side_b: the two opposing half-faces of the new face,
 *                oriented as the respective source half-faces were, i.e.
 *                \c side_a is incident to the cell that owned \c source_a
 *                and \c side_b to the cell that owned \c source_b.
 */
struct OVM_EXPORT StitchedFace {
    FaceHandle     face;
    HalfFaceHandle source_a;
    HalfFaceHandle source_b;
    HalfFaceHandle side_a;
    HalfFaceHandle side_b;
};

/**
 * \brief Stitch two independently meshed, geometrically coincident interfaces
 *        into one shared topological interface.
 *
 * The two input sets consist of boundary half-faces of planar, convex
 * polygons, each set being free of area overlaps. Both sets lie in one
 * common plane, cover exactly the same region with opposite orientations,
 * and may use different triangulations, interior center vertices or
 * different numbers of collinear split points on their boundaries.
 *
 * The operation works locally: only the star of interface vertices and
 * edges (including side faces not contained in the input sets) is rewired.
 * Original cell handles and cell properties are preserved, the original
 * interface faces and any entities that lose their last reference are
 * marked deleted (deferred deletion; no garbage collection is performed),
 * and all bottom-up incidences as well as the cyclic ordering of
 * half-faces around edges remain valid.
 *
 * \pre  Full bottom-up incidences and deferred deletion are enabled,
 *       otherwise std::logic_error is thrown.
 * \throws std::invalid_argument if the input sets do not satisfy the
 *         documented geometric or topological preconditions; in that case
 *         the mesh, its properties and its deletion flags are unchanged.
 *
 * The returned records are sorted lexicographically by
 * (source_a, source_b, face).
 */
OVM_EXPORT std::vector<StitchedFace>
stitch_interfaces(GeometricPolyhedralMeshV3d& mesh,
                  const std::vector<HalfFaceHandle>& a,
                  const std::vector<HalfFaceHandle>& b);

} // namespace unstable
} // namespace OpenVolumeMesh
