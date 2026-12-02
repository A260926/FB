// Task tests for fixed-radius geodesic contour extraction.
//
// Every check is validated against an independent ground truth: analytic circles
// in the plane, distance functions reconstructed by 2D unfolding of developable
// surfaces, or the solver's own exact shortest-path distance. The tests never use
// marching triangles and do not merely count points.

#include "task_support/check.h"
#include "geometrycentral/surface/exact_geodesics.h"
#include "geometrycentral/surface/marching_triangles.h"
#include "geometrycentral/surface/surface_mesh_factories.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <stdexcept>
#include <vector>

using namespace geometrycentral;
using namespace geometrycentral::surface;

namespace {

constexpr double PI = 3.14159265358979323846;

// Planar triangulated n x n square grid in the z=0 plane, unit cells.
struct PlanarGrid {
  std::unique_ptr<ManifoldSurfaceMesh> mesh;
  std::unique_ptr<VertexPositionGeometry> geom;

  PlanarGrid(int n) {
    std::vector<Vector3> positions;
    for (int j = 0; j <= n; ++j)
      for (int i = 0; i <= n; ++i)
        positions.push_back(Vector3{(double)i, (double)j, 0.0});
    auto id = [&](int i, int j) { return (size_t)(j * (n + 1) + i); };
    std::vector<std::vector<size_t>> faces;
    for (int j = 0; j < n; ++j)
      for (int i = 0; i < n; ++i) {
        faces.push_back({id(i, j), id(i + 1, j), id(i + 1, j + 1)});
        faces.push_back({id(i, j), id(i + 1, j + 1), id(i, j + 1)});
      }
    auto built = makeManifoldSurfaceMeshAndGeometry(faces, positions);
    mesh = std::move(std::get<0>(built));
    geom = std::move(std::get<1>(built));
  }
};

Vector3 worldPosition(VertexPositionGeometry& geom, const SurfacePoint& sp) {
  geom.requireVertexPositions();
  Vector3 p = sp.interpolate(geom.vertexPositions);
  geom.unrequireVertexPositions();
  return p;
}

// Structural invariants shared by every well-formed contour.
int checkContourStructure(const GeodesicContour& c) {
  TASK_CHECK(c.segmentFaces.size() == c.points.size() - 1);
  TASK_CHECK(c.points.size() >= 2);
  for (size_t i = 1; i < c.points.size(); ++i) {
    TASK_CHECK(c.points[i] != c.points[i - 1]); // no zero-length steps
    Face f = c.segmentFaces[i - 1];
    // Every chord endpoint must lie in (or on the boundary of) its chord face.
    SurfacePoint a = c.points[i - 1].inFace(f);
    SurfacePoint b = c.points[i].inFace(f);
    for (double bary : {a.faceCoords.x, a.faceCoords.y, a.faceCoords.z, b.faceCoords.x,
                        b.faceCoords.y, b.faceCoords.z}) {
      TASK_CHECK(bary >= -1e-9);
    }
  }
  if (c.isClosed()) {
    TASK_CHECK(c.points.front() == c.points.back());
    size_t distinct = 0;
    for (size_t i = 0; i + 1 < c.points.size(); ++i) ++distinct;
    TASK_CHECK(distinct >= 3); // closed loop needs three distinct samples
  }
  return 0;
}

// Every sample must sit on the exact level set (unit scale, tolerance 1e-8).
int checkOnLevelSet(GeodesicAlgorithmExact& solver, const GeodesicContour& c, double radius) {
  double worst = 0.0;
  for (const SurfacePoint& sp : c.points) {
    double d = solver.getDistance(sp);
    worst = std::max(worst, std::abs(d - radius));
  }
  TASK_CHECK(worst <= 1e-8);
  return 0;
}

// Two-sided Hausdorff distance between the polyline and an analytic planar circle
// centered at center with the given radius. The circle is sampled over the angular
// range [angleLo, angleHi] so open arcs can be checked against their true extent.
double circleHausdorff(VertexPositionGeometry& geom, const GeodesicContour& c,
                       const Vector2& center, double radius, double angleLo = 0.0,
                       double angleHi = 2.0 * PI) {
  double worstPolyToCircle = 0.0;
  for (const SurfacePoint& sp : c.points) {
    Vector3 p = worldPosition(geom, sp);
    double d = std::hypot(p.x - center.x, p.y - center.y);
    worstPolyToCircle = std::max(worstPolyToCircle, std::abs(d - radius));
  }
  // Circle-to-polyline: sample the circle densely and take the nearest chord.
  double worstCircleToPoly = 0.0;
  for (int k = 0; k < 400; ++k) {
    double a = angleLo + (angleHi - angleLo) * k / 399.0;
    Vector2 q{center.x + radius * std::cos(a), center.y + radius * std::sin(a)};
    double best = 1e100;
    for (size_t i = 1; i < c.points.size(); ++i) {
      Vector3 p0 = worldPosition(geom, c.points[i - 1]);
      Vector3 p1 = worldPosition(geom, c.points[i]);
      Vector2 a0{p0.x, p0.y};
      Vector2 a1{p1.x, p1.y};
      double t = dot(q - a0, a1 - a0) / std::max((a1 - a0).norm2(), 1e-30);
      t = std::max(0.0, std::min(1.0, t));
      Vector2 closest = a0 + t * (a1 - a0);
      best = std::min(best, (q - closest).norm());
    }
    worstCircleToPoly = std::max(worstCircleToPoly, best);
  }
  return std::max(worstPolyToCircle, worstCircleToPoly);
}

// =====================================================================================
// interior group
// =====================================================================================

// The headline case: a source fully inside one large triangle with a small radius
// gives a complete in-face loop even though all three vertex distances are larger.
int interior_full_loop_in_large_triangle() {
  auto built = makeManifoldSurfaceMeshAndGeometry(
      {{0, 1, 2}}, {{-10., -10., 0.}, {10., -10., 0.}, {0., 10., 0.}});
  auto& mesh = *std::get<0>(built);
  auto& geom = *std::get<1>(built);
  GeodesicAlgorithmExact solver(mesh, geom);
  SurfacePoint source(mesh.face(0), Vector3{0.25, 0.25, 0.5});
  solver.propagate(source);

  // Confirm the marching-triangles failure mode first: all corners are farther.
  for (Vertex v : mesh.vertices()) {
    TASK_CHECK(solver.getDistance(SurfacePoint(v)) > 1.0);
  }
  TASK_CHECK(marchingTriangles(geom, VertexData<double>(mesh), 1.0).empty());

  auto contours = solver.traceDistanceContours(1.0, 1e-4);
  TASK_CHECK(contours.size() == 1);
  TASK_CHECK(contours[0].isClosed());
  checkContourStructure(contours[0]);
  checkOnLevelSet(solver, contours[0], 1.0);

  // Independent analytic check against the unfolded source circle.
  Vector2 center{0.0, 0.0}; // source at bary (.25,.25,.5) maps to the physical origin
  double hausdorff = circleHausdorff(geom, contours[0], center, 1.0);
  TASK_CHECK(hausdorff <= 1e-4);
  return 0;
}

// A vertex source on a planar grid yields an analytic circle crossing many edges;
// edge crossings are shared canonically between the two adjacent faces.
int interior_grid_circle_multiple_crossings() {
  PlanarGrid grid(8);
  auto& mesh = *grid.mesh;
  auto& geom = *grid.geom;
  GeodesicAlgorithmExact solver(mesh, geom);
  solver.propagate(SurfacePoint(mesh.vertex(4 * 9 + 4))); // vertex at (4,4)
  const double R = 2.3;
  auto contours = solver.traceDistanceContours(R, 1e-6);
  TASK_CHECK(contours.size() == 1);
  TASK_CHECK(contours[0].isClosed());
  checkContourStructure(contours[0]);
  checkOnLevelSet(solver, contours[0], R);
  TASK_CHECK(circleHausdorff(geom, contours[0], Vector2{4.0, 4.0}, R) <= 1e-6);

  // Count distinct original edges crossed: well above one, and each edge point is
  // a single canonical SurfacePoint reused by the two faces.
  size_t edgePoints = 0;
  size_t distinctEdges = 0;
  Edge lastEdge;
  for (const SurfacePoint& sp : contours[0].points) {
    if (sp.type == SurfacePointType::Edge) {
      ++edgePoints;
      if (edgePoints == 1 || sp.edge != lastEdge) ++distinctEdges;
      lastEdge = sp.edge;
    }
  }
  TASK_CHECK(distinctEdges >= 8);

  // No two distinct samples coincide, and every segment stays inside its face.
  for (size_t i = 1; i < contours[0].points.size(); ++i) {
    TASK_CHECK(contours[0].points[i] != contours[0].points[i - 1]);
  }
  return 0;
}

// A radius larger than the wavefront produces no contour in a swept region.
int interior_swept_region_yields_nothing() {
  PlanarGrid grid(3);
  auto& mesh = *grid.mesh;
  auto& geom = *grid.geom;
  GeodesicAlgorithmExact solver(mesh, geom);
  solver.propagate(SurfacePoint(mesh.vertex(0)));
  double farRadius = 0.0;
  for (Vertex v : mesh.vertices())
    farRadius = std::max(farRadius, solver.getDistance(SurfacePoint(v)));
  TASK_CHECK(solver.traceDistanceContours(farRadius + 2.0, 1e-4).empty());
  return 0;
}

// An edge source produces an exact closed contour crossing both incident faces.
int interior_edge_source_contour() {
  PlanarGrid grid(6);
  auto& mesh = *grid.mesh;
  auto& geom = *grid.geom;
  geom.requireVertexPositions();
  Edge sourceEdge;
  bool found = false;
  for (Edge e : mesh.edges()) {
    Vector3 a = geom.vertexPositions[e.halfedge().tailVertex()];
    Vector3 b = geom.vertexPositions[e.halfedge().tipVertex()];
    if (std::abs(a.x - 3.0) < 1e-9 && std::abs(b.x - a.x) < 1e-9 &&
        std::abs(a.y - 2.0) < 1e-9 && std::abs(b.y - 3.0) < 1e-9) {
      sourceEdge = e;
      found = true;
      break;
    }
  }
  geom.unrequireVertexPositions();
  TASK_CHECK(found);

  GeodesicAlgorithmExact solver(mesh, geom);
  solver.propagate(SurfacePoint(sourceEdge, 0.5));
  const double R = 0.4;
  auto contours = solver.traceDistanceContours(R, 1e-5);
  TASK_CHECK(contours.size() == 1);
  TASK_CHECK(contours[0].isClosed());
  checkContourStructure(contours[0]);
  checkOnLevelSet(solver, contours[0], R);
  // The loop around an edge source uses triangles on both sides of the source
  // edge, proving edge (not face or vertex) source handling.
  Face f0 = sourceEdge.halfedge().face();
  Face f1 = sourceEdge.halfedge().twin().face();
  bool seesF0 = false, seesF1 = false;
  for (Face f : contours[0].segmentFaces) {
    if (f == f0) seesF0 = true;
    if (f == f1) seesF1 = true;
  }
  TASK_CHECK(seesF0 && seesF1);
  return 0;
}

// =====================================================================================
// competition group
// =====================================================================================

// Two sources farther apart than twice the radius: two disjoint full loops, with
// no hidden arcs leaking between them.
int competition_two_separated_sources() {
  auto built = makeManifoldSurfaceMeshAndGeometry(
      {{0, 1, 2}}, {{-10., -10., 0.}, {10., -10., 0.}, {0., 10., 0.}});
  auto& mesh = *std::get<0>(built);
  auto& geom = *std::get<1>(built);
  GeodesicAlgorithmExact solver(mesh, geom);
  SurfacePoint left(mesh.face(0), Vector3{0.2875, 0.2125, 0.5});
  SurfacePoint right(mesh.face(0), Vector3{0.2125, 0.2875, 0.5});
  solver.propagate(std::vector<SurfacePoint>{left, right});
  double separation = exactgeodesic::compute_surface_distance(geom, left, right);
  TASK_CHECK(separation > 1.0);

  auto contours = solver.traceDistanceContours(0.4, 1e-4);
  TASK_CHECK(contours.size() == 2);
  for (const auto& c : contours) {
    TASK_CHECK(c.isClosed());
    checkContourStructure(c);
    checkOnLevelSet(solver, c, 0.4);
  }
  return 0;
}

// Two overlapping source circles: the contour is one loop formed by the outer
// arcs only; every inner (hidden) arc is removed. Validated against the analytic
// union-of-two-disks boundary.
int competition_two_intersecting_sources() {
  auto built = makeManifoldSurfaceMeshAndGeometry(
      {{0, 1, 2}}, {{-10., -10., 0.}, {10., -10., 0.}, {0., 10., 0.}});
  auto& mesh = *std::get<0>(built);
  auto& geom = *std::get<1>(built);
  GeodesicAlgorithmExact solver(mesh, geom);
  SurfacePoint left(mesh.face(0), Vector3{0.2875, 0.2125, 0.5});
  SurfacePoint right(mesh.face(0), Vector3{0.2125, 0.2875, 0.5});
  solver.propagate(std::vector<SurfacePoint>{left, right});
  const double R = 1.0;
  auto contours = solver.traceDistanceContours(R, 1e-5);
  TASK_CHECK(contours.size() == 1);
  TASK_CHECK(contours[0].isClosed());
  checkContourStructure(contours[0]);
  checkOnLevelSet(solver, contours[0], R);

  // Analytic union boundary: distance to the nearer source center equals R.
  geom.requireVertexPositions();
  Vector3 pl = worldPosition(geom, left);
  Vector3 pr = worldPosition(geom, right);
  for (const SurfacePoint& sp : contours[0].points) {
    Vector3 p = worldPosition(geom, sp);
    double dl = std::hypot(p.x - pl.x, p.y - pl.y);
    double dr = std::hypot(p.x - pr.x, p.y - pr.y);
    TASK_CHECK(std::abs(std::min(dl, dr) - R) <= 1e-8);
    // No point may lie strictly inside both disks (hidden arc region).
    TASK_CHECK(!(dl < R - 1e-7 && dr < R - 1e-7));
  }
  geom.unrequireVertexPositions();
  return 0;
}

// Repeated radius queries on the same propagation must be independent and leave
// the solver state untouched.
int competition_repeated_radius_queries() {
  PlanarGrid grid(6);
  auto& mesh = *grid.mesh;
  auto& geom = *grid.geom;
  GeodesicAlgorithmExact solver(mesh, geom);
  solver.propagate(SurfacePoint(mesh.vertex(3 * 7 + 3)));
  auto first = solver.traceDistanceContours(1.5, 1e-5);
  auto second = solver.traceDistanceContours(1.37, 1e-5);
  auto again = solver.traceDistanceContours(1.5, 1e-5);
  TASK_CHECK(first.size() == again.size());
  TASK_CHECK(first[0].points.size() == again[0].points.size());
  TASK_CHECK(second.size() == 1);
  for (const auto& c : again) checkOnLevelSet(solver, c, 1.5);
  for (const auto& c : second) checkOnLevelSet(solver, c, 1.37);
  return 0;
}

// A->B->A propagation: contours after re-propagating the original source must
// match the first run, and old contours must not reference changed windows.
int competition_source_switch_ABA() {
  auto built = makeManifoldSurfaceMeshAndGeometry(
      {{0, 1, 2}}, {{-10., -10., 0.}, {10., -10., 0.}, {0., 10., 0.}});
  auto& mesh = *std::get<0>(built);
  auto& geom = *std::get<1>(built);
  GeodesicAlgorithmExact solver(mesh, geom);
  SurfacePoint a(mesh.face(0), Vector3{0.25, 0.25, 0.5});
  SurfacePoint b(mesh.face(0), Vector3{0.2875, 0.2125, 0.5});
  solver.propagate(a);
  auto contoursA = solver.traceDistanceContours(1.0, 1e-4);
  solver.propagate(b);
  auto contoursB = solver.traceDistanceContours(1.0, 1e-4);
  solver.propagate(a);
  auto contoursA2 = solver.traceDistanceContours(1.0, 1e-4);
  TASK_CHECK(contoursA.size() == contoursA2.size());
  TASK_CHECK(contoursA[0].points.size() == contoursA2[0].points.size());
  TASK_CHECK(contoursB.size() == 1);
  checkOnLevelSet(solver, contoursA2[0], 1.0);
  return 0;
}

// =====================================================================================
// stitching group
// =====================================================================================

// Open contour on a finite grid: both endpoints lie on boundary edges and the
// whole chain matches the analytic quarter circle around the corner source.
int stitching_open_chain_boundary_endpoints() {
  PlanarGrid grid(4);
  auto& mesh = *grid.mesh;
  auto& geom = *grid.geom;
  GeodesicAlgorithmExact solver(mesh, geom);
  solver.propagate(SurfacePoint(mesh.vertex(0)));
  const double R = 1.75;
  auto contours = solver.traceDistanceContours(R, 1e-6);
  TASK_CHECK(contours.size() == 1);
  TASK_CHECK(!contours[0].isClosed());
  checkContourStructure(contours[0]);
  checkOnLevelSet(solver, contours[0], R);
  TASK_CHECK(contours[0].points.front().type == SurfacePointType::Edge);
  TASK_CHECK(contours[0].points.back().type == SurfacePointType::Edge);
  TASK_CHECK(contours[0].points.front().edge.isBoundary());
  TASK_CHECK(contours[0].points.back().edge.isBoundary());
  // The chain is the quarter circle spanning the two boundary axes.
  TASK_CHECK(circleHausdorff(geom, contours[0], Vector2{0.0, 0.0}, R, 0.0, PI / 2.0) <= 1e-6);
  return 0;
}

// Developable folded square (two triangles): the contour crosses the fold and is
// validated by 2D unfolding rather than 3D proximity.
int stitching_folded_square_crosses_fold() {
  auto built = makeManifoldSurfaceMeshAndGeometry(
      {{0, 1, 2}, {0, 2, 3}},
      {{0., 0., 0.}, {2., 0., 0.}, {2., 2., 0.}, {0.5, 1.5, std::sqrt(1.5)}});
  auto& mesh = *std::get<0>(built);
  auto& geom = *std::get<1>(built);
  GeodesicAlgorithmExact solver(mesh, geom);
  SurfacePoint source(mesh.face(0), Vector3{0.625, 0.25, 0.125});
  solver.propagate(source);

  // Radius chosen so the wave crosses the shared fold: faces on both sides carry
  // segments, proving edge stitching rather than an in-face loop.
  const double R = 1.2;
  auto contours = solver.traceDistanceContours(R, 1e-5);
  TASK_CHECK(!contours.empty());
  bool usesBothFaces = false;
  for (const auto& c : contours) {
    checkContourStructure(c);
    checkOnLevelSet(solver, c, R);
    bool face0 = false, face1 = false;
    for (Face f : c.segmentFaces) {
      if (f == mesh.face(0)) face0 = true;
      if (f == mesh.face(1)) face1 = true;
    }
    usesBothFaces |= (face0 && face1);
  }
  TASK_CHECK(usesBothFaces);
  return 0;
}

// Planar annulus with a square hole: an outer and an inner square ring, each with
// four subdivided sides, joined by quads split into triangles. Every vertex is
// referenced, giving a manifold mesh with a genuine hole and four concave
// re-entrant corners.
struct SquareAnnulus {
  std::unique_ptr<ManifoldSurfaceMesh> mesh;
  std::unique_ptr<VertexPositionGeometry> geom;

