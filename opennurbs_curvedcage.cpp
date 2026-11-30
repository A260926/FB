#include "opennurbs_curvedcage.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace
{
// ---------------------------------------------------------------------------
// Small helpers
// ---------------------------------------------------------------------------

bool Finite(double x)
{
  return std::isfinite(x);
}

bool FinitePoint(const ON_3dPoint& p)
{
  return Finite(p.x) && Finite(p.y) && Finite(p.z);
}

bool FiniteVector(const ON_3dVector& v)
{
  return Finite(v.x) && Finite(v.y) && Finite(v.z);
}

double Dot(const ON_3dVector& a, const ON_3dVector& b)
{
  return a.x * b.x + a.y * b.y + a.z * b.z;
}

ON_3dVector Cross(const ON_3dVector& a, const ON_3dVector& b)
{
  return ON_3dVector(
    a.y * b.z - a.z * b.y,
    a.z * b.x - a.x * b.z,
    a.x * b.y - a.y * b.x);
}

double Norm(const ON_3dVector& v)
{
  return std::sqrt(Dot(v, v));
}

// ---------------------------------------------------------------------------
// Interval arithmetic
// ---------------------------------------------------------------------------

struct Iv
{
  double lo = 0.0;
  double hi = 0.0;
};

Iv MkIv(double lo, double hi)
{
  Iv r;
  r.lo = (lo <= hi) ? lo : hi;
  r.hi = (lo <= hi) ? hi : lo;
  return r;
}

Iv IvAdd(const Iv& a, const Iv& b) { return MkIv(a.lo + b.lo, a.hi + b.hi); }
Iv IvSub(const Iv& a, const Iv& b) { return MkIv(a.lo - b.hi, a.hi - b.lo); }

Iv IvMul(const Iv& a, const Iv& b)
{
  const double p0 = a.lo * b.lo, p1 = a.lo * b.hi;
  const double p2 = a.hi * b.lo, p3 = a.hi * b.hi;
  return MkIv(std::min(std::min(p0, p1), std::min(p2, p3)),
              std::max(std::max(p0, p1), std::max(p2, p3)));
}

// c * [lo,hi] with a constant c.
Iv IvScale(const Iv& a, double c)
{
  const double p0 = c * a.lo, p1 = c * a.hi;
  return MkIv(std::min(p0, p1), std::max(p0, p1));
}

// ---------------------------------------------------------------------------
// 3x3 matrices
// ---------------------------------------------------------------------------

struct Mat3
{
  double m[3][3];

  Mat3()
  {
    for (int i = 0; i < 3; ++i)
      for (int j = 0; j < 3; ++j)
        m[i][j] = 0.0;
  }

  static Mat3 Columns(const ON_3dVector& a, const ON_3dVector& b, const ON_3dVector& c)
  {
    Mat3 r;
    r.m[0][0] = a.x; r.m[1][0] = a.y; r.m[2][0] = a.z;
    r.m[0][1] = b.x; r.m[1][1] = b.y; r.m[2][1] = b.z;
    r.m[0][2] = c.x; r.m[1][2] = c.y; r.m[2][2] = c.z;
    return r;
  }

  double Det() const
  {
    return m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1])
         - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0])
         + m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
  }

  Mat3 Inverse() const
  {
    Mat3 r;
    const double d = Det();
    if (d == 0.0)
      return r;
    const double id = 1.0 / d;
    r.m[0][0] = (m[1][1] * m[2][2] - m[1][2] * m[2][1]) * id;
    r.m[0][1] = (m[0][2] * m[2][1] - m[0][1] * m[2][2]) * id;
    r.m[0][2] = (m[0][1] * m[1][2] - m[0][2] * m[1][1]) * id;
    r.m[1][0] = (m[1][2] * m[2][0] - m[1][0] * m[2][2]) * id;
    r.m[1][1] = (m[0][0] * m[2][2] - m[0][2] * m[2][0]) * id;
    r.m[1][2] = (m[0][2] * m[1][0] - m[0][0] * m[1][2]) * id;
    r.m[2][0] = (m[1][0] * m[2][1] - m[1][1] * m[2][0]) * id;
    r.m[2][1] = (m[0][1] * m[2][0] - m[0][0] * m[2][1]) * id;
    r.m[2][2] = (m[0][0] * m[1][1] - m[0][1] * m[1][0]) * id;
    return r;
  }

  Mat3 Mul(const Mat3& b) const
  {
    Mat3 r;
    for (int i = 0; i < 3; ++i)
      for (int j = 0; j < 3; ++j)
      {
        double s = 0.0;
        for (int k = 0; k < 3; ++k)
          s += m[i][k] * b.m[k][j];
        r.m[i][j] = s;
      }
    return r;
  }

  ON_3dVector MulVec(const ON_3dVector& v) const
  {
    return ON_3dVector(
      m[0][0] * v.x + m[0][1] * v.y + m[0][2] * v.z,
      m[1][0] * v.x + m[1][1] * v.y + m[1][2] * v.z,
      m[2][0] * v.x + m[2][1] * v.y + m[2][2] * v.z);
  }

  // cofactor(A) = det(A) * A^{-T}; the signed 2x2 minors.  For an
  // invertible map this is exactly det(A) * A^{-T}, which is the
  // transformation rule for normals under the inverse transpose.
  Mat3 Cofactor() const
  {
    Mat3 r;
    r.m[0][0] = m[1][1] * m[2][2] - m[1][2] * m[2][1];
    r.m[0][1] = m[1][2] * m[2][0] - m[1][0] * m[2][2];
    r.m[0][2] = m[1][0] * m[2][1] - m[1][1] * m[2][0];
    r.m[1][0] = m[0][2] * m[2][1] - m[0][1] * m[2][2];
    r.m[1][1] = m[0][0] * m[2][2] - m[0][2] * m[2][0];
    r.m[1][2] = m[0][1] * m[2][0] - m[0][0] * m[2][1];
    r.m[2][0] = m[0][1] * m[1][2] - m[0][2] * m[1][1];
    r.m[2][1] = m[0][2] * m[1][0] - m[0][0] * m[1][2];
    r.m[2][2] = m[0][0] * m[1][1] - m[0][1] * m[1][0];
    return r;
  }
};

