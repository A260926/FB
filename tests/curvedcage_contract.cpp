// Contract tests for ON_CurvedCageBinding.
//
// Three registered groups:
//   inverse      - whole-cube preimage certification classifications
//   differential - independent analytic / finite-difference cross
//                  checks of the production deformation differential
//   mesh         - end to end mesh binding, application, ownership,
//                  failure recovery and .3dm round trip
//
// The test side implements its own independent tensor product
// polynomial engine (monomial form plus monomial->Bernstein control
// point conversion).  Production differential code never uses finite
// differences; finite differences here only validate the test's own
// analytic derivatives and, through them, the production results.

#include "../task_support/check.h"
#include "opennurbs_curvedcage.h"

#include <cmath>
#include <cstdio>
#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

// ---------------------------------------------------------------------
// Independent analytic tensor polynomial:
//   P(u,v,w)[r] = sum term.k[r] * u^a v^b w^c
// ---------------------------------------------------------------------
struct Poly3
{
  struct Term
  {
    int a, b, c;
    double k[3];
  };
  std::vector<Term> terms;

  ON_3dPoint Eval(double u, double v, double w) const
  {
    double out[3] = { 0.0, 0.0, 0.0 };
    for (const Term& t : terms)
    {
      const double m = std::pow(u, t.a) * std::pow(v, t.b) * std::pow(w, t.c);
      for (int r = 0; r < 3; ++r) out[r] += t.k[r] * m;
    }
    return ON_3dPoint(out[0], out[1], out[2]);
  }

  // Analytic Jacobian J[component][axis].
  void Jacobian(double u, double v, double w, double J[3][3]) const
  {
    for (int r = 0; r < 3; ++r)
      for (int x = 0; x < 3; ++x) J[r][x] = 0.0;
    for (const Term& t : terms)
    {
      const int pw[3] = { t.a, t.b, t.c };
      const double q[3] = { u, v, w };
      for (int axis = 0; axis < 3; ++axis)
      {
        if (pw[axis] == 0) continue;
        double m = (double)pw[axis];
        for (int x = 0; x < 3; ++x)
        {
          const int e = pw[x] - (x == axis ? 1 : 0);
          for (int z = 0; z < e; ++z) m *= q[x];
        }
        for (int r = 0; r < 3; ++r) J[r][axis] += t.k[r] * m;
      }
    }
  }
};

// Bernstein coefficient of the monomial t^p inside a degree-d
// Bernstein basis: t^p = sum_{j>=p} C(j,p)/C(d,p) B_j^d(t).
double MonomialBernsteinCoef(int p, int j, int d)
{
  if (j < p) return 0.0;
  auto binom = [](int n, int k) -> double
  {
    if (k < 0 || k > n) return 0.0;
    double v = 1.0;
    for (int i = 1; i <= k; ++i) v *= (double)(n - k + i) / i;
    return v;
  };
  return binom(j, p) / binom(d, p);
}

// Build a non-rational Bezier cage whose map is exactly the given
// tensor polynomial, with orders nu,nv,nw (degrees <= 3).
ON_BezierCage MakeCage(const Poly3& poly, int nu, int nv, int nw)
{
  ON_BezierCage cage;
  if (!cage.Create(ON_BoundingBox(ON_3dPoint(0, 0, 0),
                                  ON_3dPoint(1, 1, 1)), nu, nv, nw))
    throw std::runtime_error("cage create failed");
  for (int i = 0; i < nu; ++i)
    for (int j = 0; j < nv; ++j)
      for (int k = 0; k < nw; ++k)
      {
        double cv[3] = { 0.0, 0.0, 0.0 };
        for (const Poly3::Term& t : poly.terms)
        {
          const double mu = MonomialBernsteinCoef(t.a, i, nu - 1);
          const double mv = MonomialBernsteinCoef(t.b, j, nv - 1);
          const double mw = MonomialBernsteinCoef(t.c, k, nw - 1);
          for (int r = 0; r < 3; ++r) cv[r] += t.k[r] * mu * mv * mw;
        }
        if (!cage.SetCV(i, j, k, ON_3dPoint(cv[0], cv[1], cv[2])))
          throw std::runtime_error("cage setcv failed");
      }
  return cage;
}

// Centered finite-difference Jacobian of an analytic point function.
void FiniteDifferenceJacobian(const Poly3& poly,
                              const ON_3dPoint& q, double h,
                              double J[3][3])
{
  for (int axis = 0; axis < 3; ++axis)
  {
    double qa[3] = { q.x, q.y, q.z };
    double qb[3] = { q.x, q.y, q.z };
    qa[axis] += h; qb[axis] -= h;
    const ON_3dPoint fp = poly.Eval(qa[0], qa[1], qa[2]);
    const ON_3dPoint fm = poly.Eval(qb[0], qb[1], qb[2]);
    for (int r = 0; r < 3; ++r) J[r][axis] = (fp[r] - fm[r]) / (2.0 * h);
  }
}

// A mesh of one non-degenerate triangle through the supplied points.
ON_Mesh TriangleMesh(const ON_3dPoint p[3], bool with_normals = true,
                     bool with_uv = true, bool with_color = true)
{
  ON_Mesh m(1, 3, with_normals, with_uv);
  for (int i = 0; i < 3; ++i)
  {
    if (!m.SetVertex(i, p[i])) throw std::runtime_error("setvertex");
    if (with_normals &&
        !m.SetVertexNormal(i, ON_3dVector(0.0, 0.0, 1.0)))
      throw std::runtime_error("setnormal");
    if (with_uv && !m.SetTextureCoord(i, 0.25f * i, 0.5f * i))
      throw std::runtime_error("setuv");
    if (with_color) m.m_C.Append(ON_Color(10 + i, 20 + i, 30 + i));
  }
  if (!m.SetTriangle(0, 0, 1, 2)) throw std::runtime_error("settriangle");
  m.UpdateDoublePrecisionVertices();
  if (!m.ComputeFaceNormals() || !m.IsValid())
    throw std::runtime_error("mesh build");
  return m;
}

const ON_CurvedCageBinding::Options DefaultOpts()
{
  ON_CurvedCageBinding::Options o;
  return o;
}

// Cubic-on-every-axis non-affine cage with mixed terms.  Its Jacobian
// is strictly diagonally dominant on the whole cube, so the map is
// globally injective and every interior point has one non-singular
// preimage.
Poly3 CubicMixedPoly()
{
  Poly3 p;
  p.terms.push_back({ 1, 0, 0, { 1.0, 0.0, 0.0 } });
  p.terms.push_back({ 1, 1, 1, { 0.10, 0.0, 0.0 } });
  p.terms.push_back({ 0, 1, 0, { 0.0, 1.0, 0.0 } });
  p.terms.push_back({ 2, 0, 1, { 0.0, 0.05, 0.0 } });
  p.terms.push_back({ 0, 0, 1, { 0.0, 0.0, 1.0 } });
  p.terms.push_back({ 1, 0, 2, { 0.0, 0.0, 0.08 } });
  p.terms.push_back({ 0, 3, 0, { 0.0, 0.0, 0.04 } });
  return p;
}

