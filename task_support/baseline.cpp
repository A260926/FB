#include "render.h"
#include <cassert>
#include <cmath>
#include <fstream>
#include <string>
int main() {
  using namespace edupt;
  Sphere s(2,Vec(),Color(),Color(1,1,1),REFLECTION_TYPE_DIFFUSE);
  Hitpoint h;
  assert(s.intersect(Ray(Vec(0,0,5),Vec(0,0,-1)),&h));
  assert(std::fabs(h.distance-3)<1e-12 && std::fabs(h.normal.z-1)<1e-12);
  assert(!s.intersect(Ray(Vec(0,0,5),Vec(0,1,0)),&h));
  Random rng(7);
  Color L=radiance(Ray(Vec(50,70,81.6),Vec(0,1,0)),&rng,0);
  assert(std::fabs(L.x-36)<1e-12 && L.x==L.y && L.y==L.z);
  assert(render(8,6,1,1)==0);
  std::ifstream in("image.ppm"); std::string magic; int w,hg,range,value;
  in>>magic>>w>>hg>>range; assert(magic=="P3" && w==8 && hg==6 && range==255);
  int count=0,sum=0; while(in>>value){assert(value>=0 && value<=255); ++count;sum+=value;}
  assert(count==8*6*3 && sum>0);
  std::cout<<"EDUPT_BASELINE sphere_t=3 emitter=36 ppm_channels="<<count<<" sum="<<sum<<"\n";
}
