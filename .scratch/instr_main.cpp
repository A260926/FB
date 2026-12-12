#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "linkage_vector.hpp"

extern long long gv_init, gv_range, gv_nn2, gv_inval, gv_inval_rows, gv_range_rows, gv_nn2_rows;
extern long long gv_range_max, gv_range_sum;

int main(int argc, char ** argv) {
  int dim = std::atoi(argv[2]);
  std::ifstream in(argv[1]);
  std::string line, id;
  std::vector<double> X;
  t_index n = 0;
  while (std::getline(in, line)) {
    if (line.empty() || line[0] == '#') continue;
    std::size_t comma = line.find(',');
    const char * p = line.c_str() + comma + 1;
    for (int k = 0; k < dim; ++k) {
      char * end = nullptr;
      double v = std::strtod(p, &end);
      X.push_back(v);
      p = end;
      if (*p == ',') ++p;
    }
    ++n;
  }
  std::vector<double> Z(static_cast<std::size_t>(n-1)*4);
  auto t0 = std::chrono::steady_clock::now();
  fc::linkage_vector(X.data(), n, dim, fc::VM_WARD, Z.data());
  double dt = std::chrono::duration<double>(std::chrono::steady_clock::now()-t0).count();
  std::fprintf(stderr, "instr n=%ld dim=%d time=%.4f init=%lld range=%lld nn2=%lld invalrows=%lld rangepairs=%lld nn2pairs=%lld\n",
    (long)n, dim, dt, gv_init, gv_range, gv_nn2, gv_inval_rows, gv_range_rows, gv_nn2_rows);
  return 0;
}
