#include "mesh.hpp"
#include <OpenVolumeMesh/FileManager/FileManager.hh>
#include <cmath>
#include <iostream>
int main(){
  using namespace OpenVolumeMesh;
  StitchTestMesh mesh;mesh.enable_deferred_deletion(true);mesh.enable_bottom_up_incidences(true);
  auto a=make_stitch_cube(mesh,0),b=make_stitch_cube(mesh,1);
  auto ah=a.sides[3],bh=b.sides[5];
  if(mesh.face_handle(ah)==mesh.face_handle(bh)||stitch_internal_face_count(mesh)!=0||mesh.n_cells()!=2)return 2;
  if(mesh.incident_cell(ah)!=a.cell||mesh.incident_cell(bh)!=b.cell)return 3;
  NormalAttrib<StitchTestMesh> normals(mesh);normals.update_face_normals();auto an=normals[ah],bn=normals[bh];double dot=0;for(int i=0;i<3;++i)dot+=an[i]*bn[i];if(std::abs(dot+1)>1e-12)return 4;
  auto materials=mesh.request_cell_property<int>("c:baseline_material");materials[a.cell]=17;materials[b.cell]=29;mesh.set_persistent(materials);
  auto uv=mesh.request_halfface_property<std::vector<double>>("hf:uv");uv[ah]={0,0,1,0,1,1,0,1};uv[bh]={2,0,2,1,3,1,3,0};mesh.set_persistent(uv);
  IO::FileManager fm;if(!fm.writeFile(".task-build/baseline.ovm",mesh))return 5;
  StitchTestMesh copy;if(!fm.readFile(".task-build/baseline.ovm",copy,true,true))return 6;
  auto cm=copy.request_cell_property<int>("c:baseline_material");auto cu=copy.request_halfface_property<std::vector<double>>("hf:uv");
  if(copy.n_cells()!=2||copy.n_vertices()!=16||stitch_internal_face_count(copy)!=0||cm[CellHandle(1)]!=29||cu[bh]!=uv[bh])return 7;
  std::cout<<"OVM_BASELINE cells=2 coincident_interface_faces=2 shared_faces=0 opposite_normals=1 uv_and_material_roundtrip=1\n";
}
