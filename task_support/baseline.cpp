#include "mesh.hpp"
#include <cmath>
#include <iostream>
int main(){
  RenderTestMesh m;make_render_quad(m);
  using A=vcg::tri::Allocator<RenderTestMesh>;
  auto vu=A::AddPerVertexAttribute<uint64_t>(m,"baseline:vuid");
  auto fu=A::AddPerFaceAttribute<uint64_t>(m,"baseline:fuid");
  for(size_t i=0;i<m.vert.size();++i)vu[m.vert[i]]=i+1;
  for(size_t i=0;i<m.face.size();++i)fu[m.face[i]]=i+10;
  if(m.face[0].FFp(2)!=&m.face[1]||m.face[1].FFp(0)!=&m.face[0])return 2;
  for(auto& v:m.vert)if(std::abs(v.N()[2]-1)>1e-12)return 3;
  A::AddVertices(m,1024);
  if(m.face[0].V(0)!=&m.vert[0]||vu[m.vert[2]]!=3)return 4;
  for(size_t i=4;i<m.vert.size();++i)A::DeleteVertex(m,m.vert[i]);
  A::DeleteFace(m,m.face[0]);A::CompactEveryVector(m);
  if(m.vn!=4||m.fn!=1||vu[m.vert[2]]!=3||fu[m.face[0]]!=11)return 5;
  vcg::tri::UpdateTopology<RenderTestMesh>::FaceFace(m);
  vcg::tri::UpdateNormal<RenderTestMesh>::PerFaceNormalized(m);
  if(std::abs(m.face[0].N()[2]-1)>1e-12)return 6;
  std::cout<<"VCG_BASELINE adjacency=shared normals=unit reallocation=1024 uid_after_compaction=11 live_faces=1\n";
}
