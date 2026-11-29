#include "hlsl2glsl.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include "task_support/es100_baseline.h"
static void need(bool b,const char* s){if(!b){std::fprintf(stderr,"BASELINE_FAIL %s\n",s);std::exit(1);}}
static void check_es100(const std::string& source,const ShUniformInfo* reflected,int count){
 using namespace es100_baseline;
 Program program(source);
 require(count==1 && reflected,"one reflected uniform");
 require(reflected[0].name && std::strcmp(reflected[0].name,"gain")==0 && reflected[0].type==EShTypeFloat && reflected[0].arraySize==0,"gain reflection name/type/nonarray");
 require(program.uniforms.size()==1 && program.uniforms.count(reflected[0].name)==1 && program.uniforms.at(reflected[0].name)==1,"generated uniform matches reflection");
 require(program.varyings.size()==1 && program.varyings.count("xlv_TEXCOORD0")==1 && program.varyings.at("xlv_TEXCOORD0")==2,"generated UV binding");
 const float samples[][4]={{.25f,.75f,2.f,.5f},{-.375f,.625f,-1.5f,.5625f},{.6f,-.2f,.75f,.45f}};
 for(size_t i=0;i<3;++i){
  Value uv;uv.c={samples[i][0],samples[i][1]};
  Value color=program.run({{reflected[0].name,Value(samples[i][2])},{"xlv_TEXCOORD0",uv}});
  const float expected[4]={samples[i][3],samples[i][3],samples[i][3],1.f};
  for(size_t k=0;k<4;++k){
   if(std::fabs(color.c[k]-expected[k])>1e-6f){
    std::fprintf(stderr,"ES100_COLOR_FAIL sample=%zu component=%zu actual=%.9g expected=%.9g\n",i,k,color.c[k],expected[k]);
    throw std::runtime_error("generated ES100 color mismatch");
   }
  }
  std::printf("ES100_COLOR sample=%zu uv=(%.9g,%.9g) gain=%.9g rgba=(%.9g,%.9g,%.9g,%.9g)\n",i,uv.c[0],uv.c[1],samples[i][2],color.c[0],color.c[1],color.c[2],color.c[3]);
 }
 std::puts("ES100_NUMERIC_OK samples=3 uniforms=1 name=gain type=float array=0 host_float=1");
}
int main(){
 need(Hlsl2Glsl_Initialize()!=0,"initialize");
 ShHandle h=Hlsl2Glsl_ConstructCompiler(EShLangFragment); need(h!=0,"handle");
 const char* s="uniform float gain;\nfloat bump(float x){return x*x;}\nfloat2 bump(float2 x){return x.yx*x;}\nvoid step(inout float2 p){p.yx=p.xy+float2(1,2);}\nfloat4 main(float2 uv:TEXCOORD0):COLOR { float2 p=uv; step(p); float h=bump(p.x)*gain; return float4(h,p,1); }\n";
 bool ok=Hlsl2Glsl_Parse(h,s,ETargetGLSL_120,0,0)!=0;
 if(!ok)std::fprintf(stderr,"%s\n",Hlsl2Glsl_GetInfoLog(h));need(ok,"parse");
 ok=Hlsl2Glsl_Translate(h,"main",ETargetGLSL_120,0)!=0;
 if(!ok)std::fprintf(stderr,"%s\n",Hlsl2Glsl_GetInfoLog(h));need(ok,"translate");
 const char* out=Hlsl2Glsl_GetShader(h);need(out&&std::strlen(out)>200,"GLSL output");
 need(std::strstr(out,"inout")&&std::strstr(out,"gl_FragData"),"production entry and helper");
 need(Hlsl2Glsl_GetUniformCount(h)==1,"one uniform");
 const ShUniformInfo* u=Hlsl2Glsl_GetUniformInfo(h);need(u&&std::strcmp(u[0].name,"gain")==0,"gain reflection");
 std::ofstream f(".task-build/baseline.glsl");f<<out;f.close();
 std::printf("HLSL_BASELINE_OK uniforms=%d bytes=%zu\n",Hlsl2Glsl_GetUniformCount(h),std::strlen(out));
 Hlsl2Glsl_DestructCompiler(h);
 ShHandle es=Hlsl2Glsl_ConstructCompiler(EShLangFragment);
 const char* simple="uniform float gain; float4 main(float2 uv:TEXCOORD0):COLOR {half h=uv.x*gain; return float4(h,h,h,1);}";
 need(Hlsl2Glsl_Parse(es,simple,ETargetGLSL_ES_100,0,0)!=0,"ES parse");
 need(Hlsl2Glsl_Translate(es,"main",ETargetGLSL_ES_100,0)!=0,"ES translate");
 const char* esout=Hlsl2Glsl_GetShader(es);need(esout&&std::strstr(esout,"mediump float h"),"existing half precision");
 need(Hlsl2Glsl_GetUniformCount(es)==1,"ES uniform count");
 std::ofstream ef(".task-build/baseline-es.glsl");ef<<esout;ef.close();
 try {check_es100(esout,Hlsl2Glsl_GetUniformInfo(es),Hlsl2Glsl_GetUniformCount(es));}
 catch(const std::exception& error){std::fprintf(stderr,"BASELINE_FAIL %s\n",error.what());Hlsl2Glsl_DestructCompiler(es);Hlsl2Glsl_Shutdown();return 1;}
 std::printf("PRECISION_EXISTING_OK uniforms=%d mediump_local=1\n",Hlsl2Glsl_GetUniformCount(es));
 Hlsl2Glsl_DestructCompiler(es);Hlsl2Glsl_Shutdown();
}
