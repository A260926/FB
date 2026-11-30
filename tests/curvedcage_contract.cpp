// Contract tests for ON_CurvedCageBinding.
//
// The tests construct non affine Bezier volumes from monomial polynomial
// maps, evaluate those polynomials independently (positions and analytic
// Jacobians), and assert the production results.  No production code is
// used to obtain expected values.

#include "opennurbs_curvedcage.h"
#include "task_support/check.h"

#include <cmath>
#include <cstdio>
#include <vector>

namespace
{
// ---------------------------------------------------------------------------
// Independent polynomial maps of degree <= 3 per variable.
// c[a][b][d] is the coefficient of u^a v^b w^d.
// ---------------------------------------------------------------------------

struct Poly
{
  int deg[3] = { 0, 0, 0 };
  double c[4][4][4][3] = {};
  // c[a][b][e][comp]: coefficient of u^a v^b w^e in component comp.

  Poly(int d0, int d1, int d2)
  {
    deg[0] = d0; deg[1] = d1; deg[2] = d2;
  }
};

double Binom(int n, int k)
{
  if (k < 0 || k > n)
    return 0.0;
  double r = 1.0;
  for (int i = 0; i < k; ++i)
    r = r * (n - i) / (i + 1);
  return r;
}

ON_BezierCage MakeCage(const Poly& P)
{
  ON_BezierCage cage;
  cage.Create(3, false, P.deg[0] + 1, P.deg[1] + 1, P.deg[2] + 1);

  // Monomial to Bernstein conversion per axis:
  //   t^m = sum_{i>=m} binom(i,m)/binom(d,m) B_i^d(t)
  double M[3][4][4] = {};
  for (int a = 0; a < 3; ++a)
  {
    const int d = P.deg[a];
    for (int i = 0; i <= d; ++i)
      for (int m = 0; m <= i; ++m)
        M[a][i][m] = Binom(i, m) / Binom(d, m);
  }

  for (int i = 0; i <= P.deg[0]; ++i)
    for (int j = 0; j <= P.deg[1]; ++j)
      for (int k = 0; k <= P.deg[2]; ++k)
      {
        ON_3dPoint p(0, 0, 0);
        for (int a = 0; a <= i; ++a)
          for (int b = 0; b <= j; ++b)
            for (int e = 0; e <= k; ++e)
            {
              const double w = M[0][i][a] * M[1][j][b] * M[2][k][e];
              if (w == 0.0)
                continue;
              const double* co = P.c[a][b][e];
              p.x += w * co[0];
              p.y += w * co[1];
              p.z += w * co[2];
            }
        cage.SetCV(i, j, k, p);
      }
  return cage;
}

double Pow(double x, int n)
{
  double r = 1.0;
  for (int i = 0; i < n; ++i)
    r *= x;
  return r;
}

ON_3dPoint PEval(const Poly& P, double u, double v, double w)
{
  ON_3dPoint p(0, 0, 0);
  for (int a = 0; a <= P.deg[0]; ++a)
    for (int b = 0; b <= P.deg[1]; ++b)
      for (int e = 0; e <= P.deg[2]; ++e)
      {
        const double wt = Pow(u, a) * Pow(v, b) * Pow(w, e);
        const double* co = P.c[a][b][e];
        p.x += wt * co[0];
        p.y += wt * co[1];
        p.z += wt * co[2];
      }
  return p;
}

// J columns are d/dq for q = (u,v,w).
void PJac(const Poly& P, double u, double v, double w, double J[3][3])
{
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j)
      J[i][j] = 0.0;
  for (int a = 0; a <= P.deg[0]; ++a)
    for (int b = 0; b <= P.deg[1]; ++b)
      for (int e = 0; e <= P.deg[2]; ++e)
      {
        const double* co = P.c[a][b][e];
        double dp[3] = { 0, 0, 0 };
        // derivative wrt u
        if (a >= 1)
          dp[0] = a * Pow(u, a - 1) * Pow(v, b) * Pow(w, e);
        if (b >= 1)
          dp[1] = b * Pow(u, a) * Pow(v, b - 1) * Pow(w, e);
        if (e >= 1)
          dp[2] = e * Pow(u, a) * Pow(v, b) * Pow(w, e - 1);
        for (int col = 0; col < 3; ++col)
          for (int row = 0; row < 3; ++row)
            J[row][col] += dp[col] * co[row];
      }
}

// ---------------------------------------------------------------------------
// Small 3x3 helpers for the expected normal rule.
// ---------------------------------------------------------------------------

double Det3(const double A[3][3])
{
  return A[0][0] * (A[1][1] * A[2][2] - A[1][2] * A[2][1])
       - A[0][1] * (A[1][0] * A[2][2] - A[1][2] * A[2][0])
       + A[0][2] * (A[1][0] * A[2][1] - A[1][1] * A[2][0]);
}

void Inv3(const double A[3][3], double I[3][3])
{
  const double d = Det3(A);
  const double id = 1.0 / d;
  I[0][0] = (A[1][1] * A[2][2] - A[1][2] * A[2][1]) * id;
  I[0][1] = (A[0][2] * A[2][1] - A[0][1] * A[2][2]) * id;
  I[0][2] = (A[0][1] * A[1][2] - A[0][2] * A[1][1]) * id;
  I[1][0] = (A[1][2] * A[2][0] - A[1][0] * A[2][2]) * id;
  I[1][1] = (A[0][0] * A[2][2] - A[0][2] * A[2][0]) * id;
  I[1][2] = (A[0][2] * A[1][0] - A[0][0] * A[1][2]) * id;
  I[2][0] = (A[1][0] * A[2][1] - A[1][1] * A[2][0]) * id;
  I[2][1] = (A[0][1] * A[2][0] - A[0][0] * A[2][1]) * id;
  I[2][2] = (A[0][0] * A[1][1] - A[0][1] * A[1][0]) * id;
}

void Mul3(const double A[3][3], const double B[3][3], double C[3][3])
{
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j)
    {
      double s = 0.0;
      for (int k = 0; k < 3; ++k)
        s += A[i][k] * B[k][j];
      C[i][j] = s;
    }
}

// cofactor(A) * n  (cofactor(A) = det(A) A^{-T}).
void CofactorTimes(const double A[3][3], const ON_3dVector& n, ON_3dVector& out)
{
  double C[3][3];
  C[0][0] = A[1][1] * A[2][2] - A[1][2] * A[2][1];
  C[0][1] = A[1][2] * A[2][0] - A[1][0] * A[2][2];
  C[0][2] = A[1][0] * A[2][1] - A[1][1] * A[2][0];
  C[1][0] = A[0][2] * A[2][1] - A[0][1] * A[2][2];
  C[1][1] = A[0][0] * A[2][2] - A[0][2] * A[2][0];
  C[1][2] = A[0][1] * A[2][0] - A[0][0] * A[2][1];
  C[2][0] = A[0][1] * A[1][2] - A[0][2] * A[1][1];
  C[2][1] = A[0][2] * A[1][0] - A[0][0] * A[1][2];
  C[2][2] = A[0][0] * A[1][1] - A[0][1] * A[1][0];
  out = ON_3dVector(
    C[0][0] * n.x + C[0][1] * n.y + C[0][2] * n.z,
    C[1][0] * n.x + C[1][1] * n.y + C[1][2] * n.z,
    C[2][0] * n.x + C[2][1] * n.y + C[2][2] * n.z);
}

