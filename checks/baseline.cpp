#include <cstddef>
#include "MaskedOcclusionCulling.h"
#include <vector>
#include <cstdio>
#include <cmath>
using M=MaskedOcclusionCulling;
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"baseline fail line %d: %s\n",__LINE__,#x);return 1;}}while(0)
int main(){
 for(auto requested:{M::SSE2,M::SSE41,M::AVX2}){
  M* m=M::Create(requested);M* b=M::Create(requested);CHECK(m&&b);
  for(M* p:{m,b}){p->SetResolution(160,72);p->SetNearClipPlane(1);p->ClearBuffer();}
  CHECK(m->TestRect(-.15f,-.15f,.15f,.15f,4)==M::VISIBLE);
  float v[]={-1.8f,-1.8f,0,2, 1.8f,-1.8f,0,2, 1.8f,1.8f,0,2, -1.8f,1.8f,0,2};
  unsigned ix[]={0,1,2,0,2,3};
  m->RenderTriangles(v,ix,2,nullptr,M::BACKFACE_NONE);
  CHECK(m->TestRect(-.15f,-.15f,.15f,.15f,4)==M::OCCLUDED);
  CHECK(m->TestRect(-.15f,-.15f,.15f,.15f,1.5f)==M::VISIBLE);
  CHECK(m->TestRect(-.15f,-.15f,.15f,.15f,2)==M::VISIBLE);
  unsigned bw,bh;m->ComputeBinWidthHeight(3,2,bw,bh);CHECK(bw&&bh);
  std::vector<std::vector<float>> data(6,std::vector<float>(9*64));std::vector<M::TriList> lists(6);
  for(unsigned i=0;i<6;i++)lists[i]={64,0,data[i].data()};
  b->BinTriangles(v,ix,2,lists.data(),3,2,nullptr,M::BACKFACE_NONE);
  unsigned n=0;for(unsigned y=0;y<2;y++)for(unsigned x=0;x<3;x++){
   M::ScissorRect clip(x*bw,y*bh,x==2?160:(x+1)*bw,y==1?72:(y+1)*bh);
   b->RenderTrilist(lists[y*3+x],&clip);n+=lists[y*3+x].mTriIdx;
  }CHECK(n>0);CHECK(b->TestRect(-.15f,-.15f,.15f,.15f,4)==M::OCCLUDED);
  std::vector<float> z(160*72),zb(z.size());m->ComputePixelDepthBuffer(z.data(),false);b->ComputePixelDepthBuffer(zb.data(),false);
  unsigned covered=0;for(size_t i=0;i<z.size();i++){CHECK(std::isfinite(z[i]));CHECK(z[i]==zb[i]);covered+=z[i]>0;}
  CHECK(covered>1000);
  m->ClearBuffer();CHECK(m->TestRect(-.15f,-.15f,.15f,.15f,4)==M::VISIBLE);
  std::printf("BASELINE impl=%d opaque=OCCLUDED front=VISIBLE equal=VISIBLE bin_triangles=%u covered=%u PASS\n",(int)m->GetImplementation(),n,covered);
  M::Destroy(m);M::Destroy(b);
 }
 std::puts("OPAQUE_BIN_BASELINE PASS");return 0;
}
