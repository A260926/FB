// Advection with a nonlinear relaxation source, solved through the C API.
//
//   v_t + v_x = 0
//   u_t + u_x = -k (u - v) u / v
//   p_t + p_x = 0
//
// on the periodic unit interval, v0 = A(2 + sin 2πx), u0 = v0 + A cos 2πx,
// p0 = A sin 2πx.  The exact solution is known along characteristics, and the
// system is unchanged when every variable is multiplied by the same constant A
// (a change of units), so the relative error printed below should not depend
// on A.
//
// usage: relaxation [nx] [order] [k] [A] [stiff 0/1] [tf]
#include "../src/api.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <fcntl.h>
#include <unistd.h>
#include <vector>

static double gA = 1.0, gK = 1.0;
static long nF = 0, nS = 0;

static void flux(double *ret, double *Q, double *, int) {
  ++nF;
  ret[0] = Q[0];
  ret[1] = Q[1];
  ret[2] = Q[2];
}

static void source(double *ret, double *Q) {
  ++nS;
  ret[0] = 0.;
  ret[1] = -gK * (Q[1] - Q[0]) * Q[1] / Q[0];
  ret[2] = 0.;
}

static void exact_avg(double xl, double xr, double t, double *out) {
  // 8-point Gauss-Legendre on [xl, xr]
  static const double X[8] = {-0.9602898564975363, -0.7966664774136267,
                              -0.5255324099163290, -0.1834346424956498,
                              0.1834346424956498,  0.5255324099163290,
                              0.7966664774136267,  0.9602898564975363};
  static const double W[8] = {0.1012285362903763, 0.2223810344533745,
                              0.3137066458778873, 0.3626837833783620,
                              0.3626837833783620, 0.3137066458778873,
                              0.2223810344533745, 0.1012285362903763};
  const double w = 2 * M_PI, E = std::exp(-gK * t);
  out[0] = out[1] = out[2] = 0.;
  for (int i = 0; i < 8; i++) {
    double x = 0.5 * (xl + xr) + 0.5 * (xr - xl) * X[i], xi = x - t;
    double v = gA * (2. + std::sin(w * xi)), w0 = gA * std::cos(w * xi);
    out[0] += 0.5 * W[i] * v;
    out[1] += 0.5 * W[i] * (v + w0 * E / (1. + (w0 / v) * (1. - E)));
    out[2] += 0.5 * W[i] * gA * std::sin(w * xi);
  }
}

int main(int argc, char **argv) {
  int nx = argc > 1 ? atoi(argv[1]) : 32;
  int order = argc > 2 ? atoi(argv[2]) : 3;
  gK = argc > 3 ? atof(argv[3]) : 1000.;
  gA = argc > 4 ? atof(argv[4]) : 1.;
  int stiff = argc > 5 ? atoi(argv[5]) : 1;
  double tf = argc > 6 ? atof(argv[6]) : 0.05;

  const int V = 3;
  double dx = 1. / nx;
  std::vector<double> u(nx * V), ret(nx * V, 0.);
  for (int i = 0; i < nx; i++)
    exact_avg(i * dx, (i + 1) * dx, 0., &u[i * V]);
  int nX[1] = {nx}, bt[1] = {1};
  double dX[1] = {dx};

  fflush(stdout); // silence the per-step progress output of the solver
  int saved = dup(1), devnull = open("/dev/null", O_WRONLY);
  dup2(devnull, 1);
  std::clock_t c0 = std::clock();
  pde_solver(flux, NULL, source, true, false, true, u.data(), tf, nX, 1, dX,
             0.5, bt, stiff != 0, 0, order, V, 1, false, ret.data(), 1);
  double cpu = double(std::clock() - c0) / CLOCKS_PER_SEC;
  fflush(stdout);
  dup2(saved, 1);
  close(devnull);

  double err = 0.;
  for (int j = 0; j < V; j++) {
    double e = 0.;
    for (int i = 0; i < nx; i++) {
      double ex[3];
      exact_avg(i * dx, (i + 1) * dx, tf, ex);
      e += std::fabs(ret[i * V + j] - ex[j]) * dx;
    }
    err = std::fmax(err, e / gA);
  }
  printf("nx=%-4d order=%d k=%-6g A=%-8g stiff=%d  rel_L1_err=%.3e  "
         "flux+source calls=%ld  cpu=%.2fs\n",
         nx, order, gK, gA, stiff, err, nF + nS, cpu);
  return 0;
}
