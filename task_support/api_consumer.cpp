#include "TriMesh.h"
#include "TextureLabelPlan.h"
#include <cassert>
#include <cmath>
#include <cstdio>
int main(){
 using namespace trimesh;TriMesh::set_verbose(0);TriMesh m;
 m.vertices={point(0,0,0),point(1,0,0),point(1,1,0),point(0,1,0)};m.faces={TriMesh::Face(0,1,2),TriMesh::Face(0,2,3)};
 std::vector<std::array<std::array<double,2>,3>> uv(2);
 uv[0]={{{{0,0}},{{1,0}},{{1,1}}}};uv[1]={{{{0,0}},{{1,1}},{{0,1}}}};
 std::vector<std::array<double,3>> palette={{{1,0,0}},{{0,1,0}},{{0,0,1}}};
 TextureLabelPlan plan(m,uv,{0,0},2,2,palette,1.,1.);
 assert(plan.nodes().size()==4&&plan.edges().size()==4);
 std::vector<double> unary(12,10.);for(size_t i=0;i<4;i++)unary[3*i]=0;
 auto r=plan.solve(unary,std::vector<unsigned>(4,1),64);
 assert(r.labels.size()==4&&r.colors.size()==4&&r.converged);
 assert(r.energy_trace.size()>=2&&r.energy_trace.front()>r.energy_trace.back());
 assert(std::abs(r.energy_trace.back())<1e-9&&r.max_expansion_decrease<=1e-9);
 for(size_t i=0;i<4;i++){assert(r.labels[i]==0);assert(r.colors[i][0]==1&&r.colors[i][1]==0&&r.colors[i][2]==0);}
 assert(m.across_edge.empty()&&m.adjacentfaces.empty());
 puts("TEXTURE_LABEL_API_BOUND");
}
