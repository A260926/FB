#include <stdio.h>
#include <math.h>
#include <string.h>

/* Replica of HyPar explicit-RK storage and TimeRK.c stepping logic.
   ODE: du/dt = F(u) = -u  (exact: u(t)=u0*exp(-t)) */

typedef struct {
  int nstages;
  double A[16], b[4], c[4];
} RK;

static void init_rk(const char *type, RK *p) {
  memset(p, 0, sizeof(*p));
  if (!strcmp(type, "44")) {
    p->nstages = 4;
    p->A[4] = 0.5; p->A[9] = 0.5; p->A[14] = 1.0;
    p->c[1] = p->c[2] = 0.5; p->c[3] = 1.0;
    p->b[0] = 1.0/6.0; p->b[1] = 1.0/3.0; p->b[2] = 1.0/3.0; p->b[3] = 1.0/6.0;
  } else if (!strcmp(type, "33-current")) {
    /* exactly as in TimeExplicitRKInitialize.c right now */
    p->nstages = 3;
    p->A[3] = 2.0/3.0; p->A[6] = 2.0/3.0-1.0/4.0; p->A[7] = 1.0/4.0;
    p->c[1] = 2.0/3.0; p->c[2] = 2.0/3.0;
    p->b[0] = 1.0/4.0; p->b[1] = -1.0/4.0; p->b[2] = 1.0;
  } else if (!strcmp(type, "33-classic")) {
    /* classic Kutta third-order */
    p->nstages = 3;
    p->A[3] = 0.5; p->A[6] = -1.0; p->A[7] = 2.0;
    p->c[1] = 0.5; p->c[2] = 1.0;
    p->b[0] = 1.0/6.0; p->b[1] = 2.0/3.0; p->b[2] = 1.0/6.0;
  } else if (!strcmp(type, "ssprk3")) {
    p->nstages = 3;
    p->A[3] = 1.0; p->A[6] = 0.25; p->A[7] = 0.25;
    p->c[1] = 1.0; p->c[2] = 0.5;
    p->b[0] = p->b[1] = 1.0/6.0; p->b[2] = 2.0/3.0;
  }
}

static double F(double u) { return -u; }

static double advance(const RK *p, double u0, double dt, int nsteps) {
  double u = u0;
  double U[4], Udot[4];
  for (int k = 0; k < nsteps; k++) {
    for (int stage = 0; stage < p->nstages; stage++) {
      U[stage] = u;
      for (int i = 0; i < stage; i++)
        U[stage] += dt * p->A[stage*p->nstages+i] * Udot[i];
      Udot[stage] = F(U[stage]);
    }
    for (int stage = 0; stage < p->nstages; stage++)
      u += dt * p->b[stage] * Udot[stage];
  }
  return u;
}

int main(void) {
  const char *names[] = {"ssprk3", "33-current", "33-classic", "44"};
  double T = 1.0, u0 = 1.0;
  for (int m = 0; m < 4; m++) {
    RK p; init_rk(names[m], &p);
    double prev = 0;
    printf("%s\n", names[m]);
    for (int n = 25; n <= 1600; n *= 2) {
      double dt = T / n;
      double u = advance(&p, u0, dt, n);
      double err = fabs(u - exp(-T));
      printf("  n=%5d dt=%.3e err=%.6e", n, dt, err);
      if (prev > 0) printf(" order=%.2f", log(prev/err)/log(2.0));
      printf("\n");
      prev = err;
    }
  }
  return 0;
}
