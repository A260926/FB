//
// Copyright (c) 1993-2026 Robert McNeel & Associates. All rights reserved.
// OpenNURBS, Rhinoceros, and Rhino3D are registered trademarks of Robert
// McNeel & Associates.
//
// THIS SOFTWARE IS PROVIDED "AS IS" WITHOUT EXPRESS OR IMPLIED WARRANTY.
// ALL IMPLIED WARRANTIES OF FITNESS FOR ANY PARTICULAR PURPOSE AND OF
// MERCHANTABILITY ARE HEREBY DISCLAIMED.
//
////////////////////////////////////////////////////////////////

#include "opennurbs_curvedcage.h"

#include <cmath>
#include <memory>
#include <vector>
#include <array>
#include <algorithm>
#include <limits>

//
// Implementation notes
// --------------------
// The rest cage is a non-rational tensor product Bezier volume
//   F(q) = sum_{i,j,k} C_ijk B_i^du(u) B_j^dv(v) B_k^dw(w), q in [0,1]^3,
// i.e. a vector of degree (du,dv,dw) Bernstein polynomials.  All
// certification runs in normalized coordinates x/S where S is the
// longest edge of the rest control point bounding box, keeping every
// polynomial coefficient inside the finite supported envelope.
//
// Whole-domain root certification uses conservative interval
// arithmetic.  Every sub-box of the cube is bounded with inclusion
// monotonic interval evaluation of F(q)-p and its Jacobian.  Boxes
// whose image interval cannot contain p are discarded; every other
// box is bisected along its widest axis.  Once the Jacobian bounds
// prove invertibility throughout a box, a Krawczyk (Newton/Moore)
// contraction either certifies the box root-free or certifies exactly
// one non-singular root inside it.  Roots rediscovered in adjacent
// boxes are merged, so a shared root is never counted twice.  If the
// work budget runs out before every surviving box is settled, the
// result is Undetermined: local convergence alone is never accepted
// as evidence of global uniqueness or of absence of roots.
//

namespace {

// ---------------------------------------------------------------------
// Interval arithmetic.  Directed rounding is not required: every
// operation is widened by a small multiple of machine epsilon so the
// computed interval always contains the exact range at the magnitudes
// encountered in the supported numerical envelope.
// ---------------------------------------------------------------------
struct Interval
{
  double lo = 0.0;
  double hi = 0.0;

  Interval() = default;
  Interval(double a, double b) : lo(a), hi(b) { if (b < a) { lo = b; hi = a; } }

  bool IsFinite() const { return std::isfinite(lo) && std::isfinite(hi); }
  double Width() const { return hi - lo; }
  double Mid() const { return 0.5 * (lo + hi); }
  bool ContainsZero() const { return lo <= 0.0 && hi >= 0.0; }
};

inline Interval Widen(double lo, double hi)
{
  const double mag = std::max(std::fabs(lo), std::fabs(hi));
  const double pad = 4.0 * std::numeric_limits<double>::epsilon() * (mag + 1.0);
  return Interval(lo - pad, hi + pad);
}

inline Interval operator+(const Interval& a, const Interval& b)
{ return Widen(a.lo + b.lo, a.hi + b.hi); }

inline Interval operator-(const Interval& a, const Interval& b)
{ return Widen(a.lo - b.hi, a.hi - b.lo); }

inline Interval operator-(const Interval& a)
{ return Interval(-a.hi, -a.lo); }

inline Interval operator*(const Interval& a, const Interval& b)
{
  const double p1 = a.lo * b.lo, p2 = a.lo * b.hi;
  const double p3 = a.hi * b.lo, p4 = a.hi * b.hi;
  return Widen(std::min(std::min(p1, p2), std::min(p3, p4)),
               std::max(std::max(p1, p2), std::max(p3, p4)));
}

// ---------------------------------------------------------------------
// Tensor product polynomial in Bernstein form on [0,1]^3.
// Each output component stores (du+1)(dv+1)(dw+1) normalized control
// values with index k + nw*(j + nv*i).  Partial derivatives are stored
// as Bernstein polynomials with one degree dropped on the diff axis.
// ---------------------------------------------------------------------
class BernsteinVolume
{
public:
  int du = 0, dv = 0, dw = 0;
  int nu = 0, nv = 0, nw = 0;
  std::array<std::vector<double>, 3> c;                       // components
  std::array<std::array<std::vector<double>, 3>, 3> d;        // [axis][comp]

  void Allocate(int u, int v, int w)
  {
    du = u - 1; dv = v - 1; dw = w - 1;
    nu = u; nv = v; nw = w;
    const size_t n = (size_t)u * v * w;
    for (int r = 0; r < 3; ++r) c[r].assign(n, 0.0);
    BuildDerivatives();
  }

  size_t Idx(int i, int j, int k) const
  { return (size_t)k + (size_t)nw * ((size_t)j + (size_t)nv * i); }

  static double Bernstein(int deg, int i, double t)
  {
    double b[4] = { 1.0, 0.0, 0.0, 0.0 };
    const double u = 1.0 - t;
    for (int q = 1; q <= deg; ++q)
    {
      for (int r = q; r >= 1; --r)
        b[r] = t * b[r - 1] + u * b[r];
      b[0] *= u;
    }
    return b[i];
  }

  void BuildDerivatives()
  {
    for (int axis = 0; axis < 3; ++axis)
    {
      const int ou = (axis == 0) ? nu - 1 : nu;
      const int ov = (axis == 1) ? nv - 1 : nv;
      const int ow = (axis == 2) ? nw - 1 : nw;
      const int deg = (axis == 0) ? du : (axis == 1 ? dv : dw);
      for (int r = 0; r < 3; ++r)
      {
        d[axis][r].assign((size_t)ou * ov * ow, 0.0);
        const std::vector<double>& src = c[r];
        std::vector<double>& out = d[axis][r];
        for (int i = 0; i < ou; ++i)
          for (int j = 0; j < ov; ++j)
            for (int k = 0; k < ow; ++k)
            {
              double val;
              if (axis == 0)
                val = (double)deg *
                  (src[(size_t)(i + 1) * nv * nw + (size_t)j * nw + k]
                 - src[(size_t)i       * nv * nw + (size_t)j * nw + k]);
              else if (axis == 1)
                val = (double)deg *
                  (src[(size_t)i * nv * nw + (size_t)(j + 1) * nw + k]
                 - src[(size_t)i * nv * nw + (size_t)j       * nw + k]);
              else
                val = (double)deg *
                  (src[(size_t)i * nv * nw + (size_t)j * nw + (k + 1)]
                 - src[(size_t)i * nv * nw + (size_t)j * nw + k]);
              out[(size_t)k + (size_t)ow * ((size_t)j + (size_t)ov * i)] = val;
            }
      }
    }
  }

