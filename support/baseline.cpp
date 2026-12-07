#include <yoga/Yoga.h>
#include <cassert>
#include <cmath>
#include <iostream>
static void eq(float a,float b){assert(std::abs(a-b)<0.01f);}
static YGSize measure(YGNodeConstRef,float w,YGMeasureMode wm,float,YGMeasureMode){return {wm==YGMeasureModeExactly?w:80,25};}
int main(){
 auto root=YGNodeNew();YGNodeStyleSetFlexDirection(root,YGFlexDirectionRow);YGNodeStyleSetWidth(root,300);YGNodeStyleSetHeight(root,40);
 auto a=YGNodeNew(),b=YGNodeNew();YGNodeStyleSetWidth(a,100);YGNodeStyleSetFlexGrow(b,1);YGNodeInsertChild(root,a,0);YGNodeInsertChild(root,b,1);YGNodeCalculateLayout(root,YGUndefined,YGUndefined,YGDirectionLTR);
 eq(YGNodeLayoutGetWidth(a),100);eq(YGNodeLayoutGetWidth(b),200);eq(YGNodeLayoutGetLeft(b),100);std::cout<<"BASELINE flex allocation PASS widths=100,200 secondLeft=100\n";YGNodeFreeRecursive(root);
 root=YGNodeNew();YGNodeStyleSetWidth(root,200);auto inner=YGNodeNew(),leaf=YGNodeNew();YGNodeStyleSetWidth(inner,120);YGNodeSetMeasureFunc(leaf,measure);YGNodeInsertChild(root,inner,0);YGNodeInsertChild(inner,leaf,0);YGNodeCalculateLayout(root,YGUndefined,YGUndefined,YGDirectionLTR);
 eq(YGNodeLayoutGetWidth(leaf),120);eq(YGNodeLayoutGetHeight(root),25);YGNodeStyleSetWidth(inner,160);YGNodeCalculateLayout(root,YGUndefined,YGUndefined,YGDirectionLTR);eq(YGNodeLayoutGetWidth(leaf),160);eq(YGNodeLayoutGetHeight(root),25);std::cout<<"BASELINE nested measure and dirty propagation PASS widths=120,160 height=25\n";YGNodeFreeRecursive(root);
 root=YGNodeNew();YGNodeStyleSetDisplay(root,YGDisplayGrid);YGNodeStyleSetWidth(root,200);YGNodeStyleSetGridTemplateColumnsCount(root,2);YGNodeStyleSetGridTemplateColumn(root,0,YGGridTrackTypePoints,80);YGNodeStyleSetGridTemplateColumn(root,1,YGGridTrackTypePoints,120);YGNodeStyleSetGridTemplateRowsCount(root,1);YGNodeStyleSetGridTemplateRow(root,0,YGGridTrackTypePoints,40);
 a=YGNodeNew();b=YGNodeNew();YGNodeStyleSetHeight(a,10);YGNodeStyleSetHeight(b,10);YGNodeStyleSetGridColumnStart(a,1);YGNodeStyleSetGridColumnEnd(a,2);YGNodeStyleSetGridColumnStart(b,2);YGNodeStyleSetGridColumnEnd(b,3);for(auto child:{a,b}){YGNodeStyleSetGridRowStart(child,1);YGNodeStyleSetGridRowEnd(child,2);}YGNodeInsertChild(root,a,0);YGNodeInsertChild(root,b,1);YGNodeCalculateLayout(root,YGUndefined,YGUndefined,YGDirectionLTR);
 std::cout<<"CURRENT grid secondLeft="<<YGNodeLayoutGetLeft(b)<<" secondTop="<<YGNodeLayoutGetTop(b)<<" firstWidth="<<YGNodeLayoutGetWidth(a)<<" (diagnostic, no grid support asserted)\n";YGNodeFreeRecursive(root);
}
