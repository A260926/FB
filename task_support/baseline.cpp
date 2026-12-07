#include <stddef.h>
#include "MaskedOcclusionCulling.h"
#include "CullingThreadpool.h"
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <vector>
using M=MaskedOcclusionCulling;
static unsigned checks=0;
#define CHECK(x) do { ++checks; if(!(x)) {std::fprintf(stderr,"baseline failure line %d: %s\n",__LINE__,#x);std::exit(1);} } while(0)
static const unsigned tris[]={0,1,2,0,2,3};
static std::vector<float> quad(float w){return {-w,-w,0,w,w,-w,0,w,w,w,0,w,-w,w,0,w};}
static M* create(){auto*m=M::Create(M::SSE2);CHECK(m);m->SetResolution(96,64);m->SetNearClipPlane(.1f);m->ClearBuffer();return m;}
static M::CullingResult query(M*m){return m->TestRect(-.35f,-.35f,.35f,.35f,4.f);}
static void draw(M*m,const std::vector<float>&v){m->RenderTriangles(v.data(),tris,2,nullptr,M::BACKFACE_NONE);}
int main(){
    auto a=create();auto b=create();auto c=create();auto front=quad(1.f);auto rear=quad(2.f);
    CHECK(query(a)==M::VISIBLE);draw(a,front);CHECK(query(a)==M::OCCLUDED);
    // A farther whole object is safely hidden in the legacy one-result buffer.
    draw(a,rear);CHECK(query(a)==M::OCCLUDED);
    CHECK(a->TestRect(-.35f,-.35f,.35f,.35f,1.f)==M::VISIBLE);
    draw(b,rear);CHECK(query(b)==M::OCCLUDED);c->MergeBuffer(b);CHECK(query(c)==M::OCCLUDED);
    std::vector<float> storage(9*64);M::TriList list;list.mNumTriangles=64;list.mTriIdx=0;list.mPtr=storage.data();
    c->ClearBuffer();c->BinTriangles(front.data(),tris,2,&list,1,1,nullptr,M::BACKFACE_NONE);
    CHECK(list.mTriIdx==2);c->RenderTrilist(list,nullptr);CHECK(query(c)==M::OCCLUDED);
    std::vector<float> depth(96*64);c->ComputePixelDepthBuffer(depth.data(),false);
    CHECK(depth[32*96+48]>.99f);c->ClearBuffer();CHECK(query(c)==M::VISIBLE);
    {CullingThreadpool pool(2,2,2,2);pool.SetBuffer(c);pool.WakeThreads();
      pool.RenderTriangles(front.data(),tris,2,M::BACKFACE_NONE);pool.Flush();CHECK(query(c)==M::OCCLUDED);pool.SuspendThreads();}
    c->SetResolution(64,32);c->ClearBuffer();CHECK(query(c)==M::VISIBLE);
    std::printf("BASELINE_OK checks=%u direct=occluded equal=visible bins=occluded merge=occluded pool=occluded resize=visible\n",checks);
    std::puts("LEGACY_GAP ownership_exclusion_not_available; farther distinct owner is not represented as an identity-bearing candidate");
    M::Destroy(a);M::Destroy(b);M::Destroy(c);
}
