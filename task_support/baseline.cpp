#include "yocto_shape.h"
#include "yocto_image.h"
#include "yocto_scene.h"
#include <cassert>
#include <cmath>
#include <iostream>
using namespace yocto;
int main(){
 fvshape_data f; f.positions={{0,0,0},{1,0,0},{0,1,0},{1,1,0}};
 f.quadspos={{0,1,2,2},{1,3,2,2}};
 f.texcoords={{0,0},{.4f,0},{0,.4f},{.6f,0},{1,0},{1,.4f}};
 f.quadstexcoord={{0,1,2,2},{3,4,5,5}};
 auto sh=fvshape_to_shape(f); assert(sh.positions.size()==6 && sh.quads.size()==2);
 scene_data scene; scene.shapes.resize(1); scene.materials.resize(1);scene.instances.resize(1);scene.textures.resize(1);
 auto& shape=scene.shapes[0];shape.positions={{0,0,0},{1,0,0},{0,1,0}};shape.triangles={{0,1,2}};shape.texcoords={{0,0},{1,0},{0,1}};
 scene.instances[0].shape=0;scene.instances[0].material=0;scene.materials[0].normal_tex=0;
 auto& tex=scene.textures[0];tex.width=1;tex.height=1;tex.linear=true;tex.pixelsf={{.5f,.5f,1,1}};
 auto n=eval_normalmap(scene,scene.instances[0],0,{.2f,.3f});assert(length(n-vec3f{0,0,1})<1e-6);
 auto image=make_bumps(8,8);assert(image.width==8 && image.height==8);
 std::cout<<"BASELINE uv_split_vertices="<<sh.positions.size()<<" normal_z="<<n.z<<" procedural_pixels="<<image.pixels.size()<<"\n";
}
