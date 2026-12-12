#include "Geometry/Polyhedron.h"
#include <algorithm>
#include <iostream>

int main() {
    math::Polyhedron solid;
    const float xy[][2] = {{0,0},{6,0},{6,2},{2,2},{2,5},{0,5}};
    for (int layer = 0; layer != 2; ++layer)
        for (auto const &point : xy)
            solid.v.emplace_back(point[0] + 9.f, point[1] - 3.f, 12.f + 3.f * layer);
    solid.f.resize(8);
    solid.f[0].v = {5,4,3,2,1,0};
    solid.f[1].v = {6,7,8,9,10,11};
    for (int i=0; i<6; ++i) {
        int j=(i+1)%6;
        solid.f[2+i].v={i,j,j+6,i+6};
    }
    const float a=solid.Volume();
    std::rotate(solid.f[1].v.begin(),solid.f[1].v.begin()+2,solid.f[1].v.end());
    std::cout << "L-solid vertex-start " << a << " then " << solid.Volume()
              << " expected 54, area " << solid.SurfaceArea() << '\n';
}
