#include "solvers/weno/weno.h"

#include <chrono>
#include <cmath>
#include <iostream>

int main() {
  const int nodes = 4;
  const int nx = 40, ny = 23;
  iVec shape(2);
  shape << nx + 2 * (nodes - 1), ny + 2 * (nodes - 1);
  Mat data(shape.prod(), 2);
  for (int i = 0; i < shape(0); ++i) {
    for (int j = 0; j < shape(1); ++j) {
      const int row = i * shape(1) + j;
      const double tracer = std::sin(i * 0.41) + 0.25 * (j >= ny / 2);
      data(row, 0) = tracer;
      data(row, 1) = tracer * 1e25;
    }
  }
  WenoSolver reconstruction(shape, nodes, 2);
  const auto start = std::chrono::steady_clock::now();
  const Mat field = reconstruction.reconstruction(data);
  long different = 0;
  for (int i = 0; i < field.rows(); ++i) {
    const double converted = field(i, 1) * 1e-25;
    if (!std::isfinite(converted) || std::abs(converted - field(i, 0)) > 1e-4)
      ++different;
  }
  auto span = std::chrono::steady_clock::now() - start;
  std::cout << "unit_disagreements " << different << " / " << field.rows() << "\n";
  std::cout << "reconstruction_us "
            << std::chrono::duration_cast<std::chrono::microseconds>(span).count()
            << "\n";
}
