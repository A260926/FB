// Fixed compile/link consumer. This fixture and probe do not implement stitching.
#include "mesh.hpp"
#include <OpenVolumeMesh/Unstable/Topology/InterfaceStitch.hh>
#include <iostream>
int main(){
  using namespace OpenVolumeMesh;
  StitchTestMesh mesh;mesh.enable_deferred_deletion(true);mesh.enable_bottom_up_incidences(true);
  auto a=make_stitch_cube(mesh,0),b=make_stitch_cube(mesh,1);
  auto result=unstable::stitch_interfaces(mesh,{a.sides[3]},{b.sides[5]});
  if(result.size()!=1){std::cerr<<"STITCH_API_RESULT count="<<result.size()<<"\n";return 41;}
  const auto& r=result[0];
  if(mesh.n_logical_cells()!=2||!r.face.is_valid()||mesh.is_deleted(r.face)||mesh.face_handle(r.side_a)!=r.face||mesh.face_handle(r.side_b)!=r.face||mesh.opposite_halfface_handle(r.side_a)!=r.side_b||mesh.incident_cell(r.side_a)!=a.cell||mesh.incident_cell(r.side_b)!=b.cell){std::cerr<<"STITCH_API_RESULT invalid shared face\n";return 42;}
  std::cout<<"STITCH_API_PROBE shared_interface=1 original_cells=2\n";
}
