#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>
int main(int argc,char**argv){assert(argc==2);std::FILE*f=std::fopen(argv[1],"rb");assert(f);
    std::vector<double> x(2*12289+1);size_t n=std::fread(x.data(),sizeof(double),x.size(),f);assert(!std::ferror(f));std::fclose(f);assert(n==2*12289);
    double e=0,link=0;for(size_t i=0;i<n;i+=2){assert(std::isfinite(x[i])&&std::isfinite(x[i+1]));e+=x[i]*x[i];link=std::max(link,std::abs(x[i+1]+0.5*x[i]));}
    double rms=std::sqrt(e/12289);assert(rms>0.1&&rms<0.4&&link<1e-6);
    std::printf("EXAMPLE_COMPLETE frames=12289 rms=%.9f stereo_error=%.3g\n",rms,link);
}
