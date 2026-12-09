#include <cstdio>
#include "idefix.hpp"
#include "setup.hpp"

static real omega0;
static int nlevels;
static real rcoarse;
static int coarsenDir;

void CoarsenFunction(DataBlock &data) {
  if(coarsenDir == JDIR) {
    IdefixArray2D<int> lev = data.coarseningLevel[JDIR];
    IdefixArray1D<real> r = data.x[IDIR];
    const int nl = nlevels;
    const real rc = rcoarse;
    const real r0 = data.mygrid->xbeg[IDIR];
    idefix_for("set_coarsening_x2", 0, lev.extent(0), 0, lev.extent(1),
      KOKKOS_LAMBDA(int k, int i) {
        int l = 1;
        if(r(i) < rc) l = 1 + static_cast<int>(nl*(rc - r(i))/(rc - r0) + 0.5);
        if(l > nl) l = nl;
        lev(k,i) = l;
      });
  } else {
    IdefixArray2D<int> lev = data.coarseningLevel[IDIR];
    IdefixArray1D<real> th = data.x[JDIR];
    const int nl = nlevels;
    idefix_for("set_coarsening_x1", 0, lev.extent(0), 0, lev.extent(1),
      KOKKOS_LAMBDA(int k, int j) {
        real d = fabs(th(j) - 0.5*M_PI);
        int l = 1 + static_cast<int>(nl*d/(0.25*M_PI));
        if(l > nl) l = nl;
        lev(k,j) = l;
      });
  }
}

void Diagnostics(DataBlock &data) {
  data.hydro->ConvertPrimToCons();
  auto Uc = data.hydro->Uc;
  auto dV = data.dV;
  auto r = data.x[IDIR];
  auto th = data.x[JDIR];
  real m = 0, lz = 0, e = 0;
  idefix_reduce("mass", data.beg[KDIR], data.end[KDIR], data.beg[JDIR], data.end[JDIR],
      data.beg[IDIR], data.end[IDIR],
      KOKKOS_LAMBDA (int k, int j, int i, real &c) { c += dV(k,j,i)*Uc(RHO,k,j,i); },
      Kokkos::Sum<real>(m));
  idefix_reduce("lz", data.beg[KDIR], data.end[KDIR], data.beg[JDIR], data.end[JDIR],
      data.beg[IDIR], data.end[IDIR],
      KOKKOS_LAMBDA (int k, int j, int i, real &c) {
        c += dV(k,j,i)*Uc(MX3,k,j,i)*r(i)*sin(th(j)); },
      Kokkos::Sum<real>(lz));
  idefix_reduce("etot", data.beg[KDIR], data.end[KDIR], data.beg[JDIR], data.end[JDIR],
      data.beg[IDIR], data.end[IDIR],
      KOKKOS_LAMBDA (int k, int j, int i, real &c) { c += dV(k,j,i)*Uc(ENG,k,j,i); },
      Kokkos::Sum<real>(e));
  FILE *f = fopen("conservation.dat", "a");
  if(f) {
    fprintf(f, "%.10e %.17e %.17e %.17e\n", data.t, m, lz, e);
    fclose(f);
  }
}

Setup::Setup(Input &input, Grid &grid, DataBlock &data, Output &output) {
  omega0 = input.GetOrSet<real>("Setup", "omega", 0, 0.5);
  nlevels = input.GetOrSet<int>("Setup", "levels", 0, 3);
  rcoarse = input.GetOrSet<real>("Setup", "rcoarse", 0, 2.0);
  coarsenDir = input.GetOrSet<int>("Setup", "coarsenDir", 0, 1);
  if(data.haveGridCoarsening) data.EnrollGridCoarseningLevels(&CoarsenFunction);
  output.EnrollAnalysis(&Diagnostics);
}

void Setup::InitFlow(DataBlock &data) {
  DataBlockHost d(data);
  for(int k = 0; k < d.np_tot[KDIR] ; k++) {
    for(int j = 0; j < d.np_tot[JDIR] ; j++) {
      for(int i = 0; i < d.np_tot[IDIR] ; i++) {
        real r = d.x[IDIR](i);
        real th = d.x[JDIR](j);
        real R = r*sin(th);
        d.Vc(RHO,k,j,i) = 1.0 + 0.3*cos(3.0*th)*exp(-(r-1.8)*(r-1.8)/0.1);
        d.Vc(PRS,k,j,i) = 1.0;
        d.Vc(VX1,k,j,i) = 0.0;
        d.Vc(VX2,k,j,i) = 0.0;
        real dr = r-1.8, dz = r*(th-0.5*M_PI);
        d.Vc(VX3,k,j,i) = omega0*R*exp(-(dr*dr+dz*dz)/(0.25*0.25));
      }
    }
  }
  d.SyncToDevice();
}

void MakeAnalysis(DataBlock & data) {}
