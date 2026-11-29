#include "hlsl2glsl.h"
#include <cassert>
#include <cstring>
int main(){
 assert(Hlsl2Glsl_Initialize());
 ShHandle h=Hlsl2Glsl_ConstructCompiler(EShLangFragment);assert(h);
 const char* s="float sum(float n){if(n<0.5)return 0.0;return n+sum(n-1.0);}float4 main():COLOR0{return float4(sum(3.0),0.0,0.0,1.0);}";
 assert(Hlsl2Glsl_ParseBoundedRecursion(h,s,8,ETargetGLSL_120,0,0));
 assert(Hlsl2Glsl_Translate(h,"main",ETargetGLSL_120,0));
 const char* g=Hlsl2Glsl_GetShader(h);assert(g&&std::strlen(g)>30&&std::strstr(g,"gl_FragData"));
 assert(Hlsl2Glsl_GetUniformCount(h)==0);
 Hlsl2Glsl_DestructCompiler(h);Hlsl2Glsl_Shutdown();
}
