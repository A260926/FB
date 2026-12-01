#include <cstdio>
#include "graph.h"
int main(){
  using namespace pack_graph;
  for(uint64_t d: {1ull,127ull,128ull,129ull,255ull,256ull,16383ull,16384ull,2097151ull}){
    auto e=encode_ofs_distance(d); size_t pos=0; uint64_t got=0;
    bool ok=decode_ofs_distance(e,&pos,&got);
    printf("d=%llu enc=",(unsigned long long)d);
    for(auto c:e)printf("%02x ",c);
    printf("ok=%d got=%llu pos=%zu size=%zu\n",ok,(unsigned long long)got,pos,e.size());
  }
}
