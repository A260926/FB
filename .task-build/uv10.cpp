#include <mapbox/spherical.hpp>
#include <cmath>
#include <cstdio>
using P=mapbox::SpherePoint;
using Rg=mapbox::SphereRings;
static P ll(double loD,double laD){double lo=loD*3.14159265358979323846/180,la=laD*3.14159265358979323846/180;return {std::cos(la)*std::cos(lo),std::cos(la)*std::sin(lo),std::sin(la)};}
int main(){
    Rg r;r.push_back({ll(120,55),ll(-120,55),ll(-60,70),ll(60,70)});
    mapbox::SphereMesh m; mapbox::triangulate_spherical(r,{0,0,1},0.02,300000,m);
    for(size_t f=0;f<m.indices.size()/3;++f){
        for(int k=0;k<3;++k){
            unsigned idx=m.indices[3*f+k]; P p=m.positions[idx];
            bool pole=std::abs(p[2])>=1-1e-9;
            if(!pole) continue;
            double sum=0;
            for(int j=0;j<3;++j) if(j!=k) sum+=m.corner_uv[3*f+j][0];
            double pu=m.corner_uv[3*f+k][0];
            if(std::abs(pu-sum/2)>1e-9){
                std::printf("BAD face%zu poleK%d poleU=%.6f mean=%.6f\n",f,k,pu,sum/2);
                for(int j=0;j<3;++j){unsigned q=m.indices[3*f+j];P pj=m.positions[q];
                    std::printf("  k%d idx%u z=%.10f u=%.6f\n",j,q,pj[2],m.corner_uv[3*f+j][0]);}
            }
        }
    }
    std::printf("done tris=%zu\n",m.indices.size()/3);
}
