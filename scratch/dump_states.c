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
static const char *sname(mpeg2_state_t s){
    switch(s){
    case STATE_BUFFER: return "BUFFER";
    case STATE_SEQUENCE: return "SEQ";
    case STATE_SEQUENCE_REPEATED: return "SEQ_REP";
    case STATE_GOP: return "GOP";
    case STATE_PICTURE: return "PIC";
    case STATE_SLICE_1ST: return "SLICE1";
    case STATE_PICTURE_2ND: return "PIC2";
    case STATE_SLICE: return "SLICE";
    case STATE_END: return "END";
    case STATE_INVALID: return "INVALID";
    case STATE_INVALID_END: return "INVALID_END";
    case STATE_SEQUENCE_MODIFIED: return "SEQ_MOD";
    }
    return "?";
}

int main(int argc,char**argv){
    if(argc<2)return 2;
    FILE*f=fopen(argv[1],"rb");if(!f){perror("fopen");return 2;}
    fseek(f,0,SEEK_END); long fsz=ftell(f); rewind(f);
    uint8_t*all=malloc((size_t)fsz); fread(all,1,(size_t)fsz,f); fclose(f);
    mpeg2dec_t*d=mpeg2_init();if(!d)return 3;
    mpeg2_accel(0);
    const mpeg2_info_t*i=mpeg2_info(d);
    size_t off=0; int ev=0; int fed=0;
    for(;;){
        mpeg2_state_t s=mpeg2_parse(d);
        if(s==STATE_BUFFER){
            size_t n = fsz-off; if(n>4096) n=4096;
            if(!n){ printf("BUFFER_EOF off=%zu\n",off); break; }
            mpeg2_buffer(d, all+off, all+off+n); off+=n; fed++;
            continue;
        }
        printf("STATE %s\n", sname(s));
        if(s==STATE_SEQUENCE){
            printf("SEQ w=%u h=%u cw=%u ch=%u period=%u flags=0x%x progseq=%d\n",
                i->sequence->width,i->sequence->height,i->sequence->chroma_width,i->sequence->chroma_height,
                i->sequence->frame_period,i->sequence->flags,
                !!(i->sequence->flags&SEQ_FLAG_PROGRESSIVE_SEQUENCE));
        }
        if((s==STATE_SLICE||s==STATE_SLICE_1ST||s==STATE_END||s==STATE_INVALID_END)&&i->display_fbuf){
            const mpeg2_picture_t*p=i->display_picture;
            const mpeg2_picture_t*q=i->display_picture_2nd;
            printf("  DISP ev=%d via=%s p=%s q=%s fbuf=%p y=%p\n",ev,sname(s),
                p?ctype(p->flags):"-", q?ctype(q->flags):"-",
                (void*)i->display_fbuf,(void*)i->display_fbuf->buf[0]);
            if(p) printf("    p nb=%u fl=0x%08x TFF=%d RFF=%d PF=%d tr=%u\n",p->nb_fields,p->flags,
                !!(p->flags&PIC_FLAG_TOP_FIELD_FIRST),!!(p->flags&PIC_FLAG_REPEAT_FIRST_FIELD),
                !!(p->flags&PIC_FLAG_PROGRESSIVE_FRAME),p->temporal_reference);
            if(q) printf("    q nb=%u fl=0x%08x TFF=%d RFF=%d PF=%d tr=%u\n",q->nb_fields,q->flags,
                !!(q->flags&PIC_FLAG_TOP_FIELD_FIRST),!!(q->flags&PIC_FLAG_REPEAT_FIRST_FIELD),
                !!(q->flags&PIC_FLAG_PROGRESSIVE_FRAME),q->temporal_reference);
            ev++;
        }
        if(s==STATE_INVALID||s==STATE_INVALID_END){ printf("ERROR_STATE\n"); break; }
        if(s==STATE_END){ break; }
    }
    free(all);mpeg2_close(d);
    printf("TOTAL_DISP=%d chunks=%d\n",ev,fed);
    return 0;
}