// Jacobi eigenvalues of a symmetric 3x3 matrix.
void EigenSym3(const double A0[3][3], double ev[3])
{
  double A[3][3];
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j)
      A[i][j] = A0[i][j];

  for (int sweep = 0; sweep < 64; ++sweep)
  {
    const double off = A[0][1] * A[0][1] + A[0][2] * A[0][2] + A[1][2] * A[1][2];
    if (!(off > 0.0) || off < 1e-300)
      break;
    for (int p = 0; p < 2; ++p)
      for (int q = p + 1; q < 3; ++q)
      {
        const double apq = A[p][q];
        if (!(std::abs(apq) > 0.0) || std::abs(apq) < 1e-300)
          continue;
        const double tau = (A[q][q] - A[p][p]) / (2.0 * apq);
        const double t = (tau >= 0.0)
          ? 1.0 / (tau + std::sqrt(1.0 + tau * tau))
          : -1.0 / (-tau + std::sqrt(1.0 + tau * tau));
        const double c = 1.0 / std::sqrt(1.0 + t * t);
        const double s = t * c;
        for (int k = 0; k < 3; ++k)
        {
          const double akp = A[k][p], akq = A[k][q];
          A[k][p] = c * akp - s * akq;
          A[k][q] = s * akp + c * akq;
        }
        for (int k = 0; k < 3; ++k)
        {
          const double apk = A[p][k], aqk = A[q][k];
          A[p][k] = c * apk - s * aqk;
          A[q][k] = s * apk + c * aqk;
        }
      }
  }
  ev[0] = A[0][0];
  ev[1] = A[1][1];
  ev[2] = A[2][2];
}

void SingularValues(const Mat3& J, double& smax, double& smin)
{
  double G[3][3];
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j)
    {
      double s = 0.0;
      for (int k = 0; k < 3; ++k)
        s += J.m[k][i] * J.m[k][j];
      G[i][j] = s;
    }
  double ev[3];
  EigenSym3(G, ev);
  for (int i = 0; i < 3; ++i)
    if (ev[i] < 0.0)
      ev[i] = 0.0;
  smax = std::sqrt(std::max(ev[0], std::max(ev[1], ev[2])));
  smin = std::sqrt(std::min(ev[0], std::min(ev[1], ev[2])));
}

// ---------------------------------------------------------------------------
// Non rational tensor product Bezier volume (degree 1..3 per axis)
// ---------------------------------------------------------------------------

struct Cage
{
  int order[3] = { 0, 0, 0 };
  int degree[3] = { 0, 0, 0 };
  std::vector<ON_3dPoint> cv;        // cv[(i*n1 + j)*n2 + k]
  std::vector<ON_3dPoint> dcv[3];    // derivative control nets
  int dorder[3][3] = { { 0, 0, 0 }, { 0, 0, 0 }, { 0, 0, 0 } };
  // dorder[a][b] = number of control points in derivative net a along
  // parameter direction b.

  bool Build(const ON_BezierCage& src)
  {
    if (!src.IsValid() || src.Dimension() != 3 || src.IsRational())
      return false;
    for (int a = 0; a < 3; ++a)
    {
      const int o = src.Order(a);
      if (o < 2 || o > 4)
        return false;
      order[a] = o;
      degree[a] = o - 1;
    }
    const int n1 = order[1], n2 = order[2];
    cv.resize((size_t)order[0] * n1 * n2);
    for (int i = 0; i < order[0]; ++i)
      for (int j = 0; j < n1; ++j)
        for (int k = 0; k < n2; ++k)
        {
          ON_3dPoint p;
          if (!src.GetCV(i, j, k, p) || !FinitePoint(p))
            return false;
          cv[((size_t)i * n1 + j) * n2 + k] = p;
        }
    BuildDerivative(0);
    BuildDerivative(1);
    BuildDerivative(2);
    return true;
  }

  void BuildDerivative(int a)
  {
    int dn[3] = { order[0], order[1], order[2] };
    dn[a] = degree[a];
    for (int b = 0; b < 3; ++b)
      dorder[a][b] = dn[b];
    const int da = degree[a];
    const int n1 = order[1], n2 = order[2];
    dcv[a].resize((size_t)dn[0] * dn[1] * dn[2]);
    for (int i = 0; i < dn[0]; ++i)
      for (int j = 0; j < dn[1]; ++j)
        for (int k = 0; k < dn[2]; ++k)
        {
          int idx[3] = { i, j, k };
          int idx2[3] = { i, j, k };
          idx2[a] = idx[a] + 1;
          const ON_3dPoint& p0 = cv[((size_t)idx[0] * n1 + idx[1]) * n2 + idx[2]];
          const ON_3dPoint& p1 = cv[((size_t)idx2[0] * n1 + idx2[1]) * n2 + idx2[2]];
          dcv[a][((size_t)i * dn[1] + j) * dn[2] + k] =
            ON_3dPoint((p1.x - p0.x) * da, (p1.y - p0.y) * da, (p1.z - p0.z) * da);
        }
  }

  static void Basis(int d, double t, double* B)
  {
    const double s = 1.0 - t;
    if (d == 1) { B[0] = s; B[1] = t; }
    else if (d == 2) { B[0] = s * s; B[1] = 2.0 * s * t; B[2] = t * t; }
    else
    {
      B[0] = s * s * s; B[1] = 3.0 * s * s * t;
      B[2] = 3.0 * s * t * t; B[3] = t * t * t;
    }
  }

  static void BasisDeriv(int d, double t, double* B, double* D)
  {
    const double s = 1.0 - t;
    if (d == 1)
    {
      B[0] = s; B[1] = t;
      D[0] = -1.0; D[1] = 1.0;
    }
    else if (d == 2)
    {
      B[0] = s * s; B[1] = 2.0 * s * t; B[2] = t * t;
      D[0] = -2.0 * s; D[1] = 2.0 * (s - t); D[2] = 2.0 * t;
    }
    else
    {
      B[0] = s * s * s; B[1] = 3.0 * s * s * t;
      B[2] = 3.0 * s * t * t; B[3] = t * t * t;
      D[0] = -3.0 * s * s;
      D[1] = 3.0 * s * s - 6.0 * s * t;
      D[2] = 6.0 * s * t - 3.0 * t * t;
      D[3] = 3.0 * t * t;
    }
  }