  static double EvalPoly(const std::vector<double>& a,
                         int ou, int ov, int ow,
                         double u, double v, double w)
  {
    double bu[4], bv[4], bw[4];
    for (int i = 0; i < ou; ++i) bu[i] = Bernstein(ou - 1, i, u);
    for (int j = 0; j < ov; ++j) bv[j] = Bernstein(ov - 1, j, v);
    for (int k = 0; k < ow; ++k) bw[k] = Bernstein(ow - 1, k, w);
    double s = 0.0;
    for (int i = 0; i < ou; ++i)
      for (int j = 0; j < ov; ++j)
      {
        const double row = bu[i] * bv[j];
        const size_t base = (size_t)ow * ((size_t)j + (size_t)ov * i);
        for (int k = 0; k < ow; ++k)
          s += row * bw[k] * a[base + k];
      }
    return s;
  }

  // Inclusive range of one Bernstein basis function over t.
  static Interval BernsteinRange(int deg, int i, const Interval& t)
  {
    Interval b[4];
    for (int r = 0; r <= deg; ++r) b[r] = Interval(0.0, 0.0);
    b[0] = Interval(1.0, 1.0);
    const Interval u = Interval(1.0, 1.0) - t;
    for (int q = 1; q <= deg; ++q)
    {
      for (int r = q; r >= 1; --r)
        b[r] = t * b[r - 1] + u * b[r];
      b[0] = u * b[0];
    }
    return b[i];
  }

  static Interval RangePoly(const std::vector<double>& a,
                            int ou, int ov, int ow,
                            const Interval& u,
                            const Interval& v,
                            const Interval& w)
  {
    Interval bu[4], bv[4], bw[4];
    for (int i = 0; i < ou; ++i) bu[i] = BernsteinRange(ou - 1, i, u);
    for (int j = 0; j < ov; ++j) bv[j] = BernsteinRange(ov - 1, j, v);
    for (int k = 0; k < ow; ++k) bw[k] = BernsteinRange(ow - 1, k, w);
    Interval total(0.0, 0.0);
    for (int i = 0; i < ou; ++i)
      for (int j = 0; j < ov; ++j)
      {
        const Interval row = bu[i] * bv[j];
        const size_t base = (size_t)ow * ((size_t)j + (size_t)ov * i);
        for (int k = 0; k < ow; ++k)
        {
          const Interval coef(a[base + k], a[base + k]);
          total = total + row * bw[k] * coef;
        }
      }
    return total;
  }

  ON_3dPoint Evaluate(const ON_3dPoint& q) const
  {
    return ON_3dPoint(EvalPoly(c[0], nu, nv, nw, q.x, q.y, q.z),
                      EvalPoly(c[1], nu, nv, nw, q.x, q.y, q.z),
                      EvalPoly(c[2], nu, nv, nw, q.x, q.y, q.z));
  }

  // Jacobian J[component][axis] at q (normalized coordinates).
  void Jacobian(const ON_3dPoint& q, double J[3][3]) const
  {
    for (int axis = 0; axis < 3; ++axis)
    {
      const int ou = (axis == 0) ? nu - 1 : nu;
      const int ov = (axis == 1) ? nv - 1 : nv;
      const int ow = (axis == 2) ? nw - 1 : nw;
      for (int r = 0; r < 3; ++r)
        J[r][axis] = EvalPoly(d[axis][r], ou, ov, ow, q.x, q.y, q.z);
    }
  }

  // Inclusive component ranges of F(q)-p and of the Jacobian on box.
  void BoxRanges(const Interval box[3], const double pn[3],
                 Interval frange[3], Interval jrange[3][3]) const
  {
    for (int r = 0; r < 3; ++r)
    {
      const Interval g = RangePoly(c[r], nu, nv, nw, box[0], box[1], box[2]);
      frange[r] = g - Interval(pn[r], pn[r]);
    }
    for (int axis = 0; axis < 3; ++axis)
    {
      const int ou = (axis == 0) ? nu - 1 : nu;
      const int ov = (axis == 1) ? nv - 1 : nv;
      const int ow = (axis == 2) ? nw - 1 : nw;
      for (int r = 0; r < 3; ++r)
        jrange[r][axis] =
          RangePoly(d[axis][r], ou, ov, ow, box[0], box[1], box[2]);
    }
  }
};

// ---------------------------------------------------------------------
// Small dense 3x3 linear algebra, no external dependencies.
// ---------------------------------------------------------------------
double MatDet(const double A[3][3])
{
  return A[0][0] * (A[1][1] * A[2][2] - A[1][2] * A[2][1])
       - A[0][1] * (A[1][0] * A[2][2] - A[1][2] * A[2][0])
       + A[0][2] * (A[1][0] * A[2][1] - A[1][1] * A[2][0]);
}

bool MatInverse(const double A[3][3], double Ainv[3][3])
{
  const double det = MatDet(A);
  if (!std::isfinite(det) || std::fabs(det) < 1e-300)
    return false;
  const double inv = 1.0 / det;
  double B[3][3];
  B[0][0] = (A[1][1] * A[2][2] - A[1][2] * A[2][1]) * inv;
  B[0][1] = (A[0][2] * A[2][1] - A[0][1] * A[2][2]) * inv;
  B[0][2] = (A[0][1] * A[1][2] - A[0][2] * A[1][1]) * inv;
  B[1][0] = (A[1][2] * A[2][0] - A[1][0] * A[2][2]) * inv;
  B[1][1] = (A[0][0] * A[2][2] - A[0][2] * A[2][0]) * inv;
  B[1][2] = (A[0][2] * A[1][0] - A[0][0] * A[1][2]) * inv;
  B[2][0] = (A[1][0] * A[2][1] - A[1][1] * A[2][0]) * inv;
  B[2][1] = (A[0][1] * A[2][0] - A[0][0] * A[2][1]) * inv;
  B[2][2] = (A[0][0] * A[1][1] - A[0][1] * A[1][0]) * inv;
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j)
    {
      if (!std::isfinite(B[i][j])) return false;
      Ainv[i][j] = B[i][j];
    }
  return true;
}

void MatMul(const double A[3][3], const double B[3][3], double C[3][3])
{
  double T[3][3];
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j)
    {
      double s = 0.0;
      for (int k = 0; k < 3; ++k) s += A[i][k] * B[k][j];
      T[i][j] = s;
    }
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j) C[i][j] = T[i][j];
}

