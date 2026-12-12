#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>
#include "linkage_vector.hpp"
extern long long g_mid_rows, g_mid_updates, g_mid_inval;
int main(int argc, char ** argv) {
  int dim = std::atoi(argv[2]);
  std::ifstream in(argv[1]);
  std::string line;
  std::vector<double> X;
  t_index n = 0;
  while (std::getline(in, line)) {
    if (line.empty() || line[0]=='#') continue;
    std::size_t c = line.find(',');
    const char * p = line.c_str()+c+1;
    for (int k=0;k<dim;++k) { char * e; double v=std::strtod(p,&e); X.push_back(v); p=e; if(*p==',')++p; }
    ++n;
  }
  std::vector<double> Z((size_t)(n-1)*4);
  fc::linkage_vector(X.data(), n, dim, fc::VM_WARD, Z.data());
  std::fprintf(stderr, "mid n=%ld dim=%d rows=%lld updates=%lld inval=%lld\n", (long)n, dim, g_mid_rows, g_mid_updates, g_mid_inval);
  return 0;
}
