/*****************************************************************************
 *
 *  gradient_3d_27pt_wall.c
 *
 *  Fast 27-point gradient stencil for flat, axis-aligned, neutral
 *  no-flux walls and a scalar order parameter.
 *
 *  This is a restricted form of gradient_3d_27pt_solid.c.  In the
 *  solid routine, any link from a fluid site to a boundary site
 *  contributes zero to the gradient and Laplacian (for neutral walls,
 *  the wetting term -(C phi_b + H)/kappa vanishes because C = H = 0).
 *  When the boundaries are complete lattice planes, the nine links
 *  to a given neighbouring plane share the same fluid/boundary
 *  status, so the per-link map lookups and wetting bookkeeping can be
 *  replaced by two status checks per site.  The surviving
 *  contributions are accumulated in the same stencil order as the
 *  solid routine, giving bit-identical grad and delsq for the
 *  supported geometry.
 *
 *  Edinburgh Soft Matter and Statistical Physics Group and
 *  Edinburgh Parallel Computing Centre
 *
 *****************************************************************************/

#include <assert.h>

#include "pe.h"
#include "coords.h"
#include "kernel.h"
#include "gradient_3d_27pt_wall.h"

/* The link table must follow the same ordering as the solid stencil
 * so that the floating-point accumulation is bit-for-bit identical. */

#define NGRAD_ 27
static const int wall_cv[NGRAD_][3] = {{ 0, 0, 0},
				       {-1,-1,-1}, {-1,-1, 0}, {-1,-1, 1},
				       {-1, 0,-1}, {-1, 0, 0}, {-1, 0, 1},
				       {-1, 1,-1}, {-1, 1, 0}, {-1, 1, 1},
				       { 0,-1,-1}, { 0,-1, 0}, { 0,-1, 1},
				       { 0, 0,-1},             { 0, 0, 1},
				       { 0, 1,-1}, { 0, 1, 0}, { 0, 1, 1},
				       { 1,-1,-1}, { 1,-1, 0}, { 1,-1, 1},
				       { 1, 0,-1}, { 1, 0, 0}, { 1, 0, 1},
				       { 1, 1,-1}, { 1, 1, 0}, { 1, 1, 1}};

typedef struct wall_grad_s {
  int isvalid;     /* Geometry supports this restricted stencil */
  int axis;        /* Wall normal direction X, Y or Z */
  map_t * map;
  fe_symm_t * fe;
} wall_grad_t;

static wall_grad_t static_wall_grad = {0};

__global__ void grad_3d_27pt_wall_kernel(kernel_3d_t k3d,
						field_grad_t * fg,
						map_t * map,
						int axis);

/*****************************************************************************
 *
 *  grad_3d_27pt_wall_fe_set
 *
 *  Examine the free energy and map and register the fast stencil if
 *  the geometry is a single set of flat, neutral, axis-aligned walls
 *  (no colloids or other solid sites).  A non-zero return via isvalid
 *  = 0 leaves the caller to select the general solid stencil.
 *
 *****************************************************************************/

__host__ int grad_3d_27pt_wall_fe_set(fe_symm_t * fe, map_t * map,
				      int * isvalid) {

  int nlocal[3];
  int periodic[3];
  int nwall;
  int axis;
  int nsite;
  int nboundary;
  int nhalo;
  int coords[3];

  assert(fe);
  assert(map);
  assert(isvalid);

  *isvalid = 0;
  static_wall_grad.isvalid = 0;
  static_wall_grad.axis = -1;
  static_wall_grad.map = map;
  static_wall_grad.fe = fe;

  /* Neutral walls only: the dead-link contribution must be zero. */

  if (fe->param->c != 0.0 || fe->param->h != 0.0) return 0;

  cs_nlocal(fe->cs, nlocal);
  cs_periodic(fe->cs, periodic);
  cs_nhalo(fe->cs, &nhalo);

  /* Exactly one non-periodic direction, bounded by walls; the other
   * directions must remain periodic. */

  nwall = 0;
  axis = -1;
  for (int ia = 0; ia < 3; ia++) {
    if (periodic[ia] == 0) {
      nwall += 1;
      axis = ia;
    }
  }

  if (nwall != 1 || axis < 0) return 0;

  /* The map must contain only fluid sites and boundary sites, and
   * every boundary site must lie in one of the two wall planes (the
   * planes extend through the halo region).  Any colloid or porous
   * medium site, or a boundary off the wall planes, disqualifies the
   * restricted stencil. */

  cs_nsites(fe->cs, &nsite);
  nboundary = 0;
  for (int index = 0; index < nsite; index++) {
    int status = (int) map->status[addr_rank0(map->nsite, index)];
    if (status == MAP_FLUID) continue;
    if (status != MAP_BOUNDARY) return 0;

    cs_index_to_ijk(fe->cs, index, coords);
    if (coords[axis] != 0 && coords[axis] != nlocal[axis] + 1) return 0;
    nboundary += 1;
  }

  if (nboundary == 0) return 0;

  static_wall_grad.isvalid = 1;
  static_wall_grad.axis = axis;
  *isvalid = 1;

  return 0;
}

