#include <mapbox/spherical.hpp>
#include <cmath>
#include <cstdio>
using P=mapbox::SpherePoint;
using Rg=mapbox::SphereRings;
static P ll(double loD,double laD){double lo=loD*3.14159265358979323846/180,la=laD*3.14159265358979323846/180;return {std::cos(la)*std::cos(lo),std::cos(la)*std::sin(lo),std::sin(la)};}
int main(int argc,char**argv){
    Rg r;r.push_back({ll(120,55),ll(-120,55),ll(-60,70),ll(60,70)});
    for(int rep=0;rep<(argc>1?atoi(argv[1]):1);++rep){
        mapbox::SphereMesh m; mapbox::triangulate_spherical(r,{0,0,1},0.02,300000,m);
        if(rep==(argc>1?atoi(argv[1]):1)-1) std::printf("rep%d tris=%zu\n",rep,m.indices.size()/3);
    }
}
