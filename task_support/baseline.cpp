#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>
#include "agg_path_storage.h"
#include "agg_conv_curve.h"
#include "agg_rasterizer_scanline_aa.h"
#include "agg_scanline_u.h"
#include "agg_renderer_scanline.h"
#include "agg_pixfmt_rgb.h"
int main(){
 const int w=48,h=32; std::vector<unsigned char> pixels(w*h*3,255);
 agg::rendering_buffer rb(pixels.data(),w,h,w*3); agg::pixfmt_rgb24 pf(rb);
 agg::renderer_base<agg::pixfmt_rgb24> ren(pf);
 agg::path_storage p;p.move_to(4,4);p.curve4(4,24,40,24,40,4);p.line_to(4,4);p.close_polygon();
 agg::conv_curve<agg::path_storage> c(p);c.approximation_scale(4);
 agg::rasterizer_scanline_aa<> ras;ras.add_path(c);agg::scanline_u8 sl;
 agg::render_scanlines_aa_solid(ras,sl,ren,agg::rgba8(0,0,0));
 unsigned dark=0,partial=0;for(size_t i=0;i<pixels.size();i+=3){dark+=pixels[i]<255;partial+=pixels[i]>0&&pixels[i]<255;}
 assert(dark>300&&partial>10);assert(pixels[(8*w+20)*3]==0);assert(pixels[(28*w+20)*3]==255);
 std::printf("BASELINE_AGG dark=%u partial=%u inside=0 outside=255\n",dark,partial);
 FILE*f=std::fopen(".task-build/baseline.ppm","wb");assert(f);std::fprintf(f,"P6\n%d %d\n255\n",w,h);assert(std::fwrite(pixels.data(),1,pixels.size(),f)==pixels.size());assert(std::fclose(f)==0);
}
