/* Steady heat conduction in a square steel plate with an internal heat source.
 *
 *   -k (T_xx + T_yy) = q(x,y)   on (0,L)^2,   T = 0 on the walls
 *
 * Second-order finite differences, assembled either in SI units (W, m, K) or
 * multiplied through by h^2/k (dimensionless stencil 4,-1), solved with
 * BiCGStab + ILUT from ViennaCL. The heat source is chosen so that the exact
 * temperature field is known, which lets us check the discretisation error and
 * the observed order of accuracy under grid refinement.
 *
 * usage: plate_conduction si|scaled [entries_per_row] [drop_tolerance] [nx ...]
 */
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <vector>
#include <string>
#include <sys/resource.h>

#include "viennacl/vector.hpp"
#include "viennacl/compressed_matrix.hpp"
#include "viennacl/linalg/ilu.hpp"
#include "viennacl/linalg/bicgstab.hpp"

typedef double Real;

static const Real k_steel = 45.0;   // W/(m K)
static const Real L_plate = 0.4;    // m
static const Real T_amp   = 60.0;   // K above wall temperature

static Real exact(Real x, Real y) { return T_amp * std::sin(3 * M_PI * x / L_plate) * std::sin(M_PI * y / L_plate); }

static long peak_rss_kib()
{
  struct rusage ru; getrusage(RUSAGE_SELF, &ru);
#ifdef __APPLE__
  return ru.ru_maxrss / 1024;
#else
  return ru.ru_maxrss;
#endif
}

int main(int argc, char **argv)
{
  bool         si  = !(argc > 1 && std::string(argv[1]) == "scaled");
  unsigned int p   = argc > 2 ? (unsigned int)atoi(argv[2]) : 20;
  double       tau = argc > 3 ? atof(argv[3]) : 1e-3;
  std::vector<int> grids;
  for (int a = 4; a < argc; ++a) grids.push_back(atoi(argv[a]));
  if (grids.empty()) { grids.push_back(80); grids.push_back(160); grids.push_back(320); grids.push_back(640); }

  printf("%s units, ILUT(entries_per_row=%u, drop_tolerance=%g), BiCGStab tol=1e-10, max 800 iterations\n", si ? "SI" : "scaled", p, tau);
  printf("%6s %10s %8s %14s %12s %8s %10s\n", "nx", "unknowns", "iters", "solver_resid", "max_err[K]", "order", "rss[MiB]");

  Real prev_err = -1, prev_h = -1;
  for (size_t g = 0; g < grids.size(); ++g)
  {
    int nx = grids[g];
    unsigned int n = (unsigned int)(nx * nx);
    Real h = L_plate / (nx + 1);
    Real c = si ? k_steel / (h * h) : Real(1);
    Real s = si ? Real(1) : h * h / k_steel;

    std::vector<unsigned int> row(n + 1, 0), col; std::vector<Real> val;
    col.reserve(5 * n); val.reserve(5 * n);
    std::vector<Real> rhs(n), Tex(n);
    Real lap = (9.0 + 1.0) * M_PI * M_PI / (L_plate * L_plate);
    for (int j = 0; j < nx; ++j)
      for (int i = 0; i < nx; ++i)
      {
        unsigned int r = (unsigned int)(j * nx + i);
        Real x = (i + 1) * h, y = (j + 1) * h;
        Tex[r] = exact(x, y);
        rhs[r] = s * k_steel * lap * Tex[r];
        if (j > 0)      { col.push_back(r - nx); val.push_back(-c); }
        if (i > 0)      { col.push_back(r - 1);  val.push_back(-c); }
        col.push_back(r); val.push_back(4 * c);
        if (i < nx - 1) { col.push_back(r + 1);  val.push_back(-c); }
        if (j < nx - 1) { col.push_back(r + nx); val.push_back(-c); }
        row[r + 1] = (unsigned int)col.size();
      }

    viennacl::compressed_matrix<Real> A(n, n);
    A.set(&row[0], &col[0], &val[0], n, n, col.size());
    viennacl::vector<Real> b(n);
    viennacl::copy(rhs, b);

    viennacl::linalg::ilut_precond< viennacl::compressed_matrix<Real> > P(A, viennacl::linalg::ilut_tag(p, tau));
    viennacl::linalg::bicgstab_tag tag(1e-10, 800);
    viennacl::vector<Real> T = viennacl::linalg::solve(A, b, tag, P);

    std::vector<Real> Th(n);
    viennacl::copy(T, Th);
    Real err = 0;
    for (unsigned int r = 0; r < n; ++r) err = std::max(err, std::fabs(Th[r] - Tex[r]));

    char order[32] = "-";
    if (prev_err > 0) snprintf(order, sizeof(order), "%.2f", std::log(prev_err / err) / std::log(prev_h / h));
    printf("%6d %10u %8lu %14.3e %12.4e %8s %10.1f\n", nx, n, (unsigned long)tag.iters(), tag.error(), err, order, peak_rss_kib() / 1024.0);
    fflush(stdout);
    prev_err = err; prev_h = h;
  }
  return 0;
}
