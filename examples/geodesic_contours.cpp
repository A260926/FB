// Example: extract fixed-radius geodesic contours on a folded surface and write
// them as OBJ line elements (v vertices and l polylines). The mesh itself is a
// developable pair of triangles folded along a shared diagonal, so the intrinsic
// geodesic distance differs from straight 3D chord distance.
//
// Usage: geodesic_contour_example <output.obj>

#include "geometrycentral/surface/exact_geodesics.h"
#include "geometrycentral/surface/surface_mesh_factories.h"

#include <fstream>
#include <iostream>
#include <string>

using namespace geometrycentral;
using namespace geometrycentral::surface;

int main(int argc, char** argv) {
  std::string outPath = (argc > 1) ? argv[1] : "contours.obj";

  // Two triangles folded along the shared diagonal (0,0)-(2,2).
  auto built = makeManifoldSurfaceMeshAndGeometry(
      {{0, 1, 2}, {0, 2, 3}},
      {{0., 0., 0.},
       {2., 0., 0.},
       {2., 2., 0.},
       {0.5, 1.5, std::sqrt(1.5)}});
  auto& mesh = *std::get<0>(built);
  auto& geom = *std::get<1>(built);

  GeodesicAlgorithmExact solver(mesh, geom);
  SurfacePoint source(mesh.face(0), Vector3{0.625, 0.25, 0.125});
  solver.propagate(source);

  // Two wavefronts: one that stays within the source face and one that crosses
  // the fold, exercising both the closed-loop and edge-stitched cases.
  std::vector<GeodesicContour> contours;
  for (double radius : {0.5, 1.2}) {
    auto part = solver.traceDistanceContours(radius, 1e-5);
    for (auto& c : part) contours.push_back(std::move(c));
  }

  geom.requireVertexPositions();
  std::ofstream out(outPath);
  if (!out) {
    std::cerr << "cannot open " << outPath << " for writing\n";
    return 1;
  }

  size_t lineCount = 0;
  for (const GeodesicContour& contour : contours) {
    std::vector<size_t> indices;
    indices.reserve(contour.points.size());
    for (const SurfacePoint& sp : contour.points) {
      Vector3 p = sp.interpolate(geom.vertexPositions);
      out << "v " << p.x << ' ' << p.y << ' ' << p.z << '\n';
      indices.push_back(++lineCount); // OBJ indices are 1-based
    }
    out << "l";
    for (size_t idx : indices) out << ' ' << idx;
    out << '\n';
  }
  geom.unrequireVertexPositions();

  std::cout << "wrote " << contours.size() << " contour component(s) to " << outPath
            << '\n';
  return 0;
}
