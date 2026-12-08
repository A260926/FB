#define LZ4F_STATIC_LINKING_ONLY
#include "lz4frame.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static size_t g_live,g_peak;
static void* al(void*o,size_t s){(void)o;void*p=malloc(s+16);if(!p)return 0;((size_t*)p)[0]=s;g_live+=s;if(g_live>g_peak)g_peak=g_live;return(char*)p+16;}
static void* ca(void*o,size_t s){void*p=al(o,s);if(p)memset(p,0,s);return p;}
static void fr(void*o,void*p){(void)o;if(!p)return;size_t*h=(size_t*)((char*)p-16);g_live-=h[0];free(h);}
int main(void){
 size_t n=1;unsigned char s[1]={42};
 LZ4F_preferences_t p;memset(&p,0,sizeof p);
 size_t fc=LZ4F_compressFrameBound(n,NULL)+64;unsigned char*f=malloc(fc);
 size_t fn=LZ4F_compressFrame(f,fc,s,n,NULL);
 LZ4F_CustomMem cm={al,ca,fr,NULL};
 LZ4F_dctx*d=LZ4F_createDecompressionContext_advanced(cm,LZ4F_VERSION);
 unsigned char dst[1024];size_t dl=sizeof dst,sl=fn;
 size_t r=LZ4F_decompress(d,dst,&dl,f,&sl,NULL);
 printf("r=%zu sl=%zu dl=%zu live=%zu peak=%zu\n",r,sl,dl,g_live,g_peak);
 LZ4F_freeDecompressionContext(d);printf("after free live=%zu\n",g_live);
 return 0;}
