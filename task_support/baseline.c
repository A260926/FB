#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <inttypes.h>
#include "mpeg2.h"
static int check(const char *path,int chunk) {
 FILE *f=fopen(path,"rb");if(!f)return 2;
 mpeg2dec_t*d=mpeg2_init();if(!d)return 3;
 const mpeg2_info_t*i=mpeg2_info(d);uint8_t buf[8192];
 int frames=0,fields=0,b=0,seq=0;uint64_t hash=1469598103934665603ULL,energy=0;
 for(;;) {
  mpeg2_state_t s=mpeg2_parse(d);
  if(s==STATE_BUFFER){size_t n=fread(buf,1,(size_t)chunk,f);if(!n)break;mpeg2_buffer(d,buf,buf+n);}
  else if(s==STATE_SEQUENCE){if(i->sequence->picture_width!=64||i->sequence->picture_height!=64||i->sequence->frame_period!=900900||!(i->sequence->flags&SEQ_FLAG_MPEG2))return 4;seq++;}
  else if((s==STATE_SLICE||s==STATE_END||s==STATE_INVALID_END)&&i->display_fbuf){
   const mpeg2_picture_t*p=i->display_picture;if(!p)return 5;
   frames++; fields+=(int)p->nb_fields+(i->display_picture_2nd?(int)i->display_picture_2nd->nb_fields:0);
   b+=((p->flags&PIC_MASK_CODING_TYPE)==PIC_FLAG_CODING_TYPE_B);
   if(p->flags&PIC_FLAG_PROGRESSIVE_FRAME)return 6;
   for(int plane=0;plane<3;plane++){
    unsigned w=plane?i->sequence->chroma_width:i->sequence->width,h=plane?i->sequence->chroma_height:i->sequence->height;
    for(unsigned y=0;y<(plane?32:64);y++)for(unsigned x=0;x<(plane?32:64);x++){
     unsigned v=i->display_fbuf->buf[plane][y*w+x];hash=(hash^v)*1099511628211ULL;energy+=v;
    }(void)h;
   }
  }else if(s==STATE_INVALID)return 7;
 }
 fclose(f);mpeg2_close(d);
 printf("MPEG2_BASELINE chunk=%d frames=%d fields=%d B=%d sum=%"PRIu64" hash=%016"PRIx64"\n",chunk,frames,fields,b,energy,hash);
 return !(seq&&frames==10&&fields==20&&b==6&&energy==UINT64_C(6892318)&&hash==UINT64_C(0xf7c11168a77f27e7));
}
int main(void){mpeg2_accel(0);int a=check("fixtures/telecine.m2v",8192);return a?a:check("fixtures/telecine.m2v",1);}
