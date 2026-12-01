#include <mapbox/spherical.hpp>
#include <cmath>
#include <cstdio>
#include <unordered_map>
using P=mapbox::SpherePoint;
static P ll(double loD,double laD){double lo=loD*3.14159265/180,la=laD*3.14159265/180;return {std::cos(la)*std::cos(lo),std::cos(la)*std::sin(lo),std::sin(la)};}
int main(){
    mapbox::SphereRings r; r.push_back({ll(120,55),ll(-120,55),ll(-60,70),ll(60,70)});
    mapbox::SphereMesh m; mapbox::triangulate_spherical(r,{0,0,1},0.02,300000,m);
    std::unordered_map<unsigned,std::pair<double,double>> ext;
    for(size_t c=0;c<m.indices.size();++c){
        P p=m.positions[m.indices[c]];
        if(p[0]<0 && std::abs(p[1])<1e-7){
            double u=m.corner_uv[c][0];
            auto& e=ext[m.indices[c]];
            e.first=std::min(e.first,u); e.second=std::max(e.second,u);
        }
    }
    for(auto&kv:ext) std::printf("seam v%u u in [%.4f, %.4f]\n",kv.first,kv.second.first,kv.second.second);
}
