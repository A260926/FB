
//@HEADER
// ***************************************************
//
// HPCG: High Performance Conjugate Gradient Benchmark
//
// Contact:
// Michael A. Heroux ( maherou@sandia.gov)
// Jack Dongarra     (dongarra@eecs.utk.edu)
// Piotr Luszczek    (luszczek@eecs.utk.edu)
//
// ***************************************************
//@HEADER

/*!
 @file WriteProblem.cpp

 HPCG routine
 */

#include <cstdio>
#include "WriteProblem.hpp"
#include "StructuredStencil.hpp"


/*!
  Routine to dump:
   - matrix in row, col, val format for analysis with MATLAB
   - x, xexact, b as simple arrays of numbers.

   Writes to A.dat, x.dat, xexact.dat and b.dat, respectivly.

   NOTE:  THIS CODE ONLY WORKS ON SINGLE PROCESSOR RUNS

   Read into MATLAB using:

       load A.dat
       A=spconvert(A);
       load x.dat
       load xexact.dat
       load b.dat

  @param[in] geom   The description of the problem's geometry.
  @param[in] A      The known system matrix
  @param[in] b      The known right hand side vector
  @param[in] x      The solution vector computed by CG iteration
  @param[in] xexact Generated exact solution

  @return Returns with -1 if used with more than one MPI process. Returns with 0 otherwise.

  @see GenerateProblem
*/
int WriteProblem( const Geometry & geom, const SparseMatrix & A,
    const Vector b, const Vector x, const Vector xexact) {

  if (geom.size!=1) return -1; //TODO Only works on one processor.  Need better error handler
  const global_int_t nrow = A.totalNumberOfRows;

  FILE * fA = 0, * fx = 0, * fxexact = 0, * fb = 0;
  fA = fopen("A.dat", "w");
  fx = fopen("x.dat", "w");
  fxexact = fopen("xexact.dat", "w");
  fb = fopen("b.dat", "w");

  if (! fA || ! fx || ! fxexact || ! fb) {
    if (fb) fclose(fb);
    if (fxexact) fclose(fxexact);
    if (fx) fclose(fx);
    if (fA) fclose(fA);
    return -1;
  }

  if (A.structuredStencil) {
    // Dump the implicit structured stencil in the same row/col/val format.
    const Geometry & g = *A.geom;
    const global_int_t planeGlobal = g.gnx*g.gny;
    for (local_int_t iz=0; iz<g.nz; ++iz) {
      global_int_t giz = g.giz0+iz;
      for (local_int_t iy=0; iy<g.ny; ++iy) {
        global_int_t giy = g.giy0+iy;
        for (local_int_t ix=0; ix<g.nx; ++ix) {
          global_int_t gix = g.gix0+ix;
          local_int_t row = iz*g.nx*g.ny+iy*g.nx+ix;
          global_int_t globalRow = giz*planeGlobal+giy*g.gnx+gix;
          for (int sz=-1; sz<=1; ++sz) {
            if (!(giz+sz>-1 && giz+sz<g.gnz)) continue;
            for (int sy=-1; sy<=1; ++sy) {
              if (!(giy+sy>-1 && giy+sy<g.gny)) continue;
              for (int sx=-1; sx<=1; ++sx) {
                if (!(gix+sx>-1 && gix+sx<g.gnx)) continue;
                global_int_t curCol = globalRow + (global_int_t)sz*planeGlobal
                                    + (global_int_t)sy*g.gnx + sx;
                double val = (curCol==globalRow) ? A.stencilDiag[row] : -1.0;
                fprintf(fA, " %lld %lld %22.16e\n",
                        (long long)(globalRow+1), (long long)(curCol+1), val);
              }
            }
          }
          fprintf(fx, "%22.16e\n",x.values[row]);
          fprintf(fxexact, "%22.16e\n",xexact.values[row]);
          fprintf(fb, "%22.16e\n",b.values[row]);
        }
      }
    }
    fclose(fA); fclose(fx); fclose(fxexact); fclose(fb);
    return 0;
  }

  for (global_int_t i=0; i< nrow; i++) {
    const double * const currentRowValues = A.matrixValues[i];
    const global_int_t * const currentRowIndices = A.mtxIndG[i];
    const int currentNumberOfNonzeros = A.nonzerosInRow[i];
    for (int j=0; j< currentNumberOfNonzeros; j++)
#ifdef HPCG_NO_LONG_LONG
      fprintf(fA, " %d %d %22.16e\n",i+1,(global_int_t)(currentRowIndices[j]+1),currentRowValues[j]);
#else
      fprintf(fA, " %lld %lld %22.16e\n",i+1,(global_int_t)(currentRowIndices[j]+1),currentRowValues[j]);
#endif
    fprintf(fx, "%22.16e\n",x.values[i]);
    fprintf(fxexact, "%22.16e\n",xexact.values[i]);
    fprintf(fb, "%22.16e\n",b.values[i]);
  }

  fclose(fA);
  fclose(fx);
  fclose(fxexact);
  fclose(fb);
  return 0;
}
