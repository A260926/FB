#include <cstdio>
#include <cmath>
#include <vector>
#include "cyVector.h"
#include "cySampleElim.h"

typedef cy::Vec2d V;
typedef cy::WeightedSampleElimination2d E;
static double W(V const&a, V const&b, double d2, double dm){ (void)b; double t=1-std::sqrt(d2)/dm; return t<0?0:t*t; }

int main(){
    // exact boundary: two points distance exactly d_max must not contribute.
    {
        V p[] = {{0.0,0.0},{0.5,0.0},{0.25,0.0}};
        std::vector<int> lay = {0,0,0};
        std::vector<int> sl = {0,0};      // keep 2 of 3
        E e; e.SetWeightLimiting(false); e.SetBoundsMin(V(0,0)); e.SetBoundsMax(V(1,1));
        std::vector<size_t> out(2);
        bool ok = e.EliminateScheduled(p,3,lay.data(),sl.data(),2,static_cast<size_t const *>(nullptr),0,out.data(),0.5,W);
        std::printf("exact-boundary ok=%d picks=%zu,%zu\n",(int)ok,out[0],out[1]);
        if(!ok) return 1;
        // Points 0 and 1 are exactly 0.5 apart -> no weight between them.
        // Scores: 0 sees 2 (dist .25) => w. 1 sees 2 (dist .25) => w. 2 sees 0 and 1 dist .25 each.
        // Highest score is 2, so it's removed first, then leave 0 and 1.
        if((out[0]==2)||(out[1]==2)) return 2;
    }
    // huge radius with tiling on a tiny 3-point periodic set, every pair neighbors.
    {
        V p[] = {{0.0,0.0},{0.4,0.4},{0.1,0.9}};
        std::vector<int> lay = {0,1,0};
        std::vector<int> sl = {0,1};
        E e; e.SetTiling(true); e.SetWeightLimiting(false); e.SetBoundsMin(V(0,0)); e.SetBoundsMax(V(1,1));
        std::vector<size_t> out(2);
        bool ok = e.EliminateScheduled(p,3,lay.data(),sl.data(),2,static_cast<size_t const *>(nullptr),0,out.data(),5.0,W);
        std::printf("huge-radius ok=%d\n",(int)ok);
        if(!ok) return 3;
        // layer0 has 2 candidates (0,2), must drop exactly 1; layer1 keeps 1.
        if(lay[out[0]]!=0||lay[out[1]]!=1) return 4;
        if(out[0]==out[1]) return 5;
    }
    // zero slots.
    {
        V p[] = {{0.0,0.0}};
        std::vector<int> lay = {0};
        E e; std::vector<size_t> out;
        // pointer form with 0 slots and null output
        bool ok = e.EliminateScheduled(p,1,lay.data(),static_cast<int const*>(nullptr),0,static_cast<size_t const*>(nullptr),0,static_cast<size_t*>(nullptr),1.0,W);
        std::printf("zero-slots ok=%d\n",(int)ok);
        if(!ok) return 6;
        // vector form
        std::vector<int> sl, fx; std::vector<size_t> vo(99);
        bool ok2 = e.EliminateScheduled(p,1,lay,sl,fx,vo,1.0,W);
        std::printf("zero-slots-vec ok=%d size=%zu\n",(int)ok2,vo.size());
        if(!ok2||vo.size()!=0) return 7;
    }
    // duplicated non-fixed candidate selection impossible: slots <= candidates and unique picks.
    {
        V p[] = {{0,0},{1,0},{0,1},{1,1}};
        std::vector<int> lay = {0,0,0,0};
        std::vector<int> sl = {0,0,0,0};
        E e; e.SetTiling(true); e.SetBoundsMin(V(0,0)); e.SetBoundsMax(V(2,2));
        std::vector<size_t> out(4);
        bool ok = e.EliminateScheduled(p,4,lay.data(),sl.data(),4,static_cast<size_t const *>(nullptr),0,out.data(),0.1,W);
        unsigned mask=0; bool dup=false;
        for(int i=0;i<4;++i){ if(mask&(1u<<out[i]))dup=true; mask|=1u<<out[i]; }
        std::printf("all-slots ok=%d dup=%d\n",(int)ok,(int)dup);
        if(!ok||dup) return 8;
        // All scores tie at zero, so the last slot takes the smallest index first.
        if(out[0]!=3||out[1]!=2||out[2]!=1||out[3]!=0) return 9;
    }
    std::puts("EDGE OK");
    return 0;
}
