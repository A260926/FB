#include "yocto/yocto_svgf.h"
#include "yocto/yocto_trace.h"
#include <cmath>
#include <cstdlib>
using namespace yocto;
static int fixed_api_probe() {
  svgf_frame f;f.width=2;f.height=1;f.sequence=0;
  f.radiance={{1,1,1},{1,1,1}};f.albedo=f.radiance;f.normal={{0,0,1},{0,0,1}};
  f.depth={1,1};f.previous_depth={0,0};f.previous_pixel={{0,0},{1,0}};f.instance={0,0};
  svgf_filter filter;auto out=filter.resolve(f);
  if(out.image.width!=2||out.image.height!=1||out.image.pixels.size()!=2||out.feedback.size()!=2||out.history_length.size()!=2||out.variance.size()!=2||out.moment1.size()!=2||out.moment2.size()!=2)return 1;
  if(std::fabs(out.image.pixels[0].x-1)>1e-6||std::fabs(out.feedback[0].x-1)>1e-6||out.history_length[0]!=1||std::fabs(out.variance[0])>1e-6)return 2;
  filter.reset();
  scene_data scene;scene.cameras.push_back({});scene.cameras[0].aspect=1;scene.cameras[0].frame.o={0,0,2};
  shape_data shape;shape.positions={{-4,-4,0},{4,-4,0},{4,4,0},{-4,4,0}};shape.triangles={{0,1,2},{0,2,3}};scene.shapes.push_back(shape);
  material_data mat;mat.type=material_type::matte;mat.color={.5f,.5f,.5f};scene.materials.push_back(mat);
  instance_data ins;ins.shape=0;ins.material=0;scene.instances.push_back(ins);
  environment_data env;env.emission={1,1,1};scene.environments.push_back(env);
  trace_params params;params.resolution=2;params.samples=1;params.bounces=3;params.noparallel=true;
  auto aov=make_svgf_frame(scene,params,scene.cameras[0],1,false);
  if(aov.width!=2||aov.height!=2||aov.instance.size()!=4||aov.instance[0]!=0||std::fabs(aov.depth[0]-2)>1e-5||std::fabs(aov.radiance[0].x-.5f)>1e-5)return 3;
  return 0;
}
static const int fixed_api_result=[](){int code=fixed_api_probe();if(code)std::exit(80+code);return code;}();
