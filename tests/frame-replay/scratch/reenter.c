#define LZ4F_STATIC_LINKING_ONLY
#include "lz4frame.h"
#include <stdio.h>
#include <stdlib.h>
int main(int c,char**v){FILE*f=fopen(v[1],"rb");fseek(f,0,2);long n=ftell(f);fseek(f,0,0);
unsigned char*src=malloc(n);if(fread(src,1,n,f)!=(size_t)n)return 2;fclose(f);
LZ4F_dctx*d;LZ4F_createDecompressionContext(&d,LZ4F_VERSION);
unsigned char*dst=malloc(100000);
/* present whole frame but tiny output, then after r=0 present trailing garbage */
size_t pos=0,hint=7;
while(pos<(size_t)n){
 size_t take=hint?hint:4; if(take>(size_t)n-pos)take=n-pos;
 size_t used=0;
 for(;;){size_t sl=take-used,dl=1;size_t r=LZ4F_decompress(d,dst,&dl,src+pos+used,&sl,NULL);
   used+=sl; if(LZ4F_isError(r)){printf("err\n");return 1;}
   hint=r;
   if(r==0){printf("r=0 at piece used=%zu take=%zu (drained=%d)\n",used,take,used==take);}
   if(used==take&&dl<1)break;
   if(used>take){printf("OVERCONSUME\n");return 1;}
 }
 pos+=used;
}
printf("done pos=%zu n=%ld hint=%zu\n",pos,n,hint);return 0;}
