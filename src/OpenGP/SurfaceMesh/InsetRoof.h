#pragma once
#include <OpenGP/headeronly.h>
#include <OpenGP/types.h>
#include <OpenGP/SurfaceMesh/SurfaceMesh.h>
#include <vector>

//=============================================================================
namespace OpenGP {
//=============================================================================

/// Replace a planar triangular region of \c mesh by an editable straight
/// skeleton "inset roof".
///
/// The selected faces \c region must lie in one common plane, be consistently
/// oriented, connected, non-overlapping and non-degenerate; their boundary may
/// be concave and contain several holes. The boundary edges, boundary vertices
/// and both halfedge handles of the region boundary are preserved, unselected
/// faces (with all their properties, positions and handles) are left untouched
/// and no garbage collection is performed.
///
/// The skeleton wavefront moves inward at unit speed and is lifted by the
/// elapsed time; whatever survives at time \c distance is capped at that
/// height. Every output triangle belongs to exactly one source triangle and
/// either one roof plane (face property "f:roof_edge" = generating boundary
/// halfedge index) or the cap (-1); "f:source_face" records the source face
/// index.
///
/// \throws std::invalid_argument for invalid/deleted handles, non-planar or
/// non-manifold regions, empty (after duplicate removal) selections or
/// non-positive/non-finite distances. An empty region leaves the mesh
/// unchanged.
HEADERONLY_INLINE void inset_roof(SurfaceMesh& mesh,
                                  const std::vector<SurfaceMesh::Face>& region,
                                  Scalar distance);

//=============================================================================
} // namespace OpenGP
//=============================================================================

// Header only support
#ifdef HEADERONLY
    #include "InsetRoof.cpp"
#endif
