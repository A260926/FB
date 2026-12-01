#include <stdio.h>
#include <git2.h>
#include <sys/stat.h>
int main(){
  git_libgit2_init();
  const char *p="/tmp/claude-501/probe_prefix/pack";
  mkdir("/tmp/claude-501/probe_prefix", 0755);
  git_indexer *idx=NULL;
#ifdef GIT_EXPERIMENTAL_SHA256
  int rc=git_indexer_new(&idx,p,NULL);
#else
  int rc=git_indexer_new(&idx,p,0,NULL,NULL);
#endif
  printf("rc=%d err=%s\n",rc, rc<0&&git_error_last()?git_error_last()->message:"none");
  if(rc==0) git_indexer_free(idx);
  return 0;
}
