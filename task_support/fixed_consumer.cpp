#include "Sources/Hoa_Reflection.hpp"
#include "Sources/Hoa_Encoder.hpp"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <stdexcept>
#include <string>
#include <sstream>
static void need(bool x){if(!x)throw std::runtime_error("FIXED_REFLECTION_MISMATCH");}
static void fixture(double (&x)[64][4],double (&z)[64][4],double (&pcm)[64][2]) {
  hoa::Encoder<hoa::Hoa3d,double> enc(1);
  double a=1;enc.setCoordinates(1,.2,.3);enc.process(&a,x[0]);
  a=.5;enc.setCoordinates(1,-.7,-.2);enc.process(&a,x[1]);
  double state[64][4]={};
  for(int n=0;n<64;++n)for(int k=0;k<4;++k){
    int d=k?3:2;z[n][k]=n>=d?state[n-d][k]:0;
    state[n][k]=x[n][k]+.2*z[n][k];
  }
  double mic[2][4];a=1;
  enc.setCoordinates(1,.1,.2);enc.process(&a,mic[0]);
  enc.setCoordinates(1,1.1,-.3);enc.process(&a,mic[1]);
  for(int n=0;n<64;++n)for(int c=0;c<2;++c)for(int k=0;k<4;++k)pcm[n][c]+=z[n][k]*mic[c][k];
}
int main(int argc,char**argv){try{
  double x[64][4]={},z[64][4]={},pcm[64][2]={};fixture(x,z,pcm);
  if(argc==1){
    size_t delays[]={2,3};hoa::Reflection3d p(1,delays,.4);
    hoa::ReflectionParameters a={{1,0,0,0},{1,0,0},{.5,0,0}};
    need(p.submit(a,0));double actual[64][4]={};p.process(x[0],actual[0],64);
    for(int n=0;n<64;++n)for(int k=0;k<4;++k)need(std::isfinite(actual[n][k])&&std::abs(actual[n][k]-z[n][k])<2e-10);
    need(std::abs(actual[4][0]-.2)<2e-10); // second delayed return of W impulse
    p.reset();double zeros[64][4]={};p.process(zeros[0],actual[0],64);
    for(auto&frame:actual)for(double v:frame)need(v==0);
    std::puts("FIXED_REFLECTION_OK nonzero_impulse positive_delays feedback");
  } else {
    need(argc==2);std::ifstream f(argv[1]);need(bool(f));std::string line;double energy[2]={};
    for(int n=0;n<64;++n){need(bool(std::getline(f,line)));std::istringstream in(line);double l,r;char comma;
      need(bool(in>>l>>comma>>r)&&comma==',');in>>std::ws;need(in.eof());
      double got[]={l,r};for(int c=0;c<2;++c){need(std::isfinite(got[c]));need(std::abs(got[c]-pcm[n][c])<2e-10);energy[c]+=got[c]*got[c];}
    }
    need(!std::getline(f,line));need(energy[0]>.01&&energy[1]>.01);
    std::puts("FIXED_PCM_OK rows=64 channels=2 finite_nonzero");
  }
  return 0;
}catch(const std::exception&e){std::fprintf(stderr,"%s\n",e.what());return 1;}}
