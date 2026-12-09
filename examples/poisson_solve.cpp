// Solve the HPCG 27-point Poisson problem on a single nx x ny x nz box with
// multigrid-preconditioned CG until the relative residual drops below a
// tolerance, and print iteration count, residual and error.
//
// Usage: bin/poisson_solve nx ny nz [tolerance] [max_iter]

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>

#include "hpcg.hpp"
#include "Geometry.hpp"
#include "SparseMatrix.hpp"
#include "Vector.hpp"
#include "CGData.hpp"
#include "CG.hpp"
#include "GenerateGeometry.hpp"
#include "GenerateProblem.hpp"
#include "GenerateCoarseProblem.hpp"
#include "SetupHalo.hpp"
#include "OptimizeProblem.hpp"
#include "mytimer.hpp"

int main(int argc, char * argv[]) {
  if (argc < 4) {
    std::fprintf(stderr, "usage: %s nx ny nz [tolerance] [max_iter]\n", argv[0]);
    return 2;
  }
  local_int_t nx = std::atoi(argv[1]), ny = std::atoi(argv[2]), nz = std::atoi(argv[3]);
  double tolerance = argc > 4 ? std::atof(argv[4]) : 1.0e-9;
  int max_iter = argc > 5 ? std::atoi(argv[5]) : 500;
  if (nx < 2 || ny < 2 || nz < 2) {
    std::fprintf(stderr, "grid dimensions must be >= 2\n");
    return 2;
  }
  HPCG_fout.open("hpcg_poisson.log");

  double t0 = mytimer();
  Geometry * geom = new Geometry;
  GenerateGeometry(1, 0, 1, 0, 0, 0, nx, ny, nz, 1, 1, 1, geom);

  SparseMatrix A;
  InitializeSparseMatrix(A, geom);
  Vector b, x, xexact;
  GenerateProblem(A, &b, &x, &xexact);
  SetupHalo(A);
  int numberOfMgLevels = 4; // Number of levels including first
  SparseMatrix * curLevelMatrix = &A;
  for (int level = 1; level < numberOfMgLevels; ++level) {
    GenerateCoarseProblem(*curLevelMatrix);
    curLevelMatrix = curLevelMatrix->Ac;
  }
  CGData data;
  InitializeSparseCGData(A, data);
  OptimizeProblem(A, data, b, x, xexact);
  double tsetup = mytimer() - t0;

  int niters = 0;
  double normr = 0.0, normr0 = 0.0;
  double times[8] = {0};
  ZeroVector(x);
  t0 = mytimer();
  CG(A, data, b, x, max_iter, tolerance, niters, normr, normr0, &times[0], true);
  double tsolve = mytimer() - t0;

  double maxerr = 0.0;
  for (local_int_t i = 0; i < A.localNumberOfRows; ++i) {
    double e = std::fabs(x.values[i] - xexact.values[i]);
    if (e > maxerr) maxerr = e;
  }
  std::printf("grid %d x %d x %d  levels %d\n", (int)nx, (int)ny, (int)nz, numberOfMgLevels);
  std::printf("iterations %d  rel_residual %.3e  max_error %.3e\n", niters, normr / normr0, maxerr);
  std::printf("setup %.3f s  solve %.3f s\n", tsetup, tsolve);
  std::fflush(stdout);

  DeleteCGData(data);
  DeleteMatrix(A); // also releases the geometry
  DeleteVector(b);
  DeleteVector(x);
  DeleteVector(xexact);
  HPCG_fout.close();
  return niters < max_iter ? 0 : 1;
}
