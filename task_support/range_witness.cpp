#include <new>
#include <cmath>
#include <cstdio>
#include <microgl/math/matrix_4x4.h>
#include <microgl/canvas.h>
#include <microgl/bitmaps/bitmap.h>
#include <microgl/pixel_coders/RGB888_PACKED_32.h>
#include <microgl/shaders/flat_color_shader.h>
#include <microgl/z_buffer.h>
using namespace microgl;
template<microgl::ints::uint8_t Opt> int run(const char*label,int n){
 using C=canvas<bitmap<coder::RGB888_PACKED_32>,Opt>;
 using S=shading::flat_color_shader<float,rgba_t<8,8,8,0>>;
 C c(n,n);z_buffer<16> z(n,n);c.clear({0,0,0,255});S s;s.color={180,20,40,255};s.matrix.identity();
 typename S::vertex_attributes a{},b{},d{};
 a.point={-.9f,-.9f,.5f};b.point={.9f,-.9f,.5f};d.point={0,.9f,.5f};
 c.template drawTriangle<blendmode::Normal,porterduff::None<>,false,true,true>(s,n,n,a,b,d,255,microtess::triangles::face_culling::none,&z);
 color_t p{};c.bitmapCanvas().decode(n/2,n/2,p);
 std::printf("%s n=%d center=%u,%u,%u depth=%u expected=49151\n",label,n,p.r,p.g,p.b,unsigned(z(n/2,n/2)));
 return p.r==180 && p.g==20 && p.b==40 && std::abs(int(z(n/2,n/2))-49151)<=3 ? 0 : 1;
}
int main(){int bad=0;bad+=run<CANVAS_OPT_32_BIT_FREE>("32free",32);bad+=run<CANVAS_OPT_32_BIT_FREE>("32free",640);bad+=run<CANVAS_OPT_32_BIT>("32guard",640);bad+=run<CANVAS_OPT_64_BIT>("64guard",640);if(bad)return 1;std::puts("RANGE_WITNESS_OK");}
