#include "libHh/CirclePackingMetric.h"
#include "libHh/CirclePackingUv.h"
#include <cmath>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <map>
#include <vector>
using namespace hh;
static void require(bool b){if(!b)throw std::runtime_error("fixed packing consumer failed");}
int main(){
 GMesh mesh;auto c=mesh.create_vertex();mesh.set_point(c,Point(0,0,.2f));std::vector<Vertex> b;
 for(int i=0;i<6;++i){double a=6.283185307179586*i/6;auto v=mesh.create_vertex();mesh.set_point(v,Point(float(std::cos(a)),float(std::sin(a)),0));b.push_back(v);}
 for(int i=0;i<6;++i)mesh.create_face(c,b[i],b[(i+1)%6]);
 PackingInput in;for(auto v:mesh.vertices())in.radii[mesh.vertex_id(v)]=v==c?.7:1.;
 for(auto e:mesh.edges()){auto a=mesh.vertices(e);int x=mesh.vertex_id(a[0]),y=mesh.vertex_id(a[1]);in.edge_cosines[{std::min(x,y),std::max(x,y)}]=1.;}
 for(auto v:b)in.boundary_curvatures[mesh.vertex_id(v)]=6.283185307179586/6;
 CirclePackingMetric metric(mesh,in);auto u=metric.initial_log_radii();auto k=metric.curvatures(u);require(k.size()==7&&std::abs(k[0])>.1);
 std::vector<double>one(7,1.);auto j=metric.jacobian_action(u,one);require(j.size()==7);for(double x:j)require(std::abs(x)<1e-9);
 auto solved=metric.solve();require(solved.converged&&solved.accepted_steps>0&&solved.residuals.size()==solved.accepted_steps+1);
 require(solved.residuals.back()<=1e-9);for(double x:solved.log_radii)require(std::abs(x)<1e-6);
 GMesh output;auto report=make_circle_packing_uv(mesh,in,output);require(output.num_vertices()==7&&output.num_faces()==6&&report.uv.size()==7&&report.max_relative_edge_error<=1e-5);
 std::stringstream ss;output.write(ss);require(!ss.str().empty());GMesh reload;reload.read(ss);reload.ok();
 for(auto f:reload.faces())for(auto corner:reload.corners(f)){float uv[2];require(reload.parse_corner_key_vec(corner,"uv",uv));require(std::isfinite(uv[0])&&std::isfinite(uv[1]));}
 std::cout<<"PACKING_FIXED_CONSUMER_OK vertices=7 faces=6\n";
}