/*****************************************************************************
 *
 *  grad_3d_27pt_wall_d2
 *
 *****************************************************************************/

__host__ int grad_3d_27pt_wall_d2(field_grad_t * fgrad) {

  int nextra;
  int nlocal[3];

  assert(fgrad);
  assert(static_wall_grad.isvalid);
  assert(static_wall_grad.map);

  cs_nhalo(fgrad->field->cs, &nextra);
  nextra -= 1;
  cs_nlocal(fgrad->field->cs, nlocal);

  assert(nextra >= 0);

  {
    dim3 nblk = {};
    dim3 ntpb = {};
    cs_limits_t lim = {
      .imin = 1 - nextra, .imax = nlocal[X] + nextra,
      .jmin = 1 - nextra, .jmax = nlocal[Y] + nextra,
      .kmin = 1 - nextra, .kmax = nlocal[Z] + nextra
    };
    kernel_3d_t k3d = kernel_3d(fgrad->field->cs, lim);

    kernel_3d_launch_param(k3d.kiterations, &nblk, &ntpb);

    tdpLaunchKernel(grad_3d_27pt_wall_kernel, nblk, ntpb, 0, 0,
		    k3d, fgrad->target, static_wall_grad.map->target,
		    static_wall_grad.axis);

    tdpAssert( tdpPeekAtLastError() );
    tdpAssert( tdpDeviceSynchronize() );
  }

  return 0;
}

/****************************************************************************
 *
 *  grad_3d_27pt_wall_kernel
 *
 *  r9 and r18 are the normalisers of the 27-point fluid stencil.
 *  Links to a boundary plane are dead (zero contribution), matching
 *  the solid stencil with C = H = 0.
 *
 ****************************************************************************/

__global__ void grad_3d_27pt_wall_kernel(kernel_3d_t k3d,
						field_grad_t * fg,
						map_t * map,
						int axis) {
  int kindex = 0;
  const double r9 = (1.0/9.0);
  const double r18 = (1.0/18.0);

  /* Memory strides, matching kernel_3d_cs_index(). */
  const int zs = 1;
  const int ys = zs*(k3d.nlocal[Z] + 2*k3d.nhalo);
  const int xs = ys*(k3d.nlocal[Y] + 2*k3d.nhalo);

  for_simt_parallel(kindex, k3d.kiterations, 1) {

    int nop;
    int ic, jc, kc;
    int index;
    int n;
    int status;

    int ico[3];                 /* Coordinates one plane each side */
    int indexm;
    int indexp;
    int minus_dead;
    int plus_dead;

    field_t * phi = NULL;

    nop = fg->field->nf;
    phi = fg->field;

    ic = kernel_3d_ic(&k3d, kindex);
    jc = kernel_3d_jc(&k3d, kindex);
    kc = kernel_3d_kc(&k3d, kindex);

    index = kernel_3d_cs_index(&k3d, ic, jc, kc);
    map_status(map, index, &status);

    if (status != MAP_FLUID) continue;

    /* The wall planes are complete, so all nine links to the plane
     * on each side share the status of a single representative. */

    ico[X] = ic;
    ico[Y] = jc;
    ico[Z] = kc;
    ico[axis] -= 1;
    indexm = kernel_3d_cs_index(&k3d, ico[X], ico[Y], ico[Z]);
    map_status(map, indexm, &status);
    minus_dead = (status != MAP_FLUID);

    ico[axis] += 2;
    indexp = kernel_3d_cs_index(&k3d, ico[X], ico[Y], ico[Z]);
    map_status(map, indexp, &status);
    plus_dead = (status != MAP_FLUID);

    for (n = 0; n < nop; n++) {

      double dphi_sum = 0.0;
      double gradn[3] = {0.0, 0.0, 0.0};
      double phi0 = phi->data[addr_rank1(phi->nsites, nop, index, n)];

      /* Same link order as the solid stencil; dead links contribute
       * nothing and are skipped in the same positions.  Neighbour
       * addresses use stride increments rather than recomputing the
       * full coordinate index. */

      for (int p = 1; p < NGRAD_; p++) {

	int dw = wall_cv[p][axis];
	if ((dw == -1 && minus_dead) || (dw == +1 && plus_dead)) continue;

	{
	  int indexn = index
	    + wall_cv[p][X]*xs + wall_cv[p][Y]*ys + wall_cv[p][Z]*zs;
	  double dphi = phi->data[addr_rank1(phi->nsites, nop, indexn, n)]
	    - phi0;

	  dphi_sum += dphi;
	  for (int ia = 0; ia < 3; ia++) {
	    gradn[ia] += wall_cv[p][ia]*dphi;
	  }
	}
      }

      fg->delsq[addr_rank1(phi->nsites, nop, index, n)] = r9*dphi_sum;
      for (int ia = 0; ia < 3; ia++) {
	fg->grad[addr_rank2(phi->nsites, nop, 3, index, n, ia)] =
	  r18*gradn[ia];
      }
    }
  }

  return;
}
