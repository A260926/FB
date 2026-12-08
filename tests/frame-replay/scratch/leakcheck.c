/* leak check on malformed frames that trigger full-block promotion, plus reset-and-reuse after error */
#define LZ4F_STATIC_LINKING_ONLY
#include "lz4frame.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static size_t g_live,g_peak,nalloc;
static void* al(void*o,size_t s){(void)o;void*p=malloc(s+16);if(!p)return 0;((size_t*)p)[0]=s;g_live+=s;nalloc++;if(g_live>g_peak)g_peak=g_live;return(char*)p+16;}
static void* ca(void*o,size_t s){void*p=al(o,s);if(p)memset(p,0,s);return p;}
static void fr(void*o,void*p){(void)o;if(!p)return;size_t*h=(size_t*)((char*)p-16);g_live-=h[0];free(h);}
static unsigned char* load(const char*p,size_t*n){FILE*f=fopen(p,"rb");fseek(f,0,2);*n=(size_t)ftell(f);fseek(f,0,0);unsigned char*b=malloc(*n);if(fread(b,1,*n,f)!=*n)exit(2);fclose(f);return b;}
int main(int ac,char**av){
 LZ4F_CustomMem cm={al,ca,fr,NULL};
 size_t n;unsigned char*frame=load(av[1],&n);
 unsigned char dst[4096];
 for(int rep=0;rep<50;rep++){
  LZ4F_dctx*d=LZ4F_createDecompressionContext_advanced(cm,LZ4F_VERSION);
  size_t pos=0;int goterr=0;
  while(pos<n){size_t sl=n-pos,dl=sizeof dst;
   size_t r=LZ4F_decompress(d,dst,&dl,frame+pos,&sl,NULL);
   pos+=sl;
   if(LZ4F_isError(r)){goterr=1;break;}
   if(r==0)break;if(sl==0&&dl==0)break;}
  if(!goterr){printf("rep %d: expected an error, none\n",rep);return 1;}
  LZ4F_errorCode_t frc=LZ4F_freeDecompressionContext(d);
  if(g_live!=0){printf("LEAK after rep %d: live=%zu\n",rep,g_live);return 2;}
  (void)frc;
 }
 /* reset-after-error reuse with a valid frame */
 LZ4F_dctx*d=LZ4F_createDecompressionContext_advanced(cm,LZ4F_VERSION);
 size_t sl=n,dl=sizeof dst; (void)LZ4F_decompress(d,dst,&dl,frame,&sl,NULL);
 LZ4F_resetDecompressionContext(d);
 unsigned char src[100];for(int i=0;i<100;i++)src[i]=(unsigned char)i;
 size_t fc=LZ4F_compressFrameBound(100,NULL)+64;unsigned char*vf=malloc(fc);
 size_t vfn=LZ4F_compressFrame(vf,fc,src,100,NULL);
 sl=vfn;dl=sizeof dst;size_t r=LZ4F_decompress(d,dst,&dl,vf,&sl,NULL);
 if(LZ4F_isError(r)||dl!=100||memcmp(dst,src,100)!=0){printf("reuse failed: %s dl=%zu\n",LZ4F_isError(r)?LZ4F_getErrorName(r):"mismatch",dl);return 3;}
 LZ4F_freeDecompressionContext(d);
 printf("OK: 50 malformed rounds no leak (allocs=%zu peak=%zu), reset+reuse works, final live=%zu\n",nalloc,g_peak,g_live);
 return g_live!=0;}