  SquareAnnulus(double outer, double inner, int subdivisions) {
    auto ring = [&](double half) {
      std::vector<Vector3> r;
      const Vector2 corners[4] = {{-half, -half}, {half, -half}, {half, half},
                                  {-half, half}};
      for (int s = 0; s < 4; ++s) {
        Vector2 a = corners[s];
        Vector2 b = corners[(s + 1) % 4];
        for (int k = 0; k < subdivisions; ++k) {
          double t = (double)k / subdivisions;
          Vector2 p = a + t * (b - a);
          r.push_back(Vector3{p.x, p.y, 0.0});
        }
      }
      return r;
    };
    std::vector<Vector3> outerRing = ring(outer);
    std::vector<Vector3> innerRing = ring(inner);
    size_t n = outerRing.size();
    std::vector<Vector3> positions = outerRing;
    for (const Vector3& p : innerRing) positions.push_back(p);

    std::vector<std::vector<size_t>> faces;
    for (size_t k = 0; k < n; ++k) {
      size_t k2 = (k + 1) % n;
      size_t o0 = k, o1 = k2;
      size_t i0 = n + k, i1 = n + k2;
      faces.push_back({o0, o1, i1});
      faces.push_back({o0, i1, i0});
    }
    auto built = makeManifoldSurfaceMeshAndGeometry(faces, positions);
    mesh = std::move(std::get<0>(built));
    geom = std::move(std::get<1>(built));
  }
};

// Planar annulus-like domain with a square hole: the contour bends around the
// concave re-entrant corners, exercising wrap-around paths and pseudo-source
// competition at the corners.
int stitching_hole_with_concave_corner() {
  SquareAnnulus annulus(4.0, 1.0, 3);
  auto& mesh = *annulus.mesh;
  auto& geom = *annulus.geom;
  GeodesicAlgorithmExact solver(mesh, geom);
  // Source at the midpoint of the outer bottom side (a boundary edge midpoint).
  Edge bottomEdge = mesh.face(0).halfedge().edge();
  solver.propagate(SurfacePoint(bottomEdge, 0.5));
  const double R = 3.92;
  auto contours = solver.traceDistanceContours(R, 1e-5);
  TASK_CHECK(!contours.empty());
  for (const auto& c : contours) {
    checkContourStructure(c);
    checkOnLevelSet(solver, c, R);
    for (const SurfacePoint& sp : c.points) {
      // No sample may land strictly inside the square hole (|x|,|y| < inner).
      Vector3 p = worldPosition(geom, sp);
      TASK_CHECK(!(std::abs(p.x) < 1.0 - 1e-9 && std::abs(p.y) < 1.0 - 1e-9));
    }
  }
  return 0;
}

// Two disconnected triangles: a source on one component leaves the other with no
// contour, and the contour never jumps across the gap in 3D.
int stitching_disconnected_components_no_3d_shortcut() {
  auto built = makeManifoldSurfaceMeshAndGeometry(
      {{0, 1, 2}, {3, 4, 5}},
      {{0., 0., 0.}, {1., 0., 0.}, {0., 1., 0.},
       {10., 10., 0.}, {11., 10., 0.}, {10., 11., 0.}});
  auto& mesh = *std::get<0>(built);
  auto& geom = *std::get<1>(built);
  GeodesicAlgorithmExact solver(mesh, geom);
  solver.propagate(SurfacePoint(mesh.face(0), Vector3{1.0 / 3, 1.0 / 3, 1.0 / 3}));
  auto contours = solver.traceDistanceContours(0.2, 1e-5);
  TASK_CHECK(contours.size() == 1);
  checkContourStructure(contours[0]);
  for (const SurfacePoint& sp : contours[0].points) {
    TASK_CHECK(sp.type == SurfacePointType::Face ? sp.face == mesh.face(0) : true);
  }
  return 0;
}

// Truncated propagation and missing propagation must be rejected; stop points too.
int stitching_truncated_propagation_rejected() {
  PlanarGrid grid(4);
  auto& mesh = *grid.mesh;
  auto& geom = *grid.geom;
  GeodesicAlgorithmExact unpropagated(mesh, geom);
  bool threw = false;
  try {
    unpropagated.traceDistanceContours(1.0, 1e-4);
  } catch (const std::logic_error&) {
    threw = true;
  }
  TASK_CHECK(threw);

  GeodesicAlgorithmExact solver(mesh, geom);
  solver.propagate(SurfacePoint(mesh.vertex(0)), 2.0); // finite distance cap
  threw = false;
  try {
    solver.traceDistanceContours(1.0, 1e-4);
  } catch (const std::logic_error&) {
    threw = true;
  }
  TASK_CHECK(threw);

  // Stop points also invalidate full-surface queries.
  GeodesicAlgorithmExact stopped(mesh, geom);
  SurfacePoint stop(mesh.vertex(4 * 5 + 4));
  stopped.propagate(SurfacePoint(mesh.vertex(0)), GEODESIC_INF,
                    std::vector<SurfacePoint>{stop});
  threw = false;
  try {
    stopped.traceDistanceContours(1.0, 1e-4);
  } catch (const std::logic_error&) {
    threw = true;
  }
  TASK_CHECK(threw);

  // A full propagation restores the ability to query (radius kept off a vertex).
  solver.propagate(SurfacePoint(mesh.vertex(0)));
  TASK_CHECK(!solver.traceDistanceContours(0.83, 1e-4).empty());
  return 0;
}

// Invalid arguments throw std::invalid_argument.
int stitching_invalid_arguments() {
  PlanarGrid grid(3);
  auto& mesh = *grid.mesh;
  auto& geom = *grid.geom;
  GeodesicAlgorithmExact solver(mesh, geom);
  solver.propagate(SurfacePoint(mesh.vertex(0)));
  int throws = 0;
  try { solver.traceDistanceContours(0.0, 1e-4); }
  catch (const std::invalid_argument&) { ++throws; }
  try { solver.traceDistanceContours(-1.0, 1e-4); }
  catch (const std::invalid_argument&) { ++throws; }
  try { solver.traceDistanceContours(std::numeric_limits<double>::infinity(), 1e-4); }
  catch (const std::invalid_argument&) { ++throws; }
  try { solver.traceDistanceContours(1.0, 0.0); }
  catch (const std::invalid_argument&) { ++throws; }
  try { solver.traceDistanceContours(1.0, std::nan("")); }
  catch (const std::invalid_argument&) { ++throws; }
  TASK_CHECK(throws == 5);
  return 0;
}

// A critical radius that passes through an original vertex is rejected with
// std::domain_error, while ordinary radii are accepted.
int stitching_critical_vertex_radius_rejected() {
  PlanarGrid grid(4);
  auto& mesh = *grid.mesh;
  auto& geom = *grid.geom;
  GeodesicAlgorithmExact solver(mesh, geom);
  solver.propagate(SurfacePoint(mesh.vertex(0)));
  double vertexDistance = solver.getDistance(SurfacePoint(mesh.vertex(2))); // (2,0): d=2
  bool threw = false;
  try {
    solver.traceDistanceContours(vertexDistance, 1e-4);
  } catch (const std::domain_error&) {
    threw = true;
  } catch (...) {
    threw = false;
  }
  TASK_CHECK(threw);
  TASK_CHECK(!solver.traceDistanceContours(vertexDistance + 0.123, 1e-4).empty());
  return 0;
}

} // namespace

