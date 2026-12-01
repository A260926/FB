#include <cstdio>
#include "graph.h"
#include "mutator.h"
#include "pdbuild.h"
int main(){
  using namespace pack_graph;
  std::string text="PDG1\nNODE 1 BLOB 00112233445566778899aabbccddeeff\nNODE 2 DELTA OFS 1 copy(0,8) insert(42)\nNODE 3 DELTA REF 2 copy(0,4) insert(43)\nNODE 4 DELTA OFS 3 copy(1,3)\nBASE 1 2 3 4\n";
  Graph g; std::string err;
  parse_graph(text,&g,&err); validate_graph(g);
  Expanded before; expand_graph(g,&before,&err);
  auto m=mutate_graph_kind(g, 991, MutationKind::BlobContent, 1<<20);
  printf("status=%d reason=%s\n", (int)m.status, m.reason.c_str());
  printf("text:\n%s\n", m.text.c_str());
  Graph mg; parse_graph(m.text,&mg,&err); Expanded after; expand_graph(mg,&after,&err);
  printf("node1 before=%02x after=%02x\n", before.oid[1][0], after.oid[1][0]);
  for(auto &n: mg.nodes){
    bool same = before.oid[(size_t)n.id]==after.oid[(size_t)n.id];
    printf("node %d same=%d content=", n.id, same);
    for(auto c: after.content[(size_t)n.id]) printf("%02x",c);
    printf("\n");
  }
  return 0;
}