// ---------------------------------------------------------------------
// inverse group
// ---------------------------------------------------------------------
int inverse_cubic_mixed_unique()
{
  const Poly3 poly = CubicMixedPoly();
  const ON_BezierCage cage = MakeCage(poly, 4, 4, 4);
  const ON_3dPoint qs[3] = {
    ON_3dPoint(0.21, 0.37, 0.44),
    ON_3dPoint(0.63, 0.18, 0.72),
    ON_3dPoint(0.45, 0.81, 0.29)
  };
  ON_3dPoint ps[3];
  for (int i = 0; i < 3; ++i)
    ps[i] = poly.Eval(qs[i].x, qs[i].y, qs[i].z);
  const ON_Mesh mesh = TriangleMesh(ps);
  ON_CurvedCageBinding b;
  TASK_CHECK(b.Bind(cage, mesh, DefaultOpts()) ==
             ON_CurvedCageBinding::Status::Success);
  for (int i = 0; i < 3; ++i)
  {
    ON_3dPoint q;
    TASK_CHECK(b.Parameter(i, q));
    TASK_CHECK(q.DistanceTo(qs[i]) < 1e-7);
  }
  TASK_CHECK(!b.Parameter(3, ps[0]));
  return 0;
}

int inverse_root_on_subdivision_face()
{
  // A parameter coordinate equal to 0.5 lands exactly on the first
  // bisection boundary; it must still bind exactly once.
  const Poly3 poly = CubicMixedPoly();
  const ON_BezierCage cage = MakeCage(poly, 4, 4, 4);
  const ON_3dPoint qs[3] = {
    ON_3dPoint(0.5, 0.31, 0.62),
    ON_3dPoint(0.27, 0.5, 0.5),
    ON_3dPoint(0.5, 0.5, 0.5)
  };
  ON_3dPoint ps[3];
  for (int i = 0; i < 3; ++i)
    ps[i] = poly.Eval(qs[i].x, qs[i].y, qs[i].z);
  const ON_Mesh mesh = TriangleMesh(ps);
  ON_CurvedCageBinding b;
  TASK_CHECK(b.Bind(cage, mesh, DefaultOpts()) ==
             ON_CurvedCageBinding::Status::Success);
  for (int i = 0; i < 3; ++i)
  {
    ON_3dPoint q;
    TASK_CHECK(b.Parameter(i, q));
    TASK_CHECK(q.DistanceTo(qs[i]) < 1e-7);
  }
  return 0;
}

int inverse_three_preimages_two_close()
{
  // f(u) = 0.5 + 2(u-.25)(u-.55)(u-.6): the level f(u)=0.5 has the
  // three known interior roots 0.25, 0.55 and 0.60; the last two are
  // only 0.05 apart.
  Poly3 poly;
  poly.terms.push_back({ 3, 0, 0, { 2.0, 0.0, 0.0 } });
  poly.terms.push_back({ 2, 0, 0, { -2.8, 0.0, 0.0 } });
  poly.terms.push_back({ 1, 0, 0, { 1.235, 0.0, 0.0 } });
  poly.terms.push_back({ 0, 0, 0, { 0.335, 0.0, 0.0 } });
  poly.terms.push_back({ 0, 1, 0, { 0.0, 1.0, 0.0 } });
  poly.terms.push_back({ 0, 0, 1, { 0.0, 0.0, 1.0 } });
  const ON_BezierCage cage = MakeCage(poly, 4, 2, 2);

  // Independent sanity check of the three analytic roots.
  const double roots[3] = { 0.25, 0.55, 0.60 };
  for (double u : roots)
    TASK_CHECK(std::fabs(poly.Eval(u, 0.4, 0.45).x - 0.5) < 1e-12);

  ON_3dPoint ps[3] = {
    ON_3dPoint(0.5, 0.40, 0.45),
    ON_3dPoint(0.5, 0.61, 0.38),
    ON_3dPoint(0.5, 0.27, 0.71)
  };
  const ON_Mesh mesh = TriangleMesh(ps);
  ON_CurvedCageBinding b;
  TASK_CHECK(b.Bind(cage, mesh, DefaultOpts()) ==
             ON_CurvedCageBinding::Status::MultiplePreimages);
  { ON_3dPoint probe; TASK_CHECK(!b.Parameter(0, probe)); }

  // A generous budget reaches the same finished classification: a
  // small residual at one root must never be used to pick a winner.
  ON_CurvedCageBinding b2;
  auto opts = DefaultOpts();
  opts.max_boxes = 200000;
  TASK_CHECK(b2.Bind(cage, mesh, opts) ==
             ON_CurvedCageBinding::Status::MultiplePreimages);
  return 0;
}

int inverse_bbox_contains_but_no_preimage()
{
  // The exact monomial form of the degree-3 Bezier curve with
  // control values (0.1, 0.9, -0.5, 0.9):
  //   g(u) = 0.1 + 2.4 u - 6.6 u^2 + 5.0 u^3
  // A target below the curve minimum of 0.10 (attained at the u=0
  // boundary) has no preimage while still lying inside the control
  // point box spanning [-0.5, 0.9].
  Poly3 poly;
  poly.terms.push_back({ 0, 0, 0, { 0.1, 0.0, 0.0 } });
  poly.terms.push_back({ 1, 0, 0, { 2.4, 0.0, 0.0 } });
  poly.terms.push_back({ 2, 0, 0, { -6.6, 0.0, 0.0 } });
  poly.terms.push_back({ 3, 0, 0, { 5.0, 0.0, 0.0 } });
  poly.terms.push_back({ 0, 1, 0, { 0.0, 1.0, 0.0 } });
  poly.terms.push_back({ 0, 0, 1, { 0.0, 0.0, 1.0 } });
  const ON_BezierCage cage = MakeCage(poly, 4, 2, 2);

  // The constructed cage must really carry the intended control
  // values, so its bounding box contains the chosen target.
  ON_3dPoint cv0, cv2;
  TASK_CHECK(cage.GetCV(0, 0, 0, cv0));
  TASK_CHECK(cage.GetCV(2, 0, 0, cv2));
  TASK_CHECK(std::fabs(cv0.x - 0.1) < 1e-12);
  TASK_CHECK(std::fabs(cv2.x - (-0.5)) < 1e-12);

  // Test-side dense sampling confirms the image lower bound.
  double gmin = 1e30;
  for (int i = 0; i <= 1000; ++i)
    gmin = std::min(gmin, poly.Eval(i / 1000.0, 0.0, 0.0).x);
  TASK_CHECK(gmin > 0.09);

  ON_3dPoint ps[3] = {
    ON_3dPoint(0.05, 0.41, 0.52),
    ON_3dPoint(0.02, 0.63, 0.34),
    ON_3dPoint(0.08, 0.28, 0.77)
  };
  for (const ON_3dPoint& p : ps) TASK_CHECK(p.x < gmin);
  const ON_Mesh mesh = TriangleMesh(ps);
  ON_CurvedCageBinding b;
  TASK_CHECK(b.Bind(cage, mesh, DefaultOpts()) ==
             ON_CurvedCageBinding::Status::NoPreimage);
  return 0;
}

