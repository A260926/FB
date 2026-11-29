#include <GL/gl3w.h>
#define TARP_IMPLEMENTATION_OPENGL
#include <Tarp/Tarp.h>
#define CHECK(x) do { if(!(x)){fprintf(stderr,"BASELINE_FAIL line=%d %s\n",__LINE__,#x);return 2;} }while(0)
int main(void){
 tpPath p=tpPathCreate();CHECK(tpPathIsValidHandle(p));
 CHECK(!tpPathMoveTo(p,2,2));CHECK(!tpPathCubicCurveTo(p,2,20,28,20,28,2));CHECK(!tpPathClose(p));
 _tpGLPath*raw=(_tpGLPath*)p.pointer;
 _tpVec2Array verts;_tpBoolArray joints;_tpGLRect bounds;_tpGLRenderCacheContour out;
 _tpVec2ArrayInit(&verts,16);_tpBoolArrayInit(&joints,16);_tpGLInitBounds(&bounds);
 tpTransform t=tpTransformMakeIdentity();
 CHECK(!_tpGLFlattenContour(_tpGLContourArrayAtPtr(&raw->contours,0),.05f,&t,&verts,&joints,&bounds,&out));
 CHECK(tpPathContourCount(p)==1);CHECK(verts.count==34);CHECK(joints.count==verts.count);
 CHECK(verts.array[0].x==2&&verts.array[0].y==2);CHECK(bounds.min.x==2&&bounds.max.x==28&&bounds.max.y>15);
 CHECK(glGetError==NULL); /* loader uninitialized: no GL operation can be used */
 FILE*f=fopen(".task-build/baseline.obj","w");CHECK(f);
 int i;for(i=0;i<verts.count;i++){CHECK(isfinite(verts.array[i].x)&&isfinite(verts.array[i].y));fprintf(f,"v %.9g %.9g 0\n",(double)verts.array[i].x,(double)verts.array[i].y);}
 fprintf(f,"l");for(i=0;i<verts.count;i++)fprintf(f," %d",i+1);fprintf(f,"\n");CHECK(!fclose(f));
 printf("BASELINE_TARP contours=1 vertices=%d joints=%d GL_UNINITIALIZED=1\n",verts.count,joints.count);
 _tpVec2ArrayDeallocate(&verts);_tpBoolArrayDeallocate(&joints);tpPathDestroy(p);return 0;
}
