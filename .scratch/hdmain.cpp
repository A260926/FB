#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <vector>
#include <chrono>
typedef int_fast32_t t_index; typedef double t_float;
#include "../cpp/linkage_vector.hpp"
int main(int argc,char**argv){
  int dim=std::atoi(argv[2]);
  std::ifstream in(argv[1]); std::string line; std::vector<double> X;
  while(std::getline(in,line)){ if(line.empty())continue; std::size_t c=line.find(','); const char*p=line.c_str()+c+1;
    for(int k=0;k<dim;k++){char*e;double v=std::strtod(p,&e);X.push_back(v);p=e;if(*p==',')++p;} }
  t_index n=(t_index)(X.size()/dim);
  std::vector<double> Z((size_t)(n-1)*4);
  auto t0=std::chrono::steady_clock::now();
  fc::ward_fast(X.data(),n,dim,Z.data());
  double t1=std::chrono::duration<double>(std::chrono::steady_clock::now()-t0).count();
  auto t2=std::chrono::steady_clock::now();
  fc::linkage_vector(X.data(),n,dim,fc::VM_WARD,Z.data());
  double t3=std::chrono::duration<double>(std::chrono::steady_clock::now()-t2).count();
  std::fprintf(stderr,"n=%d dim=%d ward_fast=%.4f linkage_vector=%.4f\n",(int)n,dim,t1,t3);
}
