#include <mapbox/spherical.hpp>
#include <cmath>
#include <cstdio>
using P=mapbox::SpherePoint;
using Rg=mapbox::SphereRings;
static P ll(double loD,double laD){double lo=loD*3.14159265358979323846/180,la=laD*3.14159265358979323846/180;return {std::cos(la)*std::cos(lo),std::cos(la)*std::sin(lo),std::sin(la)};}
int main(){
    Rg r;r.push_back({ll(120,55),ll(-120,55),ll(-60,70),ll(60,70)});
    mapbox::SphereMesh m; mapbox::triangulate_spherical(r,{0,0,1},0.02,300000,m);
    int facesWithExactPole=0;
    for(size_t f=0;f<m.indices.size()/3;++f)
      for(int k=0;k<3;++k){P p=m.positions[m.indices[3*f+k]]; if(p[2]==1.0){++facesWithExactPole;break;}}
    std::printf("faces containing exact pole: %d / %zu\n",facesWithExactPole,m.indices.size()/3);
}
