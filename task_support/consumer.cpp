#include <mapbox/spherical.hpp>
#include <cmath>
#include <cstdio>
int main(){mapbox::SphereMesh m;mapbox::triangulate_spherical({{{1,0,0},{1,.1,0},{1,0,.1}}},{1,0,0},.02,10000,m);if(m.positions.size()<3||m.indices.empty()||m.indices.size()%3||m.corner_uv.size()!=m.indices.size())return 2;for(auto p:m.positions){double n=0;for(double x:p)n+=x*x;if(!std::isfinite(n)||std::abs(n-1)>1e-9)return 3;}for(auto i:m.indices)if(i>=m.positions.size())return 4;puts("SPHERE_API_OK");}