// Smallest/largest singular value of a 3x3 matrix via a Jacobi
// eigendecomposition of A^T A.
void SingularInfo(const double A[3][3],
                  double& smin, double& smax, double& cond)
{
  double ata[3][3];
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j)
    {
      double s = 0.0;
      for (int k = 0; k < 3; ++k) s += A[k][i] * A[k][j];
      ata[i][j] = s;
    }
  for (int sweep = 0; sweep < 30; ++sweep)
  {
    const double off = std::fabs(ata[0][1]) + std::fabs(ata[0][2])
                     + std::fabs(ata[1][2]);
    if (off <= 1e-300) break;
    for (int p = 0; p < 3; ++p)
      for (int q = p + 1; q < 3; ++q)
      {
        const double apq = ata[p][q];
        if (std::fabs(apq) <= 1e-300) continue;
        const double app = ata[p][p], aqq = ata[q][q];
        const double tau = (aqq - app) / (2.0 * apq);
        const double t = (tau >= 0.0)
          ? 1.0 / (tau + std::sqrt(1.0 + tau * tau))
          : -1.0 / (-tau + std::sqrt(1.0 + tau * tau));
        const double c = 1.0 / std::sqrt(1.0 + t * t);
        const double s = t * c;
        ata[p][p] = app - t * apq;
        ata[q][q] = aqq + t * apq;
        ata[p][q] = ata[q][p] = 0.0;
        for (int r = 0; r < 3; ++r)
          if (r != p && r != q)
          {
            const double arp = ata[r][p], arq = ata[r][q];
            ata[r][p] = ata[p][r] = c * arp - s * arq;
            ata[r][q] = ata[q][r] = s * arp + c * arq;
          }
      }
  }
  const double e0 = std::max(0.0, ata[0][0]);
  const double e1 = std::max(0.0, ata[1][1]);
  const double e2 = std::max(0.0, ata[2][2]);
  const double lmin = std::min(std::min(e0, e1), e2);
  const double lmax = std::max(std::max(e0, e1), e2);
  smin = std::sqrt(lmin);
  smax = std::sqrt(lmax);
  cond = (smin > 0.0) ? smax / smin
                      : std::numeric_limits<double>::infinity();
}

// Cofactor matrix cof(J) with det(J) J^{-T} = cof(J), computed
// directly so it stays defined for nearly singular J.
void CofactorMatrix(const double J[3][3], double C[3][3])
{
  C[0][0] = J[1][1] * J[2][2] - J[1][2] * J[2][1];
  C[0][1] = J[1][2] * J[2][0] - J[1][0] * J[2][2];
  C[0][2] = J[1][0] * J[2][1] - J[1][1] * J[2][0];
  C[1][0] = J[0][2] * J[2][1] - J[0][1] * J[2][2];
  C[1][1] = J[0][0] * J[2][2] - J[0][2] * J[2][0];
  C[1][2] = J[0][1] * J[2][0] - J[0][0] * J[2][1];
  C[2][0] = J[0][1] * J[1][2] - J[0][2] * J[1][1];
  C[2][1] = J[0][2] * J[1][0] - J[0][0] * J[1][2];
  C[2][2] = J[0][0] * J[1][1] - J[0][1] * J[1][0];
}

// ---------------------------------------------------------------------
// Certifying inverse search for F(q) = p over the whole unit cube.
// ---------------------------------------------------------------------
struct SearchBox
{
  Interval t[3];
};

struct RootCert
{
  ON_3dPoint q;
  double residual = 0.0;      // normalized |F(q)-p|
  bool singular = false;      // terminal singular-preimage candidate
  Interval cert_box[3];       // certified neighborhood of q
};

enum class RootVerdict
{
  Unique,
  None,
  Multiple,
  SingularOnly,
  Undetermined
};

// Krawczyk contraction outcome.
enum class KrawczykResult
{
  Disjoint,      // K misses the box: the box is root-free
  Unique,        // K strictly inside the box: exactly one root
  Contained,     // K is inside the box but not strictly
  Escapes        // K reaches outside the box
};

struct InverseSearch
{
  const BernsteinVolume& F;
  const double target[3];
  unsigned long long budget;
  unsigned long long used = 0;
  const double res_tol;
  const double par_tol;

  InverseSearch(const BernsteinVolume& f, const double p[3],
                unsigned long long max_boxes, double rtol, double ptol)
    : F(f), target{p[0], p[1], p[2]}, budget(max_boxes),
      res_tol(rtol), par_tol(ptol) {}

  // Sufficient test that J is invertible throughout the box: with Jm
  // the midpoint matrix, every component of Jm^{-1}(J - Jm) must be
  // bounded strictly inside (-1,1) (then Jm^{-1}J cannot be singular).
  bool JacobianInvertible(const Interval jr[3][3]) const
  {
    double Jm[3][3];
    for (int i = 0; i < 3; ++i)
      for (int j = 0; j < 3; ++j)
        Jm[i][j] = 0.5 * (jr[i][j].lo + jr[i][j].hi);
    double Jminv[3][3];
    if (!MatInverse(Jm, Jminv))
      return false;
    for (int i = 0; i < 3; ++i)
      for (int j = 0; j < 3; ++j)
      {
        double lo = 0.0, hi = 0.0;
        for (int k = 0; k < 3; ++k)
        {
          const Interval d(jr[k][j].lo - Jm[k][j],
                           jr[k][j].hi - Jm[k][j]);
          lo += Jminv[i][k] * d.lo;
          hi += Jminv[i][k] * d.hi;
        }
        if (!(std::max(std::fabs(lo), std::fabs(hi)) < 0.9))
          return false;
      }
    return true;
  }

  // Krawczyk contraction of g(q)=F(q)-p on box.
  KrawczykResult Krawczyk(const SearchBox& box,
                          const Interval jr[3][3],
                          Interval Kout[3]) const
  {
    double Jm[3][3];
    for (int i = 0; i < 3; ++i)
      for (int j = 0; j < 3; ++j)
        Jm[i][j] = 0.5 * (jr[i][j].lo + jr[i][j].hi);
    double Y[3][3];
    if (!MatInverse(Jm, Y))
      return KrawczykResult::Escapes;
    const ON_3dPoint m(box.t[0].Mid(), box.t[1].Mid(), box.t[2].Mid());
    const ON_3dPoint fm = F.Evaluate(m);
    double gm[3];
    for (int r = 0; r < 3; ++r) gm[r] = fm[r] - target[r];

    // Interval matrix E = I - Y*J(box), E[i][k] = delta_ik -
    // sum_q Y[i][q] * J[q][k].
    Interval E[3][3];
    for (int i = 0; i < 3; ++i)
      for (int k = 0; k < 3; ++k)
      {
        double elo = (i == k) ? 1.0 : 0.0;
        double ehi = elo;
        for (int q = 0; q < 3; ++q)
        {
          const Interval yc(Y[i][q], Y[i][q]);
          const Interval prod = yc * jr[q][k];
          elo -= prod.hi;
          ehi -= prod.lo;
        }
        E[i][k] = Widen(elo, ehi);
      }

    // K = m - Y*g(m) + E*(box-m), with box_k-m_k = [-rad_k, rad_k].
    for (int i = 0; i < 3; ++i)
    {
      double yg = 0.0;
      for (int k = 0; k < 3; ++k) yg += Y[i][k] * gm[k];
      double klo = m[i] - yg;
      double khi = klo;
      for (int k = 0; k < 3; ++k)
      {
        const double rad = 0.5 * box.t[k].Width();
        const double mag = std::max(std::fabs(E[i][k].lo),
                                    std::fabs(E[i][k].hi));
        klo -= mag * rad;
        khi += mag * rad;
      }
      Kout[i] = Widen(klo, khi);
    }

    for (int i = 0; i < 3; ++i)
      if (Kout[i].hi < box.t[i].lo || Kout[i].lo > box.t[i].hi)
        return KrawczykResult::Disjoint;  // no root in box
    bool inside = true;
    bool strict = true;
    for (int i = 0; i < 3; ++i)
    {
      if (Kout[i].lo < box.t[i].lo || Kout[i].hi > box.t[i].hi)
        inside = false;
      if (!(Kout[i].lo > box.t[i].lo && Kout[i].hi < box.t[i].hi))
        strict = false;
    }
    if (inside && strict)
      return KrawczykResult::Unique;
    if (inside)
      return KrawczykResult::Contained;
    return KrawczykResult::Escapes;
  }

