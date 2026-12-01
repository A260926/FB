#include <cstdio>
#include <filesystem>
#include <string>
#include <unistd.h>
#include <git2.h>
#include "replay.h"
int main(){
  std::string text,err;
  {
    FILE*f=fopen("examples/pack_graph.case","rb"); char b[4096]; size_t n=fread(b,1,sizeof b,f); fclose(f); text.assign(b,n);
  }
  pack_graph::ReplayOptions o;
  auto rep=pack_graph::replay_text(text,o);
  printf("outcome=%d normalized=%s\n",(int)rep.outcome, rep.normalized.c_str());
  for(auto &m: rep.modes) printf("mode=%s stage=%s msg=%s\n",pack_graph::mode_name(m.mode),m.stage.c_str(),m.message.c_str());
  return 0;
}
