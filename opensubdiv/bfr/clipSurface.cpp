//
//   Public entry point for clipping regular Bfr Catmull-Clark surfaces.
//
//   Contract-level input validation lives here; the adaptive conservative
//   subdivision, clip-line resolution and conforming trimmed assembly are
//   implemented in trimTessellation.cpp.
//

#include "opensubdiv/bfr/clipSurface.h"
#include "opensubdiv/bfr/trimTessellation.h"

#include <opensubdiv/far/topologyRefiner.h>
#include <opensubdiv/far/topologyLevel.h>

#include <cmath>
#include <cstddef>
#include <set>
#include <string>
#include <vector>

namespace OpenSubdiv {
namespace OPENSUBDIV_VERSION {
namespace Bfr {

namespace {

bool finiteDouble(double x) {
    return std::isfinite(x);
}

bool validateClipOptions(ClipOptions const & o, std::string & error) {
    if (!finiteDouble(o.geometricTolerance) || o.geometricTolerance <= 0.0) {
        error = "ClipRegularSurfaceMesh: geometricTolerance must be finite and positive";
        return false;
    }
    if (!finiteDouble(o.planeTolerance) || o.planeTolerance <= 0.0) {
        error = "ClipRegularSurfaceMesh: planeTolerance must be finite and positive";
        return false;
    }
    if (o.maxDepth < 1 || o.maxDepth > 24) {
        error = "ClipRegularSurfaceMesh: maxDepth must be in the range 1..24";
        return false;
    }
    return true;
}

} // namespace

bool ClipRegularSurfaceMesh(
    Far::TopologyRefiner const & topology,
    std::vector<double> const & positions,
    std::vector<double> const & uv,
    std::vector<int> const & selectedFaces,
    ClipPlane const & plane,
    ClipOptions const & options,
    ClippedMesh & output,
    std::string & error) {

    error.clear();

    if (!validateClipOptions(options, error)) {
        return false;
    }

    if (!finiteDouble(plane.normal[0]) || !finiteDouble(plane.normal[1]) ||
        !finiteDouble(plane.normal[2]) || !finiteDouble(plane.offset)) {
        error = "ClipRegularSurfaceMesh: clip plane contains non-finite values";
        return false;
    }
    double nlen = std::sqrt(plane.normal[0] * plane.normal[0] +
                            plane.normal[1] * plane.normal[1] +
                            plane.normal[2] * plane.normal[2]);
    if (!(nlen > 0.0) || !std::isfinite(nlen)) {
        error = "ClipRegularSurfaceMesh: clip plane normal must be non-zero";
        return false;
    }

    Far::TopologyLevel const & level = topology.GetLevel(0);
    int const numVertices = level.GetNumVertices();
    int const numFaces = level.GetNumFaces();

    if (positions.size() != static_cast<std::size_t>(numVertices) * 3u) {
        error = "ClipRegularSurfaceMesh: positions length must equal "
                "numCoarseVertices*3";
        return false;
    }
    for (double p : positions) {
        if (!finiteDouble(p)) {
            error = "ClipRegularSurfaceMesh: positions contain non-finite values";
            return false;
        }
        if (std::fabs(p) > 16.0) {
            error = "ClipRegularSurfaceMesh: coordinate magnitude exceeds the "
                    "supported range of +/-16";
            return false;
        }
    }

    int const numFVarChannels = level.GetNumFVarChannels();
    if (numFVarChannels < 1) {
        error = "ClipRegularSurfaceMesh: topology has no face-varying channel 0";
        return false;
    }
    int const numFVarValues = level.GetNumFVarValues(0);
    if (uv.size() != static_cast<std::size_t>(numFVarValues) * 2u) {
        error = "ClipRegularSurfaceMesh: uv length must equal channel 0 "
                "numFVarValues*2";
        return false;
    }
    for (double t : uv) {
        if (!finiteDouble(t)) {
            error = "ClipRegularSurfaceMesh: uv contain non-finite values";
            return false;
        }
    }

    if (selectedFaces.empty()) {
        // Empty selection is a successful empty result.  Do not run the
        // engine; publish an empty owned mesh.
        output = ClippedMesh();
        error.clear();
        return true;
    }

    std::set<int> uniqueFaces;
    for (int f : selectedFaces) {
        if (f < 0 || f >= numFaces) {
            error = "ClipRegularSurfaceMesh: selected face index out of range";
            return false;
        }
        if (!uniqueFaces.insert(f).second) {
            error = "ClipRegularSurfaceMesh: selectedFaces must be unique";
            return false;
        }
    }

    // Normalize the plane once; the engine works with unit normal.
    ClipPlane normalizedPlane = plane;
    normalizedPlane.normal[0] /= nlen;
    normalizedPlane.normal[1] /= nlen;
    normalizedPlane.normal[2] /= nlen;
    normalizedPlane.offset /= nlen;

    // Build the result in a local object so that any failure leaves the
    // caller's output field-by-field untouched.
    ClippedMesh result;
    std::string engineError;
    if (!TrimClipRegularMesh(topology, positions, uv, selectedFaces,
                            normalizedPlane, options, result, engineError)) {
        error = engineError.empty()
                    ? std::string("ClipRegularSurfaceMesh: clipping failed")
                    : engineError;
        return false;
    }

    output = std::move(result);
    error.clear();
    return true;
}

} // namespace Bfr
} // namespace OPENSUBDIV_VERSION

using namespace OPENSUBDIV_VERSION;

} // namespace OpenSubdiv
