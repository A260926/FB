#include "glsl_optimizer.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <regex>
#include <stdexcept>
#include <string>
static void require(bool v,const char* s){if(!v)throw std::runtime_error(s);}
static glslopt_shader* compile(glslopt_ctx* ctx,const char* src){
 auto* s=glslopt_optimize(ctx,kGlslOptShaderFragment,src,0);
 if(!s||!glslopt_get_status(s)){if(s)std::fprintf(stderr,"compiler: %s\n",glslopt_get_log(s));throw std::runtime_error("production compile");}return s;
}
int main(){try{
 auto* ctx=glslopt_initialize(kGlslTargetOpenGL);require(ctx,"context");
 auto* folded=compile(ctx,"#version 330 core\nout vec4 color; void main(){color=vec4(0.125*2.0+0.25,0.25+0.5,0.75*0.5,1.0);}");
 const std::string text=glslopt_get_output(folded);
 std::smatch m;std::regex value("color\\s*=\\s*vec4\\s*\\(\\s*([0-9.]+)\\s*,\\s*([0-9.]+)\\s*,\\s*([0-9.]+)\\s*,\\s*([0-9.]+)\\s*\\)");
 require(std::regex_search(text,m,value),"constant production output");
 const double ref[]={.5,.75,.375,1.0};for(int i=0;i<4;++i)require(std::fabs(std::stod(m[i+1].str())-ref[i])<1e-7,"folded RGBA numeric");
 int math,tex,flow;glslopt_shader_get_stats(folded,&math,&tex,&flow);require(tex==0,"folded texture stats");
 printf("BASELINE_FOLD rgba=0.5,0.75,0.375,1 tex=0\n");
 glslopt_shader_delete(folded);
 const char* source=R"GLSL(#version 330 core
uniform bool glossy; uniform int count; uniform vec2 stepUV;
uniform sampler2D atlas; in vec2 uv; out vec4 color;
void main(){vec4 total=vec4(0.0);for(int i=0;i<count;++i){
 if(glossy) total+=texture(atlas,uv+float(i)*stepUV); else total+=vec4(float(i)*0.25,0.125,0.5,1.0);
 }color=total;})GLSL";
 glslopt_set_max_unroll_iterations(ctx,0);
 auto* loop=compile(ctx,source);const std::string a=glslopt_get_output(loop);
 require(a.find("glossy")!=std::string::npos&&a.find("atlas")!=std::string::npos,"loop resources emitted");
 require((a.find("for (")!=std::string::npos||a.find("while (")!=std::string::npos)&&a.find("if (")!=std::string::npos,"dynamic material loop retained");
 require(glslopt_shader_get_texture_count(loop)==1,"sampler reflection");
 glslopt_shader_get_stats(loop,&math,&tex,&flow);require(tex==1&&flow>=2&&math>0,"actual IR stats");
 std::ofstream(".task-build/baseline-loop.glsl")<<a;
 auto* second=compile(ctx,a.c_str());require(glslopt_shader_get_texture_count(second)==1,"recompile resource");
 printf("BASELINE_LOOP texture_count=1 tex_ops=%d flow_ops=%d math_ops=%d recompile=1\n",tex,flow,math);
 glslopt_shader_delete(second);
 auto* metalctx=glslopt_initialize(kGlslTargetMetal);glslopt_set_max_unroll_iterations(metalctx,0);
 auto* metal=compile(metalctx,source);const std::string b=glslopt_get_output(metal);
 require(b.find("fragment ")!=std::string::npos&&b.find(".sample(")!=std::string::npos,"Metal source emission");
 require(glslopt_shader_get_texture_count(metal)==1,"Metal sampler reflection");
 std::ofstream(".task-build/baseline-loop.metal")<<b;
 glslopt_cleanup(ctx);require(std::string(glslopt_get_output(loop))==a,"GLSL result owns text");
 glslopt_cleanup(metalctx);require(std::string(glslopt_get_output(metal))==b,"Metal result owns text");
 glslopt_shader_delete(loop);glslopt_shader_delete(metal);
 printf("BASELINE_O3002_COMPLETE glsl=1 metal=1 result_lifetime=1\n");return 0;
 }catch(const std::exception& e){fprintf(stderr,"baseline: %s\n",e.what());return 1;}}
