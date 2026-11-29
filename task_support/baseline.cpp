#include <mapbox/earcut.hpp>
#include <array>
#include <vector>
#include <cmath>
#include <cstdio>
#include <cstdlib>
using P=std::array<double,2>;
static double area(const std::vector<P>& v,const std::vector<uint32_t>& t){
 double a=0;for(size_t i=0;i<t.size();i+=3){if(t[i]>=v.size()||t[i+1]>=v.size()||t[i+2]>=v.size())std::abort();auto x=v[t[i]],y=v[t[i+1]],z=v[t[i+2]];double c=(y[0]-x[0])*(z[1]-x[1])-(y[1]-x[1])*(z[0]-x[0]);if(!std::isfinite(c)||c<=0)std::abort();a+=c/2;}return a;
}
int main(){std::vector<std::vector<P>> r={{{0,0},{10,0},{10,10},{0,10}},{{3,3},{3,7},{7,7},{7,3}}};std::vector<P> v;for(auto& q:r)v.insert(v.end(),q.begin(),q.end());auto t=mapbox::earcut<uint32_t>(r);if(t.size()!=24)return 1;double a=area(v,t);mapbox::refine(t,v);double b=area(v,t);if(std::abs(a-84)>1e-10||std::abs(b-84)>1e-10)return 2;std::printf("EARCUT_BASELINE triangles=%zu area=%.0f refined_area=%.0f\n",t.size()/3,a,b);}
