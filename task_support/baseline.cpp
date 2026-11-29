#include <cassert>
#include <cmath>
#include <iostream>
#include "cyLightingGrid.h"
int main() {
    cy::Vec3f p[2] = {cy::Vec3f(-1,-1,0), cy::Vec3f(1,1,0)};
    cy::Color c[2] = {cy::Color(1,2,3),cy::Color(2,3,4)};
    cy::LightingGridHierarchy lights;
    assert(lights.Build(p,c,2,1,1.0f,1));
    int count=0;
    float red=0;
    lights.Light(cy::Vec3f(0,0,10),1.0f,[&](int level,int,const cy::Vec3f&,const cy::Color &rgb) {
        assert(level == 1);
        ++count;
        red+=rgb.r;
    });
    assert(count>0 && std::isfinite(red) && red>0);
    std::cout<<"levels="<<lights.GetNumLevels()<<" callbacks="<<count<<" flux_r="<<red<<"\n";
}
