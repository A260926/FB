#include <mapbox/spherical.hpp>
#include <cmath>
#include <cstdio>
using P=mapbox::SpherePoint;
using Rg=mapbox::SphereRings;
static P ll(double loD,double laD){double lo=loD*3.14159265358979323846/180,la=laD*3.14159265358979323846/180;return {std::cos(la)*std::cos(lo),std::cos(la)*std::sin(lo),std::sin(la)};}
int main(){
    Rg r;r.push_back({ll(120,55),ll(-120,55),ll(-60,70),ll(60,70)});
    mapbox::SphereMesh m; mapbox::triangulate_spherical(r,{0,0,1},0.1,300000,m); // loose gap -> few bisects
    for(size_t i=0;i<m.positions.size();++i){P p=m.positions[i]; if(p[2]>0.999) std::printf("loose near-pole v%zu (%.3e,%.3e,%.12f)\n",i,p[0],p[1],p[2]);}
}
