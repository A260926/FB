#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "mpeg2ivtc.h"
#include "../libmpeg2/ivtc_core.h"

static int emit(void *v, const mpeg2_ivtc_frame_t *f){
    unsigned *n=(unsigned*)v;
    printf("FRAME %u: first=%llu count=%u start=%llu end=%llu %ux%u y0=%u ymid=%u cb0=%u cr0=%u planes=%p,%p,%p\n",
        *n, (unsigned long long)f->first_field, f->field_count,
        (unsigned long long)f->start27, (unsigned long long)f->end27,
        f->width,f->height,
        f->planes[0][0], f->planes[0][(f->height/2)*f->width/2 + f->width/2],
        f->planes[1][0], f->planes[2][0],
        (void*)f->planes[0],(void*)f->planes[1],(void*)f->planes[2]);
    (*n)++;
    return 0;
}

int main(int argc,char**argv){
    const char*path=argc>1?argv[1]:"fixtures/telecine.m2v";
    FILE*f=fopen(path,"rb"); if(!f){perror("fopen");return 2;}
    fseek(f,0,SEEK_END); long n=ftell(f); rewind(f);
    uint8_t*p=malloc((size_t)n); if(fread(p,1,(size_t)n,f)!=(size_t)n)return 3; fclose(f);
    mpeg2_ivtc_options_t o={16384,4,4096};
    unsigned frames=0;
    int rc=mpeg2_ivtc(p,(size_t)n,&o,emit,&frames);
    printf("RC=%d FRAMES=%u peak=%llu\n",rc,frames,(unsigned long long)mpeg2_ivtc_internal_pixel_peak());
    free(p);
    return rc;
}
