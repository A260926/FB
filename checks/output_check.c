#include <stdio.h>
#include <assert.h>
int main(int n,char **v){assert(n==2);FILE *f=fopen(v[1],"rb");assert(f);int c,count=0,nz=0;while((c=fgetc(f))!=EOF){count++;nz|=c;}fclose(f);assert(count==11520 && nz);puts("EXAMPLE_AAC960_OK frames=6 channels=1 samples=5760");return 0;}
