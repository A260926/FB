#include <cassert>
#include <iostream>
#include "polypartition.h"
int main() {
    TPPLPoly poly;
    poly.Init(6);
    const TPPLPoint p[] = {{0,0,0},{4,0,1},{4,2,2},{2,1,3},{1,3,4},{0,2,5}};
    for (int i=0;i<6;i++) poly[i]=p[i];
    TPPLPartition partition;
    TPPLPolyList triangles;
    assert(partition.Triangulate_OPT(&poly,&triangles)==1 && triangles.size()==4);
    double area2=0;
    for (auto& t:triangles) {
        assert(t.GetNumPoints()==3);
        for (int i=0;i<3;i++) assert(t[i].id>=0 && t[i].id<6);
        area2 += (t[1].x-t[0].x)*(t[2].y-t[0].y)-(t[2].x-t[0].x)*(t[1].y-t[0].y);
    }
    assert(area2==15);
    std::cout<<"triangles=4 summed_area2="<<area2<<"\n";
}
