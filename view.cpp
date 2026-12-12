#include "thermal.hpp"
#include <cstdio>
#include <ctime>
using namespace tinycolormap;
int main(){
 uint16_t a[]={8,9,9,9,12};uint8_t v[]={0,1,1,1,1},o[20];
 thermal::paint(a,v,5,4,ColormapType::Gray,o);
 printf("gray legend %.12f, masked %u, repeated %u, expected %u\n",GetQuantizedColor(.25,4,ColormapType::Gray).r(),o[3],o[4],GetGrayColor(.375).ri());
 std::vector<uint16_t>x(140000);std::vector<uint8_t> m(x.size(),1),z(x.size()*4);
 for(size_t i=0;i<x.size();i++)x[i]=i*7319;
 auto t=clock();thermal::paint(x.data(),m.data(),x.size(),55,ColormapType::Turbo,z.data());
 printf("frame %.3f ms last %u\n",1000.*(clock()-t)/CLOCKS_PER_SEC,z.back());
}
