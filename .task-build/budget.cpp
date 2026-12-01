#include <mapbox/spherical.hpp>
#include <cstdio>
#include <cmath>
using P=mapbox::SpherePoint;
static P ll(double loD,double laD){double lo=loD*3.14159265/180,la=laD*3.14159265/180;return {std::cos(la)*std::cos(lo),std::cos(la)*std::sin(lo),std::sin(la)};}
int main(){
    mapbox::SphereRings r;r.push_back({ll(-40,-40),ll(40,-40),ll(40,40),ll(-40,40)});
    for(size_t bud: {50u,100u,500u}){
        mapbox::SphereMesh m;
        try{mapbox::triangulate_spherical(r,{1,0,0},0.001,bud,m);std::printf("bud=%zu OK tris=%zu\n",bud,m.indices.size()/3);}
        catch(const std::length_error&e){std::printf("bud=%zu length_error (preserved empty=%d)\n",bud,(int)m.positions.empty());}
        catch(const std::exception&e){std::printf("bud=%zu OTHER %s\n",bud,e.what());}
    }
}
