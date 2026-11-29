#include "task_support/glsl_host.h"
#include <cstdio>
#define in
#define out
#define main generated_main
#include ".task-build/baseline.glsl.h"
#undef main
#undef in
#undef out
int main(){frag_TEXCOORD0=vec2(.2f,.4f);generated_main();auto p=rast_FragData[0];if(std::abs(p.x-.4f)>1e-6f||std::abs(p.y-.65f)>1e-6f||std::abs(p.z-.5f)>1e-6f||std::abs(p.w-1)>1e-6f)return 1;std::puts("BASELINE_NUMERIC_OK rgba=0.4,0.65,0.5,1");}