  void Evaluate(double u, double v, double w, ON_3dPoint& p,
    ON_3dVector& du, ON_3dVector& dv, ON_3dVector& dw) const
  {
    double B[3][4], D[3][4];
    BasisDeriv(degree[0], u, B[0], D[0]);
    BasisDeriv(degree[1], v, B[1], D[1]);
    BasisDeriv(degree[2], w, B[2], D[2]);
    p = ON_3dPoint(0, 0, 0);
    du = ON_3dVector(0, 0, 0);
    dv = ON_3dVector(0, 0, 0);
    dw = ON_3dVector(0, 0, 0);
    for (int i = 0; i <= degree[0]; ++i)
      for (int j = 0; j <= degree[1]; ++j)
        for (int k = 0; k <= degree[2]; ++k)
        {
          const ON_3dPoint& c = cv[((size_t)i * order[1] + j) * order[2] + k];
          const double b = B[0][i] * B[1][j] * B[2][k];
          p.x += b * c.x; p.y += b * c.y; p.z += b * c.z;
          const double au = D[0][i] * B[1][j] * B[2][k];
          du.x += au * c.x; du.y += au * c.y; du.z += au * c.z;
          const double av = B[0][i] * D[1][j] * B[2][k];
          dv.x += av * c.x; dv.y += av * c.y; dv.z += av * c.z;
          const double aw = B[0][i] * B[1][j] * D[2][k];
          dw.x += aw * c.x; dw.y += aw * c.y; dw.z += aw * c.z;
        }
  }

  Mat3 JacobianAt(double u, double v, double w) const
  {
    ON_3dPoint p;
    ON_3dVector du, dv, dw;
    Evaluate(u, v, w, p, du, dv, dw);
    return Mat3::Columns(du, dv, dw);
  }

  // Restrict a control net (with given dimensions dim[3]) to a sub-box by
  // one-dimensional de Casteljau subdivision in each direction.  The
  // result has the same dimensions and is the exact Bezier control net of
  // the restricted volume; its hull contains the image of the sub-box.
  static void RestrictNet(
    const std::vector<ON_3dPoint>& in, const int dim[3], int degree_dir[3],
    const double lo[3], const double hi[3], std::vector<ON_3dPoint>& out)
  {
    std::vector<ON_3dPoint> a = in;
    std::vector<ON_3dPoint> b(a.size());
    const int stride[3] = { dim[1] * dim[2], dim[2], 1 };
    const int n2 = dim[2];

    for (int dir = 0; dir < 3; ++dir)
    {
      const int d = degree_dir[dir];
      if (d < 1)
        continue;
      const int line_len = dim[dir];
      const double t0 = lo[dir];
      const double t1 = hi[dir];
      const double denom = 1.0 - t0;
      const double s1 = (denom > 0.0) ? (t1 - t0) / denom : 1.0;
      const int st = stride[dir];

      for (int p0 = 0; p0 < dim[0]; ++p0)
        for (int p1 = 0; p1 < dim[1]; ++p1)
          for (int p2 = 0; p2 < dim[2]; ++p2)
          {
            int idx[3] = { p0, p1, p2 };
            if (idx[dir] != 0)
              continue;            // only line starts
            const int start = (p0 * dim[1] + p1) * n2 + p2;
            ON_3dPoint line[4];
            for (int m = 0; m < line_len; ++m)
              line[m] = a[start + m * st];
            // De Casteljau split of the line at t0.  tri[k][m] is level k.
            ON_3dPoint tri[4][4];
            for (int m = 0; m < line_len; ++m)
              tri[0][m] = line[m];
            for (int level = 1; level < line_len; ++level)
              for (int m = 0; m < line_len - level; ++m)
              {
                const ON_3dPoint& u = tri[level - 1][m];
                const ON_3dPoint& v = tri[level - 1][m + 1];
                tri[level][m] = ON_3dPoint(
                  (1.0 - t0) * u.x + t0 * v.x,
                  (1.0 - t0) * u.y + t0 * v.y,
                  (1.0 - t0) * u.z + t0 * v.z);
              }
            // Right sub-curve (parameter in [t0,1]): r[m] = tri[d-m][m].
            const int d = line_len - 1;
            ON_3dPoint rpts[4];
            for (int m = 0; m <= d; ++m)
              rpts[m] = tri[d - m][m];
            // Restrict the right sub-curve to its first portion [0, s1] by
            // splitting at s1 and keeping the left sub-curve.
            ON_3dPoint tri2[4][4];
            for (int m = 0; m <= d; ++m)
              tri2[0][m] = rpts[m];
            for (int level = 1; level <= d; ++level)
              for (int m = 0; m <= d - level; ++m)
              {
                const ON_3dPoint& u = tri2[level - 1][m];
                const ON_3dPoint& v = tri2[level - 1][m + 1];
                tri2[level][m] = ON_3dPoint(
                  (1.0 - s1) * u.x + s1 * v.x,
                  (1.0 - s1) * u.y + s1 * v.y,
                  (1.0 - s1) * u.z + s1 * v.z);
              }
            // Left sub-curve control points: tri2[k][0] for k=0..d.
            for (int m = 0; m <= d; ++m)
              b[start + m * st] = tri2[m][0];
          }
      a = b;
    }
    out = a;
  }

  void ValueInterval(const double lo[3], const double hi[3], Iv out[3]) const
  {
    std::vector<ON_3dPoint> net;
    int dim[3] = { order[0], order[1], order[2] };
    int deg[3] = { degree[0], degree[1], degree[2] };
    RestrictNet(cv, dim, deg, lo, hi, net);
    out[0] = MkIv(net[0].x, net[0].x);
    out[1] = MkIv(net[0].y, net[0].y);
    out[2] = MkIv(net[0].z, net[0].z);
    for (size_t n = 1; n < net.size(); ++n)
    {
      out[0].lo = std::min(out[0].lo, net[n].x);
      out[0].hi = std::max(out[0].hi, net[n].x);
      out[1].lo = std::min(out[1].lo, net[n].y);
      out[1].hi = std::max(out[1].hi, net[n].y);
      out[2].lo = std::min(out[2].lo, net[n].z);
      out[2].hi = std::max(out[2].hi, net[n].z);
    }
  }

