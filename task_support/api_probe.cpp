#include "glsl_optimizer.h"
#include <cstdio>
int main(){
 auto* c=glslopt_initialize(kGlslTargetOpenGL);if(!c)return 2;
 glslopt_set_unswitch_budget(c,0);
 auto* s=glslopt_optimize(c,kGlslOptShaderFragment,"#version 330 core\nout vec4 color;void main(){color=vec4(0.5,0.25,0.75,1.0);}",kGlslOptionUnswitchUniformLoops);
 if(!s||!glslopt_get_status(s))return 3;
 const glslopt_loop_unswitch_stats* stats=glslopt_shader_get_unswitch_stats(s);
 glslopt_cleanup(c);
 if(!stats||stats->loops_versioned||stats->instructions_charged||stats->budget_rejections)return 4;
 if(glslopt_shader_get_unswitch_stats(nullptr)!=nullptr)return 5;
 glslopt_shader_delete(s);std::puts("API_O3002_COMPLETE zero_budget=1 result_ownership=1");return 0;
}