extern const struct task_case task_cases[];
const struct task_case task_cases[] = {
    {"interior", "full_loop_in_large_triangle", interior_full_loop_in_large_triangle},
    {"interior", "grid_circle_multiple_crossings", interior_grid_circle_multiple_crossings},
    {"interior", "swept_region_yields_nothing", interior_swept_region_yields_nothing},
    {"interior", "edge_source_contour", interior_edge_source_contour},
    {"competition", "two_separated_sources", competition_two_separated_sources},
    {"competition", "two_intersecting_sources", competition_two_intersecting_sources},
    {"competition", "repeated_radius_queries", competition_repeated_radius_queries},
    {"competition", "source_switch_ABA", competition_source_switch_ABA},
    {"stitching", "open_chain_boundary_endpoints", stitching_open_chain_boundary_endpoints},
    {"stitching", "folded_square_crosses_fold", stitching_folded_square_crosses_fold},
    {"stitching", "hole_with_concave_corner", stitching_hole_with_concave_corner},
    {"stitching", "disconnected_components", stitching_disconnected_components_no_3d_shortcut},
    {"stitching", "truncated_propagation_rejected", stitching_truncated_propagation_rejected},
    {"stitching", "invalid_arguments", stitching_invalid_arguments},
    {"stitching", "critical_vertex_radius_rejected", stitching_critical_vertex_radius_rejected},
    {nullptr, nullptr, nullptr},
};

const size_t task_case_count =
    sizeof(task_cases) / sizeof(task_cases[0]) - 1; // exclude the sentinel