  void JacobianInterval(const double lo[3], const double hi[3], Iv J[3][3]) const
  {
    // A conservative enclosure of each derivative control value over the
    // sub-box, obtained from the hull of the restricted derivative net.
    for (int i = 0; i < 3; ++i)
      for (int j = 0; j < 3; ++j)
        J[i][j] = MkIv(0.0, 0.0);

    for (int a = 0; a < 3; ++a)
    {
      int dim[3] = { dorder[a][0], dorder[a][1], dorder[a][2] };
      int deg3[3] = { dorder[a][0] - 1, dorder[a][1] - 1, dorder[a][2] - 1 };
      for (int b = 0; b < 3; ++b)
        if (deg3[b] < 0)
          deg3[b] = 0;
      std::vector<ON_3dPoint> net;
      RestrictNet(dcv[a], dim, deg3, lo, hi, net);
      Iv hx = MkIv(net[0].x, net[0].x);
      Iv hy = MkIv(net[0].y, net[0].y);
      Iv hz = MkIv(net[0].z, net[0].z);
      for (size_t n = 1; n < net.size(); ++n)
      {
        hx.lo = std::min(hx.lo, net[n].x);
        hx.hi = std::max(hx.hi, net[n].x);
        hy.lo = std::min(hy.lo, net[n].y);
        hy.hi = std::max(hy.hi, net[n].y);
        hz.lo = std::min(hz.lo, net[n].z);
        hz.hi = std::max(hz.hi, net[n].z);
      }
      J[0][a] = hx;
      J[1][a] = hy;
      J[2][a] = hz;
    }
  }
};

// ---------------------------------------------------------------------------
// Point solvers (local refinement only; never used to prove uniqueness)
// ---------------------------------------------------------------------------

bool NewtonPoint(const Cage& f, const ON_3dPoint& p, ON_3dPoint q,
  double residual_tol, ON_3dPoint& qout)
{
  // Iterate until the residual is below the (normalised) requirement, with
  // a tighter internal target so that the returned root satisfies the
  // caller's tolerance with margin.
  const double target = std::min(residual_tol * 1e-2, 1e-15);
  for (int iter = 0; iter < 100; ++iter)
  {
    ON_3dPoint val;
    ON_3dVector du, dv, dw;
    f.Evaluate(q.x, q.y, q.z, val, du, dv, dw);
    const ON_3dVector r(p.x - val.x, p.y - val.y, p.z - val.z);
    const double rn = Norm(r);
    if (!Finite(rn))
      return false;
    if (rn <= target)
    {
      qout = q;
      return true;
    }
    const Mat3 J = Mat3::Columns(du, dv, dw);
    if (J.Det() == 0.0 || !Finite(J.Det()))
      return false;
    const ON_3dVector dq = J.Inverse().MulVec(r);
    if (!FiniteVector(dq))
      return false;
    q.x += dq.x; q.y += dq.y; q.z += dq.z;
    if (!FinitePoint(q))
      return false;
    if (std::abs(dq.x) + std::abs(dq.y) + std::abs(dq.z) <= 1e-16)
      break;
  }
  ON_3dPoint val;
  ON_3dVector du, dv, dw;
  f.Evaluate(q.x, q.y, q.z, val, du, dv, dw);
  const ON_3dVector r(p.x - val.x, p.y - val.y, p.z - val.z);
  const double rn = Norm(r);
  if (!Finite(rn) || rn > residual_tol)
    return false;
  qout = q;
  return true;
}

bool RootRefine(const Cage& f, const ON_3dPoint& p, ON_3dPoint q,
  double residual_tol, ON_3dPoint& qout)
{
  // Gauss-Newton with damping is used only to locate candidate roots, so
  // that singular roots are found and can be reported.  Certification of
  // existence and uniqueness is done by the interval Krawczyk test.
  double lambda = 1e-4;
  double best = std::numeric_limits<double>::infinity();
  ON_3dPoint bestq = q;
  for (int iter = 0; iter < 80; ++iter)
  {
    ON_3dPoint val;
    ON_3dVector du, dv, dw;
    f.Evaluate(q.x, q.y, q.z, val, du, dv, dw);
    const ON_3dVector r(val.x - p.x, val.y - p.y, val.z - p.z);
    const double rn = Norm(r);
    if (!Finite(rn))
      break;
    if (rn < best)
    {
      best = rn;
      bestq = q;
    }
    if (rn <= residual_tol * 1e-3)
      break;
    const Mat3 J = Mat3::Columns(du, dv, dw);
    double A[3][3], b[3];
    for (int i = 0; i < 3; ++i)
    {
      b[i] = -(J.m[0][i] * r.x + J.m[1][i] * r.y + J.m[2][i] * r.z);
      for (int j = 0; j < 3; ++j)
      {
        double s = 0.0;
        for (int k = 0; k < 3; ++k)
          s += J.m[k][i] * J.m[k][j];
        A[i][j] = s + (i == j ? lambda : 0.0);
      }
    }
    double M[3][3];
    for (int i = 0; i < 3; ++i)
      for (int j = 0; j < 3; ++j)
        M[i][j] = A[i][j];
    const double det =
      M[0][0] * (M[1][1] * M[2][2] - M[1][2] * M[2][1])
      - M[0][1] * (M[1][0] * M[2][2] - M[1][2] * M[2][0])
      + M[0][2] * (M[1][0] * M[2][1] - M[1][1] * M[2][0]);
    if (!(std::abs(det) > 0.0) || !Finite(det))
    {
      lambda *= 10.0;
      if (lambda > 1e14)
        break;
      continue;
    }
    double delta[3];
    for (int col = 0; col < 3; ++col)
    {
      double N[3][3];
      for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
          N[i][j] = (j == col) ? b[i] : M[i][j];
      const double dn =
        N[0][0] * (N[1][1] * N[2][2] - N[1][2] * N[2][1])
        - N[0][1] * (N[1][0] * N[2][2] - N[1][2] * N[2][0])
        + N[0][2] * (N[1][0] * N[2][1] - N[1][1] * N[2][0]);
      delta[col] = dn / det;
    }
    ON_3dPoint trial(q.x + delta[0], q.y + delta[1], q.z + delta[2]);
    if (!FinitePoint(trial))
      break;
    ON_3dPoint v2;
    ON_3dVector a1, a2, a3;
    f.Evaluate(trial.x, trial.y, trial.z, v2, a1, a2, a3);
    const ON_3dVector r2(v2.x - p.x, v2.y - p.y, v2.z - p.z);
    const double rn2 = Norm(r2);
    if (Finite(rn2) && rn2 < rn)
    {
      q = trial;
      lambda = std::max(lambda * 0.3, 1e-14);
    }
    else
    {
      lambda *= 10.0;
      if (lambda > 1e14)
        break;
    }
  }
  ON_3dPoint val;
  ON_3dVector du, dv, dw;
  f.Evaluate(bestq.x, bestq.y, bestq.z, val, du, dv, dw);
  const ON_3dVector r(val.x - p.x, val.y - p.y, val.z - p.z);
  if (!Finite(Norm(r)) || Norm(r) > residual_tol)
    return false;
  qout = bestq;
  return true;
}