  // Sufficient test that a 2x2 interval matrix is invertible on a box.
  bool Interval2x2Invertible(const Interval M[2][2]) const
  {
    double m[2][2];
    for (int i = 0; i < 2; ++i)
      for (int j = 0; j < 2; ++j)
        m[i][j] = 0.5 * (M[i][j].lo + M[i][j].hi);
    const double det = m[0][0] * m[1][1] - m[0][1] * m[1][0];
    if (!std::isfinite(det) || std::fabs(det) < 1e-300)
      return false;
    const double inv[2][2] = {
      { m[1][1] / det, -m[0][1] / det },
      { -m[1][0] / det, m[0][0] / det }
    };
    for (int i = 0; i < 2; ++i)
      for (int j = 0; j < 2; ++j)
      {
        double lo = 0.0, hi = 0.0;
        for (int k = 0; k < 2; ++k)
          lo += inv[i][k] * (M[k][j].lo - m[k][j]),
          hi += inv[i][k] * (M[k][j].hi - m[k][j]);
        if (!(std::max(std::fabs(lo), std::fabs(hi)) < 0.9))
          return false;
      }
    return true;
  }

  // Certify a singular preimage inside a small box whose Jacobian is
  // provably non-invertible.  A guaranteed-invertible 2x2 Jacobian
  // block eliminates two parameter axes with a rigorous Krawczyk
  // contraction; the remaining parameter axis is settled with
  // conservative interval subdivision using the exact polynomial
  // image enclosure.
  // Returns 1: singular root certified (filled into root);
  //         0: box certified root-free;
  //        -1: no certified statement.
  int CertifySingular(const SearchBox& box, RootCert& root)
  {
    Interval fr0[3], jr0[3][3];
    F.BoxRanges(box.t, target, fr0, jr0);
    for (int r = 0; r < 3; ++r)
      if (!fr0[r].ContainsZero())
        return 0;  // box image misses the target: root-free
    double Jm0[3][3];
    for (int i = 0; i < 3; ++i)
      for (int j = 0; j < 3; ++j)
        Jm0[i][j] = 0.5 * (jr0[i][j].lo + jr0[i][j].hi);
    double smin0, smax0, cond0;
    SingularInfo(Jm0, smin0, smax0, cond0);
    if (!std::isfinite(smin0) || smin0 >= 1e-4)
      return -1;  // not provably singular enough; stay conservative

    const int rps[3][2] = { {0,1}, {0,2}, {1,2} };
    const int cps[3][2] = { {0,1}, {0,2}, {1,2} };
    int rpair[2] = { -1, -1 }, cpair[2] = { -1, -1 };
    bool found = false;
    for (int ri = 0; ri < 3 && !found; ++ri)
      for (int ci = 0; ci < 3; ++ci)
      {
        Interval M[2][2] = {
          { jr0[rps[ri][0]][cps[ci][0]], jr0[rps[ri][0]][cps[ci][1]] },
          { jr0[rps[ri][1]][cps[ci][0]], jr0[rps[ri][1]][cps[ci][1]] }
        };
        if (Interval2x2Invertible(M))
        {
          rpair[0] = rps[ri][0]; rpair[1] = rps[ri][1];
          cpair[0] = cps[ci][0]; cpair[1] = cps[ci][1];
          found = true;
          break;
        }
      }
    if (!found)
      return -1;
    const int free_axis = 3 - cpair[0] - cpair[1];

    struct Piece { Interval t; Interval solved[2]; };
    std::vector<Piece> pending;
    pending.push_back({ box.t[free_axis],
                        { box.t[cpair[0]], box.t[cpair[1]] } });
    bool surviving = false;
    Piece kept = pending.front();
    while (!pending.empty())
    {
      Piece piece = pending.back();
      pending.pop_back();
      if (++used > budget)
        return -1;

      SearchBox X = box;
      X.t[free_axis] = piece.t;
      X.t[cpair[0]] = piece.solved[0];
      X.t[cpair[1]] = piece.solved[1];

      Interval fr[3], jr[3][3];
      F.BoxRanges(X.t, target, fr, jr);
      bool excluded = false;
      for (int r = 0; r < 3; ++r)
        if (!fr[r].ContainsZero()) excluded = true;
      if (excluded)
        continue;  // certified no solution over this piece
      if (JacobianInvertible(jr))
        return -1;  // regular behavior: abandon the singular route

      // Rigorous Krawczyk contraction of the two solved rows.
      double mm[3][3];
      for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
          mm[i][j] = 0.5 * (jr[i][j].lo + jr[i][j].hi);
      double Y[2][2];
      {
        const double det =
          mm[rpair[0]][cpair[0]] * mm[rpair[1]][cpair[1]]
          - mm[rpair[0]][cpair[1]] * mm[rpair[1]][cpair[0]];
        if (!std::isfinite(det) || std::fabs(det) < 1e-300)
          return -1;
        Y[0][0] = mm[rpair[1]][cpair[1]] / det;
        Y[0][1] = -mm[rpair[0]][cpair[1]] / det;
        Y[1][0] = -mm[rpair[1]][cpair[0]] / det;
        Y[1][1] = mm[rpair[0]][cpair[0]] / det;
      }
      const ON_3dPoint mpt(X.t[0].Mid(), X.t[1].Mid(), X.t[2].Mid());
      const ON_3dPoint fm = F.Evaluate(mpt);
      Interval E[2][2];
      for (int a = 0; a < 2; ++a)
        for (int b = 0; b < 2; ++b)
        {
          double elo = (a == b) ? 1.0 : 0.0;
          double ehi = elo;
          for (int s = 0; s < 2; ++s)
          {
            const Interval prod =
              Interval(Y[a][s], Y[a][s]) * jr[rpair[s]][cpair[b]];
            elo -= prod.hi;
            ehi -= prod.lo;
          }
          E[a][b] = Widen(elo, ehi);
        }
      Interval N[2];
      for (int a = 0; a < 2; ++a)
      {
        double fg = 0.0;
        for (int s = 0; s < 2; ++s)
          fg += Y[a][s] * (fm[rpair[s]] - target[rpair[s]]);
        double lo = mpt[cpair[a]] - fg;
        double hi = lo;
        // E * (X_c - m_c)
        for (int b = 0; b < 2; ++b)
        {
          const double rad = 0.5 * X.t[cpair[b]].Width();
          const double mag = std::max(std::fabs(E[a][b].lo),
                                      std::fabs(E[a][b].hi));
          lo -= mag * rad;
          hi += mag * rad;
        }
        // -Y * J_r,free * (T - t_mid)
        const double trad = 0.5 * piece.t.Width();
        double coupling = 0.0;
        for (int s = 0; s < 2; ++s)
        {
          const Interval jf = jr[rpair[s]][free_axis];
          const double jmag =
            std::max(std::fabs(jf.lo), std::fabs(jf.hi));
          coupling += std::fabs(Y[a][s]) * jmag * trad;
        }
        N[a] = Widen(lo - coupling, hi + coupling);
      }
      Interval next_solved[2];
      bool empty_piece = false;
      for (int a = 0; a < 2; ++a)
      {
        const double lo = std::max(piece.solved[a].lo, N[a].lo);
        const double hi = std::min(piece.solved[a].hi, N[a].hi);
        if (!(hi > lo)) { empty_piece = true; break; }
        next_solved[a] = Interval(lo, hi);
      }
      if (empty_piece)
        continue;  // contracted region empty: piece is root-free
      piece.solved[0] = next_solved[0];
      piece.solved[1] = next_solved[1];

      if (piece.t.Width() <= par_tol * 0.5)
      {
        double Jmm[3][3];
        for (int i = 0; i < 3; ++i)
          for (int j = 0; j < 3; ++j)
            Jmm[i][j] = 0.5 * (jr[i][j].lo + jr[i][j].hi);
        double smin, smax, cond;
        SingularInfo(Jmm, smin, smax, cond);
        if (!std::isfinite(smin) || smin >= 1e-4)
          return -1;
        surviving = true;
        kept = piece;
        break;
      }
      const double mid = piece.t.Mid();
      Piece right = piece, left = piece;
      right.t = Interval(mid, piece.t.hi);
      left.t = Interval(piece.t.lo, mid);
      pending.push_back(right);
      pending.push_back(left);
    }
    if (!surviving)
      return 0;

    ON_3dPoint q(0.0, 0.0, 0.0);
    q[free_axis] = kept.t.Mid();
    q[cpair[0]] = kept.solved[0].Mid();
    q[cpair[1]] = kept.solved[1].Mid();
    const ON_3dPoint fv = F.Evaluate(q);
    double res2 = 0.0;
    for (int r = 0; r < 3; ++r)
      res2 += (fv[r] - target[r]) * (fv[r] - target[r]);
    const double res = std::sqrt(res2);
    if (res > res_tol * 1e3)
      return -1;
    root.q = q;
    root.residual = res;
    root.singular = true;
    const double rad = std::max(1e-11, par_tol * 0.5);
    for (int i = 0; i < 3; ++i)
    {
      double lo = q[i] - rad, hi = q[i] + rad;
      if (lo < 0.0) lo = 0.0;
      if (hi > 1.0) hi = 1.0;
      root.cert_box[i] = Interval(lo, hi);
    }
    return 1;
  }

