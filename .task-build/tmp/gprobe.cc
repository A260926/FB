#include <cstdio>
#include "graph.h"
int main(){
  using namespace pack_graph;
  Node n; n.id=2; n.kind=NodeKind::Delta; n.delta_kind=DeltaKind::Ofs; n.base_id=1;
  Instruction a; a.kind=Instruction::Kind::Copy; a.offset=0; a.length=127;
  Instruction b; b.kind=Instruction::Kind::Copy; b.offset=0; b.length=128;
  n.instructions={a,b};
  auto body=encode_delta_body(n,false);
  printf("body size %zu:", body.size());
  for(auto c: body) printf(" %02x", c); printf("\n");
  for(uint64_t d: {1ull,127ull,128ull,129ull,255ull,256ull,16383ull}) {
    auto e=encode_ofs_distance(d); size_t pos=0; uint64_t got=0;
    bool ok=decode_ofs_distance(e,&pos,&got);
    printf("d=%llu enc=", (unsigned long long)d);
    for(auto c:e) printf("%02x", c); printf(" ok=%d got=%llu pos=%zu size=%zu\n", ok,(unsigned long long)got,pos,e.size());
  }
  return 0;
}
