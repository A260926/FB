#include <polymesh/Mesh.hh>
#include <polymesh/formats/obj.hh>
#include <sstream>
#include <iostream>
int main() {
  namespace pm=polymesh; pm::Mesh m;
  std::istringstream in("v 0 0 0\nv 2 0 0\nv 1 1 0.5\nv 0 1 0\nvt 0 0 0\nvt 1 0 0\nvt 1 1 0\nvt 7 2 0\nvn 0 0 1\nvn 0 1 0\nf 1/1/1 2/2/1 3/3/1\nf 1/4/2 3/3/2 4/2/2\n");
  pm::obj_reader<double> r(in,m); if(r.error_faces()||m.faces().size()!=2||m.vertices().size()!=4)return 1;
  auto pos=r.get_positions();auto uv=r.get_tex_coords();auto normals=r.get_normals();
  int original_corner_count=0;for(auto f:m.faces())for(auto h:f.halfedges()){
    const auto a=normals[h];if(a[0]!=0||a[1]+a[2]!=1)return 2;++original_corner_count;
  }
  if(original_corner_count!=6)return 3;
  std::ostringstream out;{pm::obj_writer<double> w(out);w.write_mesh(pos,&uv,&normals);}
  pm::Mesh back;std::istringstream input(out.str());pm::obj_reader<double> rr(input,back);
  if(rr.error_faces()||back.faces().size()!=2||back.vertices().size()!=4)return 4;
  bool seam=false;for(auto h:back.halfedges())if(!h.is_boundary()&&!h.opposite().is_boundary()){
    auto u=rr.get_tex_coords()[h];auto v=rr.get_tex_coords()[h.opposite().prev()];if(u!=v)seam=true;
  }
  if(!seam)return 5;
  m.edges().split(*m.edges().begin());m.assert_consistency();back.assert_consistency();
  if(m.vertices().size()!=5)return 6;
  std::cout<<"OBJ_CORNERS count=6 seam=preserved\nEDIT_SPLIT vertices=5\nPOLYMESH_BASELINE_OK\n";
}
