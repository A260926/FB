#include <mapbox/spherical.hpp>
#include <cmath>
#include <cstdio>
using P=mapbox::SpherePoint;
static P ll(double loD,double laD){double lo=loD*3.14159265/180,la=laD*3.14159265/180;return {std::cos(la)*std::cos(lo),std::cos(la)*std::sin(lo),std::sin(la)};}
int main(){
    mapbox::SphereRings r; r.push_back({ll(120,55),ll(-120,55),ll(-60,70),ll(60,70)});
    mapbox::SphereMesh m; mapbox::triangulate_spherical(r,{0,0,1},0.02,300000,m);
    std::printf("tris=%zu verts=%zu\n",m.indices.size()/3,m.positions.size());
    for(size_t i=0;i<m.positions.size();++i){
        P p=m.positions[i];
        if(p[2]>0.999) std::printf("near-pole v%zu z=%.12f\n",i,p[2]);
    }
    // corner 170 exact
    unsigned idx=m.indices[170]; P p=m.positions[idx];
    std::printf("corner170 idx=%u z=%.12f poleTest=%d\n",idx,p[2],(std::abs(p[2])>=1-1e-9));
}
