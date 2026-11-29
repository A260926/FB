#include "fixture.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <vector>
using namespace signalsmith::basics;
static void require(bool ok,const char *what) {
 if(!ok){std::fprintf(stderr,"CONTRACT_FAIL %s\n",what);std::exit(20);}
}
// Test-only numerical quadrature, split at the sign discontinuity.
static long double reference(double x0,double k0,double x1,double k1) {
 auto f=[&](long double t,int sign){long double x=x0+t*(x1-x0),k=k0+t*(k1-k0);return (1+sign*k-k*k)/std::sqrt(1+x*x);};
 auto part=[&](long double a,long double b,int sign){
  constexpr int n=32768;long double h=(b-a)/n,sum=f(a,sign)+f(b,sign);
  for(int i=1;i<n;++i) sum+=(i%2?4:2)*f(a+i*h,sign);
  return sum*h/3;
 };
 if((x0<0 && x1>0)||(x0>0 && x1<0)){
  long double t=-(long double)x0/((long double)x1-x0);
  return part(0,t,x0<0?-1:1)+part(t,1,x1<0?-1:1);
 }
 return part(0,1,(x0+x1)<0?-1:1);
}
static void kernel() {
 const double data[][4]={{1,0,1,1},{-1,0.1,-1,0.9},{-2,0.1,3,0.95},
  {0.7,0.9,-0.3,0.2},{1,0,1+1e-12,1},{-1,1,-1-1e-12,0},
  {0,0,0,1},{0,0.7,1e-12,0.1},{-1e-12,0.1,0,0.8}};
 double maxError=0;
 for(auto &v:data){double y=crunchPathGain(v[0],v[1],v[2],v[3]);
  double err=std::abs(y-(double)reference(v[0],v[1],v[2],v[3]));
  require(std::isfinite(y)&&err<=1e-9,"joint-path quadrature"); maxError=std::max(maxError,err);
 }
 std::printf("FIXED_KERNEL max_error=%.12g COMPLETE\n",maxError);
}
using Audio=std::vector<std::vector<double>>;
static Audio render(int mode,bool dynamic=true,bool replay=false) {
 CrunchDouble fx(false);fixture::settings(fx);require(fx.configure(48000,fixture::frames,3),"configure");
 auto d=dynamic?fixture::drive():std::vector<fixture::P>{{0,1.1}};
 auto k=dynamic?fixture::fuzz():std::vector<fixture::P>{{0,0.1}};
 require(setCrunchCurves(fx,d,k),"set curves");
 Audio in(3,std::vector<double>(fixture::frames)),out=in;
 for(std::size_t i=0;i<fixture::frames;++i)for(int c=0;c<3;++c)in[c][i]=fixture::input(c,i);
 auto run=[&]{std::size_t pos=0,turn=0;int sizes[]={1,17,63,2,251,11};
  while(pos<fixture::frames){std::size_t n=mode==0?fixture::frames:mode==1?1:sizes[turn++%6];n=std::min(n,fixture::frames-pos);
   const double *a[]={in[0].data()+pos,in[1].data()+pos,in[2].data()+pos};double *b[]={out[0].data()+pos,out[1].data()+pos,out[2].data()+pos};
   auto before=crunchCurveFrame(fx);processCrunchCurves(fx,a,b,0);require(crunchCurveFrame(fx)==before,"empty clock");
   processCrunchCurves(fx,a,b,n);pos+=n;require(crunchCurveFrame(fx)==pos,"absolute input-frame clock");
  }
 };
 run();
 if(replay){auto first=out;fx.reset();require(crunchCurveFrame(fx)==0,"reset clock");run();
  for(int c=0;c<3;++c)for(std::size_t i=0;i<fixture::frames;++i)require(std::abs(first[c][i]-out[c][i])<=1e-9,"reset replay");}
 return out;
}
int main(int argc,char **argv) {
 require(argc==2,"PCM artifact path");kernel();
 auto a=render(0),b=render(1),c=render(2,true,true),hold=render(2,false);
 std::vector<double> example(fixture::frames*3,123456.0);
 require(curveCrunchExample(example.data(),fixture::frames)==0,"example function");
 std::ifstream file(argv[1],std::ios::binary);require(bool(file),"standalone example PCM missing");
 std::vector<double> disk(example.size());file.read(reinterpret_cast<char*>(disk.data()),disk.size()*sizeof(double));
 require(file.gcount()==std::streamsize(disk.size()*sizeof(double)),"standalone PCM length");char extra;require(!file.read(&extra,1),"standalone PCM trailing data");
 double e=0,diff=0,err=0;
 for(std::size_t i=0;i<fixture::frames;++i)for(int ch=0;ch<3;++ch){double v=a[ch][i];
  require(std::isfinite(v)&&std::isfinite(b[ch][i])&&std::isfinite(c[ch][i])&&std::isfinite(hold[ch][i]),"finite PCM");e+=v*v;diff+=std::abs(v-hold[ch][i]);
  err=std::max({err,std::abs(v-b[ch][i]),std::abs(v-c[ch][i])});
  require(std::isfinite(example[i*3+ch])&&std::isfinite(disk[i*3+ch]),"finite example PCM");
  require(std::abs(example[i*3+ch]-v)<=1e-9&&std::abs(disk[i*3+ch]-v)<=1e-9,"example calls configured public pipeline");
  if(ch==1)require(std::abs(v-a[0][i])<=1e-9,"identical input channels");
  if(ch==2)require(std::abs(v)<=1e-12,"silent channel isolation");
 }
 require(e>1e-6&&e<1e8&&diff>1e-5&&err<=1e-9,"dynamic PCM and streaming witness");
 std::printf("FIXED_CRUNCH energy=%.12g dynamic_difference=%.12g split_error=%.12g COMPLETE\n",e,diff,err);
}
