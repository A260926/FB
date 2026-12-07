#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nanovg.h"

typedef struct { int w,h; unsigned char *pixels; } Texture;
typedef struct { Texture t[32]; int textures,updates,draws,verts,fills,strokes,paths,holes; unsigned long ink; } Recorder;
static int create(void *p) { (void)p; return 1; }
static int texture(void *p,int type,int w,int h,int flags,const unsigned char *data) {
 Recorder *r=p; int id=++r->textures; (void)type;(void)flags; assert(id<32);
 r->t[id]=(Texture){w,h,calloc((size_t)w*h,1)}; assert(r->t[id].pixels);
 if(data) memcpy(r->t[id].pixels,data,(size_t)w*h); return id;
}
static int drop(void *p,int id) { Recorder*r=p;free(r->t[id].pixels);r->t[id].pixels=NULL;return 1; }
static int update(void *p,int id,int x,int y,int w,int h,const unsigned char *data) {
 Recorder*r=p; Texture*t=&r->t[id];assert(x>=0&&y>=0&&x+w<=t->w&&y+h<=t->h);r->updates++;
 for(int j=y;j<y+h;j++) for(int i=x;i<x+w;i++){unsigned char v=data[j*t->w+i];t->pixels[j*t->w+i]=v;r->ink+=v;}return 1;
}
static int size(void*p,int id,int*w,int*h){Recorder*r=p;*w=r->t[id].w;*h=r->t[id].h;return 1;}
static void viewport(void*p,float w,float h,float d){(void)p;assert(w>0&&h>0&&d>0);}
static void noop(void*p){(void)p;}
static void fill(void*p,NVGpaint*a,NVGcompositeOperationState c,NVGscissor*s,float fringe,const float*b,const NVGpath*paths,int n){
 Recorder*r=p;(void)a;(void)c;(void)s;(void)fringe;assert(b[2]>b[0]&&b[3]>b[1]);r->fills++;r->paths+=n;
 for(int i=0;i<n;i++){assert(paths[i].nfill>2);if(paths[i].winding==NVG_HOLE)r->holes++;}
}
static void stroke(void*p,NVGpaint*a,NVGcompositeOperationState c,NVGscissor*s,float f,float w,const NVGpath*paths,int n){
 Recorder*r=p;(void)a;(void)c;(void)s;(void)f;assert(w>0&&n>0&&paths[0].nstroke>0);r->strokes++;
}
static void triangles(void*p,NVGpaint*a,NVGcompositeOperationState c,NVGscissor*s,const NVGvertex*v,int n,float f){
 Recorder*r=p;(void)c;(void)s;(void)f;assert(a->image>0&&n%6==0);r->draws++;r->verts+=n;
 for(int i=0;i<n;i++){assert(isfinite(v[i].x)&&isfinite(v[i].y));assert(v[i].u>=0&&v[i].u<=1&&v[i].v>=0&&v[i].v<=1);}
}
int main(void){
 Recorder r={0}; NVGparams p={0};p.userPtr=&r;p.edgeAntiAlias=1;p.renderCreate=create;p.renderCreateTexture=texture;p.renderDeleteTexture=drop;p.renderUpdateTexture=update;p.renderGetTextureSize=size;p.renderViewport=viewport;p.renderCancel=noop;p.renderFlush=noop;p.renderFill=fill;p.renderStroke=stroke;p.renderTriangles=triangles;p.renderDelete=noop;
 NVGcontext*vg=nvgCreateInternal(&p);assert(vg);int font=nvgCreateFont(vg,"regular","example/Roboto-Regular.ttf");assert(font>=0);
 int emoji=nvgCreateFont(vg,"emoji","example/NotoEmoji-Regular.ttf");assert(emoji>=0&&nvgAddFallbackFontId(vg,font,emoji));
 nvgBeginFrame(vg,500,200,1);nvgFontFaceId(vg,font);nvgFontSize(vg,40);nvgTextAlign(vg,NVG_ALIGN_LEFT|NVG_ALIGN_BASELINE);
 float x=nvgText(vg,10,60,"AV",NULL);assert(x>10&&r.verts==12&&r.updates>0&&r.ink>0);int updates=r.updates;
 float x2=nvgText(vg,10,110,"AV",NULL);assert(fabsf(x-x2)<0.001f&&r.updates==updates&&r.verts==24);
 printf("bitmap normal: verts=24 ink=yes cache_uploads=0 advance=%.3f\n",x-10);
 nvgBeginPath(vg);nvgMoveTo(vg,10,10);nvgBezierTo(vg,90,0,100,100,10,90);nvgClosePath(vg);nvgRect(vg,25,30,12,20);nvgPathWinding(vg,NVG_HOLE);nvgFill(vg);nvgStroke(vg);assert(r.fills==1&&r.paths==2&&r.holes==1&&r.strokes==1);
 puts("path normal: contours=2 holes=1 fill=1 stroke=1");nvgEndFrame(vg);nvgDeleteInternal(vg);
 puts("RENDER_BASELINE_OK");return 0;
}
