#include "plutovg.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"BASELINE FAIL line %d: %s\n",__LINE__,#x);return 1;}}while(0)
int main(int argc,char **argv){
 uint32_t src[12]={0xffff0000,0xff00ff00,0xff0000ff,0xffffffff,0xff204060,0xff806040,0xff408060,0xff608040,0xff112233,0xff334455,0xff556677,0xff778899};
 unsigned char raw[6*40];memset(raw,0,sizeof raw);for(int y=0;y<6;y++)memset(raw+y*40+32,0xa5,8);
 plutovg_surface_t *image=plutovg_surface_create_for_data((unsigned char*)src,4,3,16),*dst=plutovg_surface_create_for_data(raw,8,6,40);CHECK(image&&dst);
 plutovg_paint_t *paint=plutovg_paint_create_texture(image,PLUTOVG_TEXTURE_TYPE_PLAIN,1,NULL);CHECK(paint);plutovg_surface_destroy(image);
 plutovg_canvas_t *c=plutovg_canvas_create(dst);CHECK(c);plutovg_canvas_set_paint(c,paint);plutovg_paint_destroy(paint);plutovg_canvas_paint(c);
 for(int y=0;y<6;y++)for(int x=0;x<8;x++){uint32_t v;memcpy(&v,raw+y*40+x*4,4);CHECK(v==(x<4&&y<3?src[y*4+x]:0));}
 plutovg_canvas_save(c);plutovg_canvas_rect(c,1,1,1,1);plutovg_canvas_clip(c);plutovg_canvas_set_rgba(c,1,0,0,1);plutovg_canvas_paint(c);plutovg_canvas_restore(c);
 uint32_t v;memcpy(&v,raw+40+4,4);CHECK(v==0xffff0000);plutovg_canvas_paint(c);memcpy(&v,raw+40+4,4);CHECK(v==src[5]);
 for(int y=0;y<6;y++)for(int x=32;x<40;x++)CHECK(raw[y*40+x]==0xa5);
 CHECK(argc==2);FILE*f=fopen(argv[1],"wb");CHECK(f);fprintf(f,"P6\n8 6\n255\n");for(int y=0;y<6;y++)for(int x=0;x<8;x++){memcpy(&v,raw+y*40+x*4,4);unsigned char rgb[3]={(unsigned char)(v>>16),(unsigned char)(v>>8),(unsigned char)v};CHECK(fwrite(rgb,1,3,f)==3);}CHECK(fclose(f)==0);
 plutovg_canvas_destroy(c);plutovg_surface_destroy(dst);puts("PLUTOVG_BASELINE_OK cases=3 checked_pixels=48 padding=48");return 0;}