// ---------------------------------------------------------------------------
// Mesh construction
// ---------------------------------------------------------------------------

struct Vert
{
  ON_3dPoint p;
  ON_3dVector n;
  double s = 0.0, t = 0.0;
  ON_Color c = ON_Color(0, 0, 0);
  bool has_normal = true;
};

bool BuildMesh(const std::vector<Vert>& verts, const std::vector<int>& tris,
  ON_Mesh& mesh)
{
  const int nv = (int)verts.size();
  const int nf = (int)(tris.size() / 3);
  if (nv < 3 || nf < 1)
    return false;
  bool hasN = true;
  for (const Vert& v : verts)
    hasN = hasN && v.has_normal;
  mesh = ON_Mesh(nf, nv, true, true);
  for (int i = 0; i < nv; ++i)
  {
    const Vert& v = verts[i];
    mesh.SetVertex(i, v.p);
    if (v.has_normal)
      mesh.SetVertexNormal(i, v.n);
    mesh.SetTextureCoord(i, v.s, v.t);
    mesh.m_C.Append(v.c);
  }  if (!hasN)
    mesh.m_N.SetCount(0);
  for (int f = 0; f < nf; ++f)
    mesh.SetTriangle(f, tris[3 * f], tris[3 * f + 1], tris[3 * f + 2]);
  mesh.UpdateDoublePrecisionVertices();
  mesh.ComputeFaceNormals();
  return mesh.IsValid();
}

// ---------------------------------------------------------------------------
// Standard cages used by several cases
// ---------------------------------------------------------------------------

// Mild shear and bending; degree 2.
Poly RestShearBend()
{
  Poly P(2, 2, 2);
  P.c[1][0][0][0] = 1.0;   // x: u
  P.c[0][1][0][0] = 0.2;   // x: 0.2 v
  P.c[1][1][0][0] = 0.05;  // x: 0.05 u v
  P.c[0][1][0][1] = 1.0;   // y: v
  P.c[0][0][1][1] = 0.15;  // y: 0.15 w
  P.c[0][1][1][1] = 0.04;  // y: 0.04 v w
  P.c[0][0][1][2] = 1.0;   // z: w
  P.c[1][0][0][2] = 0.1;   // z: 0.1 u
  P.c[1][0][1][2] = 0.05;  // z: 0.05 u w
  return P;
}

// Non affine target; degree 2, non singular.
Poly TargetDeform()
{
  Poly P(2, 2, 2);
  P.c[1][0][0][0] = 1.5;   // x
  P.c[0][1][0][0] = 0.1;
  P.c[1][1][0][0] = 0.3;
  P.c[2][0][0][0] = 0.2;
  P.c[0][1][0][1] = 0.9;   // y
  P.c[0][0][1][1] = 0.1;
  P.c[0][0][2][1] = 0.05;
  P.c[0][0][1][2] = 1.1;   // z
  P.c[1][1][0][2] = 0.2;
  P.c[2][0][0][2] = 0.1;
  return P;
}

// Target with negative determinant (overall reflection in x).
Poly TargetReflect()
{
  Poly P(2, 2, 2);
  P.c[1][0][0][0] = -1.2;  // x: -1.2 u
  P.c[0][1][0][0] = 0.1;
  P.c[1][1][0][0] = 0.08;
  P.c[0][1][0][1] = 0.95;  // y
  P.c[0][0][1][1] = 0.09;
  P.c[0][0][1][2] = 1.05;  // z
  P.c[0][1][0][2] = 0.12;
  return P;
}

// Cubic mixing in each axis; degree 3.
Poly RestCubicMixed()
{
  Poly P(3, 3, 3);
  P.c[1][0][0][0] = 1.0;   // x: u
  P.c[3][0][0][0] = 0.05;  // x: 0.05 u^3
  P.c[1][1][1][0] = 0.03;  // x: 0.03 u v w
  P.c[0][1][0][1] = 1.0;   // y: v
  P.c[0][3][0][1] = 0.04;  // y: 0.04 v^3
  P.c[1][1][1][1] = 0.02;  // y: 0.02 u v w
  P.c[0][0][1][2] = 1.0;   // z: w
  P.c[0][0][3][2] = 0.03;  // z: 0.03 w^3
  P.c[1][1][1][2] = 0.02;  // z: 0.02 u v w
  return P;
}

// Cubic fold: x(u) = (u-a)(u-b)(u-c) with three roots in (0,1); y=v, z=w.
Poly RestThreeRoots(double a, double b, double c)
{
  Poly P(3, 1, 1);
  const double s = a + b + c;
  const double q = a * b + a * c + b * c;
  const double r = a * b * c;
  P.c[3][0][0][0] = 1.0;
  P.c[2][0][0][0] = -s;
  P.c[1][0][0][0] = q;
  P.c[0][0][0][0] = -r;
  P.c[0][1][0][1] = 1.0;   // y: v
  P.c[0][0][1][2] = 1.0;   // z: w
  return P;
}

// x = (u-1/2)^2, y=v, z=w.  Control point box of x is [-0.25,0.25] but the
// image is [0,0.25].
Poly RestSquare()
{
  Poly P(2, 1, 1);
  P.c[2][0][0][0] = 1.0;
  P.c[1][0][0][0] = -1.0;
  P.c[0][0][0][0] = 0.25;
  P.c[0][1][0][1] = 1.0;
  P.c[0][0][1][2] = 1.0;
  return P;
}

// x = (u-1/2)^3 + 1/2: strictly monotone, singular differential only at
// u = 1/2.
Poly RestCubicSingularCenter()
{
  Poly P(3, 1, 1);
  P.c[3][0][0][0] = 1.0;
  P.c[2][0][0][0] = -1.5;
  P.c[1][0][0][0] = 0.75;
  P.c[0][0][0][0] = 0.375;
  P.c[0][1][0][1] = 1.0;
  P.c[0][0][1][2] = 1.0;
  return P;
}

// ---------------------------------------------------------------------------
// Utility
// ---------------------------------------------------------------------------

double Norm3(const ON_3dVector& v)
{
  return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
}

ON_3dVector Unit(const ON_3dVector& v)
{
  ON_3dVector r = v;
  r.Unitize();
  return r;
}

ON_3dVector RelDiff(const ON_3dVector& a, const ON_3dVector& b)
{
  return ON_3dVector(a.x - b.x, a.y - b.y, a.z - b.z);
}

double PlaneScale(const ON_BezierCage& cage)
{
  double lo[3], hi[3];
  if (!cage.GetBBox(lo, hi, false))
    return 1.0;
  return std::max(hi[0] - lo[0], std::max(hi[1] - lo[1], hi[2] - lo[2]));
}

