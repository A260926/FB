#include <fstream>
#include <vector>
#include <string>
#include <cmath>
#include <cstdio>
static std::vector<double> load(std::string p){std::ifstream f(p,std::ios::binary|std::ios::ate);if(!f)return {};auto n=f.tellg();if(n<4096*16||n%16)return {};std::vector<double>x((size_t)n/8);f.seekg(0);f.read((char*)x.data(),n);return x;}
int main(int argc,char**argv){if(argc!=2)return 2;std::string p=argv[1];auto a=load(p+"/stem0.f64"),b=load(p+"/stem1.f64"),c=load(p+"/stem2.f64"),m=load(p+"/mix.f64");if(a.empty()||a.size()!=b.size()||a.size()!=c.size()||a.size()!=m.size())return 3;double e=0,d=0;for(size_t i=0;i<a.size();++i){if(!std::isfinite(a[i])||!std::isfinite(b[i])||!std::isfinite(c[i])||!std::isfinite(m[i])||std::abs(a[i]+b[i]+c[i]-m[i])>1e-8)return 4;e+=a[i]*a[i]+b[i]*b[i]+c[i]*c[i];d+=std::abs(a[i]-b[i]);}if(e<1||d<1)return 5;std::printf("STEMS_DEMO_OK frames=%zu\n",a.size()/2);}
