#include <cstdio>
#include <filesystem>
#include <unistd.h>
#include <git2.h>
int main(){
  git_libgit2_init();
  char tpl[]="/tmp/claude-501/dbg_XXXXXX"; char*d=mkdtemp(tpl);
  std::string prefix=std::string(d)+"/pack";
  std::error_code ec; std::filesystem::create_directories(prefix,ec);
  printf("prefix=%s ec=%d exists=%d\n",prefix.c_str(),ec.value(),std::filesystem::exists(prefix));
  git_indexer*idx=nullptr;
  if(git_indexer_new(&idx,prefix.c_str(),0,nullptr,nullptr)<0){printf("new fail %s\n",git_error_last()->message);return 1;}
  // build a pack from known graph
  std::string text="PDG1\nNODE 1 BLOB 61\nNODE 2 DELTA OFS 1 copy(0,1) insert(62)\nBASE 1 2\n";
  pack_graph::Graph g; std::string err; 
  return 0;
}
