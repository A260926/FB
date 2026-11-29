#include "yocto_reaction.h"
#include "yocto_reaction_bake.h"
#include <cmath>
#include <iostream>
using namespace yocto;
int main(){reaction_mesh m; m.positions={{0,0,0},{1,0,0},{0,1,0}};m.triangles={{0,1,2}};m.texcoords={{0,0},{1,0},{0,1}};m.triangles_texcoords=m.triangles;
reaction_surface s(m,{1,1,1},{0,0,0});reaction_params p;p.feed=0;p.kill=0;s.advance(p,1);
if(s.u().size()!=3||s.v().size()!=3||std::abs(s.u()[0]-1)>1e-8||std::abs(s.v()[0])>1e-8)return 3;
auto t=bake_reaction(s,4,4,1);if(t.concentration.width!=4||t.concentration.pixelsf.size()!=16||std::abs(t.concentration.pixelsf[0].x-1)>1e-6||std::abs(t.normal.pixelsf[0].z-1)>1e-6)return 4;
std::cout<<"API_PROBE_OK\n";}
