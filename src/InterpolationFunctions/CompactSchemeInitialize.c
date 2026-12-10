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
    /* One tridiagonal solve processes all grid lines along one dimension:
       size for the largest such line count across dimensions. This holds the
       full system for any single solve without over-allocating (the previous
       fixed-line-block sizing both wasted memory in 1D and forced repeated
       solves in multi-D). */
    int maxlines = 0;
    for (d=0; d<solver->ndims; d++) {
      int lines = 1, i;
      for (i=0; i<solver->ndims; i++)
        lines *= (i == d ? (solver->dim_local[i]+1) : solver->dim_local[i]);
      if (lines > maxlines) maxlines = lines;
    }
    size = maxlines;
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

  compact->sendbuf = (double*) calloc (size, sizeof(double));
  compact->recvbuf = (double*) calloc (size, sizeof(double));

  return(0);
}
