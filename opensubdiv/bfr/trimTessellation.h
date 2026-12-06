//
//   Internal adaptive clipping / trimmed-domain assembly engine used by
//   ClipRegularSurfaceMesh().
//
//   This header is not part of the fixed public contract; it declares the
//   implementation entry point that trimTessellation.cpp provides and that
//   clipSurface.cpp forwards to.  The heavy work -- conservative subdividable
//   surface bounds, adaptive clip-line discovery and conforming trimmed
//   tessellation assembly -- lives in trimTessellation.cpp.
//

#ifndef OPENSUBDIV3_BFR_TRIM_TESSELLATION_H
#define OPENSUBDIV3_BFR_TRIM_TESSELLATION_H

#include "../version.h"

#include "clipSurface.h"

#include <string>
#include <vector>

namespace OpenSubdiv {
namespace OPENSUBDIV_VERSION {

namespace Far {
class TopologyRefiner;
}

namespace Bfr {

/// @brief Run the full conservative-bound clip and conforming tessellation.
///
/// On success @p result is filled with the owned ClippedMesh and true is
/// returned.  On failure false is returned with a non-empty @p error and
/// @p result is left in an unspecified state (the public wrapper discards
/// it, so the caller's original output is never modified).
bool TrimClipRegularMesh(
    Far::TopologyRefiner const & topology,
    std::vector<double> const & positions,
    std::vector<double> const & uv,
    std::vector<int> const & selectedFaces,
    ClipPlane const & plane,
    ClipOptions const & options,
    ClippedMesh & result,
    std::string & error);

} // namespace Bfr

} // namespace OPENSUBDIV_VERSION

using namespace OPENSUBDIV_VERSION;

} // namespace OpenSubdiv

#endif /* OPENSUBDIV3_BFR_TRIM_TESSELLATION_H */