ON_3dPoint RestP(const Poly& P, double u, double v, double w)
{
  return PEval(P, u, v, w);
}

// Expected target position and normal at q given rest normals.
void Expected(const Poly& rest, const Poly& target, const ON_3dPoint& q,
  const ON_3dVector& nrest, ON_3dPoint& pos, ON_3dVector& nrm)
{
  pos = PEval(target, q.x, q.y, q.z);
  double JF[3][3], JG[3][3], IF[3][3], J[3][3];
  PJac(rest, q.x, q.y, q.z, JF);
  PJac(target, q.x, q.y, q.z, JG);
  Inv3(JF, IF);
  Mul3(JG, IF, J);
  ON_3dVector c;
  CofactorTimes(J, nrest, c);
  nrm = Unit(c);
}

// Finite difference cross check of the analytic Jacobian of a polynomial.
bool FiniteDifferenceCheck(const Poly& P, const ON_3dPoint& q, double tol)
{
  double Ja[3][3];
  PJac(P, q.x, q.y, q.z, Ja);
  const double h = 1e-5;
  const double* qv[3] = { &q.x, &q.y, &q.z };
  for (int col = 0; col < 3; ++col)
  {
    double qp[3] = { q.x, q.y, q.z };
    double qm[3] = { q.x, q.y, q.z };
    qp[col] += h;
    qm[col] -= h;
    const ON_3dPoint pp = PEval(P, qp[0], qp[1], qp[2]);
    const ON_3dPoint pm = PEval(P, qm[0], qm[1], qm[2]);
    const ON_3dVector fd((pp.x - pm.x) / (2 * h), (pp.y - pm.y) / (2 * h),
                         (pp.z - pm.z) / (2 * h));
    const ON_3dVector an(Ja[0][col], Ja[1][col], Ja[2][col]);
    if (Norm3(RelDiff(fd, an)) > tol)
      return false;
  }
  (void)qv;
  return true;
}

} // namespace

// ===========================================================================
// inverse group
// ===========================================================================

static int CaseInverseCubicMixed()
{
  const Poly rest = RestCubicMixed();
  const ON_BezierCage rc = MakeCage(rest);
  const double S = PlaneScale(rc);

  const double qs[3][3] = {
    { 0.2, 0.3, 0.4 }, { 0.7, 0.15, 0.8 }, { 0.45, 0.9, 0.1 } };
  std::vector<Vert> verts;
  for (int i = 0; i < 3; ++i)
  {
    Vert v;
    v.p = RestP(rest, qs[i][0], qs[i][1], qs[i][2]);
    v.n = Unit(ON_3dVector(0.1 * i, -0.2, 1.0));
    v.s = 0.1 * i; v.t = 0.2 * i;
    v.c = ON_Color(10 + i, 20 + i, 30 + i);
    verts.push_back(v);
  }
  ON_Mesh mesh;
  TASK_CHECK(BuildMesh(verts, { 0, 1, 2 }, mesh));

  ON_CurvedCageBinding binding;
  TASK_CHECK(binding.Bind(MakeCage(rest), mesh,
    ON_CurvedCageBinding::Options{}) == ON_CurvedCageBinding::Status::Success);
  for (int i = 0; i < 3; ++i)
  {
    ON_3dPoint q;
    TASK_CHECK(binding.Parameter(i, q));
    TASK_CHECK(Norm3(ON_3dVector(q.x - qs[i][0], q.y - qs[i][1],
      q.z - qs[i][2])) < 1e-7);
  }
  ON_3dPoint bad;
  TASK_CHECK(!binding.Parameter(-1, bad));
  TASK_CHECK(!binding.Parameter(3, bad));
  (void)S;
  return 0;
}

static int CaseInverseSubdivisionFace()
{
  // q lies exactly on the internal subdivision plane u = 0.5, v = 0.5.
  const Poly rest = RestCubicMixed();
  const double qs[3][3] = {
    { 0.5, 0.5, 0.5 }, { 0.5, 0.25, 0.75 }, { 0.5, 0.5, 0.25 } };
  std::vector<Vert> verts;
  for (int i = 0; i < 3; ++i)
  {
    Vert v;
    v.p = RestP(rest, qs[i][0], qs[i][1], qs[i][2]);
    v.n = ON_3dVector(0, 0, 1);
    verts.push_back(v);
  }
  ON_Mesh mesh;
  TASK_CHECK(BuildMesh(verts, { 0, 1, 2 }, mesh));

  ON_CurvedCageBinding binding;
  // A root exactly on a subdivision face must not be counted twice.
  TASK_CHECK(binding.Bind(MakeCage(rest), mesh,
    ON_CurvedCageBinding::Options{}) == ON_CurvedCageBinding::Status::Success);
  for (int i = 0; i < 3; ++i)
  {
    ON_3dPoint q;
    TASK_CHECK(binding.Parameter(i, q));
    TASK_CHECK(Norm3(ON_3dVector(q.x - qs[i][0], q.y - qs[i][1],
      q.z - qs[i][2])) < 1e-7);
  }
  return 0;
}

static int CaseInverseThreePreimages()
{
  const Poly rest = RestThreeRoots(0.2, 0.55, 0.58);  // two roots are close
  // x = -8e-5 has three distinct roots in (0,1):
  //   0.1994..., 0.56287..., 0.56772...   (the last two are close).
  const double x0 = -8e-5;
  const ON_3dPoint q0(0.0, 0.4, 0.7);
  const ON_3dPoint p0(x0, q0.y, q0.z);

  std::vector<Vert> verts(3);
  verts[0].p = p0;
  verts[1].p = RestP(rest, 0.9, 0.2, 0.1);  // one root near 0.9
  verts[2].p = RestP(rest, 0.1, 0.8, 0.5);  // one root near 0.1
  for (auto& v : verts)
    v.n = ON_3dVector(0, 0, 1);
  ON_Mesh mesh;
  TASK_CHECK(BuildMesh(verts, { 0, 1, 2 }, mesh));
  ON_CurvedCageBinding binding;
  TASK_CHECK(binding.Bind(MakeCage(rest), mesh,
    ON_CurvedCageBinding::Options{}) ==
    ON_CurvedCageBinding::Status::MultiplePreimages);

  // A vertex whose control point box contains p but whose image has no
  // preimage is reported as NoPreimage.
  {
    std::vector<Vert> v2(3);
    v2[0].p = RestP(rest, 0.9, 0.2, 0.1);
    v2[1].p = RestP(rest, 0.1, 0.8, 0.5);
    v2[2].p = RestP(rest, 0.7, 0.5, 0.5);
    for (auto& v : v2)
      v.n = ON_3dVector(0, 0, 1);
    ON_Mesh m2;
    TASK_CHECK(BuildMesh(v2, { 0, 1, 2 }, m2));
    ON_CurvedCageBinding b2;
    TASK_CHECK(b2.Bind(MakeCage(rest), m2,
      ON_CurvedCageBinding::Options{}) ==
      ON_CurvedCageBinding::Status::Success);
  }

  // Two roots separated by only ~3.4e-7 must still be reported as
  // MultiplePreimages, not merged into one.
  {
    const Poly closeRest = RestThreeRoots(0.15, 0.5, 0.5000000001);
    std::vector<Vert> v3(3);
    v3[0].p = ON_3dPoint(1e-14, 0.4, 0.7);  // three roots, last two very close
    v3[1].p = RestP(closeRest, 0.9, 0.2, 0.1);
    v3[2].p = RestP(closeRest, 0.05, 0.8, 0.5);
    for (auto& v : v3)
      v.n = ON_3dVector(0, 0, 1);
    ON_Mesh m3;
    TASK_CHECK(BuildMesh(v3, { 0, 1, 2 }, m3));
    ON_CurvedCageBinding b3;
    TASK_CHECK(b3.Bind(MakeCage(closeRest), m3,
      ON_CurvedCageBinding::Options{}) ==
      ON_CurvedCageBinding::Status::MultiplePreimages);
  }
  return 0;
}

