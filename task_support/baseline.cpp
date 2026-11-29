#include "HLSLParser.h"
#include "GLSLGenerator.h"
#include <cstdio>
#include <cstring>
#include <cstdlib>
int main(){M4::Allocator a;M4::HLSLTree t(&a);const char*s="float4 shade(float2 uv:TEXCOORD0):SV_Target { return float4(uv.x*2.0,uv.y+0.25,0.5,1.0); }";M4::HLSLParser p(&a,"normal.hlsl",s,strlen(s));if(!p.Parse(&t))return 2;M4::GLSLGenerator g;if(!g.Generate(&t,M4::GLSLGenerator::Target_FragmentShader,M4::GLSLGenerator::Version_140,"shade"))return 3;auto r=g.GetResult();if(!strstr(r,"frag_TEXCOORD0")||!strstr(r,"vec4")||!strstr(r,"2.0"))return 4;FILE* f=std::fopen(".task-build/baseline.glsl","wb");if(!f)return 5;std::fwrite(r,1,strlen(r),f);std::fclose(f);size_t n=0;const char*pos=r;while((pos=strstr(pos,"frag_TEXCOORD0"))){++n;++pos;}if(n!=2)return 6;std::printf("BASELINE_OK HLSLParser bytes=%zu input_refs=%zu\n",strlen(r),n);}
