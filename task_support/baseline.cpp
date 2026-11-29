#include <PolyVox/PagedVolume.h>
#include <PolyVox/RawVolume.h>
#include <PolyVox/CubicSurfaceExtractor.h>
#include <cassert>
#include <iostream>
#include <map>
#include <tuple>
using namespace PolyVox;
struct MemoryPager : PagedVolume<uint8_t>::Pager {
 std::map<std::tuple<int,int,int>,uint8_t> saved; int ins=0,outs=0;
 void pageIn(const Region& r,PagedVolume<uint8_t>::Chunk* c) override {
  ++ins; const int n=r.getWidthInVoxels();
  for(int z=0;z<n;++z)for(int y=0;y<n;++y)for(int x=0;x<n;++x){
   auto k=std::make_tuple(r.getLowerX()+x,r.getLowerY()+y,r.getLowerZ()+z);
   auto it=saved.find(k); c->setVoxel(x,y,z,it==saved.end()?0:it->second);
  }
 }
 void pageOut(const Region& r,PagedVolume<uint8_t>::Chunk* c) override {
  ++outs; const int n=r.getWidthInVoxels();
  for(int z=0;z<n;++z)for(int y=0;y<n;++y)for(int x=0;x<n;++x)
   saved[std::make_tuple(r.getLowerX()+x,r.getLowerY()+y,r.getLowerZ()+z)]=c->getVoxel(x,y,z);
 }
};
int main(){
 MemoryPager pager; PagedVolume<uint8_t> volume(&pager,1024*1024,8);
 RawVolume<uint8_t> raw(Region(-4,-4,-4,12,12,12));
 for(int z=-4;z<=12;++z)for(int y=-4;y<=12;++y)for(int x=-4;x<=12;++x)raw.setVoxel(x,y,z,0);
 for(int z=0;z<2;++z)for(int y=0;y<2;++y)for(int x=0;x<2;++x){volume.setVoxel(x,y,z,7);raw.setVoxel(x,y,z,7);}
 Region r(-1,-1,-1,3,3,3);
 auto a=extractCubicMesh(&volume,r);auto b=extractCubicMesh(&raw,r);
 assert(a.getNoOfIndices()==36 && b.getNoOfIndices()==36);
 assert(a.getNoOfVertices()==8 && b.getNoOfVertices()==8);
 for(unsigned i=0;i<a.getNoOfVertices();++i){
  auto p=decodeVertex(a.getVertex(i));auto t=decodeVertex(b.getVertex(i));
  assert(p.position==t.position && p.data==7 && t.data==7);
 }
 for(unsigned i=0;i<a.getNoOfIndices();++i)assert(a.getIndex(i)==b.getIndex(i));
 assert(volume.getVoxel(0,0,0)==7);volume.flushAll();assert(pager.outs==1);
 assert(volume.getVoxel(0,0,0)==7);volume.setVoxel(0,0,0,9);volume.flushAll();assert(pager.outs==2);
 assert(volume.getVoxel(0,0,0)==9);
 std::cout<<"BASELINE vertices=8 indices=36 writebacks=2 latest=9\n";
}
