#include <mapbox/spherical.hpp>
#include <cmath>
#include <cstdio>
using P=mapbox::SpherePoint;
using R=mapbox::SphereRings;
using Rg=mapbox::SphereRings;
static P ll(double loD,double laD){double lo=loD*3.14159265/180,la=laD*3.14159265/180;return {std::cos(la)*std::cos(lo),std::cos(la)*std::sin(lo),std::sin(la)};}
static void run(Rg r,P h,double g,size_t b,const char*nm){mapbox::SphereMesh m;mapbox::triangulate_spherical(r,h,g,b,m);std::printf("%s tris=%zu\n",nm,m.indices.size()/3);}
int main(){
    {Rg r; std::vector<P> t{{1,0,0},{1,0.1,0},{1,0,0.1}}; r.push_back(t); run(r,{1,0,0},0.02,100000,"small");}
    {Rg r;r.push_back({ll(0,0),ll(40,0),ll(40,40),ll(0,40)});r.push_back({ll(15,15),ll(25,15),ll(25,25),ll(15,25)});run(r,{1,0,0},0.01,200000,"hole");}
    {Rg r;r.push_back({ll(160,-25),ll(-160,-25),ll(-160,25),ll(160,25)});run(r,{-1,0,0},0.01,200000,"seam_quad");}
    {Rg r;r.push_back({ll(155,-30),ll(-155,-30),ll(-155,30),ll(155,30)});r.push_back({ll(175,-5),ll(-175,-5),ll(-175,5),ll(175,5)});run(r,{-1,0,0},0.02,300000,"seam_hole");}
    {Rg r;r.push_back({ll(0,60),ll(90,60),ll(180,60),ll(-90,60)});run(r,{0,0,1},0.01,200000,"north_pole");}
    {Rg r;r.push_back({ll(120,55),ll(-120,55),ll(-60,70),ll(60,70)});run(r,{0,0,1},0.02,300000,"pole_seam");}
}
