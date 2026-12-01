#include <cstdio>
#include <git2.h>
#include "replay.h"
int main(){
  git_libgit2_init();
  std::string text,err;
  FILE*f=fopen("examples/pack_graph.case","rb"); char b[4096]; size_t n=fread(b,1,sizeof b,f); fclose(f); text.assign(b,n);
  pack_graph::ReplayOptions o;
  auto rep=pack_graph::replay_text(text,o);
  for(auto &m: rep.modes) printf("mode=%s stage=%s msg=[%s] rejected=%d consistent=%d\n",pack_graph::mode_name(m.mode),m.stage.c_str(),m.message.c_str(),(int)m.rejected,(int)m.consistent);
  return 0;
}