// ---------------------------------------------------------------------------
// Root isolation for one vertex
// ---------------------------------------------------------------------------

enum class VStatus
{
  Success,
  NoPreimage,
  MultiplePreimages,
  Singular,
  Undetermined
};

struct SolveResult
{
  VStatus status = VStatus::Undetermined;
  ON_3dPoint q;
};

// Per-bind work accounting.  The budget is shared by all vertices so that
// exhausting it can only cause the whole Bind() to report Undetermined.
struct Budget
{
  unsigned long long max_boxes = 0;
  unsigned long long used = 0;

  bool Exhausted() const { return used >= max_boxes; }
};

struct Box
{
  ON_3dPoint lo;
  ON_3dPoint hi;
  int depth = 0;
};

bool PointInBox(const ON_3dPoint& q, const ON_3dPoint& lo, const ON_3dPoint& hi,
  double eps)
{
  return q.x >= lo.x - eps && q.x <= hi.x + eps &&
         q.y >= lo.y - eps && q.y <= hi.y + eps &&
         q.z >= lo.z - eps && q.z <= hi.z + eps;
}

void BoxInterval(const Box& b, double lo[3], double hi[3])
{
  lo[0] = b.lo.x; lo[1] = b.lo.y; lo[2] = b.lo.z;
  hi[0] = b.hi.x; hi[1] = b.hi.y; hi[2] = b.hi.z;
}

// The interval Krawczyk operator.  1: certified exactly one root in the
// (inflated) box; -1: certified no root; 0: inconclusive.
int Krawczyk(const Cage& f, const ON_3dPoint& p, const Box& b, double inflate,
  ON_3dPoint& root_out)
{
  double blo[3], bhi[3];
  BoxInterval(b, blo, bhi);
  double xlo[3], xhi[3];
  for (int a = 0; a < 3; ++a)
  {
    const double h = bhi[a] - blo[a];
    xlo[a] = blo[a] - inflate * h;
    xhi[a] = bhi[a] + inflate * h;
  }

  Iv F[3];
  f.ValueInterval(xlo, xhi, F);
  if (!Finite(F[0].lo) || !Finite(F[0].hi) || !Finite(F[1].lo) ||
      !Finite(F[1].hi) || !Finite(F[2].lo) || !Finite(F[2].hi))
    return 0;
  if (p.x < F[0].lo || p.x > F[0].hi || p.y < F[1].lo || p.y > F[1].hi ||
      p.z < F[2].lo || p.z > F[2].hi)
    return -1;

  Iv Jiv[3][3];
  f.JacobianInterval(xlo, xhi, Jiv);

  const double x0[3] = { 0.5 * (blo[0] + bhi[0]), 0.5 * (blo[1] + bhi[1]),
                         0.5 * (blo[2] + bhi[2]) };
  ON_3dPoint px0;
  ON_3dVector du, dv, dw;
  f.Evaluate(x0[0], x0[1], x0[2], px0, du, dv, dw);
  const Mat3 J0 = Mat3::Columns(du, dv, dw);
  if (J0.Det() == 0.0 || !Finite(J0.Det()))
    return 0;
  const Mat3 C = J0.Inverse();

  Iv Y[3][3];
  bool finiteY = true;
  double contraction = 0.0;        // sup-norm bound of ||I - C J(X)||
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j)
    {
      Iv s = MkIv(0.0, 0.0);
      for (int k = 0; k < 3; ++k)
        s = IvAdd(s, IvScale(Jiv[k][j], C.m[i][k]));
      Y[i][j] = IvSub(MkIv((i == j) ? 1.0 : 0.0, (i == j) ? 1.0 : 0.0), s);
      if (!Finite(Y[i][j].lo) || !Finite(Y[i][j].hi))
        finiteY = false;
    }
  if (!finiteY)
    return 0;
  for (int i = 0; i < 3; ++i)
  {
    double row = 0.0;
    for (int j = 0; j < 3; ++j)
      row += std::max(std::abs(Y[i][j].lo), std::abs(Y[i][j].hi));
    contraction = std::max(contraction, row);
  }

  double c[3];
  for (int i = 0; i < 3; ++i)
  {
    c[i] = C.m[i][0] * (px0.x - p.x) + C.m[i][1] * (px0.y - p.y) +
           C.m[i][2] * (px0.z - p.z);
    if (!Finite(c[i]))
      return 0;
  }

  Iv d[3];
  for (int a = 0; a < 3; ++a)
    d[a] = MkIv(xlo[a] - x0[a], xhi[a] - x0[a]);

  Iv K[3];
  for (int i = 0; i < 3; ++i)
  {
    Iv s = MkIv(0.0, 0.0);
    for (int k = 0; k < 3; ++k)
      s = IvAdd(s, IvMul(Y[i][k], d[k]));
    const double base = x0[i] - c[i];
    K[i] = IvAdd(MkIv(base, base), s);
  }

  bool subset = true;
  for (int i = 0; i < 3; ++i)
  {
    if (!Finite(K[i].lo) || !Finite(K[i].hi))
      return 0;
    if (K[i].hi < xlo[i] || K[i].lo > xhi[i])
      return -1;
    if (!(K[i].lo > xlo[i] && K[i].hi < xhi[i]))
      subset = false;
  }
  // Existence follows from K(X) subset X.  Uniqueness on X follows from
  // the strict contraction bound sup ||I - C J(X)|| < 1, which also
  // implies every J(x) is nonsingular on X (the mean value theorem gives
  // F(x)-F(y) = C^{-1}[I + integral(C J - I)](x-y) and the bracket is
  // invertible).
  if (!subset || !(contraction < 1.0))
    return 0;                        // inconclusive

  root_out = ON_3dPoint(0.5 * (blo[0] + bhi[0]), 0.5 * (blo[1] + bhi[1]),
                        0.5 * (blo[2] + bhi[2]));
  return 1;
}

