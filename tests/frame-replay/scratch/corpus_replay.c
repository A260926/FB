/* decode every file given as argv across many delivery/output configs; emit deterministic result lines */
#define LZ4F_STATIC_LINKING_ONLY
#include "lz4frame.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char* dec(const unsigned char* frame, size_t n, size_t seg, size_t outcap) {
    static char buf[160];
    LZ4F_dctx* d; LZ4F_createDecompressionContext(&d, LZ4F_VERSION);
    unsigned char* dst = malloc(outcap ? outcap : 1);
    size_t pos=0, out=0, hint=7;
    const char* res=NULL;
    int frameDone=0;
    while (pos < n) {
        size_t take = seg==(size_t)-1 ? (hint?hint:4) : seg;
        if (take==0) take=n-pos;
        if (take>n-pos) take=n-pos;
        size_t used=0, produced=0;
        for (;;) {
            size_t sl=take-used, dl=outcap;
            size_t r=LZ4F_decompress(d,dst,&dl,frame+pos+used,&sl,NULL);
            out+=dl; used+=sl; produced+=dl;
            if (LZ4F_isError(r)){res=LZ4F_getErrorName(r);goto done;}
            hint=r;
            if (r==0) { frameDone=1; break; }   /* frame complete : a correct client stops here */
            if (used==take && dl<outcap) break;
        }
        pos+=used;
        if (frameDone) break;
        if (used==0 && produced==0){snprintf(buf,sizeof buf,"STALL h=%zu o=%zu",hint,out);res=buf;goto done;}
    }
    snprintf(buf,sizeof buf,"%s o=%zu", frameDone?"DONE":"WAIT",out);
    res=buf;
done:
    free(dst); LZ4F_freeDecompressionContext(d); return res;
}

int main(int argc,char**argv){
    static const size_t segs[]={0,(size_t)-1,1,2,3,7,13,64,1000,65536};
    static const size_t caps[]={1,17,1000,65536,1<<20,4<<20};
    for (int a=1;a<argc;a++){
        FILE* fh=fopen(argv[a],"rb"); if(!fh)continue;
        fseek(fh,0,SEEK_END); long L=ftell(fh); fseek(fh,0,SEEK_SET);
        unsigned char* f=malloc(L?L:1); if(fread(f,1,L,fh)!=(size_t)L)return 2; fclose(fh);
        for (size_t si=0;si<sizeof segs/sizeof segs[0];si++)
            for(size_t ci=0;ci<sizeof caps/sizeof caps[0];ci++)
                printf("%s s%zu c%zu : %s\n", argv[a], segs[si], caps[ci], dec(f,L,segs[si],caps[ci]));
        free(f);
    }
    return 0;
}