  // Guarded Newton refinement followed by an interval uniqueness
  // certificate on a tight neighborhood of the limit point.  Sets
  // root.singular when the limit neighborhood is resolved down to
  // machine scale but the Jacobian stays non-invertible; returns false
  // only when no certified statement is available.
  bool CertifyRoot(const SearchBox& region, RootCert& root)
  {
    ON_3dPoint q(region.t[0].Mid(), region.t[1].Mid(), region.t[2].Mid());
    double best_res = std::numeric_limits<double>::infinity();
    ON_3dPoint best_q = q;
    for (int iter = 0; iter < 60; ++iter)
    {
      const ON_3dPoint fv = F.Evaluate(q);
      double g[3];
      for (int r = 0; r < 3; ++r) g[r] = fv[r] - target[r];
      const double res = std::sqrt(g[0] * g[0] + g[1] * g[1] + g[2] * g[2]);
      if (res < best_res) { best_res = res; best_q = q; }
      if (res < res_tol * 0.1) break;
      double J[3][3];
      F.Jacobian(q, J);
      double Jinv[3][3];
      if (!MatInverse(J, Jinv))
        break;
      double step[3];
      for (int i = 0; i < 3; ++i)
      {
        double s = 0.0;
        for (int k = 0; k < 3; ++k) s += Jinv[i][k] * g[k];
        step[i] = s;
      }
      ON_3dPoint nq(q.x - step[0], q.y - step[1], q.z - step[2]);
      double move = 0.0;
      for (int i = 0; i < 3; ++i)
      {
        if (nq[i] < region.t[i].lo) nq[i] = region.t[i].lo;
        if (nq[i] > region.t[i].hi) nq[i] = region.t[i].hi;
        move += (nq[i] - q[i]) * (nq[i] - q[i]);
      }
      q = nq;
      if (std::sqrt(move) < 1e-13) break;
    }
    root.q = best_q;
    root.residual = best_res;

    // Widen until the uniqueness certificate succeeds; stop once the
    // neighborhood would exceed parameter tolerance.
    double rad = std::max(1e-11, par_tol * 0.25);
    for (int attempt = 0; attempt < 8; ++attempt)
    {
      SearchBox nb;
      for (int i = 0; i < 3; ++i)
      {
        double lo = best_q[i] - rad, hi = best_q[i] + rad;
        if (lo < 0.0) lo = 0.0;
        if (hi > 1.0) hi = 1.0;
        nb.t[i] = Interval(lo, hi);
      }
      Interval fr[3], jr[3][3];
      F.BoxRanges(nb.t, target, fr, jr);
      bool finite = true;
      for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
          if (!jr[i][j].IsFinite()) finite = false;
      if (!finite) return false;
      Interval K[3];
      const KrawczykResult kr = Krawczyk(nb, jr, K);
      if (kr == KrawczykResult::Unique)
      {
        root.singular = false;
        for (int i = 0; i < 3; ++i) root.cert_box[i] = nb.t[i];
        return true;
      }
      if (kr == KrawczykResult::Disjoint)
        return false;  // Newton limit not a certified root
      if (kr == KrawczykResult::Contained)
      {
        // Use the contracted interval itself as the certified box:
        // K inside the neighborhood and K nonempty contains the root;
        // uniqueness follows from the invertible Jacobian on nb.
        bool valid = true;
        for (int i = 0; i < 3; ++i)
          if (!(K[i].lo > nb.t[i].lo && K[i].hi < nb.t[i].hi) &&
              nb.t[i].Width() > 1e-10)
            valid = false;
        if (valid)
        {
          root.singular = false;
          for (int i = 0; i < 3; ++i) root.cert_box[i] = K[i];
          return true;
        }
      }
      rad *= 2.0;
      if (rad > par_tol) break;
    }

    // A machine-scale resolved region whose Jacobian is provably
    // non-invertible everywhere is a certified singular preimage.
    SearchBox nb;
    for (int i = 0; i < 3; ++i)
    {
      double lo = best_q[i] - rad, hi = best_q[i] + rad;
      if (lo < 0.0) lo = 0.0;
      if (hi > 1.0) hi = 1.0;
      nb.t[i] = Interval(lo, hi);
    }
    Interval fr[3], jr[3][3];
    F.BoxRanges(nb.t, target, fr, jr);
    if (!JacobianInvertible(jr) && best_res < res_tol * 1e3)
    {
      double Jm[3][3];
      for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
          Jm[i][j] = 0.5 * (jr[i][j].lo + jr[i][j].hi);
      double smin, smax, cond;
      SingularInfo(Jm, smin, smax, cond);
      if (std::isfinite(smin) && smin < 1e-4)
      {
        root.singular = true;
        for (int i = 0; i < 3; ++i) root.cert_box[i] = nb.t[i];
        return true;
      }
    }
    return false;
  }

