#include <array>
#include <vector>
#include <cassert>
#include <cstdio>
#include "src.cmd/SimplifyTrace.h"
#include "src.cmd/Simplify.h"
int main(){
 using namespace Simplify; vertices.clear();triangles.clear();refs.clear();
 for(int i=0;i<4;i++){Vertex v={};v.p=vec3f(i==1?1:0,i==2?1:0,i==3?2:0);vertices.push_back(v);}
 Triangle t={};t.v[0]=0;t.v[1]=1;t.v[2]=2;t.attr=TEXCOORD;
 t.uvs[0]=vec3f(0,0,0);t.uvs[1]=vec3f(1,0,.1);t.uvs[2]=vec3f(0,1,.2);triangles.push_back(t);
 GradientTape tape; simplify_mesh(1,7,false,&tape);
 std::vector<std::array<double,3>> gp(vertices.size());
 std::vector<std::array<std::array<double,3>,3>> gu(triangles.size());
 gp[0]={{1,2,3}};gu[0][1]={{4,5,6}};
 auto g=tape.pullback(gp,gu); auto h=tape.pullback(gp,gu);
 assert(g.positions.size()==4&&g.uvs.size()==1&&h.positions.size()==4);
 for(int i=0;i<3;i++){assert(g.positions[0][i]==i+1);assert(g.positions[3][i]==0);assert(g.uvs[0][1][i]==i+4);assert(h.positions[0][i]==g.positions[0][i]);}
 puts("TRACE_API_BOUND");
}
