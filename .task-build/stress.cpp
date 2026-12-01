#include <mapbox/spherical.hpp>
#include <cstdio>
#include <cmath>
#include <random>
using P=mapbox::SpherePoint;
static double dot(P a,P b){return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];}
static double len(P a){return std::sqrt(dot(a,a));}
const double PI=3.14159265358979;
int main(){
    std::mt19937 rng(42);
    int fails=0;
    for(int it=0;it<200;++it){
        // random convex-ish quad near a random hemisphere
        P H; double hl;
        do{H={(double)rng()/rng.max()*2-1,(double)rng()/rng.max()*2-1,(double)rng()/rng.max()*2-1};hl=len(H);}while(hl<0.2);
        H={H[0]/hl,H[1]/hl,H[2]/hl};
        mapbox::SphereRings r; std::vector<P> ring;
        // build 4 points within 35 deg cone of H
        for(int k=0;k<4;++k){
            double ang=k*PI/2 + (double)rng()/rng.max()*0.3;
            double tilt=((double)rng()/rng.max())*0.5;
            // random dir tilted from H
            P t{H[2],0,-H[0]}; if(len(t)<1e-6)t={0,1,0}; double tl=len(t);t={t[0]/tl,t[1]/tl,t[2]/tl};
            P u{H[1]*t[2]-H[2]*t[1],H[2]*t[0]-H[0]*t[2],H[0]*t[1]-H[1]*t[0]};
            P s={H[0]*std::cos(tilt)+(t[0]*std::cos(ang)+u[0]*std::sin(ang))*std::sin(tilt),
                 H[1]*std::cos(tilt)+(t[1]*std::cos(ang)+u[1]*std::sin(ang))*std::sin(tilt),
                 H[2]*std::cos(tilt)+(t[2]*std::cos(ang)+u[2]*std::sin(ang))*std::sin(tilt)};
            double sl=len(s);s={s[0]/sl,s[1]/sl,s[2]/sl};
            if(dot(s,H)<0.15){--k;continue;}
            ring.push_back(s);
        }
        if(ring.size()<3) continue;
        r.push_back(ring);
        try{
            mapbox::SphereMesh m;
            mapbox::triangulate_spherical(r,H,0.02,1000000,m);
            for(P p:m.positions) if(std::abs(len(p)-1)>1e-10){std::printf("iter%d unit fail\n",it);++fails;break;}
        }catch(std::exception&e){std::printf("iter%d EXC %s\n",it,e.what());++fails;}
    }
    std::printf(fails?"STRESS %d FAILS\n":"STRESS ALL OK\n",fails);
}
