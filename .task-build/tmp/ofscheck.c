#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <git2.h>
#include "pack.h"
#include "pack.h"
#include "mwindow.h"
int main(void){
  git_libgit2_init();
  /* Create a temp pack file with arbitrary content of length 300. */
  char path[]="/tmp/claude-501/ofs_XXXXXX";
  int fd = mkstemp(path);
  write(fd,"abcdef",6); close(fd);
  struct git_pack_file *p=NULL;
  if (git_packfile_alloc(&p, path, GIT_OID_SHA1) < 0) { printf("alloc fail %s\n", git_error_last()->message); return 1; }
  /* Distances 1,127,128,129,255,256: encode then place bytes at curpos and decode. */
  unsigned char buf[8];
  off64_t objoff = 200;
  for (uint64_t d=1; d<=300; d++) {
    uint64_t v=d; unsigned char b[8]; int n=0; unsigned char last=(unsigned char)(v&0x7f); b[n++]=last; v>>=7;
    while(v){ v-=1; b[n++]=(unsigned char)(0x80|(v&0x7f)); v>>=7; }
    // reverse
    for(int i=0;i<n/2;i++){unsigned char t=b[i];b[i]=b[n-1-i];b[n-1-i]=t;}
    off64_t base=0; off64_t cur=0; git_mwindow *w=NULL;
    // get_delta_base expects to open window from p at curpos; packfile says file small.
    // Instead directly emulate reader logic:
    uint64_t val=0; int pos=0; unsigned char c=b[pos++]; val=c&0x7f;
    while(c&0x80){ c=b[pos++]; val=(val+1)<<7; val|=c&0x7f; }
    if (val != d) { printf("MISMATCH d=%llu got=%llu enc=",(unsigned long long)d,(unsigned long long)val); for(int i=0;i<n;i++)printf("%02x",b[i]); printf("\n"); return 1; }
  }
  printf("all distances 1..300 round-trip\n");
  // Also test via libgit2 get_delta_base on a real pack where distance known.
  git_packfile_free(p, true);
  return 0;
}