int inverse_singular_preimage()
{
  // F(u,v,w) = ((u-0.5)^2, v, w): the level x = 0 has the unique
  // preimage u = 0.5 and DF is singular there.
  Poly3 poly;
  poly.terms.push_back({ 2, 0, 0, { 1.0, 0.0, 0.0 } });
  poly.terms.push_back({ 1, 0, 0, { -1.0, 0.0, 0.0 } });
  poly.terms.push_back({ 0, 0, 0, { 0.25, 0.0, 0.0 } });
  poly.terms.push_back({ 0, 1, 0, { 0.0, 1.0, 0.0 } });
  poly.terms.push_back({ 0, 0, 1, { 0.0, 0.0, 1.0 } });
  const ON_BezierCage cage = MakeCage(poly, 3, 2, 2);
  TASK_CHECK(std::fabs(poly.Eval(0.5, 0.4, 0.5).x) < 1e-12);

  ON_3dPoint ps[3] = {
    ON_3dPoint(0.0, 0.40, 0.50),
    ON_3dPoint(0.0, 0.61, 0.33),
    ON_3dPoint(0.0, 0.28, 0.74)
  };
  const ON_Mesh mesh = TriangleMesh(ps);
  ON_CurvedCageBinding b;
  TASK_CHECK(b.Bind(cage, mesh, DefaultOpts()) ==
             ON_CurvedCageBinding::Status::Singular);
  { ON_3dPoint probe; TASK_CHECK(!b.Parameter(0, probe)); }
  return 0;
}

int inverse_small_budget_undetermined()
{
  Poly3 poly;
  poly.terms.push_back({ 3, 0, 0, { 2.0, 0.0, 0.0 } });
  poly.terms.push_back({ 2, 0, 0, { -2.8, 0.0, 0.0 } });
  poly.terms.push_back({ 1, 0, 0, { 1.235, 0.0, 0.0 } });
  poly.terms.push_back({ 0, 0, 0, { 0.335, 0.0, 0.0 } });
  poly.terms.push_back({ 0, 1, 0, { 0.0, 1.0, 0.0 } });
  poly.terms.push_back({ 0, 0, 1, { 0.0, 0.0, 1.0 } });
  const ON_BezierCage cage = MakeCage(poly, 4, 2, 2);
  ON_3dPoint ps[3] = {
    ON_3dPoint(0.5, 0.40, 0.45),
    ON_3dPoint(0.5, 0.61, 0.38),
    ON_3dPoint(0.5, 0.27, 0.71)
  };
  const ON_Mesh mesh = TriangleMesh(ps);

  ON_CurvedCageBinding b;
  auto tiny = DefaultOpts();
  tiny.max_boxes = 3;
  TASK_CHECK(b.Bind(cage, mesh, tiny) ==
             ON_CurvedCageBinding::Status::Undetermined);
  { ON_3dPoint probe; TASK_CHECK(!b.Parameter(0, probe)); }

  // Budget exhaustion must not masquerade as no-solution or success.
  ON_CurvedCageBinding b2;
  tiny.max_boxes = 20;
  TASK_CHECK(b2.Bind(cage, mesh, tiny) ==
             ON_CurvedCageBinding::Status::Undetermined);
  return 0;
}

int inverse_shear_and_bend_succeed()
{
  // Pure linear shear (degree 1 per axis).
  Poly3 shear;
  shear.terms.push_back({ 1, 0, 0, { 1.0, 0.0, 0.2 } });
  shear.terms.push_back({ 0, 1, 0, { 0.3, 1.0, 0.0 } });
  shear.terms.push_back({ 0, 0, 1, { 0.0, 0.0, 1.0 } });
  const ON_BezierCage shear_cage = MakeCage(shear, 2, 2, 2);

  // Mild quadratic bend with a mixed uv term.
  Poly3 bend;
  bend.terms.push_back({ 1, 0, 0, { 1.0, 0.0, 0.0 } });
  bend.terms.push_back({ 0, 1, 0, { 0.0, 1.0, 0.0 } });
  bend.terms.push_back({ 0, 0, 1, { 0.0, 0.0, 1.0 } });
  bend.terms.push_back({ 1, 1, 0, { 0.0, 0.0, 0.2 } });
  const ON_BezierCage bend_cage = MakeCage(bend, 3, 3, 3);

  const ON_3dPoint qs[3] = {
    ON_3dPoint(0.23, 0.31, 0.42),
    ON_3dPoint(0.57, 0.64, 0.36),
    ON_3dPoint(0.71, 0.22, 0.68)
  };
  for (const Poly3* poly : { &shear, &bend })
  {
    const ON_BezierCage& cage =
      (poly == &shear) ? shear_cage : bend_cage;
    ON_3dPoint ps[3];
    for (int i = 0; i < 3; ++i)
      ps[i] = poly->Eval(qs[i].x, qs[i].y, qs[i].z);
    const ON_Mesh mesh = TriangleMesh(ps);
    ON_CurvedCageBinding b;
    TASK_CHECK(b.Bind(cage, mesh, DefaultOpts()) ==
               ON_CurvedCageBinding::Status::Success);
    for (int i = 0; i < 3; ++i)
    {
      ON_3dPoint q;
      TASK_CHECK(b.Parameter(i, q));
      TASK_CHECK(q.DistanceTo(qs[i]) < 1e-7);
    }
  }
  return 0;
}

