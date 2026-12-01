#include <cstdio>
#include "generator.h"
#include "graph.h"
#include "pdbuild.h"
int main(){
  using namespace pack_graph;
  for(uint64_t idx=0; idx<3; idx++){
    Graph g; std::string err;
    // replicate make_legal internals partially: try generate_graph is index0 only
    if(!generate_graph(99173,&g,&err)){ printf("gen fail %s\n",err.c_str()); }
    else {
      Validation v=validate_graph(g);
      printf("idx0 legal=%d err=%s nodes=%zu\n",v.ok,v.error.c_str(),g.nodes.size());
      Expanded e; expand_graph(g,&e,&err);
      for(auto&n:g.nodes){ printf("node %d content=",n.id); for(auto c:e.content[(size_t)n.id])printf("%02x",c); printf(" oid0=%02x\n",e.oid[(size_t)n.id][0]); }
      BuiltPack p; std::string perr; build_pack(g,e,{},&p,&perr);
      printf("pack=%zu err=%s feed=",p.bytes.size(),perr.c_str());
      uint64_t tot=0; for(auto f:g.feed){ if(f>p.bytes.size()-tot){printf("OVERRUN ");break;} tot+=f;}
      printf("tot=%llu\n",(unsigned long long)tot);
    }
    break;
  }
  return 0;
}
