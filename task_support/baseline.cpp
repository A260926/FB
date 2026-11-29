#include <yocto/yocto_trace.h>
#include <yocto/yocto_scene.h>
#include <cmath>
#include <fstream>
#include <iostream>
using namespace yocto;
int main(){
 auto scene=make_cornellbox(); trace_params p; p.resolution=16;p.samples=8;p.bounces=6;p.noparallel=true;p.batch=1;p.clamp=1e6;
 auto bvh=make_trace_bvh(scene,p);auto lights=make_trace_lights(scene,p);auto state=make_trace_state(scene,p);
 if(lights.lights.empty()||bvh.bvh.bvh.nodes.empty())return 1;
 for(int k=0;k<8;k++)trace_samples(state,scene,bvh,lights,p);
 auto image=get_image(state);if(image.width!=16||image.height!=16||image.pixels.size()!=256||state.samples!=8)return 2;
 double sum=0;int nz=0;std::ofstream out(".task-build/baseline.ppm");out<<"P3\n16 16\n255\n";
 for(auto c:image.pixels){for(float x:{c.x,c.y,c.z}){if(!std::isfinite(x)||x<0)return 3;sum+=x;nz+=x>0;out<<int(std::fmin(x,1)*255)<<' ';}out<<'\n';}
 if(!(sum>0)||nz<3||!out)return 4;
 std::cout<<"BASELINE_TRACE samples="<<state.samples<<" pixels="<<image.pixels.size()<<" lights="<<lights.lights.size()<<" sum="<<sum<<" nonzero="<<nz<<" COMPLETE\n";
}
