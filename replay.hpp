#pragma once
#include <algorithm>
#include <mapbox/cheap_ruler.hpp>
namespace replay {
using namespace mapbox::cheap_ruler;
inline void locate(const CheapRuler& r,const line_string& path,const double* marks,size_t n,point* output){
 for(size_t i=0;i<n;++i) output[i]=r.along(path,marks[i]);
}
}
