#include "api/zimg_video.hpp"
#include <cassert>
#include <cmath>
#include <cstdlib>
#include <cstdio>
int main(){
 zimg_image_format src,dst;zimg_image_format_default(&src,ZIMG_API_VERSION);src.width=32;src.height=16;src.pixel_type=ZIMG_PIXEL_FLOAT;src.color_family=ZIMG_COLOR_RGB;src.matrix_coefficients=ZIMG_MATRIX_RGB;src.transfer_characteristics=ZIMG_TRANSFER_ST2084;src.color_primaries=ZIMG_PRIMARIES_BT2020;dst=src;dst.transfer_characteristics=ZIMG_TRANSFER_LINEAR;dst.color_primaries=ZIMG_PRIMARIES_BT709;
 zimg_video::Tonemap ctx(src,dst,100.0);zimg_image_buffer_const ib{};zimg_image_buffer ob{};ib.version=ob.version=ZIMG_API_VERSION;float *a[3],*b[3];
 for(int p=0;p<3;p++){assert(posix_memalign((void**)&a[p],64,32*16*4)==0);assert(posix_memalign((void**)&b[p],64,32*16*4)==0);for(int i=0;i<32*16;i++){a[p][i]=0;b[p][i]=-9;}ib.plane[p]={a[p],128,ZIMG_BUFFER_MAX};ob.plane[p]={b[p],128,ZIMG_BUFFER_MAX};}
 ctx.process(ib,ob,0.0,true);for(int p=0;p<3;p++)for(int i=0;i<512;i++)assert(std::isfinite(b[p][i]) && std::fabs(b[p][i])<1e-6);
 assert(ctx.input_buffering()>0 && ctx.output_buffering()>0);ctx.reset();for(int p=0;p<3;p++){free(a[p]);free(b[p]);}puts("VIDEO_API_PROBE black=PASS");
}
