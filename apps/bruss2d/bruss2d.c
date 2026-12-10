/* -----------------------------------------------------------------
 * 2D Brusselator reaction-diffusion on the unit square.
 *
 *   u_t = du * (u_xx + u_yy) + a - (b+1) u + u^2 v
 *   v_t = dv * (v_xx + v_yy) + b u - u^2 v
 *
 * Homogeneous Neumann (zero-flux) boundaries on all four sides,
 * cell-vertex grid of nx x ny points, second-order central
 * differences.  The whole right-hand side is treated implicitly
 * with an ARKStep DIRK method; the Newton systems are solved with
 * the SUNDIALS band direct solver using an analytic band Jacobian.
 *
 * Unknowns are interleaved by species at every grid point.
 *
 * Usage:  bruss2d [nx ny tf [outfile]]
 * ---------------------------------------------------------------*/

#include <arkode/arkode_arkstep.h>
#include <math.h>
#include <nvector/nvector_serial.h>
#include <stdio.h>
#include <stdlib.h>
#include <sundials/sundials_types.h>
#include <sunlinsol/sunlinsol_band.h>
#include <sunmatrix/sunmatrix_band.h>

#define NV 2 /* species per grid point */

typedef struct
{
  sunindextype nx, ny;
  sunindextype sx, sy; /* index strides of one grid step in x and y */
  sunrealtype dx, dy;
  sunrealtype a, b, du, dv;
} UserData;

/* index of species c at grid point (i,j) */
#define IDX(ud, i, j, c) ((i) * (ud)->sx + (j) * (ud)->sy + (c))

static void setup_layout(UserData* ud)
{
  /* Species stay interleaved at every grid point.  Choose which spatial
     axis runs fastest in memory so that the shorter grid line is the
     fast axis: the band half-width is governed by the stride to a
     neighbouring line along the slow axis (see band_halfwidth), so this
     keeps the Jacobian bandwidth (and the banded LU storage) minimal for
     rectangular grids of either orientation. */
  if (ud->nx <= ud->ny)
  {
    /* x runs fastest, species interleaved */
    ud->sx = NV;
    ud->sy = NV * ud->nx;
  }
  else
  {
    /* y runs fastest, species interleaved */
    ud->sx = NV * ud->ny;
    ud->sy = NV;
  }
}

static sunindextype band_halfwidth(const UserData* ud)
{
  /* Largest index distance to a coupled unknown.  The interleaved species
     couple at distance 1 and fast-axis neighbours at distance NV; the
     furthest entries are the slow-axis grid-line neighbours, one fast-axis
     line length (NV points per point) away. */
  sunindextype nfast = (ud->nx <= ud->ny) ? ud->nx : ud->ny;
  return NV * nfast;
}

/* reflect an out-of-range neighbour index for zero-flux boundaries */
static sunindextype refl(sunindextype k, sunindextype n)
{
  if (k < 0) { return 1; }
  if (k >= n) { return n - 2; }
  return k;
}

static int frhs(sunrealtype t, N_Vector y, N_Vector ydot, void* user_data)
{
  UserData* ud     = (UserData*)user_data;
  sunrealtype* Y   = N_VGetArrayPointer(y);
  sunrealtype* D   = N_VGetArrayPointer(ydot);
  sunindextype nx  = ud->nx, ny = ud->ny, i, j;
  sunrealtype cxu  = ud->du / (ud->dx * ud->dx);
  sunrealtype cyu  = ud->du / (ud->dy * ud->dy);
  sunrealtype cxv  = ud->dv / (ud->dx * ud->dx);
  sunrealtype cyv  = ud->dv / (ud->dy * ud->dy);
  sunrealtype a = ud->a, b = ud->b;

  for (j = 0; j < ny; j++)
  {
    sunindextype jm = refl(j - 1, ny), jp = refl(j + 1, ny);
    for (i = 0; i < nx; i++)
    {
      sunindextype im = refl(i - 1, nx), ip = refl(i + 1, nx);
      sunrealtype u = Y[IDX(ud, i, j, 0)], v = Y[IDX(ud, i, j, 1)];
      sunrealtype lu = cxu * (Y[IDX(ud, im, j, 0)] - 2.0 * u +
                              Y[IDX(ud, ip, j, 0)]) +
                       cyu * (Y[IDX(ud, i, jm, 0)] - 2.0 * u +
                              Y[IDX(ud, i, jp, 0)]);
      sunrealtype lv = cxv * (Y[IDX(ud, im, j, 1)] - 2.0 * v +
                              Y[IDX(ud, ip, j, 1)]) +
                       cyv * (Y[IDX(ud, i, jm, 1)] - 2.0 * v +
                              Y[IDX(ud, i, jp, 1)]);
      D[IDX(ud, i, j, 0)] = lu + a - (b + 1.0) * u + u * u * v;
      D[IDX(ud, i, j, 1)] = lv + b * u - u * u * v;
    }
  }
  return 0;
}

