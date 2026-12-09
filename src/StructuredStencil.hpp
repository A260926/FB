
//@HEADER
// ***************************************************
//
// HPCG: High Performance Conjugate Gradient Benchmark
//
// ***************************************************
//@HEADER

/*!
 @file StructuredStencil.hpp

 Memory-light evaluation of the regular 27-point 3D Poisson stencil used by
 the single-process HPCG problem.

 The discretized operator is the same 27-point box stencil produced by
 GenerateProblem_ref: diagonal coefficient 26.0 (or the per-row value stored
 in SparseMatrix::stencilDiag, which TestCG temporarily scales) and -1.0 for
 every in-bounds neighbour.  Instead of keeping three copies of the adjacency
 (global indices, local indices and per-row value slots), the topology is
 implicit in the grid geometry and only the diagonal vector is stored.

 The entry enumeration order (sz outer, sy middle, sx inner, with the same
 global-coordinate bounds tests) and the floating-point accumulation order
 match ComputeSPMV_ref and the reference forward/back Gauss-Seidel sweeps
 exactly, so the numerical results and CG iteration counts are unchanged.

 This path is only used for the serial (HPCG_NO_MPI), single-process regular
 box configuration; the general sparse storage path remains available for
 MPI / unstructured use.
*/

#ifndef STRUCTURED_STENCIL_HPP
#define STRUCTURED_STENCIL_HPP

#include "Geometry.hpp"
#include "SparseMatrix.hpp"
#include "Vector.hpp"

