#include <stdint.h>
#include <stdio.h>
#include "mpeg2.h"
#include "witness_contract.h"
static int check(const struct witness_spec*w){
 FILE*f=fopen(w->path,"rb");if(!f)return 2;
 mpeg2dec_t*d=mpeg2_init();if(!d){fclose(f);return 3;}
 const mpeg2_info_t*i=mpeg2_info(d);uint8_t bytes[4096];unsigned frames=0,fields=0,seq=0;int error=0;
 for(;;){
  mpeg2_state_t s=mpeg2_parse(d);
  if(s==STATE_BUFFER){size_t n=fread(bytes,1,sizeof bytes,f);if(!n){if(ferror(f))error=4;break;}mpeg2_buffer(d,bytes,bytes+n);}
  else if(s==STATE_SEQUENCE){
   if(i->sequence->picture_width!=w->width||i->sequence->picture_height!=w->height||i->sequence->frame_period!=900900||!(i->sequence->flags&SEQ_FLAG_MPEG2)||(i->sequence->flags&SEQ_FLAG_PROGRESSIVE_SEQUENCE)){error=5;break;}seq++;
  }else if((s==STATE_SLICE||s==STATE_END)&&i->display_fbuf){
   const mpeg2_picture_t*p=i->display_picture;
   if(!p||p->nb_fields!=2||i->display_picture_2nd||!(p->flags&PIC_FLAG_TOP_FIELD_FIRST)||(p->flags&PIC_FLAG_PROGRESSIVE_FRAME)){error=6;break;}
   frames++;fields+=p->nb_fields;
   for(unsigned plane=0;plane<3&&!error;plane++){
    unsigned width=plane?w->width/2:w->width,height=plane?w->height/2:w->height;
    unsigned stride=plane?i->sequence->chroma_width:i->sequence->width;
    for(unsigned y=0;y<height&&!error;y++)for(unsigned x=0;x<width;x++)if(i->display_fbuf->buf[plane][y*stride+x]!=w->color[plane]){
     fprintf(stderr,"WITNESS_SOURCE_MISMATCH case=%s frame=%u plane=%u x=%u y=%u expected=%u actual=%u\n",w->name,frames-1,plane,x,y,w->color[plane],i->display_fbuf->buf[plane][y*stride+x]);error=7;break;
    }
   }
   if(error)break;
  }else if(s==STATE_INVALID||s==STATE_INVALID_END){error=8;break;}
 }
 fclose(f);mpeg2_close(d);
 if(error)return error;if(!seq||frames!=2||fields!=4)return 9;
 printf("IVTC_WITNESS_SOURCE case=%s frames=2 fields=4 size=%ux%u Y=%u Cb=%u Cr=%u\n",w->name,w->width,w->height,w->color[0],w->color[1],w->color[2]);return 0;
}
int main(void){mpeg2_accel(0);for(unsigned j=0;j<2;j++){int rc=check(&witness_specs[j]);if(rc)return rc;}return 0;}
