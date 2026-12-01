#include <mapbox/spherical.hpp>
#include <cstdio>
#include <cmath>
#include <chrono>
using P=mapbox::SpherePoint;
static P ll(double loD,double laD){double lo=loD*3.14159265/180,la=laD*3.14159265/180;return {std::cos(la)*std::cos(lo),std::cos(la)*std::sin(lo),std::sin(la)};}
int main(){
    mapbox::SphereRings r;r.push_back({ll(-40,-40),ll(40,-40),ll(40,40),ll(-40,40)});
    for(double g: {0.1,0.01,0.001}){
        mapbox::SphereMesh m;
        auto t0=std::chrono::steady_clock::now();
        mapbox::triangulate_spherical(r,{1,0,0},g,5000000,m);
        auto t1=std::chrono::steady_clock::now();
        double ms=std::chrono::duration<double,std::milli>(t1-t0).count();
        std::printf("gap=%g tris=%zu verts=%zu time=%.1fms\n",g,m.indices.size()/3,m.positions.size(),ms);
    }
}
