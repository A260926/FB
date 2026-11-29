#include "libHh/GMesh.h"
#include "libHh/NonlinearOptimization.h"
#include <sstream>
#include <iostream>
#include <cmath>
#include <stdexcept>
using namespace hh;
static void demand(bool b){if(!b)throw std::runtime_error("baseline assertion failed");}
int main(){
 GMesh mesh;
 Vertex center=mesh.create_vertex(); mesh.set_point(center,Point(.2f,.1f,.3f));
 std::vector<Vertex> boundary;
 for(int i=0;i<7;++i){double t=6.283185307179586*i/7;auto v=mesh.create_vertex();mesh.set_point(v,Point(float(std::cos(t)),float(.8*std::sin(t)),float(.1*std::cos(2*t))));boundary.push_back(v);}
 for(int i=0;i<7;++i){auto f=mesh.create_face(center,boundary[i],boundary[(i+1)%7]);mesh.set_string(f,"material=clay");}
 mesh.ok(); demand(mesh.num_vertices()==8&&mesh.num_edges()==14&&mesh.num_faces()==7);
 int edges=0;for(auto e:mesh.edges())if(mesh.is_boundary(e))++edges;demand(edges==7&&!mesh.is_boundary(center));
 auto f=mesh.id_face(1);auto c=mesh.corner(center,f);mesh.set_string(c,"uv=(0.125 0.875) normal=(0 0 1) marker=original");
 std::stringstream stream;mesh.write(stream);demand(!stream.str().empty());GMesh restored;restored.read(stream);restored.ok();
 float uv[2]={};auto rc=restored.corner(restored.id_vertex(1),restored.id_face(1));demand(restored.parse_corner_key_vec(rc,"uv",uv));demand(uv[0]==.125f&&uv[1]==.875f);
 Array<double>x{2.,-1.};const auto eval=[&](ArrayView<double>g){g[0]=2*(x[0]-.3);g[1]=6*(x[1]-.7);return (x[0]-.3)*(x[0]-.3)+3*(x[1]-.7)*(x[1]-.7);};
 NonlinearOptimization opt(x,eval);opt.set_max_neval(200);demand(opt.solve());demand(std::abs(x[0]-.3)<1e-5&&std::abs(x[1]-.7)<1e-5);
 std::cout<<"DISK V=8 E=14 F=7 boundary_edges=7\nCORNER_UV_ROUNDTRIP 0.125 0.875\nUPSTREAM_OPTIMIZER x="<<x[0]<<","<<x[1]<<"\nO3039_BASELINE_OK\n";
}
