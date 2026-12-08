#define LZ4F_STATIC_LINKING_ONLY
#include "lz4frame.h"
#include <stdio.h>
#include <stdlib.h>
int main(int argc,char**argv){
    FILE* fh=fopen(argv[1],"rb"); fseek(fh,0,SEEK_END); long n=ftell(fh); fseek(fh,0,SEEK_SET);
    unsigned char* f=malloc(n); if(fread(f,1,n,fh)!=(size_t)n)return 2; fclose(fh);
    LZ4F_dctx* d; LZ4F_createDecompressionContext(&d,LZ4F_VERSION);
    unsigned char dst[1];
    size_t pos=0,hint=7,calls=0;
    while(pos<(size_t)n){
        size_t take=hint?hint:4; if(take>(size_t)n-pos)take=n-pos;
        size_t used=0;
        for(;;){
            size_t sl=take-used,dl=1;
            size_t r=LZ4F_decompress(d,dst,&dl,f+pos+used,&sl,NULL);
            used+=sl; calls++;
            if(calls<12||r==0) printf("call %zu r=%zu sl=%zu dl=%zu\n",calls,r,sl,dl);
            if(LZ4F_isError(r)){printf("ERR %s\n",LZ4F_getErrorName(r));return 1;}
            hint=r;
            if(used==take&&dl<1)break;
        }
        pos+=used;
        if(calls>200000){printf("runaway\n");return 1;}
    }
    printf("final hint=%zu calls=%zu pos=%zu n=%ld\n",hint,calls,pos,n);
    return 0;
}
