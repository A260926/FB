//
//   Task-provided clipping interface for the Bfr regular Catmull-Clark
//   limit surface.
//
//   This header is part of the task contract: the public value types and
//   the entry point below are fixed by task_support/contract.md.
//

#ifndef OPENSUBDIV3_BFR_CLIP_SURFACE_H
#define OPENSUBDIV3_BFR_CLIP_SURFACE_H

#include "../version.h"

#include <array>
#include <string>
#include <vector>

namespace OpenSubdiv {
namespace OPENSUBDIV_VERSION {

namespace Far {
class TopologyRefiner;
}

namespace Bfr {

/// @brief Oriented plane used for clipping: keeps dot(normal, P) + offset >= 0.
///
/// The normal need not be unit length; the implementation normalizes the
/// plane before use.
struct ClipPlane {
    std::array<double, 3> normal;
    double offset;
};

/// @brief Controls for the conservative adaptive subdivision and clip.
struct ClipOptions {
    /// Maximum Euclidean distance between a generated output triangle and
    /// the true limit surface over its parameter domain.
    double geometricTolerance;
    /// Maximum distance of clip-line vertices to the normalized plane.
    double planeTolerance;
    /// Maximum adaptive subdivision depth (1..24).
    int maxDepth;
};

/// @brief Per-corner data stored independently for every output triangle.
///
/// Attributes are triangle-major: a ClippedMesh with T triangles has
/// exactly 3*T ClipCorner entries.  Positions are shared through
/// ClippedMesh::positions; texture seams therefore keep distinct corners
/// even when several corners reference the same position index.
struct ClipCorner {
    /// Source-face parameter coordinates in [0,1]^2 (face vertex order).
    std::array<double, 2> parameter;
    /// Face-varying channel 0 UV evaluated at @c parameter.
    std::array<double, 2> uv;
    /// Unit analytic normal normalize(du x dv) of the source position patch.
    std::array<double, 3> normal;
};

/// @brief Owned result of ClipRegularSurfaceMesh().
struct ClippedMesh {
    /// Referenced positions only, dense indices.
    std::vector<std::array<double, 3> > positions;
    /// Triangle corner indices into @c positions, CCW in source parameter.
    std::vector<std::array<unsigned, 3> > triangles;
    /// Source coarse face id for every triangle (parallel to @c triangles).
    std::vector<int> sourceFaces;
    /// Three ClipCorner records per triangle, triangle-major.
    std::vector<ClipCorner> corners;
};

/// @brief Clip selected regular Bfr Catmull-Clark quad patches by a plane.
///
/// The retained domain is dot(n, P(u,v)) + d >= 0 on the true Bfr limit
/// surface.  No cap/closure is generated.  The function succeeds only for
/// the supported class described in task_support/contract.md; unsupported
/// input or exhausted subdivision resources return false with a non-empty
/// @p error and leave @p output unchanged.
///
/// An empty @p selectedFaces selection is a successful empty result.
bool ClipRegularSurfaceMesh(
    Far::TopologyRefiner const & topology,
    std::vector<double> const & positions,
    std::vector<double> const & uv,
    std::vector<int> const & selectedFaces,
    ClipPlane const & plane,
    ClipOptions const & options,
    ClippedMesh & output,
    std::string & error);

} // namespace Bfr

} // namespace OPENSUBDIV_VERSION

using namespace OPENSUBDIV_VERSION;

} // namespace OpenSubdiv

#endif /* OPENSUBDIV3_BFR_CLIP_SURFACE_H */
