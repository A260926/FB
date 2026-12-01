#include <mapbox/spherical.hpp>
#include <cmath>
#include <cstdio>
using P=mapbox::SpherePoint;
static P ll(double loD,double laD){double lo=loD*3.14159265/180,la=laD*3.14159265/180;return {std::cos(la)*std::cos(lo),std::cos(la)*std::sin(lo),std::sin(la)};}
int main(){
    mapbox::SphereRings r; r.push_back({ll(120,55),ll(-120,55),ll(-60,70),ll(60,70)});
    mapbox::SphereMesh m; mapbox::triangulate_spherical(r,{0,0,1},0.02,300000,m);
    size_t f=170/3, k=170%3;
    std::printf("face %zu corner %zu\n",f,k);
    for(int j=0;j<3;++j){
        unsigned idx=m.indices[3*f+j]; P p=m.positions[idx];
        std::printf("  corner %d idx%u p=(%.10f,%.10f,%.10f) u=%.6f |z-1|=%.3e\n",
            j,idx,p[0],p[1],p[2],m.corner_uv[3*f+j][0],std::abs(p[2]-1));
    }
}
