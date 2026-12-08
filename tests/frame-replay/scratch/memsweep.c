/* peak allocation for 4 MiB-block frames with various small declared content sizes */
#define LZ4F_STATIC_LINKING_ONLY
#include "lz4frame.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static size_t g_live,g_peak;
static void* al(void*o,size_t s){(void)o;void*p=malloc(s+16);if(!p)return 0;((size_t*)p)[0]=s;g_live+=s;if(g_live>g_peak)g_peak=g_live;return(char*)p+16;}
static void* ca(void*o,size_t s){void*p=al(o,s);if(p)memset(p,0,s);return p;}
static void fr(void*o,void*p){(void)o;if(!p)return;size_t*h=(size_t*)((char*)p-16);g_live-=h[0];free(h);}
static size_t build(unsigned char*o,size_t cap,const unsigned char*s,size_t n){
 LZ4F_preferences_t p;memset(&p,0,sizeof p);p.frameInfo.blockSizeID=LZ4F_max4MB;p.frameInfo.contentSize=n;
 LZ4F_cctx*c;LZ4F_createCompressionContext(&c,LZ4F_VERSION);
 size_t h=LZ4F_compressBegin(c,o,cap,&p),u=LZ4F_compressUpdate(c,o+h,cap-h,s,n,NULL),
 e=LZ4F_compressEnd(c,o+h+u,cap-h-u,NULL);LZ4F_freeCompressionContext(c);return h+u+e;}
static void dec(LZ4F_dctx*d,const unsigned char*f,size_t n,size_t cap,size_t seg){
 unsigned char*dst=malloc(cap);size_t pos=0,hint=7;
 while(pos<n){size_t take=seg==(size_t)-1?(hint?hint:4):seg;if(take==0)take=n-pos;if(take>n-pos)take=n-pos;
  size_t used=0;for(;;){size_t sl=take-used,dl=cap;size_t r=LZ4F_decompress(d,dst,&dl,f+pos+used,&sl,NULL);
   used+=sl;if(LZ4F_isError(r)){free(dst);return;}hint=r;if(r==0)break;if(used==take&&dl<cap)break;}
  pos+=used;if(hint==0)break;}free(dst);}
int main(void){
 LZ4F_CustomMem cm={al,ca,fr,NULL};
 size_t sizes[]={1,16,255,1024,4096,16384,32768,65536};
 unsigned x=5;
 for(size_t k=0;k<sizeof sizes/sizeof sizes[0];k++){
  size_t n=sizes[k];unsigned char*src=malloc(n);
  for(size_t i=0;i<n;i++){x=x*1103515245u+12345u;src[i]=(i<n/2)?(unsigned char)(x>>16):(unsigned char)(x>>13);}
  size_t fc=LZ4F_compressFrameBound(n,NULL)+64;unsigned char*f=malloc(fc);
  size_t fn=build(f,fc,src,n);
  g_live=g_peak=0;
  LZ4F_dctx*d=LZ4F_createDecompressionContext_advanced(cm,LZ4F_VERSION);
  dec(d,f,fn,65536,0);
  LZ4F_freeDecompressionContext(d);
  printf("content=%6zu peak=%8zu %s live=%zu\n",n,g_peak,g_peak<=1048576?"OK":"OVER",g_live);
  free(src);free(f);
 }
 return 0;}
