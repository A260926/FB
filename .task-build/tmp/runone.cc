#include <cstdio>
#include <git2.h>
#include "replay.h"
int main(){
  git_libgit2_init();
  std::string text = "PDG1\nNODE 1 BLOB 61\nNODE 2 DELTA OFS 1 copy(0,1)\nBASE 1 2\nFEED 1 0 1\n";
  pack_graph::ReplayOptions o;
  auto rep=pack_graph::replay_text(text,o);
  printf("outcome=%d\n",(int)rep.outcome);
  for(auto &m: rep.modes) printf("mode=%s stage=%s msg=[%s]\n",pack_graph::mode_name(m.mode),m.stage.c_str(),m.message.c_str());
  return 0;
}
