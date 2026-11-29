#include "geometrycentral/surface/exact_geodesics.h"
#include "geometrycentral/surface/marching_triangles.h"
#include "geometrycentral/surface/surface_mesh_factories.h"
#include <cmath>
#include <iomanip>
#include <iostream>
#include <stdexcept>

using namespace geometrycentral;
using namespace geometrycentral::surface;

static unsigned checks = 0;
static void require(bool ok, const char* message) {
  ++checks;
  if (!ok) throw std::runtime_error(message);
}
static void near(double got, double expected, const char* message) {
  require(std::isfinite(got) && std::abs(got - expected) < 1e-9, message);
}

int main() {
  try {
    std::cout << std::setprecision(17);
    auto data = makeManifoldSurfaceMeshAndGeometry(
        {{0, 1, 2}}, {{-10., -10., 0.}, {10., -10., 0.}, {0., 10., 0.}});
    auto& mesh = *std::get<0>(data);
    auto& geom = *std::get<1>(data);
    GeodesicAlgorithmExact solver(mesh, geom);
    SurfacePoint source(mesh.face(0), Vector3{.25, .25, .5});
    solver.propagate(source);
    near(solver.getDistance(source), 0., "source distance");
    SurfacePoint circlePoint(mesh.face(0), Vector3{.20, .30, .5});
    near(solver.getDistance(circlePoint), 1., "face-interior circle witness");
    auto vertexDistances = solver.getDistanceFunction();
    double minimum = GEODESIC_INF;
    for (Vertex v : mesh.vertices()) {
      minimum = std::min(minimum, vertexDistances[v]);
      require(vertexDistances[v] > 1., "all corners outside radius one");
    }
    auto interpolated = marchingTriangles(geom, vertexDistances, 1.);
    require(interpolated.empty(), "vertex interpolation witness changed");
    unsigned intervalCount = 0;
    for (Edge e : mesh.edges()) intervalCount += solver.getEdgeIntervals(e).number_of_intervals();
    require(intervalCount > 0, "production intervals must exist");
    std::cout << "INTERIOR_WITNESS min_vertex_distance=" << minimum
              << " radius=1 exact_circle_sample_distance=" << solver.getDistance(circlePoint)
              << " vertex_contours=" << interpolated.size() << " intervals=" << intervalCount << '\n';

    // Independent analytic union-of-two-disks witness, not contour extraction.
    SurfacePoint left(mesh.face(0), Vector3{.2875, .2125, .5});
    SurfacePoint right(mesh.face(0), Vector3{.2125, .2875, .5});
    solver.propagate(std::vector<SurfacePoint>{left, right});
    double y = std::sqrt(1. - .75 * .75);
    SurfacePoint meeting(mesh.face(0), Vector3{(1. - (y + 10.) / 20.) / 2.,
                                             (1. - (y + 10.) / 20.) / 2., (y + 10.) / 20.});
    near(solver.getDistance(meeting), 1., "circle intersection nearest-source distance");
    SurfacePoint hidden(mesh.face(0), Vector3{.2375, .2625, .5});
    near(solver.getDistance(hidden), .5, "inner circle arc is hidden by another source");
    std::cout << "COMPETITION_WITNESS circle_meeting_y=" << y
              << " meeting_distance=" << solver.getDistance(meeting)
              << " hidden_arc_distance=" << solver.getDistance(hidden) << '\n';
    solver.propagate(source);
    near(solver.getDistance(circlePoint), 1., "A-B-A propagation reuse");

    // A square folded around its diagonal. Edge lengths equal the planar chart.
    auto folded = makeManifoldSurfaceMeshAndGeometry(
        {{0, 1, 2}, {0, 2, 3}},
        {{0., 0., 0.}, {2., 0., 0.}, {2., 2., 0.}, {.5, 1.5, std::sqrt(1.5)}});
    auto& fm = *std::get<0>(folded);
    auto& fg = *std::get<1>(folded);
    GeodesicAlgorithmExact fs(fm, fg);
    SurfacePoint a(fm.face(0), Vector3{.625, .25, .125});
    SurfacePoint b(fm.face(1), Vector3{.125, .625, .25});
    fs.propagate(a);
    const double analytic = std::sqrt(2.5);
    near(fs.getDistance(b), analytic, "folded-square analytic chart distance");
    double length = 0.;
    auto path = fs.traceBack(b, length);
    near(length, analytic, "production traceback length");
    require(path.size() >= 3, "path must cross shared diagonal");
    Vector3 pa{.75, .25, 0.};
    Vector3 pb{1.375, 1.625, .25 * std::sqrt(1.5)};
    double chord = (pa - pb).norm();
    require(chord < analytic - .02, "fold must distinguish surface and spatial chord");
    std::cout << "FOLDED_WITNESS distance=" << fs.getDistance(b)
              << " chart_distance=" << analytic << " spatial_chord=" << chord
              << " path_points=" << path.size() << '\n';
    require(checks >= 12, "baseline must execute nonempty assertions");
    std::cout << "BASELINE_OK checks=" << checks << '\n';
    return 0;
  } catch (const std::exception& e) {
    std::cerr << "BASELINE_FAIL " << e.what() << '\n';
    return 1;
  }
}
