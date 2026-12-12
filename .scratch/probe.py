import subprocess, random, os, sys
W='/Volumes/UserFBWorkspace/questions/FSEE79F4034F31U70476/attempts/20261211T173654698203Z/repo/.scratch/'
B='/Volumes/UserFBWorkspace/questions/FSEE79F4034F31U70476/attempts/20261211T173654698203Z/repo/'
# Detect fallback: compare the fast-path timing to a known-fast profile is hard;
# instead, use the fact that fc_batch prints timed total identical either way.
# Better: build a tiny probe that calls ward_fast directly and reports success.
probe='''#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <vector>
#include <chrono>
typedef int_fast32_t t_index; typedef double t_float;
#include "%scpp/ward_fast.hpp"
int main(int argc,char**argv){
  int dim=std::atoi(argv[2]); std::ifstream in(argv[1]); std::string line; std::vector<double> X;
  while(std::getline(in,line)){ if(line.empty())continue; std::size_t c=line.find(','); const char*p=line.c_str()+c+1;
    for(int k=0;k<dim;k++){char*e;double v=std::strtod(p,&e);X.push_back(v);p=e;if(*p==',')++p;} }
  t_index n=(t_index)(X.size()/dim); std::vector<double> Z((size_t)(n-1)*4);
  bool ok=fc::ward_fast(X.data(),n,dim,Z.data());
  std::printf("%%d\\n",(int)ok); return 0;
}
''' % (B,)
open(W+'probe.cpp','w').write(probe)
subprocess.run(['clang++','-O2','-std=c++11','-o',W+'probe',W+'probe.cpp'],check=True)
random.seed(1)
for trial in range(8):
    dim=random.choice([2,3])
    n=random.randint(5000,50000)
    with open(W+'pr.csv','w') as f:
        for _ in range(n): f.write('g,'+','.join(repr(random.gauss(0,100)) for _ in range(dim))+'\n')
    out=subprocess.run([W+'probe',W+'pr.csv',str(dim)],capture_output=True,text=True).stdout.strip()
    print(f'random gauss dim={dim} n={n}: fast_path_used={out}')
for label,gen in [('strip',lambda i:(i*0.01+random.gauss(0,1e-6),random.gauss(0,1e-6))),
                  ('tile3d',lambda i:(random.uniform(0,1000),random.uniform(0,1000),random.uniform(0,50))),
                  ('grid',lambda i:(float(i%200+random.gauss(0,1e-9)),float(i//200+random.gauss(0,1e-9))))]:
    with open(W+'pr.csv','w') as f:
        for i in range(20000): f.write('g,'+','.join(repr(x) for x in gen(i))+'\n')
    d=3 if label=='tile3d' else 2
    out=subprocess.run([W+'probe',W+'pr.csv',str(d)],capture_output=True,text=True).stdout.strip()
    print(f'{label}: fast_path_used={out}')
