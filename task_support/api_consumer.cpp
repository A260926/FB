// Fixed public-API consumer. This is a small normal case, not an implementation.
#include <polymesh/algorithms/uv_unwrap.hh>
#include <polymesh/formats/obj.hh>
#include <cmath>
#include <sstream>
#include <vector>
int main(){
 namespace pm=polymesh;pm::Mesh m;
 std::istringstream in("v 0 0 0\nv 2 0 0\nv 0 1 0\nvn 0 0 1\nf 1//1 2//1 3//1\n");
 pm::obj_reader<double> reader(in,m);
 pm::uv_unwrap_session s(m,reader.get_positions(),reader.get_normals());s.set_seams({});
 std::vector<pm::unwrap_pin> pins;
 for(auto f:m.faces())for(auto h:f.halfedges())if(int(h.vertex_to())==0||int(h.vertex_to())==1)
  pins.push_back({int(h),{double(int(h.vertex_to())*2),0}});
 auto r=s.solve(pins);
 if(!r||!r->mesh||r->chart_count!=1||r->mesh->faces().size()!=1||r->mesh->vertices().size()!=3||!std::isfinite(r->energy)||std::abs(r->energy)>1e-8)return 20;
 r->mesh->assert_consistency();
 for(auto f:r->mesh->faces())for(auto h:f.halfedges()){
  int src=r->vertex_source.at(int(h.vertex_to()));auto u=r->uv.at(int(h));
  double x=src==1?2:0,y=src==2?1:0;
  if(std::abs(u[0]-x)>1e-8||std::abs(u[1]-y)>1e-8||u[2]!=0)return 21;
 }
 return 0;
}