  // Two certified neighborhoods overlap componentwise iff they share
  // the same unique root; such duplicate detections from adjacent
  // subdivision boxes are merged rather than counted as two roots.
  static bool BoxesOverlap(const Interval a[3], const Interval b[3])
  {
    for (int i = 0; i < 3; ++i)
      if (a[i].hi < b[i].lo || b[i].hi < a[i].lo)
        return false;
    return true;
  }

  void MergeRoot(std::vector<RootCert>& roots, const RootCert& cand)
  {
    for (RootCert& existing : roots)
    {
      if (BoxesOverlap(existing.cert_box, cand.cert_box))
      {
        // Same root reached through adjacent boxes: keep the sharper,
        // non-singular certification when one of them is non-singular.
        if (cand.residual < existing.residual)
          existing = cand;
        else if (!cand.singular)
          existing.singular = false;
        return;
      }
      double d2 = 0.0;
      for (int i = 0; i < 3; ++i)
        d2 += (existing.q[i] - cand.q[i]) * (existing.q[i] - cand.q[i]);
      const double dup_radius = std::max(1e-9, par_tol * 0.25);
      if (d2 <= dup_radius * dup_radius)
      {
        if (cand.residual < existing.residual)
          existing = cand;
        else if (!cand.singular)
          existing.singular = false;
        return;
      }
    }
    roots.push_back(cand);
  }

  // Intersect a box with the certified contraction K and bisect the
  // remainder when K does not settle it.
  void PushRefined(std::vector<SearchBox>& stack,
                   const SearchBox& box, const Interval K[3]) const
  {
    SearchBox shrunk = box;
    bool shrank = false;
    for (int i = 0; i < 3; ++i)
    {
      const double lo = std::max(box.t[i].lo, K[i].lo);
      const double hi = std::min(box.t[i].hi, K[i].hi);
      if (!(hi > lo))
        return;  // empty intersection: box is root-free
      if (lo > box.t[i].lo || hi < box.t[i].hi) shrank = true;
      shrunk.t[i] = Interval(lo, hi);
    }
    if (!shrank)
    {
      int axis = 0;
      for (int i = 1; i < 3; ++i)
        if (box.t[i].Width() > box.t[axis].Width()) axis = i;
      const double mid = box.t[axis].Mid();
      SearchBox left = box, right = box;
      left.t[axis] = Interval(box.t[axis].lo, mid);
      right.t[axis] = Interval(mid, box.t[axis].hi);
      stack.push_back(right);
      stack.push_back(left);
      return;
    }
    stack.push_back(shrunk);
  }

  RootVerdict Run(std::vector<RootCert>& roots)
  {
    roots.clear();
    std::vector<SearchBox> stack;
    stack.push_back(SearchBox{ Interval(0.0, 1.0),
                               Interval(0.0, 1.0),
                               Interval(0.0, 1.0) });
    bool undetermined = false;
    while (!stack.empty())
    {
      const SearchBox box = stack.back();
      stack.pop_back();
      if (++used > budget)
        return RootVerdict::Undetermined;

      // A box fully inside a certified uniqueness neighborhood can
      // only contain the already recorded root, so it needs no work.
      bool inside_certified = false;
      for (const RootCert& r : roots)
      {
        bool covered = true;
        for (int i = 0; i < 3; ++i)
          if (box.t[i].lo < r.cert_box[i].lo ||
              box.t[i].hi > r.cert_box[i].hi)
            covered = false;
        if (covered) { inside_certified = true; break; }
      }
      if (inside_certified)
        continue;

      Interval fr[3], jr[3][3];
      F.BoxRanges(box.t, target, fr, jr);
      bool finite = true;
      for (int r = 0; r < 3; ++r)
      {
        if (!fr[r].IsFinite()) finite = false;
        for (int a = 0; a < 3; ++a)
          if (!jr[r][a].IsFinite()) finite = false;
      }
      if (!finite) return RootVerdict::Undetermined;

      // Image exclusion: box image interval misses p.
      bool excluded = false;
      for (int r = 0; r < 3; ++r)
        if (!fr[r].ContainsZero()) excluded = true;
      if (excluded)
        continue;

      double maxw = 0.0;
      for (int i = 0; i < 3; ++i)
        maxw = std::max(maxw, box.t[i].Width());

      if (JacobianInvertible(jr))
      {
        Interval K[3];
        const KrawczykResult kr = Krawczyk(box, jr, K);
        if (kr == KrawczykResult::Disjoint)
          continue;  // certified root-free (Newton/Moore)
        if (kr == KrawczykResult::Unique)
        {
          RootCert root;
          if (!CertifyRoot(box, root))
            return RootVerdict::Undetermined;
          MergeRoot(roots, root);
          continue;
        }
        if (kr == KrawczykResult::Contained)
        {
          // Keep only the contracted region: it preserves every root
          // of the box, so the search stays conservative while
          // converging quickly (in particular when a root lies on an
          // internal subdivision face).
          PushRefined(stack, box, K);
          continue;
        }
      }

      if (maxw <= par_tol * 0.5)
      {
        // Unresolved box already below parameter tolerance: finish it
        // with a certified neighborhood or report undetermined; never
        // guess from a local residual.
        RootCert root;
        if (CertifyRoot(box, root))
        {
          MergeRoot(roots, root);
          continue;
        }
        const int singular = CertifySingular(box, root);
        if (singular == 1)
        {
          MergeRoot(roots, root);
          continue;
        }
        if (singular == 0)
          continue;  // certified root-free by elimination
        undetermined = true;
        continue;
      }

      int axis = 0;
      for (int i = 1; i < 3; ++i)
        if (box.t[i].Width() > box.t[axis].Width()) axis = i;
      const double mid = box.t[axis].Mid();
      SearchBox left = box, right = box;
      left.t[axis] = Interval(box.t[axis].lo, mid);
      right.t[axis] = Interval(mid, box.t[axis].hi);
      stack.push_back(right);
      stack.push_back(left);
    }

    if (undetermined)
      return RootVerdict::Undetermined;
    if (roots.empty())
      return RootVerdict::None;
    int nonsingular = 0;
    for (const RootCert& r : roots)
      if (!r.singular) ++nonsingular;
    if (nonsingular == 0)
      return RootVerdict::SingularOnly;
    if (roots.size() > 1)
      return RootVerdict::Multiple;
    return RootVerdict::Unique;
  }
};

// ---------------------------------------------------------------------
// Owned binding state.
// ---------------------------------------------------------------------
struct BoundVertex
{
  ON_3dPoint q;                 // parameter in [0,1]^3
  double Jrest[3][3];           // normalized rest Jacobian at q
  ON_3dVector rest_normal;      // unit normal when the mesh had one
  bool has_normal = false;
};

