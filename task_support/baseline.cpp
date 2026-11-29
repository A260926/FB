#include "fixture.h"
#include <vector>
#include <iostream>
#include <cmath>
int main(){
 using namespace FastBVH;std::vector<FixtureBox> boxes;
 for(unsigned i=0;i<64;++i)boxes.push_back({BBox<double>({double(i*3),-1,-1},{double(i*3+1),1,1}),i});
 auto bvh=DefaultBuilder<double>()(boxes,FixtureBounds{});unsigned calls=0,hits=0;
 Traverser<double,FixtureBox,FixtureIntersect> trace(bvh,FixtureIntersect{&calls});
 Traverser<double,FixtureBox,FixtureIntersect,OnlyTestOcclusion> shadow(bvh,FixtureIntersect{});
 for(unsigned i=0;i<64;++i){Ray<double> ray({i*3+.25,0,5},{.001,.002,-2});auto h=trace.traverse(ray);
  if(!h||h.object->id!=i||std::fabs(h.t-2)>1e-9||h.uv[0]!=.25||!shadow.traverse(ray))return 1;++hits;
 }
 auto miss=trace.traverse(Ray<double>({-10,0,5},{.001,.002,-2}));if(miss)return 2;
 std::cout<<"LEGACY_TRACE hits="<<hits<<" finite_t=2 primitive_calls="<<calls<<" nodes="<<bvh.getNodes().size()<<"\n";
 std::cout<<"BASELINE_PRODUCTION_OK\n";
}
