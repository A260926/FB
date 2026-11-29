#pragma once
#include <OpenVolumeMesh/Mesh/PolyhedralMesh.hh>
#include <OpenVolumeMesh/Attribs/NormalAttrib.hh>
#include <array>
#include <stdexcept>
#include <vector>
using StitchTestMesh=OpenVolumeMesh::GeometricPolyhedralMeshV3d;
struct StitchCube {OpenVolumeMesh::CellHandle cell;std::array<OpenVolumeMesh::HalfFaceHandle,6> sides;};
// Input fixture only: two independently built cubes with coincident interface geometry.
inline StitchCube make_stitch_cube(StitchTestMesh& mesh,double x){
  using namespace OpenVolumeMesh;using P=Geometry::Vec3d;
  const P points[8]={P(x,0,0),P(x+1,0,0),P(x+1,1,0),P(x,1,0),P(x,0,1),P(x+1,0,1),P(x+1,1,1),P(x,1,1)};
  std::array<VertexHandle,8> v;for(int i=0;i<8;++i)v[i]=mesh.add_vertex(points[i]);
  // Held half-faces have inward winding, matching the OVM cell convention.
  const int faces[6][4]={{1,2,3,0},{7,6,5,4},{4,5,1,0},{5,6,2,1},{6,7,3,2},{7,4,0,3}};
  StitchCube out;
  for(int i=0;i<6;++i){std::vector<VertexHandle> loop;for(int j=0;j<4;++j)loop.push_back(v[faces[i][j]]);auto f=mesh.add_face(loop);if(!f.is_valid())throw std::runtime_error("fixture face");out.sides[i]=mesh.halfface_handle(f,0);}
  out.cell=mesh.add_cell(std::vector<HalfFaceHandle>(out.sides.begin(),out.sides.end()),true);if(!out.cell.is_valid())throw std::runtime_error("fixture cell");return out;
}
inline size_t stitch_internal_face_count(const StitchTestMesh& mesh){
  size_t n=0;for(size_t i=0;i<mesh.n_faces();++i){OpenVolumeMesh::FaceHandle f{int(i)};if(mesh.is_deleted(f))continue;auto h=mesh.halfface_handle(f,0);if(mesh.incident_cell(h).is_valid()&&mesh.incident_cell(mesh.opposite_halfface_handle(h)).is_valid())++n;}return n;
}