static int jac(sunrealtype t, N_Vector y, N_Vector fy, SUNMatrix J,
               void* user_data, N_Vector t1, N_Vector t2, N_Vector t3)
{
  UserData* ud    = (UserData*)user_data;
  sunrealtype* Y  = N_VGetArrayPointer(y);
  sunindextype nx = ud->nx, ny = ud->ny, i, j, c;
  sunrealtype cx[NV], cy[NV];
  cx[0] = ud->du / (ud->dx * ud->dx);
  cy[0] = ud->du / (ud->dy * ud->dy);
  cx[1] = ud->dv / (ud->dx * ud->dx);
  cy[1] = ud->dv / (ud->dy * ud->dy);

  SUNMatZero(J);
  for (j = 0; j < ny; j++)
  {
    sunindextype jm = refl(j - 1, ny), jp = refl(j + 1, ny);
    for (i = 0; i < nx; i++)
    {
      sunindextype im = refl(i - 1, nx), ip = refl(i + 1, nx);
      sunrealtype u = Y[IDX(ud, i, j, 0)], v = Y[IDX(ud, i, j, 1)];
      for (c = 0; c < NV; c++)
      {
        sunindextype k = IDX(ud, i, j, c);
        SM_ELEMENT_B(J, k, k) += -2.0 * (cx[c] + cy[c]);
        SM_ELEMENT_B(J, k, IDX(ud, im, j, c)) += cx[c];
        SM_ELEMENT_B(J, k, IDX(ud, ip, j, c)) += cx[c];
        SM_ELEMENT_B(J, k, IDX(ud, i, jm, c)) += cy[c];
        SM_ELEMENT_B(J, k, IDX(ud, i, jp, c)) += cy[c];
      }
      {
        sunindextype ku = IDX(ud, i, j, 0), kv = IDX(ud, i, j, 1);
        SM_ELEMENT_B(J, ku, ku) += -(ud->b + 1.0) + 2.0 * u * v;
        SM_ELEMENT_B(J, ku, kv) += u * u;
        SM_ELEMENT_B(J, kv, ku) += ud->b - 2.0 * u * v;
        SM_ELEMENT_B(J, kv, kv) += -u * u;
      }
    }
  }
  return 0;
}

static int check(int flag, const char* what)
{
  if (flag < 0)
  {
    fprintf(stderr, "bruss2d: %s failed with flag %d\n", what, flag);
    return 1;
  }
  return 0;
}

