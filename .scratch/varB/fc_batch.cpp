/*
  fc_batch: cluster many point sets in one go.

    fc_batch <single|ward|centroid|median> <input.csv> <output.txt>

  Input: CSV rows "group,x0,x1,...". Rows of one group are contiguous and all
  rows of a group have the same number of coordinates.

  Output: for every group a line "# group <id> n=<N>" followed by N-1 rows
  "<label1> <label2> <height> <size>" in SciPy linkage format. Groups with
  non-finite coordinates get "# group <id> n=<N> error=non-finite" and no rows.
  A short timing summary goes to stderr.
*/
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

namespace {

struct group_data {
  std::string id;
  std::ptrdiff_t dim = 0;
  std::vector<double> X;
  t_index n = 0;
};

bool split_row(const std::string & line, std::string & id, std::vector<double> & coords) {
  coords.clear();
  std::size_t comma = line.find(',');
  if (comma == std::string::npos) return false;
  id.assign(line, 0, comma);
  const char * p = line.c_str() + comma + 1;
  while (*p) {
    char * end = nullptr;
    double v = std::strtod(p, &end);
    if (end == p) return false;
    coords.push_back(v);
    p = end;
    if (*p == ',') ++p;
    else if (*p == '\r' || *p == '\n') break;
    else if (*p) return false;
  }
  return !coords.empty();
}

void emit_group(FILE * out, const group_data & g, fc::vector_method method,
                std::vector<double> & Z) {
  for (double v : g.X) {
    if (!std::isfinite(v)) {
      std::fprintf(out, "# group %s n=%ld error=non-finite\n", g.id.c_str(), static_cast<long>(g.n));
      return;
    }
  }
  std::fprintf(out, "# group %s n=%ld\n", g.id.c_str(), static_cast<long>(g.n));
  if (g.n < 2) return;
  Z.assign(static_cast<std::size_t>(g.n-1)*4, 0.0);
  fc::linkage_vector(g.X.data(), g.n, g.dim, method, Z.data());
  for (t_index i = 0; i < g.n-1; ++i) {
    std::fprintf(out, "%.0f %.0f %.17g %.0f\n", Z[4*i], Z[4*i+1], Z[4*i+2], Z[4*i+3]);
  }
}

} // namespace

int main(int argc, char ** argv) {
  if (argc != 4) {
    std::fprintf(stderr, "usage: %s <single|ward|centroid|median> <input.csv> <output.txt>\n", argv[0]);
    return 2;
  }
  fc::vector_method method;
  try {
    method = fc::parse_method(argv[1]);
  } catch (const std::exception & e) {
    std::fprintf(stderr, "%s\n", e.what());
    return 2;
  }
  std::ifstream in(argv[2]);
  if (!in) {
    std::fprintf(stderr, "cannot open %s\n", argv[2]);
    return 2;
  }
  FILE * out = std::fopen(argv[3], "w");
  if (!out) {
    std::fprintf(stderr, "cannot write %s\n", argv[3]);
    return 2;
  }

  auto t0 = std::chrono::steady_clock::now();
  std::string line, id;
  std::vector<double> coords, Z;
  group_data g;
  bool have = false;
  long groups = 0, points = 0, lineno = 0;
  while (std::getline(in, line)) {
    ++lineno;
    if (line.empty() || line[0] == '#') continue;
    if (!split_row(line, id, coords)) {
      std::fprintf(stderr, "bad row at line %ld\n", lineno);
      return 1;
    }
    if (have && id != g.id) {
      emit_group(out, g, method, Z);
      ++groups;
      have = false;
    }
    if (!have) {
      g.id = id;
      g.dim = static_cast<std::ptrdiff_t>(coords.size());
      g.X.clear();
      g.n = 0;
      have = true;
    }
    if (static_cast<std::ptrdiff_t>(coords.size()) != g.dim) {
      std::fprintf(stderr, "dimension mismatch at line %ld\n", lineno);
      return 1;
    }
    g.X.insert(g.X.end(), coords.begin(), coords.end());
    ++g.n;
    ++points;
  }
  if (have) {
    emit_group(out, g, method, Z);
    ++groups;
  }
  std::fclose(out);
  double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
  std::fprintf(stderr, "fc_batch: method=%s groups=%ld points=%ld time=%.3fs\n",
               argv[1], groups, points, secs);
  return 0;
}
