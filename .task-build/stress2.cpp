#include <mapbox/spherical.hpp>
#include <cstdio>
#include <cmath>
#include <random>
#include <unordered_map>
using P=mapbox::SpherePoint;
static double dot(P a,P b){return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];}
static P cross(P a,P b){return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};}
static double len(P a){return std::sqrt(dot(a,a));}
static P sub(P a,P b){return {a[0]-b[0],a[1]-b[1],a[2]-b[2]};}
static double segR(P a,P b){P d=sub(b,a);double dd=dot(d,d);double u=std::max(0.0,std::min(1.0,-dot(a,d)/dd));return len({a[0]+d[0]*u,a[1]+d[1]*u,a[2]+d[2]*u});}
static double triR(P a,P b,P c){P n=cross(sub(b,a),sub(c,a));double nn=dot(n,n);double best=std::min({len(a),len(b),len(c),segR(a,b),segR(b,c),segR(c,a)});if(nn<1e-24)return best;double t=dot(a,n)/nn;P p{n[0]*t,n[1]*t,n[2]*t};double wa=dot(cross(sub(c,b),sub(p,b)),n)/nn,wb=dot(cross(sub(a,c),sub(p,c)),n)/nn,wc=1-wa-wb;if(wa>=-1e-10&&wb>=-1e-10&&wc>=-1e-10)best=std::min(best,len(p));return best;}
int main(){
    std::mt19937 rng(7); const double PI=3.14159265;
    double gap=0.01; int gapFail=0,manFail=0;
    for(int it=0;it<100;++it){
        P H;double hl;do{H={(double)rng()/rng.max()*2-1,(double)rng()/rng.max()*2-1,(double)rng()/rng.max()*2-1};hl=len(H);}while(hl<0.3);H={H[0]/hl,H[1]/hl,H[2]/hl};
        P t{H[2],0,-H[0]};if(len(t)<1e-6)t={0,1,0};double tl=len(t);t={t[0]/tl,t[1]/tl,t[2]/tl};
        P u{cross(H,t)[0],cross(H,t)[1],cross(H,t)[2]};
        mapbox::SphereRings r;std::vector<P> ring;
        for(int k=0;k<5;++k){double ang=k*2*PI/5;double tilt=0.3+((double)rng()/rng.max())*0.25;
            P s={H[0]*cos(tilt)+(t[0]*cos(ang)+u[0]*sin(ang))*sin(tilt),H[1]*cos(tilt)+(t[1]*cos(ang)+u[1]*sin(ang))*sin(tilt),H[2]*cos(tilt)+(t[2]*cos(ang)+u[2]*sin(ang))*sin(tilt)};
            double sl=len(s);s={s[0]/sl,s[1]/sl,s[2]/sl};ring.push_back(s);}
        r.push_back(ring);
        mapbox::SphereMesh m;
        try{mapbox::triangulate_spherical(r,H,gap,2000000,m);}catch(std::exception&e){std::printf("EXC %s\n",e.what());return 1;}
        for(size_t i=0;i<m.indices.size();i+=3) if(1-triR(m.positions[m.indices[i]],m.positions[m.indices[i+1]],m.positions[m.indices[i+2]])>gap+1e-9){++gapFail;break;}
        std::unordered_map<uint64_t,int> cnt;
        for(size_t f=0;f<m.indices.size()/3;++f)for(int k=0;k<3;++k){uint32_t a=m.indices[3*f+k],b=m.indices[3*f+(k+1)%3];if(a>b)std::swap(a,b);++cnt[(uint64_t(a)<<32)|b];}
        for(auto&kv:cnt)if(kv.second>2){++manFail;break;}
    }
    std::printf("gapFails=%d manFails=%d\n",gapFail,manFail);
}
