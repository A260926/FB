#include "task_support/sampling.hpp"
#include <cmath>
#include <iostream>
int main(){
 NurbSurface n={};n.numU=n.numV=n.orderU=n.orderV=2;AllocNurb(&n,nullptr,nullptr);
 for(int i=0;i<4;i++)n.kvU[i]=n.kvV[i]=i<2?0:1;
 for(int j=0;j<2;j++)for(int i=0;i<2;i++)n.points[j][i]=Point4{2.0*i,3.0*j,0,1};
 nurb_sampling::Sampler s(n,{{{0,0},{1,0},{1,1},{0,1}}});
 FreeNurb(&n);
 auto a=s.sample(.37,.61);
 if(s.cells().empty()||fabs(s.mass()-6)>1e-8||fabs(a.pdf_area-1.0/6)>1e-8||fabs(s.pdf_area(a.uv)-a.pdf_area)>1e-9||fabs(a.point.x-2*a.uv.u)>1e-9||fabs(a.point.y-3*a.uv.v)>1e-9)return 9;
 std::cout<<"SAMPLER_API area=6 pdf=1/6 COMPLETE\n";
}
