#include <cstdio>
#include <filesystem>
#include <string>
#include <unistd.h>
#include <git2.h>
int main(){
  git_libgit2_init();
  char tpl[]="/tmp/claude-501/rp_XXXXXX";
  char *d=mkdtemp(tpl);
  std::string prefix=d; prefix+="/pack";
  std::filesystem::create_directories(prefix);
  git_indexer*idx=nullptr; git_indexer_new(&idx,prefix.c_str(),0,nullptr,nullptr);
  std::string pack="PACK";
  git_indexer_progress st; memset(&st,0,sizeof st);
  // just deliver raw pack from a built legal graph is easier: use replay builder
  extern? 
  return 0;
}
