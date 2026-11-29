#include <cstdio>
#include <new>
#include <cstdlib>
#include <microgl/math/matrix_4x4.h>
#include <microgl/canvas.h>
#include <microgl/bitmaps/bitmap.h>
#include <microgl/pixel_coders/RGB888_PACKED_32.h>
#include <microgl/shaders/flat_color_shader.h>
#include <microgl/z_buffer.h>
using namespace microgl;
using Bitmap=bitmap<coder::RGB888_PACKED_32>;
using Canvas=canvas<Bitmap>;
using Shader=shading::flat_color_shader<float,rgba_t<8,8,8,0>>;
static void require(bool value) { if(!value) std::abort(); }
int main() {
 Canvas c(32,32); z_buffer<16> z(32,32);
 c.clear({0,0,0,255});
 Shader s; s.matrix.identity();
 auto draw=[&](float depth, color_t color){
  s.color=color;
  Shader::vertex_attributes a{},b{},d{};
  a.point={-0.75f,-0.75f,depth};b.point={0.75f,-0.75f,depth};d.point={0,0.75f,depth};
  c.drawTriangle<blendmode::Normal,porterduff::None<>,false,true,true>(s,32,32,a,b,d,255,microtess::triangles::face_culling::none,&z);
 };
 draw(0.5f,{0,200,0,255}); draw(-0.5f,{180,20,40,255}); draw(0.75f,{0,0,250,255});
 color_t center{}; c.bitmapCanvas().decode(16*32+16,center);
 require(center.r==180 && center.g==20 && center.b==40);
 require(z(16,16)>16000 && z(16,16)<17000);
 color_t corner{}; c.bitmapCanvas().decode(0,corner);require(corner.r==0 && corner.g==0 && corner.b==0);
 int covered=0;for(int y=0;y<32;++y)for(int x=0;x<32;++x){color_t p{};c.bitmapCanvas().decode(y*32+x,p);if(p.r==180)++covered;}
 require(covered>250 && covered<320);
 std::printf("BASELINE_OK micro-gl rgb=%u,%u,%u depth=%u covered=%d\n",center.r,center.g,center.b,unsigned(z(16,16)),covered);
}
