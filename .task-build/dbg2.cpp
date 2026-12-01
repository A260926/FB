#include <mapbox/spherical.hpp>
#include <cstdio>
#include <cstdlib>
#include <cmath>
using P=mapbox::SpherePoint;
static P ll(double loD,double laD){double lo=loD*3.14159265/180,la=laD*3.14159265/180;return {std::cos(la)*std::cos(lo),std::cos(la)*std::sin(lo),std::sin(la)};}
// independent triangle min radius
static P sub(P a,P b){return {a[0]-b[0],a[1]-b[1],a[2]-b[2]};}
static P cross(P a,P b){return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};}
static double dot(P a,P b){return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];}
static double len(P a){return std::sqrt(dot(a,a));}
static double triR(P a,P b,P c){
    P ab=sub(b,a),ac=sub(c,a),n=cross(ab,ac);double nn=dot(n,n);
    double best=std::min({len(a),len(b),len(c)});
    if(nn>1e-24){double t=dot(a,n)/nn;P p={n[0]*t,n[1]*t,n[2]*t};
      double wa=dot(cross(sub(c,b),sub(p,b)),n)/nn,wb=dot(cross(sub(a,c),sub(p,c)),n)/nn,wc=1-wa-wb;
      if(wa>=-1e-10&&wb>=-1e-10&&wc>=-1e-10)best=std::min(best,len(p));}
    return best;
}
int main(){
    mapbox::SphereRings r;
    r.push_back({ll(-30,-30),ll(30,-30),ll(30,30),ll(-30,30)});
    mapbox::SphereMesh m;
    // build with LARGE gap to see mesh, then compute worst gap
    try{ mapbox::triangulate_spherical(r,{1,0,0},0.005,10000000,m);
         double worst=0;
         for(size_t i=0;i<m.indices.size();i+=3){
             double rr=triR(m.positions[m.indices[i]],m.positions[m.indices[i+1]],m.positions[m.indices[i+2]]);
             worst=std::max(worst,1-rr);
         }
         std::printf("gap=0.005 tris=%zu worstgap=%.6f\n",m.indices.size()/3,worst);
    }catch(std::exception&e){std::printf("EXC %s\n",e.what());}
}
