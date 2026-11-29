#ifndef TASK_FIXTURE_H
#define TASK_FIXTURE_H
#include "ass.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static ASS_Renderer *make_renderer(ASS_Library *l) {
    FILE *f=fopen("task_support/fonts/NotoSans-Regular.ttf","rb");
    if (!f) return NULL;
    fseek(f,0,SEEK_END); long n=ftell(f); rewind(f);
    char *b=malloc((size_t)n); if (!b) {fclose(f);return NULL;}
    if(fread(b,1,(size_t)n,f)!=(size_t)n){free(b);fclose(f);return NULL;}
    fclose(f);ass_add_font(l,"NotoSans-Regular.ttf",b,(int)n);free(b);
    ASS_Renderer *r=ass_renderer_init(l);if(!r)return NULL;
    ass_set_frame_size(r,640,360);
    ass_set_fonts(r,NULL,"Noto Sans",ASS_FONTPROVIDER_NONE,NULL,0);
    return r;
}
static ASS_Track *make_track(ASS_Library*l,const char*text) {
    const char *fmt="[Script Info]\nScriptType: v4.00+\nPlayResX: 640\nPlayResY: 360\nWrapStyle: 2\n[V4+ Styles]\nFormat: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding\nStyle: Default,Noto Sans,64,&H000000FF,&H00FF0000,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,0,0,5,0,0,0,1\n[Events]\nFormat: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\nDialogue: 0,0:00:00.00,0:00:02.00,Default,,0,0,0,,%s\n";
    char b[8192];int n=snprintf(b,sizeof b,fmt,text);if(n<=0||n>=(int)sizeof b)return NULL;
    return ass_read_memory(l,b,n,NULL);
}
static uint64_t coverage(ASS_Image *p) {
    uint64_t n=0;for(;p;p=p->next)if(p->type==IMAGE_TYPE_CHARACTER)
    for(int y=0;y<p->h;y++)for(int x=0;x<p->w;x++)n+=p->bitmap[y*p->stride+x];
    return n;
}
#endif