static int CaseInverseBBoxNoPreimage()
{
  // Control point box of x is [-0.25,0.25]; the image is [0,0.25].
  const Poly rest = RestSquare();
  std::vector<Vert> verts(3);
  verts[0].p = ON_3dPoint(-0.1, 0.2, 0.3);
  verts[1].p = ON_3dPoint(-0.2, 0.7, 0.1);
  verts[2].p = ON_3dPoint(-0.05, 0.4, 0.9);
  for (auto& v : verts)
    v.n = ON_3dVector(0, 0, 1);
  ON_Mesh mesh;
  TASK_CHECK(BuildMesh(verts, { 0, 1, 2 }, mesh));
  ON_CurvedCageBinding binding;
  TASK_CHECK(binding.Bind(MakeCage(rest), mesh,
    ON_CurvedCageBinding::Options{}) ==
    ON_CurvedCageBinding::Status::NoPreimage);

  // Control point box check independent of the implementation.
  double lo[3], hi[3];
  TASK_CHECK(MakeCage(rest).GetBBox(lo, hi, false));
  TASK_CHECK(hi[0] >= 0.249 && lo[0] <= -0.249);
  return 0;
}

static int CaseInverseSingular()
{
  const Poly rest = RestCubicSingularCenter();
  const double qs[3][3] = {
    { 0.5, 0.3, 0.3 }, { 0.9, 0.1, 0.2 }, { 0.1, 0.8, 0.6 } };
  std::vector<Vert> verts;
  for (int i = 0; i < 3; ++i)
  {
    Vert v;
    v.p = RestP(rest, qs[i][0], qs[i][1], qs[i][2]);
    v.n = ON_3dVector(0, 0, 1);
    verts.push_back(v);
  }
  ON_Mesh mesh;
  TASK_CHECK(BuildMesh(verts, { 0, 1, 2 }, mesh));
  ON_CurvedCageBinding binding;
  TASK_CHECK(binding.Bind(MakeCage(rest), mesh,
    ON_CurvedCageBinding::Options{}) ==
    ON_CurvedCageBinding::Status::Singular);
  return 0;
}

static int CaseInverseSmallBudget()
{
  // A folding map with several roots.  One box of work can not certify
  // anything, so a tiny budget must report Undetermined (never
  // NoPreimage or Success).
  const Poly rest = RestThreeRoots(0.2, 0.55, 0.58);
  const ON_3dPoint p = RestP(rest, 0.0, 0.4, 0.7);
  std::vector<Vert> verts(3);
  verts[0].p = p;
  verts[1].p = ON_3dPoint(0.3, 0.2, 0.1);
  verts[2].p = ON_3dPoint(-0.03, 0.8, 0.5);
  for (auto& v : verts)
    v.n = ON_3dVector(0, 0, 1);
  ON_Mesh mesh;
  TASK_CHECK(BuildMesh(verts, { 0, 1, 2 }, mesh));
  ON_CurvedCageBinding binding;
  ON_CurvedCageBinding::Options options;
  options.max_boxes = 1;
  TASK_CHECK(binding.Bind(MakeCage(rest), mesh, options) ==
    ON_CurvedCageBinding::Status::Undetermined);

  // A successful binding with the default budget, then a tiny budget bind
  // must leave the old binding untouched.
  const Poly good = RestShearBend();
  const double qs[3][3] = {
    { 0.2, 0.3, 0.4 }, { 0.7, 0.2, 0.6 }, { 0.4, 0.8, 0.1 } };
  std::vector<Vert> gv;
  for (int i = 0; i < 3; ++i)
  {
    Vert v;
    v.p = RestP(good, qs[i][0], qs[i][1], qs[i][2]);
    v.n = ON_3dVector(0, 0, 1);
    gv.push_back(v);
  }
  ON_Mesh gmesh;
  TASK_CHECK(BuildMesh(gv, { 0, 1, 2 }, gmesh));
  ON_CurvedCageBinding keep;
  TASK_CHECK(keep.Bind(MakeCage(good), gmesh,
    ON_CurvedCageBinding::Options{}) == ON_CurvedCageBinding::Status::Success);
  TASK_CHECK(keep.Bind(MakeCage(rest), mesh, options) ==
    ON_CurvedCageBinding::Status::Undetermined);
  for (int i = 0; i < 3; ++i)
  {
    ON_3dPoint q;
    TASK_CHECK(keep.Parameter(i, q));
    TASK_CHECK(Norm3(ON_3dVector(q.x - qs[i][0], q.y - qs[i][1],
      q.z - qs[i][2])) < 1e-7);
  }
  return 0;
}

static int CaseInverseShearBend()
{
  const Poly rest = RestShearBend();
  const double qs[3][3] = {
    { 0.05, 0.1, 0.15 }, { 0.95, 0.1, 0.35 }, { 0.4, 0.9, 0.95 } };
  std::vector<Vert> verts;
  for (int i = 0; i < 3; ++i)
  {
    Vert v;
    v.p = RestP(rest, qs[i][0], qs[i][1], qs[i][2]);
    v.n = Unit(ON_3dVector(0.3 * i, 0.1, 1.0));
    verts.push_back(v);
  }
  ON_Mesh mesh;
  TASK_CHECK(BuildMesh(verts, { 0, 1, 2 }, mesh));
  ON_CurvedCageBinding binding;
  TASK_CHECK(binding.Bind(MakeCage(rest), mesh,
    ON_CurvedCageBinding::Options{}) == ON_CurvedCageBinding::Status::Success);
  for (int i = 0; i < 3; ++i)
  {
    ON_3dPoint q;
    TASK_CHECK(binding.Parameter(i, q));
    TASK_CHECK(Norm3(ON_3dVector(q.x - qs[i][0], q.y - qs[i][1],
      q.z - qs[i][2])) < 1e-7);
  }
  return 0;
}

