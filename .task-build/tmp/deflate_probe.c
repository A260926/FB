#include <stdio.h>
#include <stdlib.h>
#include <git2.h>
#include "shim.h"
int main(void) {
  git_libgit2_init();
  unsigned char *out=NULL; size_t len=0;
  int rc = pg_deflate((const unsigned char*)"abc", 3, &out, &len);
  const git_error *e = git_error_last();
  printf("rc=%d len=%zu err=%s\n", rc, len, e&&e->message?e->message:"none");
  free(out);
  git_libgit2_shutdown();
  return 0;
}
