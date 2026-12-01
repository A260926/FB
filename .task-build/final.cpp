#include <mapbox/spherical.hpp>
#include <cstdio>
#include <cmath>
using P=mapbox::SpherePoint;
static P ll(double loD,double laD){double lo=loD*3.14159265/180,la=laD*3.14159265/180;return {std::cos(la)*std::cos(lo),std::cos(la)*std::sin(lo),std::sin(la)};}
static void t(const char*nm,mapbox::SphereRings r,P H,double g,size_t b){
    mapbox::SphereMesh m;
    try{mapbox::triangulate_spherical(r,H,g,b,m);
        std::printf("%-22s tris=%4zu uv=%zu\n",nm,m.indices.size()/3,m.corner_uv.size());
    }catch(std::exception&e){std::printf("%-22s EXC %s\n",nm,e.what());}
}
int main(){
    {mapbox::SphereRings r;r.push_back({ll(0,-60),ll(90,-60),ll(180,-60),ll(-90,-60)});t("south_pole",r,{0,0,-1},0.02,200000);}
    {mapbox::SphereRings r;r.push_back({ll(155,-30),ll(-155,-30),ll(-155,30),ll(155,30)});r.push_back({ll(175,-5),ll(-175,-5),ll(-175,5),ll(175,5)});t("seam_with_hole",r,{-1,0,0},0.02,300000);}
    {mapbox::SphereRings r;r.push_back({ll(-10,-10),ll(10,-10),ll(10,10),ll(-10,10)});t("tiny_region",r,{1,0,0},0.001,2000000);}
    {mapbox::SphereRings r;std::vector<P> q{{1,0,0},{0,1,0},{0,0,1}};r.push_back(q);t("octant",r,{1,1,1},0.05,100000);}
}
