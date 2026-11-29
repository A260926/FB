#include "HLSLParser.h"
#include "GLSLGenerator.h"
#include <cstring>
#include <cstdio>
int main(){
 using namespace M4;Allocator a;HLSLTree t(&a);
 const char*s="float4 shade(float2 uv:TEXCOORD0):SV_Target { return float4(EvaluateAttributeAtSample(uv,uint(1)),0.0,1.0); }";
 HLSLParser p(&a,"smoke.hlsl",s,strlen(s));if(!p.Parse(&t))return 2;
 GLSLGenerator g;GLSLGenerator::Options o;o.reinterpolateAttributes=true;
 if(!g.Generate(&t,GLSLGenerator::Target_FragmentShader,GLSLGenerator::Version_400,"shade",o))return 3;
 const char*r=g.GetResult();if(!strstr(r,"#version 400")||!strstr(r,"interpolateAtSample")||!strstr(r,"frag_TEXCOORD0"))return 4;
 FILE*f=fopen(".task-build/interpolation-smoke.glsl","wb");if(!f)return 5;fwrite(r,1,strlen(r),f);fclose(f);
 std::puts("INTERPOLATION_API_OK");
}