struct BindingImpl
{
  bool valid = false;
  ON_BezierCage rest_cage;
  BernsteinVolume rest_poly;    // normalized
  ON_3dPoint bbox_center;
  double scale = 1.0;
  std::vector<BoundVertex> vertices;
  ON_Mesh rest_mesh;            // independent copy of attributes/topology
  bool rest_had_normals = false;
  bool rest_had_uv = false;
  bool rest_had_colors = false;
};

// Validate the narrow cage contract and fill a normalized Bernstein
// representation.
static bool BuildNormalizedCage(const ON_BezierCage& cage,
                                BernsteinVolume& poly,
                                ON_3dPoint& center_out,
                                double& scale_out)
{
  if (!cage.IsValid() || cage.m_is_rat || cage.Dimension() != 3)
    return false;
  const int o[3] = { cage.Order(0), cage.Order(1), cage.Order(2) };
  for (int a = 0; a < 3; ++a)
    if (o[a] < 2 || o[a] > 4)
      return false;
  double bbmin[3], bbmax[3];
  if (!cage.GetBBox(bbmin, bbmax))
    return false;
  ON_BoundingBox bbox;
  bbox.m_min = ON_3dPoint(bbmin[0], bbmin[1], bbmin[2]);
  bbox.m_max = ON_3dPoint(bbmax[0], bbmax[1], bbmax[2]);
  if (!bbox.IsValid())
    return false;
  const ON_3dPoint center = bbox.Center();
  const ON_3dVector diag = bbox.Diagonal();
  const double S = std::max(std::max(diag.x, diag.y), diag.z);
  if (!std::isfinite(S) || S < 1e-3 || S > 1e3)
    return false;
  for (int a = 0; a < 3; ++a)
    if (!std::isfinite(center[a]) || std::fabs(center[a]) > 1e6)
      return false;
  poly.Allocate(o[0], o[1], o[2]);
  for (int i = 0; i < o[0]; ++i)
    for (int j = 0; j < o[1]; ++j)
      for (int k = 0; k < o[2]; ++k)
      {
        ON_3dPoint cv;
        if (!cage.GetCV(i, j, k, cv) || !cv.IsValid())
          return false;
        const size_t id = poly.Idx(i, j, k);
        for (int r = 0; r < 3; ++r)
        {
          const double n = (cv[r] - center[r]) / S;
          if (!std::isfinite(n) || std::fabs(n) > 16.0)
            return false;
          poly.c[r][id] = n;
        }
      }
  poly.BuildDerivatives();
  center_out = center;
  scale_out = S;
  return true;
}

static bool ValidateMesh(const ON_Mesh& mesh)
{
  const int nv = mesh.VertexCount();
  const int nf = mesh.FaceCount();
  if (nv <= 0 || nf <= 0 || mesh.m_V.Count() != nv)
    return false;
  const bool use_double = mesh.HasDoublePrecisionVertices() &&
                          mesh.m_dV.Count() == nv;
  for (int f = 0; f < nf; ++f)
  {
    const ON_MeshFace& face = mesh.m_F[f];
    if (!face.IsTriangle())
      return false;
    for (int a = 0; a < 3; ++a)
      if (face.vi[a] < 0 || face.vi[a] >= nv)
        return false;
    if (face.vi[0] == face.vi[1] || face.vi[1] == face.vi[2] ||
        face.vi[0] == face.vi[2])
      return false;
    ON_3dPoint p[3];
    for (int a = 0; a < 3; ++a)
      p[a] = use_double ? mesh.m_dV[face.vi[a]]
                        : ON_3dPoint(mesh.m_V[face.vi[a]]);
    const ON_3dVector area = ON_CrossProduct(p[1] - p[0], p[2] - p[0]);
    if (!area.IsValid() || area.Length() <= 0.0)
      return false;
  }
  if (mesh.HasVertexNormals() && mesh.m_N.Count() != nv)
    return false;
  if (mesh.HasTextureCoordinates() && mesh.m_T.Count() != nv)
    return false;
  if (mesh.m_C.Count() != 0 && mesh.m_C.Count() != nv)
    return false;
  return true;
}

} // namespace

// ---------------------------------------------------------------------
// Public class
// ---------------------------------------------------------------------
ON_CurvedCageBinding::ON_CurvedCageBinding()
  : m_impl(new BindingImpl())
{}

ON_CurvedCageBinding::~ON_CurvedCageBinding()
{
  delete static_cast<BindingImpl*>(m_impl);
}

ON_CurvedCageBinding::ON_CurvedCageBinding(const ON_CurvedCageBinding& src)
  : m_impl(new BindingImpl(*static_cast<const BindingImpl*>(src.m_impl)))
{}

ON_CurvedCageBinding&
ON_CurvedCageBinding::operator=(const ON_CurvedCageBinding& src)
{
  if (this != &src)
  {
    delete static_cast<BindingImpl*>(m_impl);
    m_impl = new BindingImpl(*static_cast<const BindingImpl*>(src.m_impl));
  }
  return *this;
}

bool ON_CurvedCageBinding::Parameter(int vertex_index, ON_3dPoint& q) const
{
  const BindingImpl* impl = static_cast<const BindingImpl*>(m_impl);
  if (!impl->valid || vertex_index < 0 ||
      vertex_index >= (int)impl->vertices.size())
    return false;
  q = impl->vertices[vertex_index].q;
  return true;
}

