#include <cassert>
#include <cmath>
#include <iostream>
#include "clipper2/clipper.h"
using namespace Clipper2Lib;
int main() {
    const Paths64 outline = {{{0,0},{10,0},{10,10},{0,10}}};
    const Paths64 hole = {{{3,3},{7,3},{7,7},{3,7}}};
    auto foot = Difference(outline,hole,FillRule::NonZero);
    Paths64 tris;
    assert(Triangulate(foot,tris)==TriangulateResult::success);
    assert(std::abs(Area(tris))-84 < 1e-12 && std::abs(Area(tris)) >= 84);
    std::cout<<"footprint_triangles="<<tris.size()<<" area="<<Area(tris)<<"\n";
}
