#define private public
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include <string>
#include <fstream>
#include <algorithm>
#include <cmath>
#include <limits>
#include "../cpp/ward_fast_phase.hpp"
int main(int argc,char**argv){
  int dim=std::atoi(argv[2]);
  std::ifstream in(argv[1]); std::string line; std::vector<double> X;
  while(std::getline(in,line)){ if(line.empty())continue; std::size_t c=line.find(','); const char*p=line.c_str()+c+1;
    for(int k=0;k<dim;k++){char*e;double v=std::strtod(p,&e);X.push_back(v);p=e;if(*p==',')++p;} }
  t_index n=(t_index)(X.size()/dim);
  std::vector<double> Z((size_t)(n-1)*4);
  auto t0=std::chrono::steady_clock::now();
  fc::ward_fast(X.data(),n,dim,Z.data());
  std::fprintf(stderr,"n=%d time=%.4f\n",(int)n,std::chrono::duration<double>(std::chrono::steady_clock::now()-t0).count());
}
