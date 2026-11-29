#include "rasterizer/renderer.h"
#include <cmath>
#include <cstdio>
struct Vertex {Vec4 p; Vec3 c;};
struct Varying {Vec4 position;Vec3 color;VARYING(position,color);};
struct Uniforms {};
int main(){
 Renderer r(16,16);r.options().culling=false;
 Program<Vertex,Varying,Uniforms> p;
 p.onVertex([](const Uniforms&,const Vertex& v,Varying& o){o.position=v.p;o.color=v.c;});
 unsigned calls=0;
 p.onFragment([&](const Uniforms&,const Varying& v,Vec4& o){++calls;o=Vec4(v.color,1);});
 Buffer<Vertex> b;b.primitive=ePrimitive::TRIANGLES;
 b.vertices={{{-.8f,-.8f,0,1},{1,0,0}},{{.8f,-.8f,0,1},{1,0,0}},{{0,.8f,0,1},{1,0,0}}};
 r.draw(p,b);const auto& red=r.framebuffer().color()(8,8);const float d=r.framebuffer().depth()(8,8);
 if(calls==0||red.x!=255||red.y!=0||std::abs(d-.5)>1e-6)return 1;
 const unsigned before=calls;
 BufferIndexed<Vertex,unsigned> back;back.primitive=ePrimitive::TRIANGLES;back.vertices=b.vertices;back.indices={0,1,2};
 for(auto& v:back.vertices){v.p.z=.6f;v.c={0,1,0};}
 r.draw(p,back);
 if(calls!=before||r.framebuffer().color()(8,8).x!=255||std::abs(r.framebuffer().depth()(8,8)-d)>1e-6)return 2;
 std::printf("BASELINE_RENDER_OK shader_calls=%u center_red=%u depth=%.6f\n",calls,unsigned(red.x),d);
 std::puts("BASELINE_INDEXED_OCCLUSION_OK");
}
