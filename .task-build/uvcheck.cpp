#include <mapbox/spherical.hpp>
#include <cmath>
#include <cstdio>
#include <unordered_map>
using P=mapbox::SpherePoint;
static P ll(double loD,double laD){double lo=loD*3.14159265/180,la=laD*3.14159265/180;return {std::cos(la)*std::cos(lo),std::cos(la)*std::sin(lo),std::sin(la)};}
int main(){
    mapbox::SphereRings r;
    r.push_back({ll(120,55),ll(-120,55),ll(-60,70),ll(60,70)});
    mapbox::SphereMesh m;
    mapbox::triangulate_spherical(r,{0,0,1},0.02,300000,m);
    std::unordered_map<unsigned, std::pair<bool,bool>> sides;
    for(size_t c=0;c<m.indices.size();++c){
        P p=m.positions[m.indices[c]];
        if(p[0]<0 && std::abs(p[1])<1e-7){
            double u=m.corner_uv[c][0];
            auto& sd=sides[m.indices[c]];
            if(u<0.25) sd.first=true;
            if(u>0.75) sd.second=true;
        }
    }
    int onMer=0;
    for(size_t vi=0;vi<m.positions.size();++vi){
        P p=m.positions[vi];
        if(std::abs(p[1])<1e-7 && p[0]<0){ ++onMer; std::printf("mer v%zu=(%.4f,%.2e,%.4f)\n",vi,p[0],p[1],p[2]); }
    }
    std::printf("meridian points=%d\n", onMer);
    int both=0;
    for(auto& kv:sides){ if(kv.second.first&&kv.second.second) ++both; }
    std::printf("seam vertices=%zu with both u sides=%d tris=%zu\n",sides.size(),both,m.indices.size()/3);
    // per-face u span check
    int bad=0; for(size_t f=0;f<m.indices.size()/3;++f){
        double lo=1,hi=0;
        for(int k=0;k<3;++k){double u=m.corner_uv[3*f+k][0];lo=std::min(lo,u);hi=std::max(hi,u);}
        if(hi-lo>0.5+1e-12) ++bad;
    }
    std::printf("faces with u-span>0.5: %d\n",bad);
}
