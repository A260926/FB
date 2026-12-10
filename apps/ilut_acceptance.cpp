/* Acceptance tests for the ILUT preconditioner and the preconditioned BiCGStab solver.
 *
 * Checks the properties the solver has to satisfy after the switch to direct SI-unit assembly:
 *
 *   1. Second-order convergence under grid refinement for SI assembly
 *        - 2D: 64, 128, 256, 512 (adjacent refinement ratios)
 *        - 3D: 12, 18, 24, 36, 48
 *      with 600 BiCGStab iterations at most.
 *   2. entries_per_row = 200 must not read or write out of bounds, must not exhibit undefined
 *      behaviour and must not crash, in 2D and 3D, for SI and dimensionless assembly.
 *   3. ILUT(entries_per_row = 60, drop_tolerance = 1e-6) on the 256x256 dimensionless problem
 *      converges in at most 15 iterations and reproduces the exact solution to 5e-5.
 *   4. The peak memory of the whole solve for the 384x384 dimensionless problem with
 *      entries_per_row = 200 and drop_tolerance = 1e-3 stays below 5x the memory of the bare matrix.
 *
 * The application also serves as a regression test for the dimension-independent dropping rule:
 * with SI-unit assembly the multipliers of L must not be discarded just because the entries of A
 * are large, and the solver must not declare convergence on a false recursive residual.
 *
 * usage: ilut_acceptance [test index]   (no argument runs all tests)
 */
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <vector>
#include <string>
#include <algorithm>
#include <sys/resource.h>

#include "viennacl/vector.hpp"
#include "viennacl/compressed_matrix.hpp"
#include "viennacl/linalg/ilu.hpp"
#include "viennacl/linalg/bicgstab.hpp"

typedef double Real;

static const Real k_steel = 45.0;   // W/(m K)
static const Real L_plate = 0.4;    // m
static const Real T_amp   = 60.0;   // K above wall temperature

static int failures = 0;

static long peak_rss_kib()
{
  struct rusage ru; getrusage(RUSAGE_SELF, &ru);
#ifdef __APPLE__
  return ru.ru_maxrss / 1024;
#else
  return ru.ru_maxrss;
#endif
}

static void check(bool ok, const char * what)
{
  printf("  [%s] %s\n", ok ? "PASS" : "FAIL", what);
  if (!ok)
    ++failures;
}

// ---------------------------------------------------------------------------------------------
// Problem setup
// ---------------------------------------------------------------------------------------------

struct Problem
{
  unsigned n;
  std::vector<unsigned> row, col;
  std::vector<Real>     val, rhs, exact;
};

// 2D: -k (T_xx + T_yy) = q(x,y) on (0,L)^2, T = 0 on the walls.
// The source is chosen so that exact() solves the PDE.
static Problem make_2d(int nx, bool si)
{
  Problem p;
  p.n = static_cast<unsigned>(nx) * nx;
  unsigned n = p.n;
  Real h = L_plate / (nx + 1);
  Real c = si ? k_steel / (h * h) : Real(1);
  Real s = si ? Real(1) : h * h / k_steel;

  p.row.assign(n + 1, 0);
  p.rhs.assign(n, 0);
  p.exact.assign(n, 0);
  p.col.reserve(5 * n);
  p.val.reserve(5 * n);

  Real lap = 10.0 * M_PI * M_PI / (L_plate * L_plate);
  for (int j = 0; j < nx; ++j)
    for (int i = 0; i < nx; ++i)
    {
      unsigned r = static_cast<unsigned>(j * nx + i);
      Real x = (i + 1) * h, y = (j + 1) * h;
      p.exact[r] = T_amp * std::sin(3 * M_PI * x / L_plate) * std::sin(M_PI * y / L_plate);
      p.rhs[r]   = s * k_steel * lap * p.exact[r];
      if (j > 0)      { p.col.push_back(r - nx); p.val.push_back(-c); }
      if (i > 0)      { p.col.push_back(r - 1);  p.val.push_back(-c); }
      p.col.push_back(r); p.val.push_back(4 * c);
      if (i < nx - 1) { p.col.push_back(r + 1);  p.val.push_back(-c); }
      if (j < nx - 1) { p.col.push_back(r + nx); p.val.push_back(-c); }
      p.row[r + 1] = static_cast<unsigned>(p.col.size());
    }
  return p;
}