int inverse_invalid_inputs()
{
  const Poly3 poly = CubicMixedPoly();
  const ON_BezierCage good = MakeCage(poly, 4, 4, 4);
  ON_3dPoint ps[3] = {
    poly.Eval(0.2, 0.3, 0.4),
    poly.Eval(0.6, 0.3, 0.4),
    poly.Eval(0.4, 0.7, 0.4)
  };
  const ON_Mesh mesh = TriangleMesh(ps);
  ON_CurvedCageBinding b;

  // Degree 4 on one axis is outside the supported 1..3 range.
  const ON_BezierCage bad_order = MakeCage(poly, 5, 4, 4);
  TASK_CHECK(b.Bind(bad_order, mesh, DefaultOpts()) ==
             ON_CurvedCageBinding::Status::InvalidInput);

  // Empty mesh.
  ON_Mesh empty;
  TASK_CHECK(b.Bind(good, empty, DefaultOpts()) ==
             ON_CurvedCageBinding::Status::InvalidInput);

  // Bad options.
  auto bad = DefaultOpts();
  bad.max_boxes = 0;
  TASK_CHECK(b.Bind(good, mesh, bad) ==
             ON_CurvedCageBinding::Status::InvalidInput);
  bad = DefaultOpts();
  bad.residual_tolerance = -1.0;
  TASK_CHECK(b.Bind(good, mesh, bad) ==
             ON_CurvedCageBinding::Status::InvalidInput);

  // A failed bind leaves any earlier successful binding intact.
  TASK_CHECK(b.Bind(good, mesh, DefaultOpts()) ==
             ON_CurvedCageBinding::Status::Success);
  TASK_CHECK(b.Bind(bad_order, mesh, DefaultOpts()) ==
             ON_CurvedCageBinding::Status::InvalidInput);
  ON_3dPoint q;
  TASK_CHECK(b.Parameter(0, q));
  TASK_CHECK(q.DistanceTo(ON_3dPoint(0.2, 0.3, 0.4)) < 1e-7);
  return 0;
}

int inverse_rigid_and_scale_invariance()
{
  // A rigid motion plus a uniform scale applied to both cage and
  // vertices must leave the parameter classification unchanged.
  const Poly3 poly = CubicMixedPoly();
  const ON_BezierCage base = MakeCage(poly, 4, 4, 4);
  const ON_3dPoint qs[3] = {
    ON_3dPoint(0.22, 0.34, 0.41),
    ON_3dPoint(0.61, 0.52, 0.33),
    ON_3dPoint(0.48, 0.71, 0.64)
  };
  ON_3dPoint ps[3];
  for (int i = 0; i < 3; ++i)
    ps[i] = poly.Eval(qs[i].x, qs[i].y, qs[i].z);
  const ON_Mesh base_mesh = TriangleMesh(ps);

  const double angle = 0.7;
  const double c = std::cos(angle), s = std::sin(angle);
  ON_Xform motion(ON_Xform::IdentityTransformation);
  // Rotation about z followed by translation and uniform scaling.
  motion[0][0] = 2.0 * c;  motion[0][1] = -2.0 * s; motion[0][3] = 3.0;
  motion[1][0] = 2.0 * s;  motion[1][1] =  2.0 * c; motion[1][3] = -1.5;
  motion[2][2] = 2.0;                       motion[2][3] = 0.7;

  ON_BezierCage moved_cage = base;
  TASK_CHECK(moved_cage.Transform(motion));
  ON_Mesh moved_mesh = base_mesh;
  TASK_CHECK(moved_mesh.Transform(motion));
  moved_mesh.UpdateDoublePrecisionVertices();

  ON_CurvedCageBinding b;
  TASK_CHECK(b.Bind(moved_cage, moved_mesh, DefaultOpts()) ==
             ON_CurvedCageBinding::Status::Success);
  for (int i = 0; i < 3; ++i)
  {
    ON_3dPoint q;
    TASK_CHECK(b.Parameter(i, q));
    TASK_CHECK(q.DistanceTo(qs[i]) < 1e-7);
  }

  // A pure translation with large (but supported) offset.
  ON_Xform translation(ON_Xform::IdentityTransformation);
  translation[0][3] = 100.0;
  translation[1][3] = -200.0;
  translation[2][3] = 50.0;
  ON_BezierCage shifted_cage = base;
  TASK_CHECK(shifted_cage.Transform(translation));
  ON_Mesh shifted_mesh = base_mesh;
  TASK_CHECK(shifted_mesh.Transform(translation));
  shifted_mesh.UpdateDoublePrecisionVertices();
  ON_CurvedCageBinding b2;
  TASK_CHECK(b2.Bind(shifted_cage, shifted_mesh, DefaultOpts()) ==
             ON_CurvedCageBinding::Status::Success);
  for (int i = 0; i < 3; ++i)
  {
    ON_3dPoint q;
    TASK_CHECK(b2.Parameter(i, q));
    TASK_CHECK(q.DistanceTo(qs[i]) < 1e-7);
  }
  return 0;
}

// ---------------------------------------------------------------------
// differential group
// ---------------------------------------------------------------------
Poly3 TargetPoly()
{
  Poly3 p;
  p.terms.push_back({ 1, 0, 0, { 1.4, 0.0, 0.0 } });
  p.terms.push_back({ 0, 1, 0, { 0.1, 1.0, 0.0 } });
  p.terms.push_back({ 0, 0, 1, { 0.0, 0.0, 0.9 } });
  p.terms.push_back({ 1, 1, 0, { 0.0, 0.0, 0.35 } });
  p.terms.push_back({ 2, 0, 0, { 0.25, 0.0, 0.0 } });
  p.terms.push_back({ 0, 0, 2, { 0.0, 0.0, 0.15 } });
  p.terms.push_back({ 3, 1, 2, { 0.03, -0.02, 0.04 } });
  return p;
}

void Invert3(const double A[3][3], double Ainv[3][3])
{
  const double det =
    A[0][0] * (A[1][1] * A[2][2] - A[1][2] * A[2][1])
    - A[0][1] * (A[1][0] * A[2][2] - A[1][2] * A[2][0])
    + A[0][2] * (A[1][0] * A[2][1] - A[1][1] * A[2][0]);
  const double inv = 1.0 / det;
  Ainv[0][0] = (A[1][1] * A[2][2] - A[1][2] * A[2][1]) * inv;
  Ainv[0][1] = (A[0][2] * A[2][1] - A[0][1] * A[2][2]) * inv;
  Ainv[0][2] = (A[0][1] * A[1][2] - A[0][2] * A[1][1]) * inv;
  Ainv[1][0] = (A[1][2] * A[2][0] - A[1][0] * A[2][2]) * inv;
  Ainv[1][1] = (A[0][0] * A[2][2] - A[0][2] * A[2][0]) * inv;
  Ainv[1][2] = (A[0][2] * A[1][0] - A[0][0] * A[1][2]) * inv;
  Ainv[2][0] = (A[1][0] * A[2][1] - A[1][1] * A[2][0]) * inv;
  Ainv[2][1] = (A[0][1] * A[2][0] - A[0][0] * A[2][1]) * inv;
  Ainv[2][2] = (A[0][0] * A[1][1] - A[0][1] * A[1][0]) * inv;
}

