#include "media/homogeneous.h"
#include "samplers/random.h"
#include "interaction.h"
#include "memory.h"
#include <cmath>
#include <fstream>
#include <iostream>
#include <string>
using namespace pbrt;
int main(int argc,char**argv) {
  if(argc==3 && std::string(argv[1])=="image") {
    std::ifstream in(argv[2],std::ios::binary); std::string m;int w=0,h=0;float scale=0;
    in>>m>>w>>h>>scale; in.get();
    if(m!="PF" || w!=12 || h!=12 || scale>=0) return 20;
    double sum=0;int nonzero=0;
    for(int i=0;i<w*h*3;i++){float x=0;in.read(reinterpret_cast<char*>(&x),4);if(!in||!std::isfinite(x)||x<0)return 21;sum+=x;nonzero+=x>0;}
    if(!(sum>0)||nonzero<3)return 22;
    std::cout<<"BASELINE_IMAGE pixels="<<w*h<<" nonzero_channels="<<nonzero<<" sum="<<sum<<"\n";return 0;
  }
  HomogeneousMedium medium(Spectrum(.2f),Spectrum(.3f),0);
  RandomSampler sampler(20000,19); sampler.StartPixel(Point2i(0,0)); MemoryArena arena;
  Ray ray(Point3f(0,0,0),Vector3f(0,0,2),1.5f,0,&medium);
  auto tr=medium.Tr(ray,sampler); double expected=std::exp(-1.5);
  if(std::abs(tr[0]-expected)>2e-6) return 1;
  int hits=0;double total=0;const int n=20000;
  for(int i=0;i<n;i++){if(i && !sampler.StartNextSample())return 6;MediumInteraction mi;auto beta=medium.Sample(ray,sampler,arena,&mi);if(!std::isfinite(beta[0]))return 2;total+=beta[0];if(mi.IsValid()){hits++;if(mi.p.z<0||mi.p.z>3||mi.GetMedium()!=&medium)return 3;}arena.Reset();}
  double p=1-expected; if(std::abs(double(hits)/n-p)>.02)return 4;
  double target=expected+.6*(1-expected);if(std::abs(total/n-target)>.01)return 5;
  std::cout<<"BASELINE_MEDIUM samples="<<n<<" collision_rate="<<double(hits)/n<<" mean="<<total/n<<" TR="<<tr[0]<<" COMPLETE\n";
}