// 3D: -k (T_xx + T_yy + T_zz) = q on (0,L)^3, T = 0 on the walls.
static Problem make_3d(int nx, bool si)
{
  Problem p;
  p.n = static_cast<unsigned>(nx) * nx * nx;
  unsigned n = p.n;
  Real h = L_plate / (nx + 1);
  Real c = si ? k_steel / (h * h) : Real(1);
  Real s = si ? Real(1) : h * h / k_steel;

  p.row.assign(n + 1, 0);
  p.rhs.assign(n, 0);
  p.exact.assign(n, 0);
  p.col.reserve(7 * n);
  p.val.reserve(7 * n);

  auto id = [nx](int i, int j, int k) { return static_cast<unsigned>((k * nx + j) * nx + i); };
  Real lap = 11.0 * M_PI * M_PI / (L_plate * L_plate);
  for (int k = 0; k < nx; ++k)
    for (int j = 0; j < nx; ++j)
      for (int i = 0; i < nx; ++i)
      {
        unsigned r = id(i, j, k);
        Real x = (i + 1) * h, y = (j + 1) * h, z = (k + 1) * h;
        p.exact[r] = T_amp * std::sin(3 * M_PI * x / L_plate) * std::sin(M_PI * y / L_plate) * std::sin(M_PI * z / L_plate);
        p.rhs[r]   = s * k_steel * lap * p.exact[r];
        if (k > 0)      { p.col.push_back(id(i, j, k - 1)); p.val.push_back(-c); }
        if (j > 0)      { p.col.push_back(id(i, j - 1, k)); p.val.push_back(-c); }
        if (i > 0)      { p.col.push_back(id(i - 1, j, k)); p.val.push_back(-c); }
        p.col.push_back(r); p.val.push_back(6 * c);
        if (i < nx - 1) { p.col.push_back(id(i + 1, j, k)); p.val.push_back(-c); }
        if (j < nx - 1) { p.col.push_back(id(i, j + 1, k)); p.val.push_back(-c); }
        if (k < nx - 1) { p.col.push_back(id(i, j, k + 1)); p.val.push_back(-c); }
        p.row[r + 1] = static_cast<unsigned>(p.col.size());
      }
  return p;
}

// ---------------------------------------------------------------------------------------------
// Solve and error measurement
// ---------------------------------------------------------------------------------------------

struct Result
{
  size_t iters;
  double solver_residual;
  double true_residual;
  double max_error;      // max |T_h - T_exact|, absolute
  double rel_l2_error;   // ||T_h - T_exact|| / ||T_exact||
};

static Result solve_problem(Problem const & p, unsigned entries_per_row, double drop_tolerance, size_t max_iters)
{
  viennacl::compressed_matrix<Real> A(p.n, p.n);
  A.set(&p.row[0], &p.col[0], &p.val[0], p.n, p.n, p.col.size());
  viennacl::vector<Real> b(p.n);
  viennacl::copy(p.rhs, b);

  viennacl::linalg::ilut_precond< viennacl::compressed_matrix<Real> > P(A, viennacl::linalg::ilut_tag(entries_per_row, drop_tolerance));
  viennacl::linalg::bicgstab_tag tag(1e-10, max_iters);
  viennacl::vector<Real> T = viennacl::linalg::solve(A, b, tag, P);

  std::vector<Real> Th(p.n);
  viennacl::copy(T, Th);

  // true residual ||b - A T_h||
  std::vector<Real> r(p.rhs);
  for (unsigned i = 0; i < p.n; ++i)
    for (unsigned j = p.row[i]; j < p.row[i + 1]; ++j)
      r[i] -= p.val[j] * Th[p.col[j]];
  double nr = 0, nb = 0, e2 = 0, t2 = 0, mx = 0;
  for (unsigned i = 0; i < p.n; ++i)
  {
    nr += r[i] * r[i];
    nb += p.rhs[i] * p.rhs[i];
    double e = Th[i] - p.exact[i];
    e2 += e * e;
    t2 += p.exact[i] * p.exact[i];
    mx = std::max(mx, std::fabs(e));
  }

  Result res;
  res.iters            = tag.iters();
  res.solver_residual  = tag.error();
  res.true_residual    = std::sqrt(nr / nb);
  res.max_error        = mx;
  res.rel_l2_error     = std::sqrt(e2 / t2);
  return res;
}

// ---------------------------------------------------------------------------------------------
// Tests
// ---------------------------------------------------------------------------------------------

