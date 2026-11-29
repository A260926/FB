#include "fixture.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <vector>
using namespace stk;
static void require(bool ok,const char *what){if(!ok){std::fprintf(stderr,"CONTRACT_FAIL %s\n",what);std::exit(20);}}
static void first_sample(){
 Mesh2D m(3,3);fixture::settings(m);require(configureMeshNetwork(m,fixture::triangle()),"configure zero triangle");
 require(meshNetworkDiagnostics(m).storedEnergy==0,"stationary configure");m.inputTick(0.2);
 double a=meshJunctionVelocity(m,0,0),b=meshJunctionVelocity(m,1,0),c=meshJunctionVelocity(m,0,1);
 // Independent first-sample rational fixture: 11*a-2*b-2*c=1.2,
 // 11*b-2*a-2*c=0 and 11*c-2*a-2*b=0. No full network solver here.
 require(std::isfinite(a)&&std::isfinite(b)&&std::isfinite(c),"finite junctions");
 double err=std::max({std::abs(a-54.0/455),std::abs(b-12.0/455),std::abs(c-12.0/455)});
 double residual=std::max({std::abs(11*a-2*b-2*c-1.2),std::abs(11*b-2*a-2*c),std::abs(11*c-2*a-2*b)});
 require(err<1e-10&&residual<1e-10,"same-sample zero-loop fixture");
 auto d=meshNetworkDiagnostics(m);require(std::isfinite(d.residual)&&d.residual<=1e-10,"reported residual");
 std::printf("FIXED_ALGEBRA error=%.12g residual=%.12g COMPLETE\n",err,residual);
}
struct Render {std::vector<double> pcm,output;double maxBalance=0,maxResidual=0,totalLoss=0;};
static Render render(bool reverse=false,bool replay=false,bool connected=true){
 Mesh2D m(6,5);fixture::settings(m);auto links=fixture::graph();if(reverse)std::reverse(links.begin(),links.end());
 require(configureMeshNetwork(m,connected?links:std::vector<MeshConnection>{}),"configure graph");
 Render r;r.pcm.resize(fixture::frames*2);r.output.resize(fixture::frames);
 auto run=[&]{m.noteOn(220,0.2);
  for(std::size_t i=0;i<fixture::frames;++i){
   auto before=meshNetworkDiagnostics(m);require(std::isfinite(before.storedEnergy)&&before.storedEnergy>=0,"energy before");
   // Scalar and one-frame StkFrames must advance the same production chain.
   if(reverse){StkFrames f(-99.0,1,3);m.tick(f,1);require(f(0,0)==-99&&f(0,2)==-99,"sentinel channels");r.output[i]=f(0,1);}
   else r.output[i]=m.tick();
   r.pcm[i*2]=meshJunctionVelocity(m,0,0);r.pcm[i*2+1]=meshJunctionVelocity(m,1,0);
   auto d=meshNetworkDiagnostics(m);
   require(std::isfinite(d.storedEnergy)&&std::isfinite(d.loss)&&std::isfinite(d.residual),"finite diagnostics");
   require(d.storedEnergy>=-1e-12&&d.loss>=-1e-12&&d.residual>=0,"nonnegative energy and residual");
   double balance=std::abs(before.storedEnergy-d.storedEnergy-d.loss);
   require(balance<=1e-10*(1+before.storedEnergy),"per-sample storage/loss balance");
   require(d.storedEnergy+1e-10>=m.energy(),"include existing grid energy");
   require(d.residual<=1e-10*(1+std::sqrt(std::max(0.0,before.storedEnergy))),"wave-equation residual");
   r.maxBalance=std::max(r.maxBalance,balance);r.maxResidual=std::max(r.maxResidual,d.residual);r.totalLoss+=d.loss;
  }
 };
 run();
 if(replay){auto first=r.pcm;m.clear();auto d=meshNetworkDiagnostics(m);require(d.storedEnergy==0&&d.loss==0,"clear all sound state");run();
  for(std::size_t i=0;i<first.size();++i)require(std::isfinite(r.pcm[i])&&std::abs(first[i]-r.pcm[i])<1e-10,"clear retains graph/replay");}
 return r;
}
static void invalid_config(){
 Mesh2D a(6,5),b(6,5);fixture::settings(a);fixture::settings(b);auto links=fixture::graph();
 require(configureMeshNetwork(a,links)&&configureMeshNetwork(b,links),"paired graphs");a.noteOn(220,0.2);b.noteOn(220,0.2);
 for(int i=0;i<13;++i){a.tick();b.tick();}
 auto bad=links;bad[0].transmission=1.0;require(!configureMeshNetwork(a,bad),"reject invalid zero gain");
 for(int i=0;i<31;++i){double x=a.tick(),y=b.tick();require(std::isfinite(x)&&std::isfinite(y)&&std::abs(x-y)<1e-12,"invalid config retains running history");
  require(std::abs(meshJunctionVelocity(a,0,0)-meshJunctionVelocity(b,0,0))<1e-12,"invalid config retains graph");}
}
int main(int argc,char **argv){
 require(argc==2,"PCM artifact path");Stk::setSampleRate(48000);first_sample();invalid_config();
 auto a=render(),b=render(true,true),old=render(false,false,false);
 std::vector<double> example(fixture::frames*2,123456.0),disk(example.size());
 require(meshNetworkExample(example.data(),fixture::frames)==0,"example function");
 std::ifstream file(argv[1],std::ios::binary);require(bool(file),"standalone example PCM missing");
 file.read(reinterpret_cast<char*>(disk.data()),disk.size()*sizeof(double));require(file.gcount()==std::streamsize(disk.size()*sizeof(double)),"standalone PCM length");
 char extra;require(!file.read(&extra,1),"standalone PCM trailing bytes");
 double e[2]={0,0},diff=0,err=0;
 for(std::size_t i=0;i<a.pcm.size();++i){double v=a.pcm[i];
  require(std::isfinite(v)&&std::isfinite(b.pcm[i])&&std::isfinite(old.pcm[i])&&std::isfinite(example[i])&&std::isfinite(disk[i]),"finite PCM");
  e[i%2]+=v*v;diff+=std::abs(v-old.pcm[i]);err=std::max(err,std::abs(v-b.pcm[i]));
  require(std::abs(v-example[i])<=1e-10&&std::abs(v-disk[i])<=1e-10,"example public pipeline PCM");
 }
 for(std::size_t i=0;i<a.output.size();++i)require(std::isfinite(a.output[i])&&std::isfinite(b.output[i])&&std::abs(a.output[i]-b.output[i])<=1e-10,"scalar/StkFrames old output chain");
 require(e[0]>1e-8&&e[1]>1e-8&&e[0]+e[1]<100&&diff>1e-5&&err<=1e-10,"nonzero loaded PCM");
 require(a.totalLoss>1e-8,"actual dissipated energy");
 std::printf("FIXED_MESH pcm0=%.12g pcm1=%.12g difference=%.12g max_balance=%.12g max_residual=%.12g COMPLETE\n",e[0],e[1],diff,a.maxBalance,a.maxResidual);
}
