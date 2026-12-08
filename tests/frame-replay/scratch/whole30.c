#define LZ4F_STATIC_LINKING_ONLY
#include "lz4frame.h"
#include <stdio.h>
#include <stdlib.h>
int main(int c,char**v){FILE*f=fopen(v[1],"rb");fseek(f,0,2);long n=ftell(f);fseek(f,0,0);
unsigned char*src=malloc(n);if(fread(src,1,n,f)!=(size_t)n)return 2;fclose(f);
LZ4F_dctx*d;LZ4F_createDecompressionContext(&d,LZ4F_VERSION);
unsigned char*dst=malloc(100000);size_t sl=n,dl=100000;
size_t r=LZ4F_decompress(d,dst,&dl,src,&sl,NULL);
printf("r=%zu consumed=%zu/%ld produced=%zu\n",r,sl,n,dl);return 0;}
