#include "TriMesh.h"
#include "TriMesh_algo.h"
#include <cassert>
#include <cstdio>
#include <cmath>
int main(){
 using namespace trimesh;TriMesh::set_verbose(0);TriMesh m;
 m.vertices={point(0,0,0),point(1,0,0),point(1,1,0),point(0,1,0)};
 m.faces={TriMesh::Face(0,1,2),TriMesh::Face(0,2,3)};
 for(const auto&p:m.vertices){m.colors.push_back(Color(p[0],p[1],0.0f));m.confidences.push_back(1+p[0]+2*p[1]);}
 m.need_across_edge();assert(m.across_edge.size()==2);
 subdiv(&m,SUBDIV_PLANAR);assert(m.vertices.size()==9&&m.faces.size()==8);
 m.need_across_edge();m.need_normals(true);m.need_pointareas();
 assert(m.normals.size()==9&&m.pointareas.size()==9&&m.across_edge.size()==8);
 double area=0;int internal=0;
 for(size_t i=0;i<m.vertices.size();i++){
  const auto&p=m.vertices[i];assert(fabs(m.confidences[i]-(1+p[0]+2*p[1]))<1e-6);
  assert(fabs(m.colors[i][0]-p[0])<1e-6&&fabs(m.colors[i][1]-p[1])<1e-6);
  assert(m.normals[i][2]>.999);area+=m.pointareas[i];
 }
 for(const auto&a:m.across_edge)for(int j=0;j<3;j++)if(a[j]>=0)internal++;
 assert(internal==16&&fabs(area-1)<1e-6);
 printf("PLANAR_SUBDIV vertices=%zu faces=%zu shared_halfedges=%d area=%.6f\n",m.vertices.size(),m.faces.size(),internal,area);
 puts("ATTRIBUTES_INTERPOLATED normals=9 confidences=9 colors=9");puts("BASELINE_COMPLETE");
}
