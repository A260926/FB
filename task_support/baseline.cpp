#include "hlsl2glsl.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
int main(){
 assert(Hlsl2Glsl_Initialize());
 ShHandle h=Hlsl2Glsl_ConstructCompiler(EShLangFragment); assert(h);
 const char* src="uniform float gain; float shade(float x){return x*x+0.5;} float4 main():COLOR0{return float4(shade(gain),gain*2.0,0.25,1.0);}";
 if(!Hlsl2Glsl_Parse(h,src,ETargetGLSL_120,0,0)||!Hlsl2Glsl_Translate(h,"main",ETargetGLSL_120,0)){std::fprintf(stderr,"%s\n",Hlsl2Glsl_GetInfoLog(h));return 1;}
 const char* glsl=Hlsl2Glsl_GetShader(h); assert(glsl&&std::strstr(glsl,"shade")&&std::strstr(glsl,"gl_FragData"));
 int n=Hlsl2Glsl_GetUniformCount(h); assert(n==1);
 const ShUniformInfo* u=Hlsl2Glsl_GetUniformInfo(h); assert(u&&std::string(u[0].name)=="gain"&&u[0].type==EShTypeFloat&&u[0].arraySize==0);
 std::ofstream out(".task-build/baseline.glsl");out<<glsl;out.close();assert(out);
 std::printf("TRANSLATE_OK uniforms=%d type=%d\n",n,(int)u[0].type);
 Hlsl2Glsl_DestructCompiler(h);Hlsl2Glsl_Shutdown();
}
