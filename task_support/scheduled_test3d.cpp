#include <cstdio>
#include <cmath>
#include <vector>
#include "cyVector.h"
#include "cySampleElim.h"

namespace {
typedef cy::Vec3d V3;
typedef cy::WeightedSampleElimination3d Elim3;
typedef cy::Vec2f V2f;
typedef cy::WeightedSampleElimination2f Elim2f;

double W3(V3 const &a, V3 const &b, double d2, double dm) {
    double d = std::sqrt(d2), t = 1.0 - d / dm; if (t < 0) t = 0;
    return t * t * (0.2 + 0.5 * a[0] + 0.1 * b[2]);
}
double Dist2(V3 const &a, V3 const &b, bool tiling, V3 const &mn, V3 const &mx) {
    V3 d = a - b;
    if (!tiling) return d.LengthSquared();
    double best = 1e300;
    for (int x=-1;x<=1;++x) for(int y=-1;y<=1;++y) for(int z=-1;z<=1;++z) {
        V3 q = d; q[0]-=x*(mx[0]-mn[0]); q[1]-=y*(mx[1]-mn[1]); q[2]-=z*(mx[2]-mn[2]);
        double l=q.LengthSquared(); if(l<best)best=l;
    }
    return best;
}
void Score(std::vector<V3> const &p, std::vector<char> const &alive, size_t i, double dm, bool tiling, V3 const &mn, V3 const &mx, double &out){
    out=0;
    for(size_t j=0;j<p.size();++j){ if(j==i||!alive[j])continue; double d2=Dist2(p[i],p[j],tiling,mn,mx); if(d2<dm*dm) out+=W3(p[i],p[j],d2, dm); }
}
bool Ref(std::vector<V3> const &p, std::vector<int> const &lay, std::vector<int> const &sl, std::vector<size_t> const &fx, double dm, bool tiling, V3 const &mn, V3 const &mx, std::vector<size_t>&out){
    size_t n=p.size(), fs=fx.size(), maxL=0;
    for(int l:lay) if((size_t)l>maxL)maxL=l; for(int l:sl) if((size_t)l>maxL)maxL=l;
    std::vector<size_t> tg(maxL+1,0),fc(maxL+1,0); for(int l:sl)tg[l]++;
    std::vector<char> isf(n,0);
    for(size_t k=0;k<fs;++k){ size_t f=fx[k]; if(f>=n||isf[f]||lay[f]!=sl[k])return false; isf[f]=1; fc[lay[f]]++; }
    std::vector<char> mv(n,1),alive(n,1); for(size_t i=0;i<n;++i) if(isf[i])mv[i]=0;
    std::vector<size_t> ma(maxL+1,0); for(size_t i=0;i<n;++i) if(mv[i])ma[lay[i]]++;
    for(size_t l=0;l<=maxL;++l) if(fc[l]+ma[l]<tg[l]) return false;
    std::vector<double> sc(n,0); for(size_t i=0;i<n;++i) Score(p,alive,i,dm,tiling,mn,mx,sc[i]);
    while(true){ std::vector<char> act(maxL+1,0); size_t ac=0; for(size_t l=0;l<=maxL;++l) if(fc[l]+ma[l]>tg[l]){act[l]=1;ac++;} if(!ac)break;
        size_t b=n; bool h=false; for(size_t i=0;i<n;++i){ if(!mv[i]||!alive[i]||!act[lay[i]])continue; if(!h||sc[i]>sc[b]||(sc[i]==sc[b]&&i<b)){b=i;h=true;} } if(!h)return false;
        alive[b]=0; ma[lay[b]]--; for(size_t i=0;i<n;++i) if(alive[i]) Score(p,alive,i,dm,tiling,mn,mx,sc[i]); }
    out.assign(sl.size(),(size_t)-1); for(size_t k=0;k<fs;++k) out[k]=fx[k];
    std::vector<char> av(n,0); for(size_t i=0;i<n;++i) if(alive[i]&&mv[i])av[i]=1;
    for(size_t s=sl.size();s>fs;){--s; int l=sl[s]; size_t b=n; bool h=false; for(size_t i=0;i<n;++i){ if(!av[i]||lay[i]!=l)continue; if(!h||sc[i]>sc[b]||(sc[i]==sc[b]&&i<b)){b=i;h=true;} } if(!h)return false; av[b]=0; out[s]=b; }
    return true;
}
} // namespace

int main(){
    // 3D tiling with radius > half period, asymmetric weights.
    std::vector<V3> p = {
        {0.01,0.01,0.01},{0.99,0.99,0.99},{0.50,0.01,0.50},{0.01,0.50,0.99},
        {0.50,0.50,0.50},{0.25,0.25,0.25},{0.75,0.75,0.75},{0.20,0.80,0.40},
        {0.80,0.20,0.60},{0.40,0.40,0.90},{0.90,0.60,0.10},{0.30,0.70,0.70},
    };
    std::vector<int> lay = {0,1,2,0,1,2,0,1,2,0,1,2};
    std::vector<int> sl  = {0,1,2,0,1,2,0,1};
    std::vector<size_t> fx = {0,1}; // slot0 layer0 idx0, slot1 layer1 idx1
    double dm = 0.7; V3 mn(0,0,0), mx(1,1,1);
    std::vector<size_t> ref, got(sl.size(),999);
    bool okr = Ref(p,lay,sl,fx,dm,true,mn,mx,ref);

    Elim3 e; e.SetTiling(true); e.SetWeightLimiting(false); e.SetBoundsMin(mn); e.SetBoundsMax(mx);
    std::vector<size_t> res(sl.size());
    bool ok = e.EliminateScheduled(p.data(),p.size(),lay.data(),sl.data(),sl.size(),fx.data(),fx.size(),res.data(),dm,
        [](V3 const&a,V3 const&b,double d2,double d){ return W3(a,b,d2,d); });
    std::printf("3D ref=%d got=%d\n",(int)okr,(int)ok);
    if(!okr||!ok) return 1;
    if(ref!=res){ std::printf("3D mismatch\n"); return 2; }

    // Float 2D non-tiled, coordinate-asymmetric weight.
    std::vector<V2f> q = {{0.1f,0.1f},{0.9f,0.1f},{0.5f,0.5f},{0.2f,0.8f},{0.8f,0.8f},{0.4f,0.3f},{0.6f,0.7f},{0.3f,0.5f}};
    std::vector<int> l2 = {0,0,1,1,2,2,0,1};
    std::vector<int> s2 = {0,1,2,0,1,0};
    std::vector<size_t> f2 = {0};
    Elim2f ef; ef.SetTiling(false); ef.SetWeightLimiting(false); ef.SetBoundsMin(V2f(0,0)); ef.SetBoundsMax(V2f(1,1));
    std::vector<size_t> rf(s2.size(),999);
    bool r = ef.EliminateScheduled(q.data(),q.size(),l2.data(),s2.data(),s2.size(),f2.data(),f2.size(),rf.data(),0.35f,
        [](V2f const&a,V2f const&b,float d2,float d){
            float t = 1.0f - std::sqrt(d2)/d; if(t<0)t=0; (void)b;
            return t*t*(0.2f+0.6f*a[0]);
        });
    std::printf("float ok=%d\n",(int)r);
    if(!r) return 3;

    std::puts("3D/FLOAT OK");
    return 0;
}
