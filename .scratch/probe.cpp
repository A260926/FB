#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <vector>
#include <chrono>
typedef int_fast32_t t_index; typedef double t_float;
#include "/Volumes/UserFBWorkspace/questions/FSEE79F4034F31U70476/attempts/20261211T173654698203Z/repo/cpp/ward_fast.hpp"
int main(int argc,char**argv){
  int dim=std::atoi(argv[2]); std::ifstream in(argv[1]); std::string line; std::vector<double> X;
  while(std::getline(in,line)){ if(line.empty())continue; std::size_t c=line.find(','); const char*p=line.c_str()+c+1;
    for(int k=0;k<dim;k++){char*e;double v=std::strtod(p,&e);X.push_back(v);p=e;if(*p==',')++p;} }
  t_index n=(t_index)(X.size()/dim); std::vector<double> Z((size_t)(n-1)*4);
  bool ok=fc::ward_fast(X.data(),n,dim,Z.data());
  std::printf("%d\n",(int)ok); return 0;
}
