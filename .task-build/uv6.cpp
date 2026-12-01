#include <mapbox/spherical.hpp>
#include <cmath>
#include <cstdio>
using P=mapbox::SpherePoint;
static P ll(double loD,double laD){double lo=loD*3.14159265/180,la=laD*3.14159265/180;return {std::cos(la)*std::cos(lo),std::cos(la)*std::sin(lo),std::sin(la)};}
int main(){
    mapbox::SphereRings r; r.push_back({ll(120,55),ll(-120,55),ll(-60,70),ll(60,70)});
    mapbox::SphereMesh m; mapbox::triangulate_spherical(r,{0,0,1},0.02,300000,m);
    std::printf("tris=%zu\n",m.indices.size()/3);
    for(size_t f=0;f<m.indices.size()/3;++f){
        int poleCount=0; int poleK=-1;
        for(int k=0;k<3;++k){P p=m.positions[m.indices[3*f+k]]; if(std::abs(p[2])>=1-1e-9){poleCount++;poleK=k;}}
        if(poleCount!=1) continue;
        double sum=0;
        for(int k=0;k<3;++k) if(k!=poleK) sum+=m.corner_uv[3*f+k][0];
        double pu=m.corner_uv[3*f+poleK][0];
        if(std::abs(pu-sum/2)>1e-9){
            std::printf("BAD face %zu poleK=%d poleU=%.6f mean=%.6f\n",f,poleK,pu,sum/2);
            for(int k=0;k<3;++k){unsigned idx=m.indices[3*f+k];P p=m.positions[idx];
                std::printf("  k%d idx%u z=%.10f u=%.6f\n",k,idx,p[2],m.corner_uv[3*f+k][0]);}
        }
    }
    std::printf("scan done\n");
}
