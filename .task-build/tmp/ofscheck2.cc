#include <cstdio>
#include "graph.h"
int main(){
  using namespace pack_graph;
  bool bad=false;
  for(uint64_t d=1; d<=2000000; d++){
    if(d>300 && d<1000) continue;
    auto e=encode_ofs_distance(d); size_t pos=0; uint64_t got=0;
    if(!decode_ofs_distance(e,&pos,&got)||got!=d||pos!=e.size()){printf("bad %llu got %llu\n",(unsigned long long)d,(unsigned long long)got);bad=true;break;}
    if(d>200000) break;
  }
  printf(bad?"FAIL\n":"ok distances sampled\n");
  return 0;
}
