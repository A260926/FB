#pragma once
#include "tinycolormap.hpp"
#include <vector>
#include <algorithm>
namespace thermal {
using namespace tinycolormap;
inline void paint(const uint16_t* a,const uint8_t* valid,size_t n,unsigned levels,ColormapType type,uint8_t* out){
 std::vector<uint16_t> readings;
 for(size_t i=0;i<n;i++)if(valid[i]) readings.push_back(a[i]);
 std::sort(readings.begin(),readings.end());
 for(size_t i=0;i<n;i++,out+=4){
  if(!valid[i]){std::fill_n(out,4,0);continue;}
  const auto j=std::lower_bound(readings.begin(),readings.end(),a[i])-readings.begin();
  double x=double(j)/readings.size();
  const Color c=GetQuantizedColor(x,levels,type);
  out[0]=c.ri();out[1]=c.gi();out[2]=c.bi();out[3]=255;
 }
}
}
