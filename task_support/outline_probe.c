#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"
static unsigned char *readfont(const char*name){FILE*f=fopen(name,"rb");assert(f);fseek(f,0,SEEK_END);long n=ftell(f);rewind(f);unsigned char*b=malloc((size_t)n);assert(b&&fread(b,1,(size_t)n,f)==(size_t)n);fclose(f);return b;}
int main(void){
 unsigned char*b=readfont("example/Roboto-Regular.ttf");stbtt_fontinfo info={0};assert(stbtt_InitFont(&info,b,0));stbtt_vertex*v=NULL;int count=stbtt_GetCodepointShape(&info,'B',&v),moves=0,curves=0;
 for(int i=0;i<count;i++){moves+=v[i].type==STBTT_vmove;curves+=v[i].type==STBTT_vcurve;}
 printf("outline probe: vertices=%d moves=%d curves=%d\n",count,moves,curves);assert(moves>=3&&curves>0);printf("outline normal: B_contours=%d quadratic_curves=%d\n",moves,curves);stbtt_FreeShape(&info,v);free(b);
 b=readfont("example/NotoEmoji-Regular.ttf");info=(stbtt_fontinfo){0};assert(stbtt_InitFont(&info,b,0));assert(stbtt_FindGlyphIndex(&info,0x1f600)>0);free(b);puts("fallback fixture: U+1F600 present in NotoEmoji");puts("BASELINE_OK");return 0;
}
