#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include "mpeg2.h"

/* Dump decoded field rows for every display event: Y rows and chroma rows. */
int main(int argc,char**argv){
    if(argc<2)return 2;
    FILE*f=fopen(argv[1],"rb");if(!f)return 2;
    fseek(f,0,SEEK_END); long n=ftell(f); rewind(f);
    uint8_t*all=malloc((size_t)n); if(fread(all,1,(size_t)n,f)!=(size_t)n)return 3; fclose(f);
    mpeg2dec_t*d=mpeg2_init();if(!d)return 3; mpeg2_accel(0);
    const mpeg2_info_t*i=mpeg2_info(d);
    size_t off=0; int ev=0;
    for(;;){
        mpeg2_state_t s=mpeg2_parse(d);
        if(s==STATE_BUFFER){ size_t k=n-off; if(k>4096)k=4096; if(!k)break;
            mpeg2_buffer(d,all+off,all+off+k); off+=k; continue; }
        if(s==STATE_SEQUENCE){
            printf("SEQ %ux%u cw=%u ch=%u period=%u\n",i->sequence->width,i->sequence->height,
                i->sequence->chroma_width,i->sequence->chroma_height,i->sequence->frame_period);
        }
        if((s==STATE_SLICE||s==STATE_SLICE_1ST||s==STATE_END)&&i->display_fbuf){
            const mpeg2_picture_t*p=i->display_picture;
            unsigned W=i->sequence->width,H=i->sequence->height;
            unsigned CW=i->sequence->chroma_width,CH=i->sequence->chroma_height;
            printf("EVENT %d via=%d nb=%u TFF=%d RFF=%d ystride=%u cstride=%u\n",ev,(int)s,
                p?p->nb_fields:0, p&&(p->flags&PIC_FLAG_TOP_FIELD_FIRST)?1:0,
                p&&(p->flags&PIC_FLAG_REPEAT_FIRST_FIELD)?1:0, W, CW);
            uint8_t*y=i->display_fbuf->buf[0];
            for(unsigned r=0;r<H;r++){
                printf("Y%02u:",r);
                for(unsigned x=0;x<W;x++) printf(" %3u", y[r*W+x]);
                printf("\n");
            }
            uint8_t*cb=i->display_fbuf->buf[1];
            for(unsigned r=0;r<CH;r++){
                printf("Cb%02u:",r);
                for(unsigned x=0;x<CW;x++) printf(" %3u", cb[r*CW+x]);
                printf("\n");
            }
            ev++;
        }
        if(s==STATE_INVALID||s==STATE_INVALID_END){printf("INVALID state=%d\n",(int)s);break;}
        if(s==STATE_END)break;
    }
    free(all);mpeg2_close(d);
    return 0;
}
