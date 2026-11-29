#include "h264bsd_decoder.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"BASELINE_FAIL line=%d %s\n",__LINE__,#x);exit(2);}}while(0)
typedef struct{unsigned char d[4096];unsigned n;} Bits;
static void bit(Bits*b,unsigned x){CHECK(b->n<sizeof(b->d)*8);b->d[b->n/8]|=(x&1)<<(7-b->n%8);b->n++;}
static void bits(Bits*b,unsigned x,unsigned n){while(n)bit(b,x>>(--n));}
static void ue(Bits*b,unsigned x){unsigned y=x+1,n=0;for(unsigned t=y;t>>=1;)n++;for(unsigned i=0;i<n;i++)bit(b,0);bits(b,y,n+1);}
static void se(Bits*b,int x){ue(b,x<=0?(unsigned)(-2*x):(unsigned)(2*x-1));}
static void trail(Bits*b){bit(b,1);while(b->n%8)bit(b,0);}
static unsigned char stream[16384];static unsigned used;
static void nal(unsigned hdr,Bits*b){CHECK(b->n%8==0);stream[used++]=0;stream[used++]=0;stream[used++]=1;stream[used++]=hdr;unsigned z=0;for(unsigned i=0;i<b->n/8;i++){unsigned x=b->d[i];if(z==2&&x<=3){stream[used++]=3;z=0;}stream[used++]=x;z=x==0?z+1:0;}}
static void fixture(unsigned char*expected){
 Bits b={{0},0};bits(&b,66,8);bits(&b,0,8);bits(&b,10,8);ue(&b,0);ue(&b,0);ue(&b,2);ue(&b,1);bit(&b,0);ue(&b,0);ue(&b,0);bit(&b,1);bit(&b,1);bit(&b,0);bit(&b,0);trail(&b);nal(0x67,&b);
 memset(&b,0,sizeof(b));ue(&b,0);ue(&b,0);bit(&b,0);bit(&b,0);ue(&b,0);ue(&b,0);ue(&b,0);bit(&b,0);bits(&b,0,2);se(&b,0);se(&b,0);se(&b,0);bit(&b,1);bit(&b,0);bit(&b,0);trail(&b);nal(0x68,&b);
 for(unsigned i=0;i<384;i++)expected[i]=(unsigned char)(i<256?32+(i%16)*7+(i/16)*3:i<320?64+(i-256)*2:192-(i-320));
 memset(&b,0,sizeof(b));ue(&b,0);ue(&b,2);ue(&b,0);bits(&b,0,4);ue(&b,0);bit(&b,0);bit(&b,0);se(&b,0);ue(&b,1);ue(&b,25);while(b.n%8)bit(&b,0);for(unsigned i=0;i<384;i++)bits(&b,expected[i],8);trail(&b);nal(0x65,&b);
 memset(&b,0,sizeof(b));ue(&b,0);ue(&b,0);ue(&b,0);bits(&b,1,4);bit(&b,0);bit(&b,0);bit(&b,0);se(&b,0);ue(&b,1);ue(&b,1);trail(&b);nal(0x41,&b);
}
int main(void){
 unsigned char expected[384];fixture(expected);storage_t dec;CHECK(h264bsdInit(&dec,1)==0);
 unsigned at=0,pictures=0,headers=0,turns=0;uint32_t hash=2166136261u;
 while(at<used){CHECK(++turns<30);u32 read=0,status=h264bsdDecode(&dec,stream+at,used-at,71,&read);CHECK(read<=used-at);at+=read;CHECK(status<=H264BSD_HDRS_RDY);if(status==H264BSD_HDRS_RDY){CHECK(h264bsdPicWidth(&dec)==1&&h264bsdPicHeight(&dec)==1);headers++;}u32 id,idr,err;u8*p;while((p=h264bsdNextOutputPicture(&dec,&id,&idr,&err))){CHECK(err==0&&id==71);CHECK(memcmp(p,expected,384)==0);for(unsigned i=0;i<384;i++){hash^=p[i];hash*=16777619u;}pictures++;}}
 h264bsdFlushBuffer(&dec);u32 id,idr,err;u8*p;while((p=h264bsdNextOutputPicture(&dec,&id,&idr,&err))){CHECK(err==0&&memcmp(p,expected,384)==0);pictures++;}
 CHECK(headers==1&&pictures==2);h264bsdShutdown(&dec);printf("H264BSD_BASELINE_OK pictures=%u samples=768 fnv=%08x bytes=%u\n",pictures,hash,used);return 0;
}
