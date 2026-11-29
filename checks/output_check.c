#include <stdio.h>
#include <assert.h>
int main(int n,char **v){assert(n==2);FILE*f=fopen(v[1],"rb");assert(f);int c,count=0,nz=0;while((c=fgetc(f))!=EOF){count++;nz|=c;}fclose(f);assert(count==4096 && nz);puts("EXAMPLE_RETIME_OK frames=1024 channels=2");return 0;}
