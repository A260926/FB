#include "yafaray_c_api.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static float pixels[16*16*3];
static int seen[16*16];
static void check(int p,const char *m){if(!p){fprintf(stderr,"baseline failed: %s\n",m);exit(2);}}
static void pixel(const char *layer,int x,int y,float r,float g,float b,float a,void *data){
 (void)a;(void)data;
 if(strcmp(layer,"Combined") && strcmp(layer,"combined")) return;
 check(x>=0&&x<16&&y>=0&&y<16,"pixel index");
 check(isfinite(r)&&isfinite(g)&&isfinite(b),"finite image");
 int i=y*16+x;seen[i]=1;pixels[3*i]=r;pixels[3*i+1]=g;pixels[3*i+2]=b;
}
int main(void){
 yafaray_Logger *l=yafaray_createLogger("baseline",NULL,NULL,YAFARAY_DISPLAY_CONSOLE_HIDDEN);
 yafaray_Scene *s=yafaray_createScene(l,"emissive triangle");
 yafaray_ParamMap *p=yafaray_createParamMap();
 yafaray_ParamMapList *nodes=yafaray_createParamMapList();
 yafaray_setParamMapString(p,"type","pathtracing");yafaray_setParamMapInt(p,"threads",1);
 yafaray_setParamMapInt(p,"path_samples",1);yafaray_setParamMapInt(p,"bounces",1);
 yafaray_SurfaceIntegrator *it=yafaray_createSurfaceIntegrator(l,"old path",p);check(it!=NULL,"integrator");
 yafaray_clearParamMap(p);yafaray_setParamMapInt(p,"width",16);yafaray_setParamMapInt(p,"height",16);
 yafaray_setParamMapInt(p,"AA_passes",1);yafaray_setParamMapInt(p,"AA_minsamples",1);
 yafaray_setParamMapString(p,"filter_type","box");
 yafaray_Film *f=yafaray_createFilm(l,it,"baseline",p);check(f!=NULL,"film");
 yafaray_setPutPixelCallback(f,pixel,NULL);
 yafaray_clearParamMap(p);yafaray_setParamMapString(p,"type","light_mat");
 yafaray_setParamMapColor(p,"color",0.2,0.4,0.6,1);yafaray_setParamMapFloat(p,"power",1);
 size_t mat=0,obj=0;
 check(!(yafaray_createMaterial(s,&mat,"emitter",p,nodes)&(YAFARAY_RESULT_ERROR_TYPE_UNKNOWN_PARAM|YAFARAY_RESULT_ERROR_WRONG_PARAM_TYPE|YAFARAY_RESULT_ERROR_WHILE_CREATING)),"material");
 yafaray_clearParamMap(p);yafaray_setParamMapString(p,"type","mesh");
 yafaray_createObject(s,&obj,"triangle",p);
 yafaray_addVertex(s,obj,-1,-1,0);yafaray_addVertex(s,obj,1,-1,0);yafaray_addVertex(s,obj,0,1,0);
 yafaray_addTriangle(s,obj,0,1,2,mat);check(yafaray_initObject(s,obj,mat),"object");
 yafaray_clearParamMap(p);yafaray_setParamMapString(p,"type","constant");
 yafaray_setParamMapColor(p,"color",0.05,0.05,0.05,1);yafaray_defineBackground(s,p);
 yafaray_clearParamMap(p);yafaray_setParamMapString(p,"type","perspective");
 yafaray_setParamMapInt(p,"resx",16);yafaray_setParamMapInt(p,"resy",16);
 yafaray_setParamMapFloat(p,"focal",1);
 yafaray_setParamMapVector(p,"from",0,0,3);yafaray_setParamMapVector(p,"to",0,0,0);
 yafaray_setParamMapVector(p,"up",0,1,3);yafaray_defineCamera(f,p);
 yafaray_RenderControl *rc=yafaray_createRenderControl();
 yafaray_RenderMonitor *rm=yafaray_createRenderMonitor(NULL,NULL,YAFARAY_DISPLAY_CONSOLE_HIDDEN);
 yafaray_setRenderControlForNormalStart(rc);
 check(yafaray_preprocessScene(s,rc,yafaray_checkAndClearSceneModifiedFlags(s)),"scene preprocess");
 yafaray_preprocessSurfaceIntegrator(rm,it,rc,s);yafaray_render(rc,rm,it,f);
 int count=0;for(int i=0;i<256;i++)count+=seen[i];check(count==256,"all pixels rendered");
 int center=3*(8*16+8);
 check(fabs(pixels[center]-.2)<1e-5&&fabs(pixels[center+1]-.4)<1e-5&&fabs(pixels[center+2]-.6)<1e-5,"emitted center RGB");
 check(fabs(pixels[0]-.05)<1e-5&&fabs(pixels[1]-.05)<1e-5&&fabs(pixels[2]-.05)<1e-5,"background corner");
 FILE *out=fopen(".task-build/baseline.ppm","wb");check(out!=NULL,"open image");
 fprintf(out,"P6\n16 16\n255\n");for(int i=0;i<256*3;i++){unsigned char b=(unsigned char)(255*fmin(1,fmax(0,pixels[i]))+.5);fwrite(&b,1,1,out);}check(!fclose(out),"write image");
 printf("BASELINE_COMPLETE pixels=%d center=%.6f,%.6f,%.6f corner=%.6f\n",count,pixels[center],pixels[center+1],pixels[center+2],pixels[0]);
 yafaray_destroyRenderMonitor(rm);yafaray_destroyRenderControl(rc);yafaray_destroySurfaceIntegrator(it);
 yafaray_destroyScene(s);yafaray_destroyFilm(f);yafaray_destroyParamMapList(nodes);yafaray_destroyParamMap(p);yafaray_destroyLogger(l);
 return 0;
}