namespace hpcg_structured {

/*!
  Number of valid (in-bounds) stencil entries for one local grid point,
  computed with the same bounds logic as GenerateProblem_ref.
*/
inline local_int_t RowNnz(const Geometry & g, local_int_t iz,
                          local_int_t iy, local_int_t ix) {
  global_int_t giz = g.giz0 + iz;
  global_int_t giy = g.giy0 + iy;
  global_int_t gix = g.gix0 + ix;
  local_int_t nnz = 0;
  for (int sz = -1; sz <= 1; ++sz) {
    if (giz + sz > -1 && giz + sz < g.gnz) {
      for (int sy = -1; sy <= 1; ++sy) {
        if (giy + sy > -1 && giy + sy < g.gny) {
          for (int sx = -1; sx <= 1; ++sx) {
            if (gix + sx > -1 && gix + sx < g.gnx) ++nnz;
          }
        }
      }
    }
  }
  return nnz;
}

/*!
  Structured equivalent of ComputeSPMV_ref for a structuredStencil matrix:
  y = A*x, with identical entry order and accumulation sequence.
*/
inline void SpMV(const SparseMatrix & A, const Vector & x, Vector & y) {
  const Geometry & g = *A.geom;
  const double * const xv = x.values;
  double * const yv = y.values;
  const double * const diag = A.stencilDiag;
  const global_int_t planeGlobal = g.gnx * g.gny;

  for (local_int_t iz = 0; iz < g.nz; ++iz) {
    const global_int_t giz = g.giz0 + iz;
    for (local_int_t iy = 0; iy < g.ny; ++iy) {
      const global_int_t giy = g.giy0 + iy;
      for (local_int_t ix = 0; ix < g.nx; ++ix) {
        const global_int_t gix = g.gix0 + ix;
        const local_int_t row = iz * g.nx * g.ny + iy * g.nx + ix;
        const global_int_t globalRow = giz * planeGlobal + giy * g.gnx + gix;
        double sum = 0.0;
        for (int sz = -1; sz <= 1; ++sz) {
          if (!(giz + sz > -1 && giz + sz < g.gnz)) continue;
          for (int sy = -1; sy <= 1; ++sy) {
            if (!(giy + sy > -1 && giy + sy < g.gny)) continue;
            for (int sx = -1; sx <= 1; ++sx) {
              if (!(gix + sx > -1 && gix + sx < g.gnx)) continue;
              const global_int_t curColGlobal =
                  globalRow + (global_int_t) sz * planeGlobal
                            + (global_int_t) sy * g.gnx + sx;
              const double coef = (curColGlobal == globalRow) ? diag[row] : -1.0;
              // In the serial single-process box configuration global and
              // local column ids coincide.
              const local_int_t curCol = (local_int_t) curColGlobal;
              sum += coef * xv[curCol];
            }
          }
        }
        yv[row] = sum;
      }
    }
  }
}

/*!
  Structured equivalent of ComputeSYMGS_ref (restored reference kernel):
  one forward sweep in increasing flat-row order followed by one backward
  sweep in decreasing flat-row order, including the reference diagonal
  correction and division.
*/
inline void SymGS(const SparseMatrix & A, const Vector & r, Vector & x) {
  const Geometry & g = *A.geom;
  const double * const rv = r.values;
  double * const xv = x.values;
  const double * const diag = A.stencilDiag;
  const global_int_t planeGlobal = g.gnx * g.gny;

  // Forward sweep (flat row order i = 0 .. nrow-1).
  for (local_int_t iz = 0; iz < g.nz; ++iz) {
    const global_int_t giz = g.giz0 + iz;
    for (local_int_t iy = 0; iy < g.ny; ++iy) {
      const global_int_t giy = g.giy0 + iy;
      for (local_int_t ix = 0; ix < g.nx; ++ix) {
        const global_int_t gix = g.gix0 + ix;
        const local_int_t i = iz * g.nx * g.ny + iy * g.nx + ix;
        const global_int_t globalRow = giz * planeGlobal + giy * g.gnx + gix;
        double sum = rv[i];
        for (int sz = -1; sz <= 1; ++sz) {
          if (!(giz + sz > -1 && giz + sz < g.gnz)) continue;
          for (int sy = -1; sy <= 1; ++sy) {
            if (!(giy + sy > -1 && giy + sy < g.gny)) continue;
            for (int sx = -1; sx <= 1; ++sx) {
              if (!(gix + sx > -1 && gix + sx < g.gnx)) continue;
              const global_int_t curColGlobal =
                  globalRow + (global_int_t) sz * planeGlobal
                            + (global_int_t) sy * g.gnx + sx;
              const double coef = (curColGlobal == globalRow) ? diag[i] : -1.0;
              const local_int_t curCol = (local_int_t) curColGlobal;
              sum -= coef * xv[curCol];
            }
          }
        }
        sum += xv[i] * diag[i]; // Remove diagonal contribution from loop
        xv[i] = sum / diag[i];
      }
    }
  }

  // Back sweep (flat row order i = nrow-1 .. 0), expressed as descending
  // nested loops so no index division is needed.
  for (local_int_t iz = g.nz - 1; iz >= 0; --iz) {
    const global_int_t giz = g.giz0 + iz;
    for (local_int_t iy = g.ny - 1; iy >= 0; --iy) {
      const global_int_t giy = g.giy0 + iy;
      for (local_int_t ix = g.nx - 1; ix >= 0; --ix) {
        const global_int_t gix = g.gix0 + ix;
        const local_int_t i = iz * g.nx * g.ny + iy * g.nx + ix;
        const global_int_t globalRow = giz * planeGlobal + giy * g.gnx + gix;
        double sum = rv[i];
        for (int sz = -1; sz <= 1; ++sz) {
          if (!(giz + sz > -1 && giz + sz < g.gnz)) continue;
          for (int sy = -1; sy <= 1; ++sy) {
            if (!(giy + sy > -1 && giy + sy < g.gny)) continue;
            for (int sx = -1; sx <= 1; ++sx) {
              if (!(gix + sx > -1 && gix + sx < g.gnx)) continue;
              const global_int_t curColGlobal =
                  globalRow + (global_int_t) sz * planeGlobal
                            + (global_int_t) sy * g.gnx + sx;
              const double coef = (curColGlobal == globalRow) ? diag[i] : -1.0;
              const local_int_t curCol = (local_int_t) curColGlobal;
              sum -= coef * xv[curCol];
            }
          }
        }
        sum += xv[i] * diag[i]; // Remove diagonal contribution from loop
        xv[i] = sum / diag[i];
      }
    }
  }
}

} // namespace hpcg_structured

#endif // STRUCTURED_STENCIL_HPP
