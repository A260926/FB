#include <mapbox/spherical.hpp>
#include <cmath>
#include <cstdio>
using P=mapbox::SpherePoint;
static P ll(double loD,double laD){double lo=loD*3.14159265/180,la=laD*3.14159265/180;return {std::cos(la)*std::cos(lo),std::cos(la)*std::sin(lo),std::sin(la)};}
int main(){
    mapbox::SphereRings r; r.push_back({ll(120,55),ll(-120,55),ll(-60,70),ll(60,70)});
    mapbox::SphereMesh m; mapbox::triangulate_spherical(r,{0,0,1},0.02,300000,m);
    const double PI=3.14159265;
    for(size_t f=0;f<m.indices.size()/3;++f){
        double lo=1,hi=0;
        for(int k=0;k<3;++k){double u=m.corner_uv[3*f+k][0];lo=std::min(lo,u);hi=std::max(hi,u);}
        if(hi-lo>0.5+1e-12){std::printf("SPAN face %zu %.3f-%.3f\n",f,lo,hi);}
    }
    for(size_t c=0;c<m.indices.size();++c){
        P p=m.positions[m.indices[c]]; double u=m.corner_uv[c][0],v=m.corner_uv[c][1];
        double lam=2*PI*u-PI,phi=PI*v;
        P q{std::sin(phi)*std::cos(lam),std::sin(phi)*std::sin(lam),std::cos(phi)};
        auto len=[](P x){return std::sqrt(x[0]*x[0]+x[1]*x[1]+x[2]*x[2]);};
        auto sub=[](P a,P b){return P{a[0]-b[0],a[1]-b[1],a[2]-b[2]};};
        bool pole=std::abs(p[2])>=1-1e-9;
        if(!pole && len(sub(q,p))>1e-8) std::printf("RECON corner %zu err=%.2e\n",c,len(sub(q,p)));
    }
    std::printf("done\n");
}