SolveResult SolveVertex(const Cage& f, const ON_3dPoint& p,
  double residual_tol, double parameter_tol, Budget& budget)
{
  SolveResult result;

  std::vector<ON_3dPoint> accepted;       // certified distinct roots
  std::vector<Box> accepted_boxes;        // boxes each root was certified in
  std::vector<ON_3dPoint> singular_roots; // candidates with singular J
  bool saw_singular = false;
  bool undetermined = false;

  std::vector<Box> stack;
  {
    Box b;
    b.lo = ON_3dPoint(0, 0, 0);
    b.hi = ON_3dPoint(1, 1, 1);
    b.depth = 0;
    stack.push_back(b);
  }

  const double inflate = 1e-2;
  const double membership_eps = std::max(1e-12, std::min(1e-7, parameter_tol * 0.5));
  const int max_depth = 60;
  const double min_diag = 1e-12;

  while (!stack.empty())
  {
    if (budget.Exhausted())
    {
      undetermined = true;
      break;
      // Caller must treat exhaustion as Undetermined, never NoPreimage.
    }
    Box b = stack.back();
    stack.pop_back();
    ++budget.used;

    const double diag = std::sqrt(
      (b.hi.x - b.lo.x) * (b.hi.x - b.lo.x) +
      (b.hi.y - b.lo.y) * (b.hi.y - b.lo.y) +
      (b.hi.z - b.lo.z) * (b.hi.z - b.lo.z));
    const ON_3dPoint center(0.5 * (b.lo.x + b.hi.x), 0.5 * (b.lo.y + b.hi.y),
                            0.5 * (b.lo.z + b.hi.z));

    ON_3dPoint root;
    const int k = Krawczyk(f, p, b, inflate, root);

    if (k == -1)
      continue;                        // provably no root in this box

    // Try a local candidate started at the box centre.  This is only used
    // to (a) obtain the parameter value of a certified root and (b) detect
    // singular preimages.  Global uniqueness still comes from Krawczyk on
    // the whole box below.
    ON_3dPoint cand;
    bool have = NewtonPoint(f, p, center, residual_tol * 100.0, cand);

    if (k == 1)
    {
      // Exactly one root in the inflated test box X.  If the local solve
      // locates it, record it.  If it lands outside b the unique root of X
      // is outside b, so b contributes no root.  If the local solve did
      // not converge, we know nothing about b's status and must subdivide
      // (never claim NoPreimage from that).
      if (!have)
      {
        // fall through to bisect
      }
      else if (!PointInBox(cand, b.lo, b.hi, 1e-7))
      {
        continue;                      // b itself contains no root
      }
      else
      {
        // Deduplicate: the same root is found from several boxes (e.g.
        // when it lies exactly on a shared subdivision face, where it is
        // in the closure of both neighbours).  Two distinct roots can
        // never both lie in one certified box, so a candidate lying in an
        // already certified box (up to a tiny rounding slack) is the same
        // root.  The slack is far below the resolvable parameter
        // separation, so genuinely distinct close roots are not merged.
        const double dedup_eps = 1e-9;
        bool dup = false;
        for (size_t n = 0; n < accepted.size(); ++n)
          if (PointInBox(cand, accepted_boxes[n].lo, accepted_boxes[n].hi,
                         dedup_eps))
            dup = true;
        if (!dup)
        {
          accepted.push_back(cand);
          accepted_boxes.push_back(b);
        }
        if (accepted.size() >= 2)
          break;                       // two distinct roots -> multiple
        continue;                      // b's only root is recorded
      }
    }
    else
    {
      // k == 0: inconclusive on the whole box.  If a local solve lands on
      // a point whose Jacobian is singular, this may be a singular
      // preimage; remember it, but keep subdividing because the box may
      // also contain one or more regular preimages (a near singular
      // candidate lying between two close regular roots must not mask the
      // MultiplePreimages verdict).
      ON_3dPoint sc;
      if (RootRefine(f, p, center, residual_tol, sc) &&
          PointInBox(sc, b.lo, b.hi, 1e-9))
      {
        const Mat3 Jc = f.JacobianAt(sc.x, sc.y, sc.z);
        double smax = 0.0, smin = 0.0;
        SingularValues(Jc, smax, smin);
        if (smax == 0.0 ||
            (smax > 0.0 && smin <= 1e-8 && smin <= 1e-10 * smax))
        {
          bool dup = false;
          for (size_t n = 0; n < singular_roots.size(); ++n)
            if (Norm(ON_3dVector(singular_roots[n].x - sc.x,
                                 singular_roots[n].y - sc.y,
                                 singular_roots[n].z - sc.z)) <= membership_eps)
              dup = true;
          if (!dup)
            singular_roots.push_back(sc);
          saw_singular = true;
        }
      }
    }

    if (b.depth >= max_depth || diag <= min_diag)
    {
      undetermined = true;
      continue;
    }

    const ON_3dPoint mid(0.5 * (b.lo.x + b.hi.x), 0.5 * (b.lo.y + b.hi.y),
                         0.5 * (b.lo.z + b.hi.z));
    const double xs[2] = { b.lo.x, mid.x }, xe[2] = { mid.x, b.hi.x };
    const double ys[2] = { b.lo.y, mid.y }, ye[2] = { mid.y, b.hi.y };
    const double zs[2] = { b.lo.z, mid.z }, ze[2] = { mid.z, b.hi.z };
    for (int i = 0; i < 2; ++i)
      for (int j = 0; j < 2; ++j)
        for (int l = 0; l < 2; ++l)
        {
          Box c;
          c.lo = ON_3dPoint(xs[i], ys[j], zs[l]);
          c.hi = ON_3dPoint(xe[i], ye[j], ze[l]);
          c.depth = b.depth + 1;
          stack.push_back(c);
        }
  }

  if (accepted.size() >= 2)
  {
    result.status = VStatus::MultiplePreimages;
    return result;
  }
  if (saw_singular)
  {
    result.status = accepted.empty() ? VStatus::Singular
                                     : VStatus::MultiplePreimages;
    return result;
  }
  if (undetermined)
  {
    result.status = VStatus::Undetermined;
    return result;
  }
  if (accepted.size() == 1)
  {
    result.status = VStatus::Success;
    result.q = accepted[0];
    return result;
  }
  result.status = VStatus::NoPreimage;
  return result;
}