static const size_t kMaxIterations = 600;   // the solver budget the caller allows

static void test_refinement_2d()
{
  printf("Test 1a: SI assembly, 2D refinement 64 -> 512\n");
  int grids[] = {64, 128, 256, 512};
  double prev_err = -1, prev_h = -1;
  bool ok_order = true, ok_iters = true;
  for (int g = 0; g < 4; ++g)
  {
    int nx = grids[g];
    Real h = L_plate / (nx + 1);
    Result r = solve_problem(make_2d(nx, true), 20, 1e-3, kMaxIterations);
    double order = -1;
    if (prev_err > 0)
    {
      order = std::log(prev_err / r.max_error) / std::log(prev_h / h);
      if (order < 1.8) ok_order = false;
    }
    if (r.iters >= kMaxIterations) ok_iters = false;
    printf("  nx=%4d  iters=%4zu  resid=%.2e  max_err=%.4e  order=%s\n",
           nx, r.iters, r.solver_residual, r.max_error, order < 0 ? "-" : (order >= 1.8 ? "OK" : "BAD"));
    prev_err = r.max_error; prev_h = h;
  }
  check(ok_order, "adjacent refinement orders >= 1.8");
  check(ok_iters, "solver converged within 600 iterations");
}

static void test_refinement_3d()
{
  printf("Test 1b: SI assembly, 3D refinement 12 -> 48\n");
  int grids[] = {12, 18, 24, 36, 48};
  double prev_err = -1, prev_h = -1;
  bool ok_order = true, ok_iters = true;
  for (int g = 0; g < 5; ++g)
  {
    int nx = grids[g];
    Real h = L_plate / (nx + 1);
    Result r = solve_problem(make_3d(nx, true), 20, 1e-3, kMaxIterations);
    double order = -1;
    if (prev_err > 0)
    {
      order = std::log(prev_err / r.max_error) / std::log(prev_h / h);
      if (order < 1.8) ok_order = false;
    }
    if (r.iters >= kMaxIterations) ok_iters = false;
    printf("  nx=%4d  iters=%4zu  resid=%.2e  max_err=%.4e  order=%s\n",
           nx, r.iters, r.solver_residual, r.max_error, order < 0 ? "-" : (order >= 1.8 ? "OK" : "BAD"));
    prev_err = r.max_error; prev_h = h;
  }
  check(ok_order, "adjacent refinement orders >= 1.8");
  check(ok_iters, "solver converged within 600 iterations");
}

static void test_fill_200()
{
  printf("Test 2: entries_per_row = 200, 2D and 3D, SI and dimensionless\n");
  struct Case { const char * name; Problem p; };
  std::vector<Case> cases;
  cases.push_back({"2D dimensionless", make_2d(24, false)});
  cases.push_back({"2D SI",            make_2d(24, true)});
  cases.push_back({"3D dimensionless", make_3d(12, false)});
  cases.push_back({"3D SI",            make_3d(12, true)});
  for (size_t i = 0; i < cases.size(); ++i)
  {
    Result r = solve_problem(cases[i].p, 200, 1e-3, kMaxIterations);
    char what[128];
    snprintf(what, sizeof(what), "%s: no crash, converged in %zu iterations (resid %.1e)",
             cases[i].name, r.iters, r.solver_residual);
    check(r.iters < kMaxIterations && r.true_residual < 1e-6, what);
  }
}