int differential_analytic_vs_finite_differences()
{
  // The test's own analytic Jacobian must agree with centered finite
  // differences of the test's own polynomial before either is used to
  // judge production output.
  const Poly3 rest = CubicMixedPoly();
  const Poly3 target = TargetPoly();
  const ON_3dPoint q(0.37, 0.58, 0.24);

  double Ja[3][3], Jf[3][3];
  rest.Jacobian(q.x, q.y, q.z, Ja);
  FiniteDifferenceJacobian(rest, q, 1e-6, Jf);
  for (int r = 0; r < 3; ++r)
    for (int a = 0; a < 3; ++a)
      TASK_CHECK(std::fabs(Ja[r][a] - Jf[r][a]) < 1e-6);

  target.Jacobian(q.x, q.y, q.z, Ja);
  FiniteDifferenceJacobian(target, q, 1e-6, Jf);
  for (int r = 0; r < 3; ++r)
    for (int a = 0; a < 3; ++a)
      TASK_CHECK(std::fabs(Ja[r][a] - Jf[r][a]) < 1e-6);
  return 0;
}

int differential_apply_positions_and_normals()
{
  const Poly3 rest_poly = CubicMixedPoly();
  const Poly3 target_poly = TargetPoly();
  const ON_BezierCage rest_cage = MakeCage(rest_poly, 4, 4, 4);
  const ON_BezierCage target_cage = MakeCage(target_poly, 4, 4, 4);

  const ON_3dPoint qs[3] = {
    ON_3dPoint(0.24, 0.33, 0.41),
    ON_3dPoint(0.62, 0.51, 0.27),
    ON_3dPoint(0.47, 0.72, 0.66)
  };
  ON_3dPoint ps[3];
  for (int i = 0; i < 3; ++i)
    ps[i] = rest_poly.Eval(qs[i].x, qs[i].y, qs[i].z);
  ON_Mesh mesh = TriangleMesh(ps);
  // Distinct tilted rest normals.
  const ON_3dVector nrm[3] = {
    ON_3dVector(0.1, 0.2, 1.0),
    ON_3dVector(-0.3, 0.5, 1.0),
    ON_3dVector(0.4, -0.1, 1.0)
  };
  for (int i = 0; i < 3; ++i)
  {
    ON_3dVector n = nrm[i];
    TASK_CHECK(n.Unitize() != 0.0);
    TASK_CHECK(mesh.SetVertexNormal(i, n));
  }

  ON_CurvedCageBinding b;
  TASK_CHECK(b.Bind(rest_cage, mesh, DefaultOpts()) ==
             ON_CurvedCageBinding::Status::Success);
  ON_Mesh out;
  TASK_CHECK(b.Apply(target_cage, out));

  for (int i = 0; i < 3; ++i)
  {
    const ON_3dPoint q = qs[i];
    // Independent analytic expected position.
    const ON_3dPoint expected = target_poly.Eval(q.x, q.y, q.z);
    TASK_CHECK(out.DoublePrecisionVertices()[i].DistanceTo(expected)
               < 2e-5);
    TASK_CHECK(ON_3dPoint(out.m_V[i]).DistanceTo(expected) < 2e-5);

    // Independent analytic expected cofactor normal.
    double Jr[3][3], Jt[3][3];
    rest_poly.Jacobian(q.x, q.y, q.z, Jr);
    target_poly.Jacobian(q.x, q.y, q.z, Jt);
    double Jri[3][3], J[3][3];
    Invert3(Jr, Jri);
    for (int r = 0; r < 3; ++r)
      for (int c = 0; c < 3; ++c)
      {
        double s = 0.0;
        for (int k = 0; k < 3; ++k) s += Jt[r][k] * Jri[k][c];
        J[r][c] = s;
      }
    double cof[3][3];
    cof[0][0] = J[1][1] * J[2][2] - J[1][2] * J[2][1];
    cof[0][1] = J[1][2] * J[2][0] - J[1][0] * J[2][2];
    cof[0][2] = J[1][0] * J[2][1] - J[1][1] * J[2][0];
    cof[1][0] = J[0][2] * J[2][1] - J[0][1] * J[2][2];
    cof[1][1] = J[0][0] * J[2][2] - J[0][2] * J[2][0];
    cof[1][2] = J[0][1] * J[2][0] - J[0][0] * J[2][1];
    cof[2][0] = J[0][1] * J[1][2] - J[0][2] * J[1][1];
    cof[2][1] = J[0][2] * J[1][0] - J[0][0] * J[1][2];
    cof[2][2] = J[0][0] * J[1][1] - J[0][1] * J[1][0];
    ON_3dVector n0 = nrm[i];
    TASK_CHECK(n0.Unitize() != 0.0);
    ON_3dVector expected_n(0.0, 0.0, 0.0);
    for (int r = 0; r < 3; ++r)
    {
      double s = 0.0;
      for (int a = 0; a < 3; ++a) s += cof[r][a] * n0[a];
      expected_n[r] = s;
    }
    TASK_CHECK(expected_n.Unitize() != 0.0);
    const ON_3dVector got(out.m_N[i].x, out.m_N[i].y, out.m_N[i].z);
    TASK_CHECK((got - expected_n).Length() < 2e-5);
  }
  return 0;
}