int main(int argc, char* argv[])
{
  UserData ud;
  SUNContext ctx;
  N_Vector y;
  SUNMatrix A;
  SUNLinearSolver LS;
  void* mem;
  sunrealtype *Y, t, tout, tf = 20.0;
  sunrealtype reltol = 1.0e-6, abstol = 1.0e-9;
  sunindextype i, j, NEQ, bw;
  const char* outfile = NULL;
  int flag, iout, nout = 10;
  long int nst, nst_a, nfi, nsetups, nje, nni, ncfn, netf;

  ud.nx = 48;
  ud.ny = 48;
  if (argc > 2)
  {
    ud.nx = atol(argv[1]);
    ud.ny = atol(argv[2]);
  }
  if (argc > 3) { tf = atof(argv[3]); }
  if (argc > 4) { outfile = argv[4]; }
  if (ud.nx < 3 || ud.ny < 3 || tf <= 0.0)
  {
    fprintf(stderr, "usage: bruss2d [nx ny tf [outfile]]  (nx, ny >= 3)\n");
    return 2;
  }

  ud.a  = 1.0;
  ud.b  = 3.4;
  ud.du = 2.0e-3;
  ud.dv = 2.0e-3;
  ud.dx = 1.0 / (ud.nx - 1);
  ud.dy = 1.0 / (ud.ny - 1);
  setup_layout(&ud);
  NEQ = NV * ud.nx * ud.ny;
  bw  = band_halfwidth(&ud);

  if (SUNContext_Create(SUN_COMM_NULL, &ctx)) { return 1; }
  y = N_VNew_Serial(NEQ, ctx);
  Y = N_VGetArrayPointer(y);
  for (j = 0; j < ud.ny; j++)
  {
    for (i = 0; i < ud.nx; i++)
    {
      sunrealtype x = i * ud.dx, yy = j * ud.dy;
      Y[IDX(&ud, i, j, 0)] = ud.a + 0.5 * cos(M_PI * x) * cos(2.0 * M_PI * yy);
      Y[IDX(&ud, i, j, 1)] = ud.b / ud.a + 0.3 * sin(M_PI * x * yy);
    }
  }

  mem = ARKStepCreate(NULL, frhs, 0.0, y, ctx);
  if (mem == NULL) { return 1; }
  if (check(ARKodeSetUserData(mem, &ud), "ARKodeSetUserData")) { return 1; }
  if (check(ARKodeSStolerances(mem, reltol, abstol), "ARKodeSStolerances"))
  {
    return 1;
  }
  A  = SUNBandMatrix(NEQ, bw, bw, ctx);
  LS = SUNLinSol_Band(y, A, ctx);
  if (A == NULL || LS == NULL) { return 1; }
  if (check(ARKodeSetLinearSolver(mem, LS, A), "ARKodeSetLinearSolver"))
  {
    return 1;
  }
  if (check(ARKodeSetJacFn(mem, jac), "ARKodeSetJacFn")) { return 1; }
  if (check(ARKodeSetAutonomous(mem, SUNTRUE), "ARKodeSetAutonomous"))
  {
    return 1;
  }
  /* extrapolate stage guesses from the previous step's interpolant */
  if (check(ARKodeSetPredictorMethod(mem, 1), "ARKodeSetPredictorMethod"))
  {
    return 1;
  }
  if (check(ARKodeSetMaxNumSteps(mem, 200000), "ARKodeSetMaxNumSteps"))
  {
    return 1;
  }

  printf("bruss2d: nx=%ld ny=%ld neq=%ld band=%ld tf=%g\n", (long)ud.nx,
         (long)ud.ny, (long)NEQ, (long)bw, (double)tf);
  t = 0.0;
  for (iout = 1; iout <= nout; iout++)
  {
    sunrealtype su = 0.0, sv = 0.0;
    tout = tf * iout / nout;
    flag = ARKodeEvolve(mem, tout, y, &t, ARK_NORMAL);
    if (check(flag, "ARKodeEvolve")) { break; }
    for (j = 0; j < ud.ny; j++)
    {
      for (i = 0; i < ud.nx; i++)
      {
        su += Y[IDX(&ud, i, j, 0)];
        sv += Y[IDX(&ud, i, j, 1)];
      }
    }
    printf("  t=%8.4f  mean(u)=%.8f  mean(v)=%.8f\n", (double)t,
           (double)(su / (ud.nx * ud.ny)), (double)(sv / (ud.nx * ud.ny)));
  }

  ARKodeGetNumSteps(mem, &nst);
  ARKodeGetNumStepAttempts(mem, &nst_a);
  ARKodeGetNumRhsEvals(mem, 1, &nfi);
  ARKodeGetNumLinSolvSetups(mem, &nsetups);
  ARKodeGetNumJacEvals(mem, &nje);
  ARKodeGetNumNonlinSolvIters(mem, &nni);
  ARKodeGetNumNonlinSolvConvFails(mem, &ncfn);
  ARKodeGetNumErrTestFails(mem, &netf);
  printf("stats: steps=%ld attempts=%ld nfi=%ld nsetups=%ld nje=%ld nni=%ld "
         "ncfn=%ld netf=%ld\n",
         nst, nst_a, nfi, nsetups, nje, nni, ncfn, netf);

  if (outfile != NULL)
  {
    FILE* fp = fopen(outfile, "w");
    if (fp == NULL) { return 1; }
    fprintf(fp, "%ld %ld %.17g\n", (long)ud.nx, (long)ud.ny, (double)t);
    for (j = 0; j < ud.ny; j++)
    {
      for (i = 0; i < ud.nx; i++)
      {
        fprintf(fp, "%.17g %.17g\n", (double)Y[IDX(&ud, i, j, 0)],
                (double)Y[IDX(&ud, i, j, 1)]);
      }
    }
    fclose(fp);
  }

  N_VDestroy(y);
  ARKodeFree(&mem);
  SUNLinSolFree(LS);
  SUNMatDestroy(A);
  SUNContext_Free(&ctx);
  return (flag < 0) ? 1 : 0;
}
