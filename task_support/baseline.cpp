#include <yoga/Yoga.h>
#include <cassert>
#include <cmath>
#include <iostream>
#include <algorithm>
static bool eq(float a,float b){return std::fabs(a-b)<0.001f;}
static YGNodeRef box(float w,float h){auto n=YGNodeNew();YGNodeStyleSetWidth(n,w);YGNodeStyleSetHeight(n,h);YGNodeStyleSetFlexShrink(n,0);return n;}
struct Metrics{float width=36,height=12;int calls=0;};
static YGSize measure(YGNodeConstRef n,float w,YGMeasureMode wm,float h,YGMeasureMode hm){
 auto& m=*static_cast<Metrics*>(YGNodeGetContext(n));m.calls++;
 return {wm==YGMeasureModeExactly?w:wm==YGMeasureModeAtMost?std::min(w,m.width):m.width,hm==YGMeasureModeExactly?h:hm==YGMeasureModeAtMost?std::min(h,m.height):m.height};
}
int main(){
 auto root=YGNodeNew();YGNodeStyleSetWidth(root,100);YGNodeStyleSetFlexDirection(root,YGFlexDirectionRow);YGNodeStyleSetFlexWrap(root,YGWrapWrap);YGNodeStyleSetAlignItems(root,YGAlignFlexStart);
 auto a=box(80,10),b=box(40,10),d=box(60,50),c=box(70,20);
 YGNodeInsertChild(root,a,0);YGNodeInsertChild(root,b,1);YGNodeInsertChild(root,d,2);YGNodeInsertChild(root,c,3);
 YGNodeCalculateLayout(root,YGUndefined,YGUndefined,YGDirectionLTR);
 assert(eq(YGNodeLayoutGetHeight(root),80));assert(eq(YGNodeLayoutGetLeft(d),40));assert(eq(YGNodeLayoutGetTop(d),10));assert(eq(YGNodeLayoutGetTop(c),60));
 std::cout<<"wrap: height="<<YGNodeLayoutGetHeight(root)<<" third-left="<<YGNodeLayoutGetLeft(d)<<" third-top="<<YGNodeLayoutGetTop(d)<<" fourth-top="<<YGNodeLayoutGetTop(c)<<"\n";
 YGNodeStyleSetDisplay(b,YGDisplayNone);YGNodeCalculateLayout(root,YGUndefined,YGUndefined,YGDirectionLTR);
 assert(eq(YGNodeLayoutGetWidth(b),0));assert(eq(YGNodeLayoutGetHeight(b),0));assert(eq(YGNodeLayoutGetHeight(root),80));assert(eq(YGNodeLayoutGetLeft(d),0));assert(YGNodeGetChildCount(root)==4);
 std::cout<<"display-none: height="<<YGNodeLayoutGetHeight(root)<<" hidden-width="<<YGNodeLayoutGetWidth(b)<<" third-left="<<YGNodeLayoutGetLeft(d)<<" child-count="<<YGNodeGetChildCount(root)<<"\n";
 YGNodeStyleSetDisplay(b,YGDisplayFlex);YGNodeStyleSetWidth(root,160);YGNodeCalculateLayout(root,YGUndefined,YGUndefined,YGDirectionLTR);
 assert(eq(YGNodeLayoutGetHeight(root),60));assert(eq(YGNodeLayoutGetTop(c),10));assert(eq(YGNodeLayoutGetLeft(c),60));
 std::cout<<"resize: height="<<YGNodeLayoutGetHeight(root)<<" fourth-left="<<YGNodeLayoutGetLeft(c)<<" fourth-top="<<YGNodeLayoutGetTop(c)<<"\n";YGNodeFreeRecursive(root);
 auto measuredRoot=YGNodeNew(),leaf=YGNodeNew();Metrics m;
 YGNodeStyleSetWidth(measuredRoot,100);YGNodeStyleSetFlexDirection(measuredRoot,YGFlexDirectionRow);YGNodeStyleSetAlignItems(measuredRoot,YGAlignFlexStart);YGNodeSetContext(leaf,&m);YGNodeSetMeasureFunc(leaf,measure);YGNodeInsertChild(measuredRoot,leaf,0);
 YGNodeCalculateLayout(measuredRoot,YGUndefined,YGUndefined,YGDirectionLTR);assert(eq(YGNodeLayoutGetWidth(leaf),36));assert(eq(YGNodeLayoutGetHeight(measuredRoot),12));int before=m.calls;
 YGNodeCalculateLayout(measuredRoot,YGUndefined,YGUndefined,YGDirectionLTR);assert(m.calls==before);m.height=24;YGNodeMarkDirty(leaf);YGNodeCalculateLayout(measuredRoot,YGUndefined,YGUndefined,YGDirectionLTR);assert(m.calls>before);assert(eq(YGNodeLayoutGetHeight(measuredRoot),24));
 std::cout<<"measure-cache: width="<<YGNodeLayoutGetWidth(leaf)<<" height="<<YGNodeLayoutGetHeight(measuredRoot)<<" cache-reused=1 dirty-recomputed=1\n";YGNodeFreeRecursive(measuredRoot);
}
