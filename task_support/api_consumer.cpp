#include "tiny-gizmo.hpp"
#include <stdexcept>
#include <cmath>
namespace {
struct selection_probe {
 selection_probe() {
  using namespace tinygizmo; using namespace minalg;
  gizmo_context g; gizmo_application_state s{};
  s.viewport_size={640,480}; s.cam.position={0,0,5}; s.cam.orientation={0,0,0,1};
  s.cam.yfov=1; s.cam.near_clip=.1f; s.cam.far_clip=100;
  s.ray_origin={8,8,5}; s.ray_direction={0,0,-1};
  const float4x4 I={{1,0,0,0},{0,1,0,0},{0,0,1,0},{0,0,0,1}};
  std::vector<affine_node> nodes={{1,0,I}}; std::vector<uint32_t> selected={1};
  size_t vertices=0; g.render=[&](const geometry_mesh& m){vertices=m.vertices.size();};
  g.update(s); auto f=rotate_selection_gizmo("fixed_probe",g,nodes,selected,{0,0,0},{0,0,0,1},false); g.draw();
  if(f.event!=selection_event::idle || f.rotation_radians!=0 || vertices==0) throw std::runtime_error("selection API idle result");
  for(int c=0;c<4;++c) for(int r=0;r<4;++r)
   if(!std::isfinite(nodes[0].local[c][r]) || std::abs(nodes[0].local[c][r]-I[c][r])>1e-6) throw std::runtime_error("selection API changed idle matrix");
 }
} fixed_probe;
}
