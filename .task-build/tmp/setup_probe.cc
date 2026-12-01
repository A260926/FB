#include <cstdio>
#include <filesystem>
#include <string>
#include <unistd.h>
#include <git2.h>
int main(){
  git_libgit2_init();
  std::string root="/tmp/claude-501";
  std::string pattern=root+"/pgdbg_XXXXXX";
  std::vector<char> buf(pattern.begin(),pattern.end()); buf.push_back(0);
  char *r=mkdtemp(buf.data());
  printf("mkdtemp=%s\n", r?r:"NULL");
  std::string prefix=std::string(r)+"/pack";
  std::error_code ec; std::filesystem::create_directories(prefix,ec);
  printf("mkdir ec=%d %s exists=%d\n",(int)ec.value(),ec.message().c_str(),(int)std::filesystem::exists(prefix));
  git_indexer *idx=NULL;
  int rc=git_indexer_new(&idx,prefix.c_str(),0,NULL,NULL);
  printf("new rc=%d err=%s\n",rc,rc<0&&git_error_last()?git_error_last()->message:"none");
  // Also test "/tmp/x/pack" style
  return 0;
}