int differential_identity_target_and_reflection()
{
  const Poly3 rest_poly = CubicMixedPoly();
  const ON_BezierCage rest_cage = MakeCage(rest_poly, 4, 4, 4);

  const ON_3dPoint qs[3] = {
    ON_3dPoint(0.31, 0.42, 0.28),
    ON_3dPoint(0.55, 0.36, 0.61),
    ON_3dPoint(0.72, 0.63, 0.44)
  };
  ON_3dPoint ps[3];
  for (int i = 0; i < 3; ++i)
    ps[i] = rest_poly.Eval(qs[i].x, qs[i].y, qs[i].z);
  ON_Mesh mesh = TriangleMesh(ps);
  for (int i = 0; i < 3; ++i)
    TASK_CHECK(mesh.SetVertexNormal(i, ON_3dVector(0.0, 0.0, 1.0)));

  ON_CurvedCageBinding b;
  TASK_CHECK(b.Bind(rest_cage, mesh, DefaultOpts()) ==
             ON_CurvedCageBinding::Status::Success);

  // Target equal to rest: local transform is the identity, so
  // positions and normals are unchanged.
  ON_Mesh same;
  TASK_CHECK(b.Apply(rest_cage, same));
  for (int i = 0; i < 3; ++i)
  {
    TASK_CHECK(same.DoublePrecisionVertices()[i].DistanceTo(ps[i])
               < 2e-5);
    const ON_3dVector n(same.m_N[i].x, same.m_N[i].y, same.m_N[i].z);
    TASK_CHECK((n - ON_3dVector(0.0, 0.0, 1.0)).Length() < 2e-5);
  }

  // Globally reflected target G(u,v,w) = (1-u, v, w): normals flip
  // consistently with the cofactor rule (here z-normal -> -z).
  Poly3 reflect;
  reflect.terms.push_back({ 0, 0, 0, { 1.0, 0.0, 0.0 } });
  reflect.terms.push_back({ 1, 0, 0, { -1.0, 0.0, 0.0 } });
  reflect.terms.push_back({ 0, 1, 0, { 0.0, 1.0, 0.0 } });
  reflect.terms.push_back({ 0, 0, 1, { 0.0, 0.0, 1.0 } });
  const ON_BezierCage reflect_cage = MakeCage(reflect, 2, 2, 2);
  // Reflection cage has different (lower) orders; bind a fresh rest
  // cage of matching orders for this check.
  Poly3 linear_rest;
  linear_rest.terms.push_back({ 1, 0, 0, { 1.0, 0.0, 0.0 } });
  linear_rest.terms.push_back({ 0, 1, 0, { 0.0, 1.0, 0.0 } });
  linear_rest.terms.push_back({ 0, 0, 1, { 0.0, 0.0, 1.0 } });
  const ON_BezierCage linear_cage = MakeCage(linear_rest, 2, 2, 2);
  ON_3dPoint lps[3];
  for (int i = 0; i < 3; ++i)
    lps[i] = linear_rest.Eval(qs[i].x, qs[i].y, qs[i].z);
  const ON_Mesh lmesh = TriangleMesh(lps);
  ON_CurvedCageBinding lb;
  TASK_CHECK(lb.Bind(linear_cage, lmesh, DefaultOpts()) ==
             ON_CurvedCageBinding::Status::Success);
  ON_Mesh mirrored;
  TASK_CHECK(lb.Apply(reflect_cage, mirrored));
  for (int i = 0; i < 3; ++i)
  {
    const ON_3dPoint expected(1.0 - qs[i].x, qs[i].y, qs[i].z);
    TASK_CHECK(mirrored.DoublePrecisionVertices()[i]
                 .DistanceTo(expected) < 2e-5);
    const ON_3dVector n(mirrored.m_N[i].x,
                        mirrored.m_N[i].y, mirrored.m_N[i].z);
    TASK_CHECK((n - ON_3dVector(0.0, 0.0, -1.0)).Length() < 2e-5);
  }
  return 0;
}

int differential_singular_target_fails()
{
  const Poly3 rest_poly = CubicMixedPoly();
  const ON_BezierCage rest_cage = MakeCage(rest_poly, 4, 4, 4);
  const ON_3dPoint qs[3] = {
    ON_3dPoint(0.24, 0.33, 0.41),
    ON_3dPoint(0.62, 0.51, 0.27),
    ON_3dPoint(0.47, 0.72, 0.66)
  };
  ON_3dPoint ps[3];
  for (int i = 0; i < 3; ++i)
    ps[i] = rest_poly.Eval(qs[i].x, qs[i].y, qs[i].z);
  const ON_Mesh mesh = TriangleMesh(ps);
  ON_CurvedCageBinding b;
  TASK_CHECK(b.Bind(rest_cage, mesh, DefaultOpts()) ==
             ON_CurvedCageBinding::Status::Success);

  // Flattened target: all z control values zero -> singular DF.
  ON_BezierCage flat = rest_cage;
  for (int i = 0; i < 4; ++i)
    for (int j = 0; j < 4; ++j)
      for (int k = 0; k < 4; ++k)
      {
        ON_3dPoint cv;
        TASK_CHECK(flat.GetCV(i, j, k, cv));
        cv.z = 0.0;
        TASK_CHECK(flat.SetCV(i, j, k, cv));
      }
  ON_Mesh out;
  TASK_CHECK(!b.Apply(flat, out));
  TASK_CHECK(out.VertexCount() == 0);  // output left untouched

  // The binding itself is unchanged and still applicable.
  ON_Mesh recovered;
  TASK_CHECK(b.Apply(rest_cage, recovered));
  for (int i = 0; i < 3; ++i)
    TASK_CHECK(recovered.DoublePrecisionVertices()[i].DistanceTo(ps[i])
               < 2e-5);
  return 0;
}

// ---------------------------------------------------------------------
// mesh group
// ---------------------------------------------------------------------
struct SeamMeshData
{
  ON_Mesh mesh;
  std::vector<ON_3dPoint> q;
};

// Non-planar triangle mesh with render-seam duplicate vertices that
// share a position but carry distinct UVs and normals.
SeamMeshData BuildSeamMesh(const Poly3& rest)
{
  SeamMeshData data;
  // Tetrahedron corners a,b,c,d plus seam duplicates a', c'.
  const ON_3dPoint qa[6] = {
    ON_3dPoint(0.20, 0.25, 0.30),  // a
    ON_3dPoint(0.62, 0.24, 0.31),  // b
    ON_3dPoint(0.41, 0.66, 0.28),  // c
    ON_3dPoint(0.40, 0.42, 0.74),  // d
    ON_3dPoint(0.20, 0.25, 0.30),  // a' (same position as a)
    ON_3dPoint(0.41, 0.66, 0.28)   // c' (same position as c)
  };
  data.q.assign(qa, qa + 6);
  ON_Mesh m(4, 6, true, true);
  for (int i = 0; i < 6; ++i)
  {
    const ON_3dPoint p = rest.Eval(qa[i].x, qa[i].y, qa[i].z);
    if (!m.SetVertex(i, p)) throw std::runtime_error("setvertex");
    // Seam copies get deliberately different normal identities.
    const ON_3dVector n = (i == 4) ? ON_3dVector(1.0, 0.0, 0.0)
                        : (i == 5) ? ON_3dVector(0.0, 1.0, 0.0)
                                   : ON_3dVector(0.1 * i, 0.2, 1.0);
    ON_3dVector un = n;
    if (un.Unitize() == 0.0) throw std::runtime_error("bad normal");
    if (!m.SetVertexNormal(i, un)) throw std::runtime_error("setnormal");
    if (!m.SetTextureCoord(i, float(i) / 11.0f, float(6 - i) / 13.0f))
      throw std::runtime_error("setuv");
    m.m_C.Append(ON_Color(40 + i, 80 + i, 120 + i));
  }
  const int faces[4][3] = {
    { 0, 1, 2 }, { 0, 1, 3 }, { 1, 2, 3 }, { 5, 4, 3 }
  };
  for (int f = 0; f < 4; ++f)
    if (!m.SetTriangle(f, faces[f][0], faces[f][1], faces[f][2]))
      throw std::runtime_error("settriangle");
  m.UpdateDoublePrecisionVertices();
  if (!m.ComputeFaceNormals() || !m.IsValid())
    throw std::runtime_error("mesh build");
  data.mesh = m;
  return data;
}

