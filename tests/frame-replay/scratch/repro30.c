#define LZ4F_STATIC_LINKING_ONLY
#include "lz4frame.h"
#include <stdio.h>
#include <stdlib.h>
int main(int argc,char**argv){
    FILE* fh=fopen(argv[1],"rb"); fseek(fh,0,SEEK_END); long n=ftell(fh); fseek(fh,0,SEEK_SET);
    unsigned char* f=malloc(n); if(fread(f,1,n,fh)!=(size_t)n)return 2; fclose(fh);
    LZ4F_dctx* d; LZ4F_createDecompressionContext(&d,LZ4F_VERSION);
    unsigned char* dst=malloc(1);
    size_t pos=0,out=0,hint=7,guard=0;
    while(pos<(size_t)n){
        size_t take=hint?hint:4; if(take>(size_t)n-pos)take=n-pos;
        size_t used=0,produced=0;
        for(;;){
            size_t sl=take-used,dl=1;
            size_t r=LZ4F_decompress(d,dst,&dl,f+pos+used,&sl,NULL);
            if(r==0) printf("r=0: pos=%zu used_this=%zu sl=%zu dl=%zu n=%ld\n",pos,used,sl,dl,n);
            out+=dl;used+=sl;produced+=dl;
            if(LZ4F_isError(r)){printf("ERR %s\n",LZ4F_getErrorName(r));return 1;}
            hint=r;
            if(used==take&&dl<1)break;
            if(++guard>1000000){printf("runaway\n");return 1;}
        }
        pos+=used;
        if(used==0&&produced==0){printf("STALL h=%zu o=%zu pos=%zu\n",hint,out,pos);return 0;}
    }
    printf("%s o=%zu finalhint=%zu\n", hint==0?"DONE":"WAIT", out, hint);
    return 0;
}
