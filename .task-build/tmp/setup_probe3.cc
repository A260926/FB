#include <cstdio>
#include <filesystem>
#include <string>
#include <unistd.h>
#include <git2.h>
#include "replay.h"
#include "pack_graph_test.h"
int main(){
  std::filesystem::remove_all("/tmp/claude-501/pg_isect");
  // Call the same mkdtemp logic as replay.cc by running replay on a tiny legal graph.
  pack_graph::Graph g;
  g.nodes.push_back({}); 
  return 0;
}
