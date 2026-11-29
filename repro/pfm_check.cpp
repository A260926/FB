#include <fstream>
#include <iostream>
#include <vector>
#include <cmath>
#include <cstdlib>
int main(int argc,char **argv){
 if(argc!=2)return 2;
 std::ifstream f(argv[1],std::ios::binary);std::string magic;int w=0,h=0;float scale=0;
 f>>magic>>w>>h>>scale;f.get();if(magic!="PF"||w!=16||h!=12||scale>=0)return 3;
 std::vector<float> p(3*w*h);f.read(reinterpret_cast<char*>(p.data()),p.size()*sizeof(float));if(!f)return 4;
 double sums[3]={};int nonblack=0;for(int i=0;i<w*h;i++){double lum=0;for(int c=0;c<3;c++){float v=p[3*i+c];if(!std::isfinite(v)||v<0||v>50)return 5;sums[c]+=v;lum+=v;}nonblack+=lum>1e-7;}
 for(auto &v:sums)v/=w*h;
 if(nonblack<100||sums[0]<.02||sums[0]>3||sums[0]<=sums[1]||sums[1]<=sums[2])return 6;
 std::cout<<"MLT_BASELINE pixels="<<w*h<<" nonblack="<<nonblack<<" mean_rgb="<<sums[0]<<","<<sums[1]<<","<<sums[2]<<" PASS\n";
}