int mesh_nonlinear_deform_and_attributes()
{
  const Poly3 rest_poly = CubicMixedPoly();
  const Poly3 target_poly = TargetPoly();
  const ON_BezierCage rest_cage = MakeCage(rest_poly, 4, 4, 4);
  const ON_BezierCage target_cage = MakeCage(target_poly, 4, 4, 4);
  SeamMeshData data = BuildSeamMesh(rest_poly);

  ON_CurvedCageBinding b;
  TASK_CHECK(b.Bind(rest_cage, data.mesh, DefaultOpts()) ==
             ON_CurvedCageBinding::Status::Success);
  ON_Mesh out;
  TASK_CHECK(b.Apply(target_cage, out));

  TASK_CHECK(out.VertexCount() == 6);
  TASK_CHECK(out.FaceCount() == 4);
  TASK_CHECK(out.HasSynchronizedDoubleAndSinglePrecisionVertices());
  TASK_CHECK(out.m_N.Count() == 6);
  TASK_CHECK(out.m_T.Count() == 6);
  TASK_CHECK(out.m_C.Count() == 6);
  TASK_CHECK(out.m_FN.Count() == 4);

  for (int i = 0; i < 6; ++i)
  {
    const ON_3dPoint expected =
      target_poly.Eval(data.q[i].x, data.q[i].y, data.q[i].z);
    TASK_CHECK(out.DoublePrecisionVertices()[i].DistanceTo(expected)
               < 2e-5);
    TASK_CHECK(ON_3dPoint(out.m_V[i]).DistanceTo(expected) < 2e-5);
    // UV and color identities are preserved.
    TASK_CHECK(out.m_T[i].x == data.mesh.m_T[i].x);
    TASK_CHECK(out.m_T[i].y == data.mesh.m_T[i].y);
    TASK_CHECK(out.m_C[i] == data.mesh.m_C[i]);
  }
  // Triangle indices are untouched.
  for (int f = 0; f < 4; ++f)
    for (int a = 0; a < 4; ++a)
      TASK_CHECK(out.m_F[f].vi[a] == data.mesh.m_F[f].vi[a]);

  // Seam duplicates keep identical new positions but distinct normal
  // and UV identities (no welding).
  TASK_CHECK(out.DoublePrecisionVertices()[0]
               .DistanceTo(out.DoublePrecisionVertices()[4]) < 1e-12);
  TASK_CHECK(out.DoublePrecisionVertices()[2]
               .DistanceTo(out.DoublePrecisionVertices()[5]) < 1e-12);
  TASK_CHECK(out.m_T[0].x != out.m_T[4].x);
  TASK_CHECK((ON_3dVector(out.m_N[0]) - ON_3dVector(out.m_N[4]))
               .Length() > 0.5);
  TASK_CHECK((ON_3dVector(out.m_N[2]) - ON_3dVector(out.m_N[5]))
               .Length() > 0.5);

  // Face normals were rebuilt from the new positions.
  for (int f = 0; f < 4; ++f)
  {
    const int* vi = out.m_F[f].vi;
    const ON_3dPoint a = out.DoublePrecisionVertices()[vi[0]];
    const ON_3dPoint bb = out.DoublePrecisionVertices()[vi[1]];
    const ON_3dPoint c = out.DoublePrecisionVertices()[vi[2]];
    ON_3dVector n = ON_CrossProduct(bb - a, c - a);
    TASK_CHECK(n.Unitize() != 0.0);
    TASK_CHECK((ON_3dVector(out.m_FN[f]) - n).Length() < 1e-5);
  }

  // The bounding box reflects the deformed coordinates.
  const ON_BoundingBox box = out.BoundingBox();
  ON_3dPoint lo(1e30, 1e30, 1e30), hi(-1e30, -1e30, -1e30);
  for (int i = 0; i < 6; ++i)
    for (int r = 0; r < 3; ++r)
    {
      lo[r] = std::min(lo[r], out.DoublePrecisionVertices()[i][r]);
      hi[r] = std::max(hi[r], out.DoublePrecisionVertices()[i][r]);
    }
  TASK_CHECK(std::fabs(box.m_min.x - lo.x) < 1e-5);
  TASK_CHECK(std::fabs(box.m_max.z - hi.z) < 1e-5);
  TASK_CHECK(box.m_min.x != data.mesh.BoundingBox().m_min.x ||
             box.m_max.z != data.mesh.BoundingBox().m_max.z);
  return 0;
}

int mesh_caller_release_and_repeat_targets()
{
  const Poly3 rest_poly = CubicMixedPoly();
  const Poly3 target_poly = TargetPoly();
  ON_CurvedCageBinding binding;
  std::vector<ON_3dPoint> qs;
  {
    // Everything the caller owns dies at the end of this scope.
    const ON_BezierCage rest_cage = MakeCage(rest_poly, 4, 4, 4);
    SeamMeshData data = BuildSeamMesh(rest_poly);
    qs = data.q;
    TASK_CHECK(binding.Bind(rest_cage, data.mesh, DefaultOpts()) ==
               ON_CurvedCageBinding::Status::Success);
  }

  const ON_BezierCage target_cage = MakeCage(target_poly, 4, 4, 4);
  Poly3 second;
  second.terms.push_back({ 1, 0, 0, { 0.8, 0.0, 0.0 } });
  second.terms.push_back({ 0, 1, 0, { 0.0, 1.1, 0.0 } });
  second.terms.push_back({ 0, 0, 1, { 0.0, 0.0, 1.2 } });
  second.terms.push_back({ 2, 1, 0, { 0.12, 0.0, -0.1 } });
  const ON_BezierCage second_cage = MakeCage(second, 4, 4, 4);

  ON_Mesh out1, out2, out1_again;
  TASK_CHECK(binding.Apply(target_cage, out1));
  TASK_CHECK(binding.Apply(second_cage, out2));
  // Repeated application restarts from rest data: no drift.
  TASK_CHECK(binding.Apply(target_cage, out1_again));
  for (int i = 0; i < 6; ++i)
  {
    const ON_3dPoint e1 = target_poly.Eval(qs[i].x, qs[i].y, qs[i].z);
    const ON_3dPoint e2 = second.Eval(qs[i].x, qs[i].y, qs[i].z);
    TASK_CHECK(out1.DoublePrecisionVertices()[i].DistanceTo(e1) < 2e-5);
    TASK_CHECK(out2.DoublePrecisionVertices()[i].DistanceTo(e2) < 2e-5);
    TASK_CHECK(out1_again.DoublePrecisionVertices()[i]
                 .DistanceTo(out1.DoublePrecisionVertices()[i]) < 1e-12);
  }
  return 0;
}

