#include <stdio.h>
#include <git2.h>
#include "futils.h"
int main(void) {
  git_str buf = GIT_STR_INIT;
  char path[] = "/tmp/claude/pg/tmp_XXXXXX";
  int fd = git_futils_mktmp(&buf, path, 0444);
  printf("fd=%d path=%s\n", fd, git_str_cstr(&buf));
  if (fd >= 0) close(fd);
  return 0;
}
