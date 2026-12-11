/*****************************************************************************
 *
 *  gradient_3d_27pt_wall.h
 *
 *  Fast 27-point gradient stencil for a scalar field between flat,
 *  axis-aligned no-flux walls (a subset of the "solid" stencil case).
 *
 *  The discrete operator is identical to that produced by
 *  grad_3d_27pt_solid_kernel(): links terminating on a boundary site
 *  contribute zero, so a boundary neighbour is treated as a ghost
 *  holding the fluid site's own value. This routine exploits the fact
 *  that flat walls occupy complete lattice planes, avoiding the
 *  per-site, per-link map and wetting bookkeeping of the general
 *  solid routine.
 *
 *  Only a single wall normal direction is supported (e.g. walls in z);
 *  the general solid stencil must be used for more complicated
 *  geometries or non-uniform wetting.
 *
 *  Edinburgh Soft Matter and Statistical Physics Group and
 *  Edinburgh Parallel Computing Centre
 *
 *****************************************************************************/

#ifndef GRADIENT_3D_27PT_WALL_H
#define GRADIENT_3D_27PT_WALL_H

#include "map.h"
#include "symmetric.h"
#include "field_grad.h"

/* Register the map/free energy and identify the wall normal.
 * Returns non-zero if the boundary geometry is not a single set of
 * flat axis-aligned walls (caller must retain the solid stencil). */

__host__ int grad_3d_27pt_wall_fe_set(fe_symm_t * fe, map_t * map,
				      int * isvalid);

__host__ int grad_3d_27pt_wall_d2(field_grad_t * fgrad);

#endif
