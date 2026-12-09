/*! @file CompactSchemeInitialize.c
    @brief Initializes the compact schemes
    @author Debojyoti Ghosh
*/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <interpolation.h>
#include <mpivars.h>
#include <hypar.h>

/*!
  This function initializes the compact finite-difference methods: allocates the arrays
  to store the tridiagonal system.
*/
int CompactSchemeInitialize(
                              void *s,      /*!< Solver object of type #HyPar */
                              void *m,      /*!< MPI object of type #MPIVariables */
                              char *type    /*!< Type of interpolation */
                           )
{
  HyPar         *solver = (HyPar*) s;
  MPIVariables  *mpi    = (MPIVariables*) m;
  CompactScheme *compact   = (CompactScheme*) solver->compact;

  int nvars = solver->nvars;
  int ndims = solver->ndims;

  int size = 1, d;
#ifdef serial
  if (    (!strcmp(solver->spatial_scheme_hyp,_FIFTH_ORDER_CRWENO_))
       && (!strcmp(solver->interp_type,_COMPONENTS_)) ) {
    /* Lines are solved in blocks of at most _CRWENO_LINE_BLOCK_ lines (see
       Interp1PrimFifthOrderCRWENO()). The workspace must hold the largest
       block of lines over all the interpolation directions: for each direction,
       the number of lines in a block is the smaller of _CRWENO_LINE_BLOCK_
       and the number of 1D lines along that direction. */
    size = 0;
    for (d=0; d<solver->ndims; d++) {
      /* number of 1D lines along dimension d */
      int N_outer = 1, i;
      for (i=0; i<solver->ndims; i++) if (i != d) N_outer *= solver->dim_local[i];
      int nlines = (N_outer < _CRWENO_LINE_BLOCK_ ? N_outer : _CRWENO_LINE_BLOCK_);
      int size_d = nlines * (solver->dim_local[d]+1);
      size = (size_d > size ? size_d : size);
    }
  } else {
    for (d=0; d<solver->ndims; d++) size *= (solver->dim_local[d]+1);
  }
#else
  for (d=0; d<solver->ndims; d++) size *= (solver->dim_local[d]+1);
#endif
  size *= solver->nvars;
  if (!strcmp(solver->interp_type,_CHARACTERISTIC_)) size *= solver->nvars;

  compact->A = (double*) calloc (size, sizeof(double));
  compact->B = (double*) calloc (size, sizeof(double));
  compact->C = (double*) calloc (size, sizeof(double));
  compact->R = (double*) calloc (size, sizeof(double));

#ifndef serial
  /* these are used to exchange data across MPI ranks only */
  compact->sendbuf = (double*) calloc (size, sizeof(double));
  compact->recvbuf = (double*) calloc (size, sizeof(double));
#endif

  return(0);
}
