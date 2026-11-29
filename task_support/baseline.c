#include "pixman.h"
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"BASELINE FAIL line %d: %s\n",__LINE__,#x);return 1;}}while(0)
static unsigned chan(int v){return v<0?0:(v>=0x1000000?255:(unsigned)v>>16);}
static uint32_t reference(const unsigned char *d,int x,int y){int yy=d[y*16+x]-16,v=d[64+(y/2)*8+x/2]-128,u=d[80+(y/2)*8+x/2]-128;
return 0xff000000|(chan(0x12b27*yy+0x19a2e*v)<<16)|(chan(0x12b27*yy-0xd0f2*v-0x647e*u)<<8)|chan(0x12b27*yy+0x206a2*u);}
int main(int argc,char**argv){uint32_t words[24];unsigned char *d=(unsigned char*)words;memset(d,0xa5,96);
for(int y=0;y<4;y++)for(int x=0;x<8;x++)d[y*16+x]=(unsigned char)(16+((y*8+x)*7)%220);
for(int y=0;y<2;y++)for(int x=0;x<4;x++){d[64+y*8+x]=(unsigned char)(96+x*17);d[80+y*8+x]=(unsigned char)(100+y*29+x*7);}
unsigned char before[96];memcpy(before,d,96);uint32_t out[40];for(int i=0;i<40;i++)out[i]=0xdeadbeef;
pixman_image_t *src=pixman_image_create_bits(PIXMAN_yv12,8,4,words,16),*dst=pixman_image_create_bits(PIXMAN_a8r8g8b8,8,4,out,40);CHECK(src&&dst);
pixman_image_composite32(PIXMAN_OP_SRC,src,NULL,dst,0,0,0,0,0,0,8,4);
for(int y=0;y<4;y++)for(int x=0;x<8;x++)CHECK(out[y*10+x]==reference(d,x,y));
pixman_transform_t tr;pixman_transform_init_identity(&tr);tr.matrix[0][2]=-pixman_fixed_1;CHECK(pixman_image_set_transform(src,&tr));pixman_image_set_repeat(src,PIXMAN_REPEAT_NORMAL);
pixman_image_composite32(PIXMAN_OP_SRC,src,NULL,dst,0,0,0,0,0,0,8,4);
for(int y=0;y<4;y++)for(int x=0;x<8;x++)CHECK(out[y*10+x]==reference(d,(x+7)%8,y));
for(int y=0;y<4;y++)for(int x=8;x<10;x++)CHECK(out[y*10+x]==0xdeadbeef);CHECK(memcmp(d,before,96)==0);
CHECK(argc==2);FILE*f=fopen(argv[1],"wb");CHECK(f);fprintf(f,"P6\n8 4\n255\n");for(int y=0;y<4;y++)for(int x=0;x<8;x++){uint32_t v=out[y*10+x];unsigned char rgb[3]={(unsigned char)(v>>16),(unsigned char)(v>>8),(unsigned char)v};CHECK(fwrite(rgb,1,3,f)==3);}CHECK(fclose(f)==0);
printf("YV12_DESTINATION_BEFORE=%d\n",pixman_format_supported_destination(PIXMAN_yv12));pixman_image_unref(src);pixman_image_unref(dst);puts("PIXMAN_BASELINE_OK cases=2 checked_pixels=64 padding_words=8 source_bytes=96");return 0;}
