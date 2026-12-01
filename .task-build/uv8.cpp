#include <mapbox/spherical.hpp>
#include <cmath>
#include <cstdio>
using P=mapbox::SpherePoint;
using Rg=mapbox::SphereRings;
static P ll(double loD,double laD){double lo=loD*3.14159265/180,la=laD*3.14159265/180;return {std::cos(la)*std::cos(lo),std::cos(la)*std::sin(lo),std::sin(la)};}
int main(){
    // churn the allocator like the scratch suite does
    for(int z=0;z<6;++z){
        {Rg r;r.push_back({ll(-50,-50),ll(50,-50),ll(50,50),ll(-50,50)});r.push_back({ll(2,2),ll(4,2),ll(4,4),ll(2,4)});mapbox::SphereMesh m;mapbox::triangulate_spherical(r,{1,0,0},0.005,500000,m);}
    }
    {Rg r;r.push_back({ll(120,55),ll(-120,55),ll(-60,70),ll(60,70)});mapbox::SphereMesh m;mapbox::triangulate_spherical(r,{0,0,1},0.02,300000,m);std::printf("pole_seam tris=%zu\n",m.indices.size()/3);}
}
