#define private public
#include "generator.h"
#include "graph.h"
#include "pdbuild.h"
#include "mutator.h"
#include <cstdio>
int main(){
  using namespace pack_graph;
  for(uint64_t a=0;a<5;a++){
    Rng rng(99173 ^ (0*0x9e3779b97f4a7c15ULL) ^ (a*0xbf58476d1ce4e5b9ULL));
    (void)rng;
  }
  printf("need build_candidate; it's in anon namespace - cannot call.\n");
  return 0;
}