static int CaseInverseInvalidInput()
{
  const Poly rest = RestShearBend();
  std::vector<Vert> verts(3);
  const double qs[3][3] = {
    { 0.2, 0.25, 0.3 }, { 0.7, 0.3, 0.55 }, { 0.45, 0.8, 0.2 } };
  for (int i = 0; i < 3; ++i)
  {
    verts[i].p = RestP(rest, qs[i][0], qs[i][1], qs[i][2]);
    verts[i].n = ON_3dVector(0, 0, 1);
  }
  ON_Mesh good;
  TASK_CHECK(BuildMesh(verts, { 0, 1, 2 }, good));

  ON_CurvedCageBinding binding;
  ON_CurvedCageBinding::Options opts;

  // Non positive tolerances are invalid.
  {
    ON_CurvedCageBinding::Options bad = opts;
    bad.residual_tolerance = 0.0;
    TASK_CHECK(binding.Bind(MakeCage(rest), good, bad) ==
      ON_CurvedCageBinding::Status::InvalidInput);
    bad = opts;
    bad.parameter_tolerance = -1.0;
    TASK_CHECK(binding.Bind(MakeCage(rest), good, bad) ==
      ON_CurvedCageBinding::Status::InvalidInput);
    bad = opts;
    bad.max_boxes = 0;
    TASK_CHECK(binding.Bind(MakeCage(rest), good, bad) ==
      ON_CurvedCageBinding::Status::InvalidInput);
  }

  // A rational cage is invalid for this interface.
  {
    ON_BezierCage rational;
    TASK_CHECK(rational.Create(3, true, 3, 3, 3));
    for (int i = 0; i < 3; ++i)
      for (int j = 0; j < 3; ++j)
        for (int k = 0; k < 3; ++k)
        {
          ON_4dPoint h((double)i * 0.5, (double)j * 0.5, (double)k * 0.5, 1.0);
          TASK_CHECK(rational.SetCV(i, j, k, h));
        }
    TASK_CHECK(rational.IsRational());
    TASK_CHECK(binding.Bind(rational, good, opts) ==
      ON_CurvedCageBinding::Status::InvalidInput);
  }
  {
    ON_BezierCage noinit;
    TASK_CHECK(binding.Bind(noinit, good, opts) ==
      ON_CurvedCageBinding::Status::InvalidInput);
  }

  // A mesh with a geometrically degenerate triangle is invalid for Bind.
  {
    ON_Mesh bad(1, 3, false, false);
    bad.SetVertex(0, ON_3dPoint(0, 0, 0));
    bad.SetVertex(1, ON_3dPoint(1, 0, 0));
    bad.SetVertex(2, ON_3dPoint(2, 0, 0));   // collinear -> zero area
    bad.SetTriangle(0, 0, 1, 2);
    bad.UpdateDoublePrecisionVertices();
    TASK_CHECK(binding.Bind(MakeCage(rest), bad, opts) ==
      ON_CurvedCageBinding::Status::InvalidInput);
  }

  // A mesh with a quad face is invalid (triangles only).
  {
    ON_Mesh quad;
    quad = ON_Mesh(1, 4, true, true);
    quad.SetVertex(0, ON_3dPoint(0, 0, 0));
    quad.SetVertex(1, ON_3dPoint(1, 0, 0));
    quad.SetVertex(2, ON_3dPoint(1, 1, 0));
    quad.SetVertex(3, ON_3dPoint(0, 1, 0));
    quad.SetQuad(0, 0, 1, 2, 3);
    quad.UpdateDoublePrecisionVertices();
    TASK_CHECK(binding.Bind(MakeCage(rest), quad, opts) ==
      ON_CurvedCageBinding::Status::InvalidInput);
  }

  // A failed Bind leaves the previous successful binding intact.
  {
    ON_CurvedCageBinding keep;
    TASK_CHECK(keep.Bind(MakeCage(rest), good, opts) ==
      ON_CurvedCageBinding::Status::Success);
    ON_BezierCage noinit;
    TASK_CHECK(keep.Bind(noinit, good, opts) ==
      ON_CurvedCageBinding::Status::InvalidInput);
    for (int i = 0; i < 3; ++i)
    {
      ON_3dPoint q;
      TASK_CHECK(keep.Parameter(i, q));
      TASK_CHECK(Norm3(ON_3dVector(q.x - qs[i][0], q.y - qs[i][1],
        q.z - qs[i][2])) < 1e-7);
    }
  }
  return 0;
}

static int CaseInverseSimilarityInvariance()
{
  // Rigid motion + uniform scale of both rest cage and point set must
  // preserve the parameter classification and the recovered parameters.
  const Poly rest = RestShearBend();
  const double qs[3][3] = {
    { 0.2, 0.25, 0.3 }, { 0.7, 0.3, 0.55 }, { 0.45, 0.8, 0.2 } };

  ON_Xform xf(ON_Xform::IdentityTransformation);
  xf[0][0] = 0.6; xf[1][0] = -0.8;   // rotation about z
  xf[0][1] = 0.8; xf[1][1] = 0.6;
  xf[1][2] = 0.0;
  const double s = 3.0;
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j)
      xf[i][j] *= s;
  xf[0][3] = 2.5; xf[1][3] = -1.0; xf[2][3] = 0.75;

  ON_BezierCage rc = MakeCage(rest);
  TASK_CHECK(rc.Transform(xf));

  std::vector<Vert> verts;
  for (int i = 0; i < 3; ++i)
  {
    Vert v;
    v.p = xf * RestP(rest, qs[i][0], qs[i][1], qs[i][2]);
    v.n = Unit(ON_3dVector(0.2 * i, 0.1, 1.0));
    verts.push_back(v);
  }
  ON_Mesh mesh;
  TASK_CHECK(BuildMesh(verts, { 0, 1, 2 }, mesh));
  ON_CurvedCageBinding binding;
  TASK_CHECK(binding.Bind(rc, mesh, ON_CurvedCageBinding::Options{}) ==
    ON_CurvedCageBinding::Status::Success);
  for (int i = 0; i < 3; ++i)
  {
    ON_3dPoint q;
    TASK_CHECK(binding.Parameter(i, q));
    TASK_CHECK(Norm3(ON_3dVector(q.x - qs[i][0], q.y - qs[i][1],
      q.z - qs[i][2])) < 1e-7);
  }
  return 0;
}

// ===========================================================================
// differential group
// ===========================================================================

