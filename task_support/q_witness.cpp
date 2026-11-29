#include <new>
#include <cstdio>
#include <microgl/math/non_std_q_math.h>
#define MICROGL_AVOID_BUILTIN_MATH
#include <microgl/canvas.h>
#include <microgl/bitmaps/bitmap.h>
#include <microgl/pixel_coders/RGB888_PACKED_32.h>
#include <microgl/shaders/color_shader.h>
#include <microgl/z_buffer.h>
int main(){using namespace microgl;using S=shading::color_shader<Q<12>,rgba_t<8,8,8,0>>;canvas<bitmap<coder::RGB888_PACKED_32>> c(32,32);z_buffer<16> z(32,32);c.clear({0,0,0,255});S s;s.matrix.identity();S::vertex_attributes a{},b{},d{};a.point={Q<12>(-.75f),Q<12>(-.75f),Q<12>(0.5f)};b.point={Q<12>(.75f),Q<12>(-.75f),Q<12>(.5f)};d.point={Q<12>(0),Q<12>(.75f),Q<12>(.5f)};a.color=b.color=d.color={180,20,40,255};c.drawTriangle<blendmode::Normal,porterduff::None<>,false,true,true>(s,32,32,a,b,d,255,microtess::triangles::face_culling::none,&z);color_t p{};c.bitmapCanvas().decode(16,16,p);std::printf("Q12 center=%u,%u,%u expected=180,20,40 depth=%u\n",p.r,p.g,p.b,unsigned(z(16,16)));return p.r==180&&p.g==20&&p.b==40?0:1;}