int mesh_reflection_failure_recovery_and_3dm()
{
  const Poly3 rest_poly = CubicMixedPoly();
  const ON_BezierCage rest_cage = MakeCage(rest_poly, 4, 4, 4);
  SeamMeshData data = BuildSeamMesh(rest_poly);

  ON_CurvedCageBinding b;
  TASK_CHECK(b.Bind(rest_cage, data.mesh, DefaultOpts()) ==
             ON_CurvedCageBinding::Status::Success);

  // A singular target must fail and leave the output object intact.
  ON_BezierCage flat = rest_cage;
  for (int i = 0; i < 4; ++i)
    for (int j = 0; j < 4; ++j)
      for (int k = 0; k < 4; ++k)
      {
        ON_3dPoint cv;
        TASK_CHECK(flat.GetCV(i, j, k, cv));
        cv.z = 0.0;
        TASK_CHECK(flat.SetCV(i, j, k, cv));
      }
  ON_Mesh out;
  TASK_CHECK(!b.Apply(flat, out));
  TASK_CHECK(out.VertexCount() == 0);

  // Global reflection through a same-order cage, built from the rest
  // cage by negating every x control value and mirroring it.
  ON_BezierCage reflected = rest_cage;
  for (int i = 0; i < 4; ++i)
    for (int j = 0; j < 4; ++j)
      for (int k = 0; k < 4; ++k)
      {
        ON_3dPoint cv;
        TASK_CHECK(reflected.GetCV(i, j, k, cv));
        // G(q).x = F_rest(q).x reflected about x=0.5.
        cv.x = 1.0 - cv.x;
        TASK_CHECK(reflected.SetCV(i, j, k, cv));
      }
  TASK_CHECK(b.Apply(reflected, out));
  for (int i = 0; i < 6; ++i)
  {
    const ON_3dPoint p =
      rest_poly.Eval(data.q[i].x, data.q[i].y, data.q[i].z);
    TASK_CHECK(std::fabs(out.DoublePrecisionVertices()[i].x
                         - (1.0 - p.x)) < 2e-5);
    TASK_CHECK(std::fabs(out.DoublePrecisionVertices()[i].y - p.y)
               < 2e-5);
  }

  // Write the successfully deformed non-planar mesh as version 80 and
  // read the actual coordinates and attributes back.
  const std::string path = ".task-build/curvedcage.3dm";
  {
    ONX_Model model;
    const auto ref = model.AddModelGeometryComponent(&out, nullptr);
    TASK_CHECK(!ref.IsEmpty());
    TASK_CHECK(model.Write(path.c_str(), 80));
  }
  {
    ONX_Model model;
    TASK_CHECK(model.Read(path.c_str()));
    ONX_ModelComponentIterator it(
      model, ON_ModelComponent::Type::ModelGeometry);
    const auto* comp =
      ON_ModelGeometryComponent::Cast(it.FirstComponent());
    TASK_CHECK(comp != nullptr);
    const ON_Mesh* restored = ON_Mesh::Cast(comp->Geometry(nullptr));
    TASK_CHECK(restored != nullptr);
    TASK_CHECK(restored->VertexCount() == 6);
    TASK_CHECK(restored->FaceCount() == 4);
    TASK_CHECK(restored->m_N.Count() == 6);
    TASK_CHECK(restored->m_T.Count() == 6);
    TASK_CHECK(restored->m_C.Count() == 6);
    for (int i = 0; i < 6; ++i)
    {
      TASK_CHECK(restored->DoublePrecisionVertices()[i]
                   .DistanceTo(out.DoublePrecisionVertices()[i]) < 2e-5);
      TASK_CHECK(restored->m_T[i].x == out.m_T[i].x);
      TASK_CHECK(restored->m_C[i] == out.m_C[i]);
      TASK_CHECK((ON_3dVector(restored->m_N[i])
                  - ON_3dVector(out.m_N[i])).Length() < 2e-5);
    }
    TASK_CHECK(it.NextComponent() == nullptr);
  }
  return 0;
}

int mesh_missing_rest_normals()
{
  const Poly3 rest_poly = CubicMixedPoly();
  const Poly3 target_poly = TargetPoly();
  const ON_BezierCage rest_cage = MakeCage(rest_poly, 4, 4, 4);
  const ON_BezierCage target_cage = MakeCage(target_poly, 4, 4, 4);
  SeamMeshData data = BuildSeamMesh(rest_poly);
  data.mesh.m_N.SetCount(0);
  TASK_CHECK(!data.mesh.HasVertexNormals());

  ON_CurvedCageBinding b;
  TASK_CHECK(b.Bind(rest_cage, data.mesh, DefaultOpts()) ==
             ON_CurvedCageBinding::Status::Success);
  ON_Mesh out;
  TASK_CHECK(b.Apply(target_cage, out));
  TASK_CHECK(out.m_N.Count() == 0);
  TASK_CHECK(out.m_T.Count() == 6);
  TASK_CHECK(out.m_C.Count() == 6);
  for (int i = 0; i < 6; ++i)
  {
    const ON_3dPoint expected =
      target_poly.Eval(data.q[i].x, data.q[i].y, data.q[i].z);
    TASK_CHECK(out.DoublePrecisionVertices()[i].DistanceTo(expected)
               < 2e-5);
  }
  return 0;
}

} // namespace

const struct task_case task_cases[] = {
  { "inverse", "cubic_mixed_unique", inverse_cubic_mixed_unique },
  { "inverse", "root_on_subdivision_face",
    inverse_root_on_subdivision_face },
  { "inverse", "three_preimages_two_close",
    inverse_three_preimages_two_close },
  { "inverse", "bbox_contains_but_no_preimage",
    inverse_bbox_contains_but_no_preimage },
  { "inverse", "singular_preimage", inverse_singular_preimage },
  { "inverse", "small_budget_undetermined",
    inverse_small_budget_undetermined },
  { "inverse", "shear_and_bend_succeed",
    inverse_shear_and_bend_succeed },
  { "inverse", "rigid_and_scale_invariance",
    inverse_rigid_and_scale_invariance },
  { "inverse", "invalid_inputs", inverse_invalid_inputs },
  { "differential", "analytic_vs_finite_differences",
    differential_analytic_vs_finite_differences },
  { "differential", "apply_positions_and_normals",
    differential_apply_positions_and_normals },
  { "differential", "identity_target_and_reflection",
    differential_identity_target_and_reflection },
  { "differential", "singular_target_fails",
    differential_singular_target_fails },
  { "mesh", "nonlinear_deform_and_attributes",
    mesh_nonlinear_deform_and_attributes },
  { "mesh", "caller_release_and_repeat_targets",
    mesh_caller_release_and_repeat_targets },
  { "mesh", "reflection_failure_recovery_and_3dm",
    mesh_reflection_failure_recovery_and_3dm },
  { "mesh", "missing_rest_normals", mesh_missing_rest_normals },
};
const size_t task_case_count =
  sizeof(task_cases) / sizeof(task_cases[0]);
