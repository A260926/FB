#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "mpeg2.h"

static const char *ctype(unsigned f){
    switch(f & PIC_MASK_CODING_TYPE){
    case PIC_FLAG_CODING_TYPE_I: return "I";
    case PIC_FLAG_CODING_TYPE_P: return "P";
    case PIC_FLAG_CODING_TYPE_B: return "B";
    case PIC_FLAG_CODING_TYPE_D: return "D";
    }
    return "?";
}

int main(int argc,char**argv){
    if(argc<2)return 2;
    FILE*f=fopen(argv[1],"rb");if(!f){perror("fopen");return 2;}
    mpeg2dec_t*d=mpeg2_init();if(!d)return 3;
    mpeg2_accel(0);
    const mpeg2_info_t*i=mpeg2_info(d);
    uint8_t buf[8192];
    int ev=0;
    for(;;){
        mpeg2_state_t s=mpeg2_parse(d);
        if(s==STATE_BUFFER){
            size_t n=fread(buf,1,sizeof buf,f);
            if(!n)break;
            mpeg2_buffer(d,buf,buf+n);
        } else if(s==STATE_SEQUENCE){
            printf("SEQ w=%u h=%u cw=%u ch=%u period=%u flags=0x%x progseq=%d mpeg2=%d\n",
                i->sequence->width,i->sequence->height,
                i->sequence->chroma_width,i->sequence->chroma_height,
                i->sequence->frame_period,i->sequence->flags,
                !!(i->sequence->flags&SEQ_FLAG_PROGRESSIVE_SEQUENCE),
                !!(i->sequence->flags&SEQ_FLAG_MPEG2));
        } else if(s==STATE_GOP){
            printf("GOP tc=%u:%u:%u:%u flags=%u\n",
                i->gop->hours,i->gop->minutes,i->gop->seconds,i->gop->pictures,i->gop->flags);
        } else if((s==STATE_SLICE||s==STATE_END||s==STATE_INVALID_END)&&i->display_fbuf){
            const mpeg2_picture_t*p=i->display_picture;
            const mpeg2_picture_t*q=i->display_picture_2nd;
            printf("EVENT %d state=%d dp=%p d2=%p dfbuf=%p\n",ev,(int)s,(void*)p,(void*)q,(void*)i->display_fbuf);
            if(p){
                printf("  P0 %s nb=%u flags=0x%08x TFF=%d RFF=%d PROGFRAME=%d tags=%d tr=%u off=(%d,%d)\n",
                    ctype(p->flags),p->nb_fields,p->flags,
                    !!(p->flags&PIC_FLAG_TOP_FIELD_FIRST),
                    !!(p->flags&PIC_FLAG_REPEAT_FIRST_FIELD),
                    !!(p->flags&PIC_FLAG_PROGRESSIVE_FRAME),
                    !!(p->flags&PIC_FLAG_TAGS),p->temporal_reference,
                    p->display_offset[0].x,p->display_offset[0].y);
            }
            if(q){
                printf("  P1 %s nb=%u flags=0x%08x TFF=%d RFF=%d PROGFRAME=%d tr=%u\n",
                    ctype(q->flags),q->nb_fields,q->flags,
                    !!(q->flags&PIC_FLAG_TOP_FIELD_FIRST),
                    !!(q->flags&PIC_FLAG_REPEAT_FIRST_FIELD),
                    !!(q->flags&PIC_FLAG_PROGRESSIVE_FRAME),q->temporal_reference);
            }
            printf("  planes y=%p cb=%p cr=%p\n",(void*)i->display_fbuf->buf[0],
                (void*)i->display_fbuf->buf[1],(void*)i->display_fbuf->buf[2]);
            ev++;
        } else if(s==STATE_INVALID){
            printf("STATE_INVALID\n");
        }
    }
    fclose(f);mpeg2_close(d);
    printf("TOTAL_EVENTS=%d\n",ev);
    return 0;
}