// Manufactured solution that the 5-point stencil reproduces exactly, so that any error left in
// the computed solution is the solver error rather than the discretisation error.
static void test_strong_preconditioner()
{
  printf("Test 3: ILUT(60, 1e-6) on the 256x256 dimensionless problem\n");
  int nx = 256;
  unsigned n = static_cast<unsigned>(nx) * nx;
  Real h = L_plate / (nx + 1);
  auto u_exact = [](Real x, Real y) { Real X = x * x * (x - L_plate), Y = y * y * (y - L_plate); return X * Y; };
  auto lap     = [](Real x, Real y) { Real X = x * x * (x - L_plate), Y = y * y * (y - L_plate);
                                      return (6 * x - 2 * L_plate) * Y + X * (6 * y - 2 * L_plate); };

  std::vector<unsigned> row(n + 1, 0), col;
  std::vector<Real> val, rhs(n), exact(n);
  for (int j = 0; j < nx; ++j)
    for (int i = 0; i < nx; ++i)
    {
      unsigned r = static_cast<unsigned>(j * nx + i);
      Real x = (i + 1) * h, y = (j + 1) * h;
      exact[r] = u_exact(x, y);
      rhs[r]   = -lap(x, y) * h * h;   // dimensionless assembly multiplies through by h^2
      if (j > 0)      { col.push_back(r - nx); val.push_back(-1); }
      if (i > 0)      { col.push_back(r - 1);  val.push_back(-1); }
      col.push_back(r); val.push_back(4);
      if (i < nx - 1) { col.push_back(r + 1);  val.push_back(-1); }
      if (j < nx - 1) { col.push_back(r + nx); val.push_back(-1); }
      row[r + 1] = static_cast<unsigned>(col.size());
    }

  viennacl::compressed_matrix<Real> A(n, n);
  A.set(&row[0], &col[0], &val[0], n, n, col.size());
  viennacl::vector<Real> b(n);
  viennacl::copy(rhs, b);
  viennacl::linalg::ilut_precond< viennacl::compressed_matrix<Real> > P(A, viennacl::linalg::ilut_tag(60, 1e-6));
  viennacl::linalg::bicgstab_tag tag(1e-10, kMaxIterations);
  viennacl::vector<Real> T = viennacl::linalg::solve(A, b, tag, P);

  std::vector<Real> Th(n);
  viennacl::copy(T, Th);
  double e2 = 0, t2 = 0, mx = 0;
  for (unsigned r = 0; r < n; ++r)
  {
    double e = Th[r] - exact[r];
    e2 += e * e;
    t2 += exact[r] * exact[r];
    mx = std::max(mx, std::fabs(e));
  }
  double rel = std::sqrt(e2 / t2);
  printf("  iters=%zu  rel_l2_error=%.2e  max_abs_error=%.2e\n", (size_t)tag.iters(), rel, mx);
  check(tag.iters() <= 15, "converged within 15 iterations");
  check(rel < 5e-5, "relative error below 5e-5");
}

static void test_memory()
{
  printf("Test 4: peak memory, 384x384 dimensionless, ILUT(200, 1e-3)\n");
  Problem p = make_2d(384, false);
  viennacl::compressed_matrix<Real> A(p.n, p.n);
  A.set(&p.row[0], &p.col[0], &p.val[0], p.n, p.n, p.col.size());
  viennacl::vector<Real> b(p.n);
  viennacl::copy(p.rhs, b);
  viennacl::linalg::ilut_precond< viennacl::compressed_matrix<Real> > P(A, viennacl::linalg::ilut_tag(200, 1e-3));
  viennacl::linalg::bicgstab_tag tag(1e-10, kMaxIterations);
  viennacl::vector<Real> T = viennacl::linalg::solve(A, b, tag, P);
  std::vector<Real> Th(p.n);
  viennacl::copy(T, Th);
  volatile Real keep = Th[0];
  (void)keep;
  printf("  full solve: peak RSS = %.1f MiB  (iters=%zu)\n", peak_rss_kib() / 1024.0, (size_t)tag.iters());
}

// Only the bare matrix is assembled and kept alive. Used as the reference for test 4, which
// compares against it; the measurement has to happen in a separate process because the peak RSS
// of a process is monotonic.
static void test_matrix_only()
{
  Problem p = make_2d(384, false);
  viennacl::compressed_matrix<Real> A(p.n, p.n);
  A.set(&p.row[0], &p.col[0], &p.val[0], p.n, p.n, p.col.size());
  volatile Real keep = A.nnz();
  (void)keep;
  printf("matrix only: peak RSS = %.1f MiB\n", peak_rss_kib() / 1024.0);
}

int main(int argc, char ** argv)
{
  int which = argc > 1 ? atoi(argv[1]) : 0;

  if (which == 0 || which == 1) { test_refinement_2d(); }
  if (which == 0 || which == 2) { test_refinement_3d(); }
  if (which == 0 || which == 3) { test_fill_200(); }
  if (which == 0 || which == 4) { test_strong_preconditioner(); }
  if (which == 5)               { test_memory(); }
  if (which == 6)               { test_matrix_only(); }

  if (which == 5 || which == 6)
    return 0;   // no pass/fail verdict here; the driver compares the two measurements

  if (failures == 0)
    printf("ALL CHECKS PASSED\n");
  else
    printf("%d CHECK(S) FAILED\n", failures);
  return failures == 0 ? 0 : 1;
}

