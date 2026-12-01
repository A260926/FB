#include <mapbox/spherical.hpp>
#include <cmath>
#include <cstdio>
using P=mapbox::SpherePoint;
using Rg=mapbox::SphereRings;
static P ll(double loD,double laD){double lo=loD*3.14159265358979323846/180,la=laD*3.14159265358979323846/180;return {std::cos(la)*std::cos(lo),std::cos(la)*std::sin(lo),std::sin(la)};}
int main(){
    Rg r;r.push_back({ll(120,55),ll(-120,55),ll(-60,70),ll(60,70)});
    mapbox::SphereMesh m; mapbox::triangulate_spherical(r,{0,0,1},0.02,300000,m);
    for(unsigned idx: {12u,37u,39u,26u}){ P p=m.positions[idx];
        std::printf("idx%u (%.12f,%.12f,%.12f) |x|=%.2e |y|=%.2e 1-z=%.2e\n",idx,p[0],p[1],p[2],std::abs(p[0]),std::abs(p[1]),1-std::abs(p[2])); }
}