// ---------------------------------------------------------------------------
// Mesh input validation
// ---------------------------------------------------------------------------

bool MeshPositions(const ON_Mesh& mesh, std::vector<ON_3dPoint>& pos)
{
  const int nv = mesh.VertexCount();
  if (nv < 3 || mesh.FaceCount() < 1)
    return false;
  pos.resize(nv);
  if (mesh.m_dV.UnsignedCount() == (unsigned int)nv)
  {
    for (int i = 0; i < nv; ++i)
      pos[i] = mesh.m_dV[i];
  }
  else if (mesh.m_V.UnsignedCount() == (unsigned int)nv)
  {
    for (int i = 0; i < nv; ++i)
      pos[i] = ON_3dPoint(mesh.m_V[i]);
  }
  else
  {
    return false;
  }
  for (int i = 0; i < nv; ++i)
    if (!FinitePoint(pos[i]))
      return false;

  for (int fi = 0; fi < mesh.FaceCount(); ++fi)
  {
    const ON_MeshFace& face = mesh.m_F[fi];
    if (face.vi[2] != face.vi[3])
      return false;
    for (int k = 0; k < 3; ++k)
      if (face.vi[k] < 0 || face.vi[k] >= nv)
        return false;
    if (face.vi[0] == face.vi[1] || face.vi[1] == face.vi[2] ||
        face.vi[0] == face.vi[2])
      return false;
    const ON_3dVector e1(pos[face.vi[1]].x - pos[face.vi[0]].x,
                         pos[face.vi[1]].y - pos[face.vi[0]].y,
                         pos[face.vi[1]].z - pos[face.vi[0]].z);
    const ON_3dVector e2(pos[face.vi[2]].x - pos[face.vi[0]].x,
                         pos[face.vi[2]].y - pos[face.vi[0]].y,
                         pos[face.vi[2]].z - pos[face.vi[0]].z);
    const double area2 = Norm(Cross(e1, e2));
    if (!Finite(area2) || !(area2 > 0.0))
      return false;
  }

  if (mesh.m_N.Count() != 0 && mesh.m_N.Count() != nv)
    return false;
  if (mesh.m_T.Count() != 0 && mesh.m_T.Count() != nv)
    return false;
  if (mesh.m_C.Count() != 0 && mesh.m_C.Count() != nv)
    return false;
  return true;
}

} // namespace

// ---------------------------------------------------------------------------
// ON_CurvedCageBinding
// ---------------------------------------------------------------------------

class ON_CurvedCageBinding::Impl
{
public:
  bool valid = false;

  Cage rest_raw;
  Cage rest_norm;
  ON_3dPoint norm_origin;
  double norm_scale = 1.0;

  ON_Mesh rest_mesh;
  bool has_normals = false;
  std::vector<ON_3dVector> rest_normals;

  std::vector<ON_3dPoint> q;
  std::vector<ON_3dVector> rdu, rdv, rdw;
};

ON_CurvedCageBinding::ON_CurvedCageBinding()
  : m_impl(new Impl)
{
}

ON_CurvedCageBinding::~ON_CurvedCageBinding()
{
  delete m_impl;
  m_impl = nullptr;
}

ON_CurvedCageBinding::ON_CurvedCageBinding(const ON_CurvedCageBinding& src)
  : m_impl(new Impl)
{
  if (src.m_impl)
    *m_impl = *src.m_impl;
}

ON_CurvedCageBinding& ON_CurvedCageBinding::operator=(const ON_CurvedCageBinding& src)
{
  if (this != &src)
  {
    Impl* copy = new Impl;
    if (src.m_impl)
      *copy = *src.m_impl;
    delete m_impl;
    m_impl = copy;
  }
  return *this;
}

