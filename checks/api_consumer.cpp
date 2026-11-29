#include "rasterizer/surface_lic.h"
#include "rasterizer/renderer.h"
#include <cmath>
int main(){
 surface_lic::Mesh m;
 m.positions={{-.8f,-.8f,0},{.8f,-.8f,0},{0,.8f,0}};
 m.triangles={{{0,1,2}}};m.directions={{{{1,0,0},{1,0,0},{1,0,0}}}};m.noise={{{1,1,1}}};
 surface_lic::SurfaceLIC lic(m);auto a=lic.evaluate(0,{.25,.25,.5},0.,1e-6);
 if(std::abs(a.value-1)>1e-10||a.support_weight!=0)return 51;
 auto trace=lic.trace(0,{.25,.25,.5},0.,1e-6);
 if(trace.empty()||trace.front().face!=0||trace.front().s!=0)return 52;
 Renderer r(16,16);r.options().culling=false;
 Mat4 identity;for(int i=0;i<4;++i)identity(i,i)=1;
 lic.draw(r,identity,0.,1e-6,{0,0,1});
 const auto c=r.framebuffer().color()(8,8);
 if(c.x<254||c.y<254||c.z<254||std::abs(r.framebuffer().depth()(8,8)-.5)>1e-6)return 53;
 return 0;
}