static int CaseDifferentialCofactor()
{
  const Poly rest = RestShearBend();
  const Poly target = TargetDeform();
  const ON_BezierCage rc = MakeCage(rest);
  const double S = PlaneScale(rc);

  const double qs[3][3] = {
    { 0.2, 0.25, 0.3 }, { 0.7, 0.3, 0.55 }, { 0.45, 0.8, 0.2 } };
  const ON_3dVector ns[3] = {
    Unit(ON_3dVector(0.2, -0.1, 1.0)),
    Unit(ON_3dVector(-0.4, 0.3, 1.0)),
    Unit(ON_3dVector(0.1, 0.5, -1.0)) };
  std::vector<Vert> verts;
  for (int i = 0; i < 3; ++i)
  {
    Vert v;
    v.p = RestP(rest, qs[i][0], qs[i][1], qs[i][2]);
    v.n = ns[i];
    verts.push_back(v);
  }
  ON_Mesh mesh;
  TASK_CHECK(BuildMesh(verts, { 0, 1, 2 }, mesh));

  ON_CurvedCageBinding binding;
  TASK_CHECK(binding.Bind(rc, mesh, ON_CurvedCageBinding::Options{}) ==
    ON_CurvedCageBinding::Status::Success);

  ON_Mesh out;
  TASK_CHECK(binding.Apply(MakeCage(target), out));
  TASK_CHECK(out.VertexCount() == 3 && out.FaceCount() == 1);

  for (int i = 0; i < 3; ++i)
  {
    const ON_3dPoint q(qs[i][0], qs[i][1], qs[i][2]);
    // Independent analytic polynomial + check side finite difference.
    TASK_CHECK(FiniteDifferenceCheck(target, q, 1e-6));
    TASK_CHECK(FiniteDifferenceCheck(rest, q, 1e-6));

    ON_3dPoint ep;
    ON_3dVector en;
    Expected(rest, target, q, ns[i], ep, en);

    TASK_CHECK(out.DoublePrecisionVertices()[i].DistanceTo(ep) < 2e-5 * S);
    TASK_CHECK(Norm3(RelDiff(ON_3dVector(out.m_N[i]), en)) < 2e-5);
  }
  return 0;
}

static int CaseDifferentialReflection()
{
  const Poly rest = RestShearBend();
  const Poly target = TargetReflect();
  const double qs[3][3] = {
    { 0.15, 0.2, 0.1 }, { 0.8, 0.25, 0.4 }, { 0.5, 0.85, 0.75 } };
  const ON_3dVector ns[3] = {
    Unit(ON_3dVector(0.0, 0.0, 1.0)),
    Unit(ON_3dVector(0.5, -0.3, 1.0)),
    Unit(ON_3dVector(-0.2, 0.4, 1.0)) };
  std::vector<Vert> verts;
  for (int i = 0; i < 3; ++i)
  {
    Vert v;
    v.p = RestP(rest, qs[i][0], qs[i][1], qs[i][2]);
    v.n = ns[i];
    verts.push_back(v);
  }
  ON_Mesh mesh;
  TASK_CHECK(BuildMesh(verts, { 0, 1, 2 }, mesh));
  ON_CurvedCageBinding binding;
  TASK_CHECK(binding.Bind(MakeCage(rest), mesh,
    ON_CurvedCageBinding::Options{}) == ON_CurvedCageBinding::Status::Success);
  ON_Mesh out;
  TASK_CHECK(binding.Apply(MakeCage(target), out));

  // Determinant of the local linearization is negative (reflection) but
  // the cofactor normal rule keeps the surface orientation.
  for (int i = 0; i < 3; ++i)
  {
    const ON_3dPoint q(qs[i][0], qs[i][1], qs[i][2]);
    ON_3dPoint ep;
    ON_3dVector en;
    Expected(rest, target, q, ns[i], ep, en);
    TASK_CHECK(out.DoublePrecisionVertices()[i].DistanceTo(ep) < 2e-5);
    TASK_CHECK(Norm3(RelDiff(ON_3dVector(out.m_N[i]), en)) < 2e-5);
  }
  // A reflection must flip the local orientation somewhere: check the
  // target map determinant sign is negative.
  double JF[3][3], JG[3][3];
  PJac(rest, 0.5, 0.5, 0.5, JF);
  PJac(target, 0.5, 0.5, 0.5, JG);
  double IF[3][3], J[3][3];
  Inv3(JF, IF);
  Mul3(JG, IF, J);
  TASK_CHECK(Det3(J) < 0.0);
  return 0;
}

// ===========================================================================
// mesh group
// ===========================================================================

static int CaseMeshSeamsAndAttributes()
{
  const Poly rest = RestShearBend();
  const Poly target = TargetDeform();
  // Quad split along the diagonal B-D.  The diagonal vertices B and D are
  // duplicated (indices 4 and 5) so the two triangles belong to different
  // render seams: they share positions but not vertex identities.
  //   A(0) --- B(1)          A(0) --- B(1)
  //   |       /       ->     |      /  + B(4) --- C(2)
  //   D(3) -- C(2)           D(3)  + D(5)
  const double qA[3] = { 0.1, 0.15, 0.2 };
  const double qB[3] = { 0.8, 0.15, 0.3 };
  const double qC[3] = { 0.8, 0.85, 0.5 };
  const double qD[3] = { 0.1, 0.85, 0.6 };
  const ON_3dVector ns[6] = {
    Unit(ON_3dVector(0, 0, 1)),      // A
    Unit(ON_3dVector(0.3, 0, 1)),    // B (copy 1)
    Unit(ON_3dVector(0.6, 0.2, 1)),  // C
    Unit(ON_3dVector(-0.3, 0, 1)),   // D (copy 1)
    Unit(ON_3dVector(0.0, -0.4, 1)), // B (copy 2)
    Unit(ON_3dVector(0.1, 0.1, 1))   // D (copy 2)
  };
  const double* qs[6] = { qA, qB, qC, qD, qB, qD };
  std::vector<Vert> verts(6);
  for (int i = 0; i < 6; ++i)
  {
    verts[i].p = RestP(rest, qs[i][0], qs[i][1], qs[i][2]);
    verts[i].n = ns[i];
    verts[i].s = 0.1 * i + 0.05;
    verts[i].t = 0.2 * i + 0.03;
    verts[i].c = ON_Color(30 + i, 60 + i, 90 + i);
  }
  ON_Mesh mesh;
  // Triangle 0: A,B,D(copy1); triangle 1: B(copy2),C,D(copy2).
  TASK_CHECK(BuildMesh(verts, { 0, 1, 3, 4, 2, 5 }, mesh));

  ON_CurvedCageBinding binding;
  TASK_CHECK(binding.Bind(MakeCage(rest), mesh,
    ON_CurvedCageBinding::Options{}) == ON_CurvedCageBinding::Status::Success);
  ON_Mesh out;
  TASK_CHECK(binding.Apply(MakeCage(target), out));

  TASK_CHECK(out.VertexCount() == 6 && out.FaceCount() == 2);
  // The seam copy of B (index 4) and of D (index 5) must land on the exact
  // same positions as their partners but keep their own identity.
  TASK_CHECK(out.DoublePrecisionVertices()[4].DistanceTo(
    out.DoublePrecisionVertices()[1]) < 1e-12);
  TASK_CHECK(out.DoublePrecisionVertices()[5].DistanceTo(
    out.DoublePrecisionVertices()[3]) < 1e-12);
  TASK_CHECK(out.m_N[3] != out.m_N[0] || out.m_N[4] != out.m_N[2]);

  for (int i = 0; i < 6; ++i)
  {
    const ON_3dPoint q(qs[i][0], qs[i][1], qs[i][2]);
    ON_3dPoint ep;
    ON_3dVector en;
    Expected(rest, target, q, ns[i], ep, en);
    TASK_CHECK(out.DoublePrecisionVertices()[i].DistanceTo(ep) < 2e-5);
    TASK_CHECK(ON_3dPoint(out.m_V[i]).DistanceTo(ep) < 2e-5);
    TASK_CHECK(Norm3(RelDiff(ON_3dVector(out.m_N[i]), en)) < 2e-5);
    // UV and color identity preserved.
    TASK_CHECK(std::abs(out.m_T[i].x - verts[i].s) < 1e-6);
    TASK_CHECK(std::abs(out.m_T[i].y - verts[i].t) < 1e-6);
    TASK_CHECK(out.m_C[i] == verts[i].c);
  }
  // Triangle indices unchanged.
  TASK_CHECK(out.m_F[0].vi[0] == 0 && out.m_F[0].vi[1] == 1 &&
    out.m_F[0].vi[2] == 3);
  TASK_CHECK(out.m_F[1].vi[0] == 4 && out.m_F[1].vi[1] == 2 &&
    out.m_F[1].vi[2] == 5);

  // Face normals rebuilt from the new positions.
  TASK_CHECK(out.m_FN.Count() == 2);
  for (int f = 0; f < 2; ++f)
  {
    const int i0 = out.m_F[f].vi[0], i1 = out.m_F[f].vi[1], i2 = out.m_F[f].vi[2];
    const ON_3dPoint a = out.DoublePrecisionVertices()[i0];
    const ON_3dPoint b = out.DoublePrecisionVertices()[i1];
    const ON_3dPoint c = out.DoublePrecisionVertices()[i2];
    ON_3dVector n = Unit(ON_CrossProduct(b - a, c - a));
    TASK_CHECK(Norm3(RelDiff(ON_3dVector(out.m_FN[f]), n)) < 2e-5);
  }

  // Bounding box reflects the new positions.
  const ON_BoundingBox box = out.BoundingBox();
  ON_3dPoint blo(1e300, 1e300, 1e300), bhi(-1e300, -1e300, -1e300);
  for (int i = 0; i < 6; ++i)
  {
    const ON_3dPoint p = out.DoublePrecisionVertices()[i];
    blo.x = std::min(blo.x, p.x); blo.y = std::min(blo.y, p.y); blo.z = std::min(blo.z, p.z);
    bhi.x = std::max(bhi.x, p.x); bhi.y = std::max(bhi.y, p.y); bhi.z = std::max(bhi.z, p.z);
  }
  TASK_CHECK(box.m_min.DistanceTo(blo) < 1e-9);
  TASK_CHECK(box.m_max.DistanceTo(bhi) < 1e-9);
  return 0;
}