ON_CurvedCageBinding::Status ON_CurvedCageBinding::Bind(
  const ON_BezierCage& rest_cage, const ON_Mesh& mesh, const Options& options)
{
  if (!(options.residual_tolerance > 0.0) ||
      !(options.parameter_tolerance > 0.0) ||
      !Finite(options.residual_tolerance) ||
      !Finite(options.parameter_tolerance) || options.max_boxes == 0)
    return Status::InvalidInput;

  Impl local;
  if (!local.rest_raw.Build(rest_cage))
    return Status::InvalidInput;

  // Normalised coordinates: centre of the rest control point box and the
  // longest edge of that box, clamped to the supported range.
  ON_3dPoint lo = local.rest_raw.cv[0];
  ON_3dPoint hi = local.rest_raw.cv[0];
  for (size_t n = 1; n < local.rest_raw.cv.size(); ++n)
  {
    const ON_3dPoint& p = local.rest_raw.cv[n];
    lo.x = std::min(lo.x, p.x); lo.y = std::min(lo.y, p.y); lo.z = std::min(lo.z, p.z);
    hi.x = std::max(hi.x, p.x); hi.y = std::max(hi.y, p.y); hi.z = std::max(hi.z, p.z);
  }
  const double longest =
    std::max(hi.x - lo.x, std::max(hi.y - lo.y, hi.z - lo.z));
  if (!Finite(longest) || !(longest > 0.0))
    return Status::InvalidInput;
  double scale = longest;
  if (scale < 1e-3) scale = 1e-3;
  if (scale > 1e3) scale = 1e3;
  local.norm_origin = ON_3dPoint(
    0.5 * (lo.x + hi.x), 0.5 * (lo.y + hi.y), 0.5 * (lo.z + hi.z));
  local.norm_scale = scale;

  for (int a = 0; a < 3; ++a)
  {
    local.rest_norm.order[a] = local.rest_raw.order[a];
    local.rest_norm.degree[a] = local.rest_raw.degree[a];
  }
  local.rest_norm.cv.resize(local.rest_raw.cv.size());
  for (size_t n = 0; n < local.rest_raw.cv.size(); ++n)
  {
    const ON_3dPoint& p = local.rest_raw.cv[n];
    local.rest_norm.cv[n] = ON_3dPoint(
      (p.x - local.norm_origin.x) / scale,
      (p.y - local.norm_origin.y) / scale,
      (p.z - local.norm_origin.z) / scale);
    if (!FinitePoint(local.rest_norm.cv[n]))
      return Status::InvalidInput;
  }
  local.rest_norm.BuildDerivative(0);
  local.rest_norm.BuildDerivative(1);
  local.rest_norm.BuildDerivative(2);

  std::vector<ON_3dPoint> pos;
  if (!MeshPositions(mesh, pos))
    return Status::InvalidInput;

  const int nv = (int)pos.size();
  local.has_normals = (mesh.m_N.Count() == nv);
  if (local.has_normals)
  {
    local.rest_normals.resize(nv);
    for (int i = 0; i < nv; ++i)
    {
      ON_3dVector n = ON_3dVector(mesh.m_N[i]);
      if (!FiniteVector(n) || !(Norm(n) > 0.0))
        return Status::InvalidInput;
      n.Unitize();
      local.rest_normals[i] = n;
    }
  }

  local.rest_mesh = mesh;
  local.rest_mesh.DestroyRuntimeCache(true);
  if (local.rest_mesh.m_dV.UnsignedCount() != (unsigned int)nv)
    local.rest_mesh.UpdateDoublePrecisionVertices();
  if (!local.rest_mesh.HasSynchronizedDoubleAndSinglePrecisionVertices())
    local.rest_mesh.UpdateSinglePrecisionVertices();

  local.q.resize(nv);
  local.rdu.resize(nv);
  local.rdv.resize(nv);
  local.rdw.resize(nv);

  Budget budget;
  budget.max_boxes = options.max_boxes;

  for (int i = 0; i < nv; ++i)
  {
    const ON_3dPoint pn(
      (pos[i].x - local.norm_origin.x) / scale,
      (pos[i].y - local.norm_origin.y) / scale,
      (pos[i].z - local.norm_origin.z) / scale);
    if (!FinitePoint(pn))
      return Status::InvalidInput;

    if (budget.Exhausted())
      return Status::Undetermined;

    const SolveResult sr = SolveVertex(local.rest_norm, pn,
      options.residual_tolerance, options.parameter_tolerance, budget);
    switch (sr.status)
    {
    case VStatus::Success: break;
    case VStatus::NoPreimage: return Status::NoPreimage;
    case VStatus::MultiplePreimages: return Status::MultiplePreimages;
    case VStatus::Singular: return Status::Singular;
    case VStatus::Undetermined:
    default: return Status::Undetermined;
    }

    local.q[i] = sr.q;
    ON_3dPoint v;
    ON_3dVector du, dv, dw;
    local.rest_raw.Evaluate(sr.q.x, sr.q.y, sr.q.z, v, du, dv, dw);
    if (!FiniteVector(du) || !FiniteVector(dv) || !FiniteVector(dw))
      return Status::Undetermined;
    local.rdu[i] = du;
    local.rdv[i] = dv;
    local.rdw[i] = dw;
  }

  local.valid = true;
  *m_impl = local;
  return Status::Success;
}

bool ON_CurvedCageBinding::Parameter(int vertex_index, ON_3dPoint& q) const
{
  if (nullptr == m_impl || !m_impl->valid)
    return false;
  if (vertex_index < 0 || vertex_index >= (int)m_impl->q.size())
    return false;
  q = m_impl->q[vertex_index];
  return true;
}

bool ON_CurvedCageBinding::Apply(
  const ON_BezierCage& target_cage, ON_Mesh& output) const
{
  if (nullptr == m_impl || !m_impl->valid)
    return false;

  Cage target;
  if (!target.Build(target_cage))
    return false;
  if (target.order[0] != m_impl->rest_raw.order[0] ||
      target.order[1] != m_impl->rest_raw.order[1] ||
      target.order[2] != m_impl->rest_raw.order[2])
    return false;

  const int nv = (int)m_impl->q.size();
  ON_Mesh tmp = m_impl->rest_mesh;
  if (tmp.m_dV.UnsignedCount() != (unsigned int)nv)
    tmp.UpdateDoublePrecisionVertices();
  if (tmp.m_dV.UnsignedCount() != (unsigned int)nv)
    return false;

  if (m_impl->has_normals)
  {
    if (tmp.m_N.Count() != nv)
      return false;
  }
  else
  {
    tmp.m_N.Destroy();
  }

  for (int i = 0; i < nv; ++i)
  {
    const ON_3dPoint& q = m_impl->q[i];
    ON_3dPoint out;
    ON_3dVector tdu, tdv, tdw;
    target.Evaluate(q.x, q.y, q.z, out, tdu, tdv, tdw);
    if (!FinitePoint(out) || !FiniteVector(tdu) || !FiniteVector(tdv) ||
        !FiniteVector(tdw))
      return false;

    const Mat3 Jt = Mat3::Columns(tdu, tdv, tdw);
    const Mat3 Jr = Mat3::Columns(m_impl->rdu[i], m_impl->rdv[i], m_impl->rdw[i]);
    if (Jr.Det() == 0.0 || !Finite(Jr.Det()))
      return false;
    const Mat3 J = Jt.Mul(Jr.Inverse());
    double smax = 0.0, smin = 0.0;
    SingularValues(J, smax, smin);
    if (!Finite(smax) || !Finite(smin))
      return false;
    if (smax == 0.0 || smin <= 1e-12 * std::max(1.0, smax))
      return false;

    tmp.m_dV[i] = out;

    if (m_impl->has_normals)
    {
      const ON_3dVector nrest = m_impl->rest_normals[i];
      const ON_3dVector nnew = J.Cofactor().MulVec(nrest);
      const double len = Norm(nnew);
      if (!FiniteVector(nnew) || !Finite(len) || !(len > 0.0))
        return false;
      const ON_3dVector unit = nnew / len;
      tmp.m_N[i] = ON_3fVector((float)unit.x, (float)unit.y, (float)unit.z);
    }
  }

  tmp.UpdateSinglePrecisionVertices();
  tmp.ComputeFaceNormals();
  tmp.DestroyTree(true);
  tmp.DestroyTopology();
  tmp.InvalidateBoundingBoxes();

  output = tmp;
  return true;
}
