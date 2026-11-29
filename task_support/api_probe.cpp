// Fixed compile/link consumer of the requested API; contains no production implementation.
#include "mesh.hpp"
#include "wrap/render/render_session.h"
#include "wrap/render/render_delta.h"
#include <iostream>
int main(){
  RenderTestMesh m;make_render_quad(m);
  vcg::tri::RenderSession<RenderTestMesh> session(m);
  vcg::tri::RenderMirror mirror;
  mirror.apply(session.initial());
  if(mirror.vertex_count()!=4||mirror.triangle_count()!=2){std::cerr<<"API_COUNTS actual="<<mirror.vertex_count()<<","<<mirror.triangle_count()<<"\n";return 41;}
  std::cout<<"RENDER_API_PROBE vertices=4 triangles=2\n";
}