static int CaseMeshOwnershipTargetsFailure()
{
  const Poly rest = RestShearBend();
  const Poly target1 = TargetDeform();
  const Poly target2 = TargetReflect();
  const double qs[3][3] = {
    { 0.2, 0.25, 0.3 }, { 0.7, 0.3, 0.55 }, { 0.45, 0.8, 0.2 } };
  std::vector<Vert> verts;
  for (int i = 0; i < 3; ++i)
  {
    Vert v;
    v.p = RestP(rest, qs[i][0], qs[i][1], qs[i][2]);
    v.n = Unit(ON_3dVector(0.2 * i, 0.1, 1.0));
    verts.push_back(v);
  }

  ON_CurvedCageBinding binding;
  {
    // The caller's rest cage and mesh are destroyed at the end of this
    // block; the binding must own its data.
    ON_Mesh mesh;
    TASK_CHECK(BuildMesh(verts, { 0, 1, 2 }, mesh));
    ON_BezierCage rc = MakeCage(rest);
    TASK_CHECK(binding.Bind(rc, mesh, ON_CurvedCageBinding::Options{}) ==
      ON_CurvedCageBinding::Status::Success);
    // Mutate the caller objects; this must not matter.
    ON_3dPoint cv;
    rc.GetCV(0, 0, 0, cv);
    rc.SetCV(0, 0, 0, cv + ON_3dPoint(50, 50, 50));
  }

  // First target.
  ON_Mesh out1;
  TASK_CHECK(binding.Apply(MakeCage(target1), out1));
  for (int i = 0; i < 3; ++i)
  {
    ON_3dPoint ep;
    ON_3dVector en;
    Expected(rest, target1, ON_3dPoint(qs[i][0], qs[i][1], qs[i][2]),
      verts[i].n, ep, en);
    TASK_CHECK(out1.DoublePrecisionVertices()[i].DistanceTo(ep) < 2e-5);
  }

  // Second target: applied from the rest data, no accumulation.
  ON_Mesh out2;
  TASK_CHECK(binding.Apply(MakeCage(target2), out2));
  for (int i = 0; i < 3; ++i)
  {
    ON_3dPoint ep;
    ON_3dVector en;
    Expected(rest, target2, ON_3dPoint(qs[i][0], qs[i][1], qs[i][2]),
      verts[i].n, ep, en);
    TASK_CHECK(out2.DoublePrecisionVertices()[i].DistanceTo(ep) < 2e-5);
  }

  // Re-apply target1; must match the earlier independent result exactly.
  ON_Mesh out1b;
  TASK_CHECK(binding.Apply(MakeCage(target1), out1b));
  for (int i = 0; i < 3; ++i)
    TASK_CHECK(out1b.DoublePrecisionVertices()[i].DistanceTo(
      out1.DoublePrecisionVertices()[i]) < 1e-12);

  // A singular target must fail and preserve the output mesh.
  Poly sing(2, 2, 2);
  sing.c[1][0][0][0] = 1.0;  // x: u
  sing.c[0][1][0][1] = 1.0;  // y: v
  // z left identically zero -> singular differential everywhere.
  ON_Mesh preserved = out1;
  TASK_CHECK(!binding.Apply(MakeCage(sing), preserved));
  TASK_CHECK(preserved.VertexCount() == out1.VertexCount());
  for (int i = 0; i < 3; ++i)
    TASK_CHECK(preserved.DoublePrecisionVertices()[i].DistanceTo(
      out1.DoublePrecisionVertices()[i]) < 1e-12);

  // A wrong-order target must fail.
  ON_BezierCage wrong;
  wrong.Create(3, false, 3, 3, 3);
  TASK_CHECK(!binding.Apply(wrong, preserved));

  // The binding still works after the failures.
  ON_Mesh after;
  TASK_CHECK(binding.Apply(MakeCage(target1), after));
  for (int i = 0; i < 3; ++i)
    TASK_CHECK(after.DoublePrecisionVertices()[i].DistanceTo(
      out1.DoublePrecisionVertices()[i]) < 1e-12);

  // Missing rest normals -> output also missing vertex normals.
  std::vector<Vert> bare = verts;
  for (auto& v : bare)
    v.has_normal = false;
  ON_Mesh bmesh;
  TASK_CHECK(BuildMesh(bare, { 0, 1, 2 }, bmesh));
  TASK_CHECK(bmesh.m_N.Count() == 0);
  ON_CurvedCageBinding noN;
  TASK_CHECK(noN.Bind(MakeCage(rest), bmesh,
    ON_CurvedCageBinding::Options{}) == ON_CurvedCageBinding::Status::Success);
  ON_Mesh bout;
  TASK_CHECK(noN.Apply(MakeCage(target1), bout));
  TASK_CHECK(bout.m_N.Count() == 0);
  for (int i = 0; i < 3; ++i)
  {
    ON_3dPoint ep;
    ON_3dVector en;
    Expected(rest, target1, ON_3dPoint(qs[i][0], qs[i][1], qs[i][2]),
      ON_3dVector(0, 0, 1), ep, en);
    TASK_CHECK(bout.DoublePrecisionVertices()[i].DistanceTo(ep) < 2e-5);
  }
  return 0;
}

