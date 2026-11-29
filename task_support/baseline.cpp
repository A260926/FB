#include "yocto/yocto_trace.h"
#include <cassert>
#include <cmath>
#include <cstdio>
using namespace yocto;
int main() {
  scene_data scene;
  scene.cameras.push_back({});scene.cameras[0].aspect=1;
  scene.cameras[0].frame.o={0,0,2};scene.cameras[0].orthographic=true;
  scene.cameras[0].film=.036f;scene.cameras[0].lens=.05f;
  shape_data shape;shape.positions={{-4,-4,0},{4,-4,0},{4,4,0},{-4,4,0}};
  shape.triangles={{0,1,2},{0,2,3}};scene.shapes.push_back(shape);
  material_data mat;mat.type=material_type::matte;mat.color={.6f,.4f,.2f};scene.materials.push_back(mat);
  instance_data instance;instance.shape=0;instance.material=0;scene.instances.push_back(instance);
  environment_data env;env.emission={1,.5f,.25f};scene.environments.push_back(env);
  trace_params params;params.sampler=trace_sampler_type::naive;params.resolution=8;
  params.samples=4;params.bounces=3;params.noparallel=true;params.clamp=100;
  auto bvh=make_trace_bvh(scene,params);
  auto hit=intersect_scene_bvh(bvh.bvh,scene,{{0,0,2},{0,0,-1}});
  assert(hit.hit&&hit.instance==0&&std::fabs(hit.distance-2)<1e-6f);
  auto lights=make_trace_lights(scene,params);auto state=make_trace_state(scene,params);
  while(state.samples<params.samples)trace_samples(state,scene,bvh,lights,params);
  assert(state.samples==4&&state.width==8&&state.height==8);
  for(auto c:state.image)assert(std::fabs(c.x-.6f)<1e-5f&&std::fabs(c.y-.2f)<1e-5f&&std::fabs(c.z-.05f)<1e-5f&&c.w==1);
  auto raw=get_rendered_image(state),denoised=get_denoised_image(state);
  assert(raw.pixels==denoised.pixels);
  printf("BVH instance=%d distance=%.3f\n",hit.instance,hit.distance);
  printf("NAIVE samples=%d size=%dx%d rgb=(%.6f,%.6f,%.6f)\n",state.samples,state.width,state.height,state.image[0].x,state.image[0].y,state.image[0].z);
  puts("DENOISE_WITHOUT_OIDN equals_raw=1");
  puts("BASELINE_COMPLETE cpu_render");
}
