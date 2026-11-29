#include "RenderHelp.h"
#include <cmath>
#include <cstdio>
#include <stdexcept>
struct Probe : RenderHelp {
    using RenderHelp::RenderHelp;
    uint32_t pixel(int x,int y) const { return _frame_buffer->GetPixel(x,y); }
    float depth(int x,int y) const { return _depth_buffer[y][x]; }
};
static void require(bool x,const char* s) { if(!x) throw std::runtime_error(s); }
int main() {
 try {
  Probe r(32,24);
  r.SetBGColor(0xff000000); r.Clear();
  const float xy[3][2]={{-.75f,-.75f},{.75f,-.75f},{0,.75f}};
  float w[3]={1,2,4};
  float values[3]={2,5,9};
  Vec4f color={1,0,0,1}; float seen=-1; int calls=0;
  r.SetVertexShader([&](int i, ShaderContext& c){c.varying_float[7]=values[i];return Vec4f{xy[i][0]*w[i],xy[i][1]*w[i],.5f*w[i],w[i]};});
  r.SetPixelShader([&](ShaderContext& c){++calls; return Vec4f{c.varying_float[7]/10,0,0,1};});
  require(r.DrawPrimitive(),"draw");
  // Independent screen barycentrics for vertices (4,21),(28,21),(16,3), sample (16.5,12.5).
  const float a=35.0f/144.0f,b=41.0f/144.0f,c=17.0f/36.0f;
  const float reciprocal=a+b/2+c/4;
  const float expected=(a*2+b*5/2+c*9/4)/reciprocal;
  const uint32_t expectedColor=vector_to_color(Vec4f{expected/10,0,0,1});
  require(std::fabs(r.depth(16,12)-reciprocal)<1e-6f,"perspective depth");
  require(r.pixel(16,12)==expectedColor,"perspective varying color");
  require(calls>100,"production shader calls");
  printf("BASELINE_PERSPECTIVE expected=%.7f depth=%.7f calls=%d\n",expected,r.depth(16,12),calls);
  for(int i=0;i<3;++i) w[i]=8;
  int previous=calls; r.DrawPrimitive();
  require(calls==previous,"far triangle rejected before shader");
  for(int i=0;i<3;++i) w[i]=.5f;
  r.SetPixelShader([&](ShaderContext&){++calls;return color;});r.DrawPrimitive();
  require(r.pixel(16,12)==vector_to_color(color),"near red wins");
  require(r.depth(16,12)==2,"near reciprocal depth");
  color={0,1,0,1};r.DrawPrimitive();
  require(r.pixel(16,12)==vector_to_color(color),"equal depth later wins");
  r.SaveFile(".task-build/baseline.bmp");
  Bitmap* bmp=Bitmap::LoadFile(".task-build/baseline.bmp");
  require(bmp && bmp->GetW()==32 && bmp->GetH()==24,"BMP roundtrip dimensions");
  require(bmp->GetPixel(16,12)==r.pixel(16,12),"BMP roundtrip pixel");delete bmp;
  r.Clear();require(r.depth(16,12)==0,"clear depth");
  require(r.pixel(16,12)==0xff000000,"clear color");
  printf("BASELINE_DEPTH far_rejected=1 near_rhw=2 equal_depth_later=1 clear=1\n");
  printf("BASELINE_O3001_COMPLETE bmp=32x24\n");return 0;
 } catch(const std::exception& e) {fprintf(stderr,"baseline: %s\n",e.what());return 1;}
}
