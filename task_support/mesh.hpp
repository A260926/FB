#pragma once
#include <vcg/complex/complex.h>
#include <vcg/complex/algorithms/update/normal.h>
#include <vcg/complex/algorithms/update/topology.h>
#include <cstdint>
#include <vector>
class RenderTestVertex; class RenderTestFace;
struct RenderTestTypes: vcg::UsedTypes<vcg::Use<RenderTestVertex>::AsVertexType,vcg::Use<RenderTestFace>::AsFaceType>{};
class RenderTestVertex: public vcg::Vertex<RenderTestTypes,vcg::vertex::Coord3d,vcg::vertex::Normal3d,vcg::vertex::BitFlags>{};
class RenderTestFace: public vcg::Face<RenderTestTypes,vcg::face::VertexRef,vcg::face::Normal3d,vcg::face::WedgeNormal,vcg::face::WedgeTexCoord2f,vcg::face::FFAdj,vcg::face::BitFlags>{};
class RenderTestMesh: public vcg::tri::TriMesh<std::vector<RenderTestVertex>,std::vector<RenderTestFace>>{};
inline void make_render_quad(RenderTestMesh& m){
  using A=vcg::tri::Allocator<RenderTestMesh>;
  A::AddVertices(m,4); A::AddFaces(m,2);
  m.vert[0].P()={0,0,0};m.vert[1].P()={2,0,0};m.vert[2].P()={2,1,0};m.vert[3].P()={0,1,0};
  const int f[2][3]={{0,1,2},{0,2,3}};
  for(int i=0;i<2;++i)for(int j=0;j<3;++j){auto& face=m.face[i];face.V(j)=&m.vert[f[i][j]];face.WT(j).P()=vcg::Point2f(float(face.V(j)->P()[0]),float(face.V(j)->P()[1]));face.WT(j).N()=0;face.WN(j)={0,0,1};}
  vcg::tri::UpdateTopology<RenderTestMesh>::FaceFace(m);
  vcg::tri::UpdateNormal<RenderTestMesh>::PerFaceNormalized(m);
  vcg::tri::UpdateNormal<RenderTestMesh>::PerVertexNormalized(m);
}