ON_CurvedCageBinding::Status
ON_CurvedCageBinding::Bind(const ON_BezierCage& rest_cage,
                           const ON_Mesh& mesh,
                           const Options& options)
{
  if (!std::isfinite(options.residual_tolerance) ||
      !std::isfinite(options.parameter_tolerance) ||
      options.residual_tolerance <= 0.0 ||
      options.parameter_tolerance <= 0.0 ||
      options.max_boxes == 0)
    return Status::InvalidInput;

  BernsteinVolume poly;
  ON_3dPoint center;
  double S;
  if (!BuildNormalizedCage(rest_cage, poly, center, S))
    return Status::InvalidInput;
  if (!ValidateMesh(mesh))
    return Status::InvalidInput;

  const int nv = mesh.VertexCount();
  const bool has_normals = mesh.HasVertexNormals();
  const bool use_double = mesh.HasDoublePrecisionVertices() &&
                          mesh.m_dV.Count() == nv;

  std::vector<BoundVertex> bound;
  bound.reserve(nv);
  bool any_undetermined = false;
  bool any_no = false;
  bool any_multiple = false;
  bool any_singular = false;

  for (int vi = 0; vi < nv; ++vi)
  {
    const ON_3dPoint p = use_double ? mesh.m_dV[vi]
                                    : ON_3dPoint(mesh.m_V[vi]);
    if (!p.IsValid() || !std::isfinite(p.x) || !std::isfinite(p.y)
        || !std::isfinite(p.z))
      return Status::InvalidInput;
    const double pn[3] = {
      (p.x - center.x) / S,
      (p.y - center.y) / S,
      (p.z - center.z) / S
    };
    for (int r = 0; r < 3; ++r)
      if (!std::isfinite(pn[r]) || std::fabs(pn[r]) > 16.0)
        return Status::InvalidInput;

    InverseSearch search(poly, pn, options.max_boxes,
                         options.residual_tolerance,
                         options.parameter_tolerance);
    std::vector<RootCert> roots;
    const RootVerdict verdict = search.Run(roots);
    if (verdict == RootVerdict::Undetermined) { any_undetermined = true; continue; }
    if (verdict == RootVerdict::None)         { any_no = true; continue; }
    if (verdict == RootVerdict::Multiple)     { any_multiple = true; continue; }
    if (verdict == RootVerdict::SingularOnly) { any_singular = true; continue; }

    // Unique non-singular root: enforce the interior margin and the
    // supported differential envelope.
    const RootCert& root = roots.front();
    bool ok = true;
    for (int a = 0; a < 3; ++a)
      if (std::min(root.q[a], 1.0 - root.q[a]) < 1e-4)
        ok = false;
    if (root.residual > options.residual_tolerance)
      ok = false;
    BoundVertex bv;
    bv.q = root.q;
    poly.Jacobian(bv.q, bv.Jrest);
    double smin, smax, cond;
    SingularInfo(bv.Jrest, smin, smax, cond);
    if (!std::isfinite(smin) || smin < 1e-4 || cond > 1e4)
    {
      any_singular = true;  // determined singular inverse image
      continue;
    }
    if (!ok)
    {
      any_undetermined = true;
      continue;
    }
    if (has_normals)
    {
      bv.has_normal = true;
      bv.rest_normal = ON_3dVector(mesh.m_N[vi].x,
                                   mesh.m_N[vi].y,
                                   mesh.m_N[vi].z);
      if (bv.rest_normal.Unitize() == 0.0)
        return Status::InvalidInput;
    }
    bound.push_back(bv);
  }

  if ((int)bound.size() != nv)
  {
    // Any uncertified vertex makes the whole bind undetermined;
    // otherwise the strongest finished classification wins.
    if (any_undetermined) return Status::Undetermined;
    if (any_multiple) return Status::MultiplePreimages;
    if (any_singular) return Status::Singular;
    if (any_no) return Status::NoPreimage;
    return Status::Undetermined;
  }

  // Success: take independent ownership of the rest data.
  BindingImpl* impl = static_cast<BindingImpl*>(m_impl);
  auto next = std::make_unique<BindingImpl>();
  next->rest_cage = rest_cage;
  next->rest_poly = poly;
  next->bbox_center = center;
  next->scale = S;
  next->vertices = std::move(bound);
  next->rest_mesh = mesh;
  next->rest_had_normals = has_normals;
  next->rest_had_uv = mesh.HasTextureCoordinates();
  next->rest_had_colors = mesh.m_C.Count() == nv;
  next->valid = true;
  *impl = std::move(*next);
  return Status::Success;
}

bool ON_CurvedCageBinding::Apply(const ON_BezierCage& target_cage,
                                 ON_Mesh& output) const
{
  const BindingImpl* impl = static_cast<const BindingImpl*>(m_impl);
  if (!impl->valid)
    return false;
  BernsteinVolume target;
  ON_3dPoint tcenter;
  double tS;
  if (!BuildNormalizedCage(target_cage, target, tcenter, tS))
    return false;
  const BindingImpl& d = *impl;
  if (target.nu != d.rest_poly.nu || target.nv != d.rest_poly.nv ||
      target.nw != d.rest_poly.nw)
    return false;

  const int nv = (int)d.vertices.size();
  std::vector<ON_3dPoint> new_points(nv);
  std::vector<ON_3dVector> new_normals;
  if (d.rest_had_normals)
    new_normals.resize(nv);

  // Certify every target evaluation before touching output.
  for (int vi = 0; vi < nv; ++vi)
  {
    const BoundVertex& bv = d.vertices[vi];
    double Jt[3][3];
    target.Jacobian(bv.q, Jt);
    double smin, smax, cond;
    SingularInfo(Jt, smin, smax, cond);
    if (!std::isfinite(smin) || !std::isfinite(cond) ||
        smin < 1e-4 || cond > 1e4)
      return false;
    const ON_3dPoint pn = target.Evaluate(bv.q);
    if (!pn.IsValid() || !std::isfinite(pn.x) || !std::isfinite(pn.y)
        || !std::isfinite(pn.z))
      return false;
    new_points[vi] = ON_3dPoint(tcenter.x + tS * pn.x,
                                tcenter.y + tS * pn.y,
                                tcenter.z + tS * pn.z);
    if (d.rest_had_normals)
    {
      double Jrinv[3][3];
      if (!MatInverse(bv.Jrest, Jrinv))
        return false;
      double J[3][3];
      MatMul(Jt, Jrinv, J);
      double cof[3][3];
      CofactorMatrix(J, cof);
      ON_3dVector n(0.0, 0.0, 0.0);
      for (int r = 0; r < 3; ++r)
      {
        double s = 0.0;
        for (int a = 0; a < 3; ++a)
          s += cof[r][a] * bv.rest_normal[a];
        n[r] = s;
      }
      if (!std::isfinite(n.x) || !std::isfinite(n.y) ||
          !std::isfinite(n.z) || n.Unitize() == 0.0)
        return false;
      new_normals[vi] = n;
    }
  }

  // Build the independent output mesh from the owned rest copy.
  const ON_Mesh& src = d.rest_mesh;
  ON_Mesh built(src.FaceCount(), nv,
                d.rest_had_normals, d.rest_had_uv);
  // Set double precision positions first; the single precision array
  // is then derived from them so both carry the same new geometry.
  built.m_dV.Reserve(nv);
  built.m_dV.SetCount(nv);
  for (int vi = 0; vi < nv; ++vi)
    built.m_dV[vi] = new_points[vi];
  built.m_V.Reserve(nv);
  built.m_V.SetCount(nv);
  built.UpdateSinglePrecisionVertices();
  for (int vi = 0; vi < nv; ++vi)
  {
    if (d.rest_had_normals &&
        !built.SetVertexNormal(vi, new_normals[vi]))
      return false;
    if (d.rest_had_uv &&
        !built.SetTextureCoord(vi, src.m_T[vi].x, src.m_T[vi].y))
      return false;
  }
  if (d.rest_had_colors)
  {
    built.m_C.Reserve(nv);
    for (int vi = 0; vi < nv; ++vi)
      built.m_C.Append(src.m_C[vi]);
  }
  for (int f = 0; f < src.FaceCount(); ++f)
  {
    const ON_MeshFace& face = src.m_F[f];
    if (!built.SetTriangle(f, face.vi[0], face.vi[1], face.vi[2]))
      return false;
  }
  // m_dV holds the full-precision new positions and m_V was derived
  // from it above, so the two arrays are already synchronized.  Clear
  // every cache derived from the old geometry, then rebuild face
  // normals for the new positions.
  built.DestroyRuntimeCache(true);
  if (!built.ComputeFaceNormals())
    return false;
  if (!built.IsValid())
    return false;

  output = std::move(built);
  return true;
}