static int CaseMesh3dmRoundTrip()
{
  const Poly rest = RestShearBend();
  const Poly target = TargetDeform();
  // Same seam quad as CaseMeshSeamsAndAttributes: the diagonal B-D is
  // duplicated so a seam survives the 3dm round trip.
  const double qA[3] = { 0.1, 0.15, 0.2 };
  const double qB[3] = { 0.8, 0.15, 0.3 };
  const double qC[3] = { 0.8, 0.85, 0.5 };
  const double qD[3] = { 0.1, 0.85, 0.6 };
  const ON_3dVector ns[6] = {
    Unit(ON_3dVector(0, 0, 1)), Unit(ON_3dVector(0.3, 0, 1)),
    Unit(ON_3dVector(0.6, 0.2, 1)), Unit(ON_3dVector(-0.3, 0, 1)),
    Unit(ON_3dVector(0.0, -0.4, 1)), Unit(ON_3dVector(0.1, 0.1, 1)) };
  const double* qs[6] = { qA, qB, qC, qD, qB, qD };
  std::vector<Vert> verts(6);
  for (int i = 0; i < 6; ++i)
  {
    verts[i].p = RestP(rest, qs[i][0], qs[i][1], qs[i][2]);
    verts[i].n = ns[i];
    verts[i].s = 0.1 * i + 0.05;
    verts[i].t = 0.2 * i + 0.03;
    verts[i].c = ON_Color(30 + i, 60 + i, 90 + i);
  }
  ON_Mesh mesh;
  TASK_CHECK(BuildMesh(verts, { 0, 1, 3, 4, 2, 5 }, mesh));

  ON_CurvedCageBinding binding;
  TASK_CHECK(binding.Bind(MakeCage(rest), mesh,
    ON_CurvedCageBinding::Options{}) == ON_CurvedCageBinding::Status::Success);
  ON_Mesh out;
  TASK_CHECK(binding.Apply(MakeCage(target), out));

  ON_3dPoint expected[6];
  ON_3dVector expectedN[6];
  for (int i = 0; i < 6; ++i)
    Expected(rest, target, ON_3dPoint(qs[i][0], qs[i][1], qs[i][2]),
      ns[i], expected[i], expectedN[i]);

  const char* path = ".task-build/curvedcage.3dm";
  {
    ONX_Model model;
    auto ref = model.AddModelGeometryComponent(&out, nullptr);
    TASK_CHECK(!ref.IsEmpty());
    TASK_CHECK(model.Write(path, 80));
  }

  ONX_Model readback;
  TASK_CHECK(readback.Read(path));
  ONX_ModelComponentIterator it(readback, ON_ModelComponent::Type::ModelGeometry);
  auto g = ON_ModelGeometryComponent::Cast(it.FirstComponent());
  TASK_CHECK(g != nullptr);
  auto m = ON_Mesh::Cast(g->Geometry(nullptr));
  TASK_CHECK(m != nullptr);
  ON_Mesh restored(*m);
  TASK_CHECK(restored.ComputeFaceNormals());
  TASK_CHECK(restored.VertexCount() == 6 && restored.FaceCount() == 2);
  TASK_CHECK(it.NextComponent() == nullptr);

  for (int i = 0; i < 6; ++i)
  {
    TASK_CHECK(restored.DoublePrecisionVertices()[i].DistanceTo(expected[i]) < 2e-5);
    TASK_CHECK(Norm3(RelDiff(ON_3dVector(restored.m_N[i]), expectedN[i])) < 2e-5);
    TASK_CHECK(std::abs(restored.m_T[i].x - verts[i].s) < 1e-5);
    TASK_CHECK(std::abs(restored.m_T[i].y - verts[i].t) < 1e-5);
    TASK_CHECK(restored.m_C[i] == verts[i].c);
  }
  TASK_CHECK(restored.m_F[0].vi[0] == 0 && restored.m_F[0].vi[1] == 1 &&
    restored.m_F[0].vi[2] == 3);
  TASK_CHECK(restored.m_F[1].vi[0] == 4 && restored.m_F[1].vi[1] == 2 &&
    restored.m_F[1].vi[2] == 5);

  for (int f = 0; f < 2; ++f)
  {
    const int i0 = restored.m_F[f].vi[0], i1 = restored.m_F[f].vi[1],
      i2 = restored.m_F[f].vi[2];
    const ON_3dPoint a = restored.DoublePrecisionVertices()[i0];
    const ON_3dPoint b = restored.DoublePrecisionVertices()[i1];
    const ON_3dPoint c = restored.DoublePrecisionVertices()[i2];
    const ON_3dVector n = Unit(ON_CrossProduct(b - a, c - a));
    TASK_CHECK(Norm3(RelDiff(ON_3dVector(restored.m_FN[f]), n)) < 2e-5);
  }
  return 0;
}

// ===========================================================================
// Registration
// ===========================================================================

extern const struct task_case task_cases[] = {
  { "inverse", "cubic_mixing", CaseInverseCubicMixed },
  { "inverse", "subdivision_face", CaseInverseSubdivisionFace },
  { "inverse", "three_preimages", CaseInverseThreePreimages },
  { "inverse", "bbox_no_preimage", CaseInverseBBoxNoPreimage },
  { "inverse", "singular", CaseInverseSingular },
  { "inverse", "small_budget", CaseInverseSmallBudget },
  { "inverse", "shear_bend", CaseInverseShearBend },
  { "inverse", "invalid_input", CaseInverseInvalidInput },
  { "inverse", "similarity_invariance", CaseInverseSimilarityInvariance },
  { "differential", "cofactor", CaseDifferentialCofactor },
  { "differential", "reflection", CaseDifferentialReflection },
  { "mesh", "seams_attributes", CaseMeshSeamsAndAttributes },
  { "mesh", "ownership_targets_failure", CaseMeshOwnershipTargetsFailure },
  { "mesh", "3dm_roundtrip", CaseMesh3dmRoundTrip },
};

extern const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
