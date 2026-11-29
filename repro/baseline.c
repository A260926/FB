#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "mpeg2.h"
typedef struct {uint64_t hash,sum;unsigned tr,type;} Item;
static int run(const unsigned char *data,size_t size,size_t step,Item items[16]){
 mpeg2dec_t *d=mpeg2_init();assert(d);const mpeg2_info_t *i=mpeg2_info(d);
 size_t pos=0;int frames=0;unsigned calls=0;
 for(;;){
  assert(++calls<1000000);mpeg2_state_t s=mpeg2_parse(d);
  if(s==STATE_BUFFER){if(pos==size)break;size_t n=size-pos;if(n>step)n=step;mpeg2_buffer(d,(uint8_t*)data+pos,(uint8_t*)data+pos+n);pos+=n;}
  else if(s==STATE_SEQUENCE){assert(i->sequence->width==64&&i->sequence->height==64);}
  else if(s==STATE_SLICE||s==STATE_END||s==STATE_INVALID_END){
   if(i->display_fbuf){
    assert(frames<16&&i->display_picture);Item *r=&items[frames++];r->hash=1469598103934665603ULL;r->sum=0;
    r->tr=i->display_picture->temporal_reference;r->type=i->display_picture->flags&PIC_MASK_CODING_TYPE;
    for(int p=0;p<3;p++){int w=p?i->sequence->chroma_width:i->sequence->width;int h=p?i->sequence->chroma_height:i->sequence->height;
     for(int a=0;a<w*h;a++){unsigned v=i->display_fbuf->buf[p][a];r->sum+=v;r->hash=(r->hash^v)*1099511628211ULL;}}
   }
  } else assert(s!=STATE_INVALID);
 }
 mpeg2_close(d);return frames;
}
int main(int argc,char **argv){
 assert(argc==2);FILE *f=fopen(argv[1],"rb");assert(f);assert(fseek(f,0,SEEK_END)==0);long size=ftell(f);assert(size>0);rewind(f);
 unsigned char *data=malloc(size);assert(data&&fread(data,1,size,f)==(size_t)size);fclose(f);
 mpeg2_accel(0);Item ref[16]={{0}},one[16]={{0}},odd[16]={{0}};
 int n=run(data,size,size,ref);assert(n==12&&run(data,size,1,one)==n&&run(data,size,37,odd)==n);
 uint64_t sum=0;int b=0;for(int k=0;k<n;k++){
  assert(ref[k].hash==one[k].hash&&ref[k].hash==odd[k].hash&&ref[k].tr==one[k].tr&&ref[k].tr==odd[k].tr&&ref[k].type==one[k].type&&ref[k].type==odd[k].type);
  sum+=ref[k].sum;b+=ref[k].type==PIC_FLAG_CODING_TYPE_B;
  printf("FRAME %d tr=%u type=%u hash=%016llx sum=%llu\n",k,ref[k].tr,ref[k].type,(unsigned long long)ref[k].hash,(unsigned long long)ref[k].sum);
 }
 assert(b>0&&sum==7896912);printf("MPEG2_BASELINE frames=%d b=%d sum=%llu split=1,37\n",n,b,(unsigned long long)sum);free(data);return 0;
}
