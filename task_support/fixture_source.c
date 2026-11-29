/* Deterministic uncompressed source of telecine.m2v; CC0-1.0. */
#include <stdio.h>
int main(void) {
  const int f[20]={0,0,1,1,1,2,2,3,3,3,4,4,5,5,5,6,6,7,7,7};
  for(int n=0;n<10;n++) {
    for(int y=0;y<64;y++) for(int x=0;x<64;x++)
      if(putchar(32+20*f[2*n+(y&1)]+4*((x/8+y/16)%3))==EOF)return 1;
    for(int p=0;p<2;p++)for(int y=0;y<32;y++)for(int x=0;x<32;x++)
      if(putchar(100+20*p+3*f[2*n+(y&1)])==EOF)return 1;
  }
  return ferror(stdout)?1:0;
}
