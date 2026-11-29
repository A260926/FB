#include <zimg.h>
#include <cassert>
#include <cstdint>
#include <cstdlib>
#include <cstdio>
#include <cstring>
static void *mem(size_t n) { void *p=nullptr; assert(!posix_memalign(&p,64,n?n:64)); return p; }
int main() {
 zimg_image_format a,b;
 zimg_image_format_default(&a,ZIMG_API_VERSION);
 a.width=32; a.height=12; a.pixel_type=ZIMG_PIXEL_BYTE;
 a.depth=8; a.color_family=ZIMG_COLOR_YUV; a.pixel_range=ZIMG_RANGE_FULL;
 a.subsample_w=0; a.subsample_h=0; b=a;
 zimg_graph_builder_params par; zimg_graph_builder_params_default(&par,ZIMG_API_VERSION);
 par.cpu_type=ZIMG_CPU_NONE; par.dither_type=ZIMG_DITHER_NONE;
 zimg_filter_graph *g=zimg_filter_graph_build(&a,&b,&par); assert(g);
 zimg_image_buffer_const in{}; zimg_image_buffer out{};
 in.version=out.version=ZIMG_API_VERSION;
 unsigned checks=0;
 for(int k=0;k<3;k++) {
  in.plane[k].data=mem(64*12); in.plane[k].stride=64; in.plane[k].mask=ZIMG_BUFFER_MAX;
  out.plane[k].data=mem(64*12); out.plane[k].stride=64; out.plane[k].mask=ZIMG_BUFFER_MAX;
  memset(out.plane[k].data,0xCC,64*12);
  for(int y=0;y<12;y++) for(int x=0;x<32;x++)
   ((uint8_t*)in.plane[k].data)[64*y+x]=(x*7+y*13+k*41)&255;
 }
 size_t n=0; assert(zimg_filter_graph_get_tmp_size(g,&n)==0); void *tmp=mem(n);
 assert(zimg_filter_graph_process(g,&in,&out,tmp,nullptr,nullptr,nullptr,nullptr)==0);
 for(int k=0;k<3;k++) for(int y=0;y<12;y++) for(int x=0;x<32;x++) {
   assert(((uint8_t*)out.plane[k].data)[64*y+x]==((uint8_t*)in.plane[k].data)[64*y+x]); ++checks;
 }
 zimg_filter_graph_free(g); free(tmp);
 // Real 444 -> 420 production graph, flat chroma must retain its level.
 b.subsample_w=b.subsample_h=1;
 g=zimg_filter_graph_build(&a,&b,&par); assert(g); assert(zimg_filter_graph_get_tmp_size(g,&n)==0); tmp=mem(n);
 for(int k=0;k<3;k++) memset((void*)in.plane[k].data,k==0?80:k==1?96:160,64*12);
 assert(zimg_filter_graph_process(g,&in,&out,tmp,nullptr,nullptr,nullptr,nullptr)==0);
 for(int k=0;k<3;k++) for(int y=0;y<(k?6:12);y++) for(int x=0;x<(k?16:32);x++) {
  assert(((uint8_t*)out.plane[k].data)[64*y+x]==(k==0?80:k==1?96:160)); ++checks;
 }
 printf("ZIMG_BASELINE identity_444=1152 flat_420=576 checks=%u PASS\n",checks); assert(checks==1728);
 zimg_filter_graph_free(g); free(tmp);
 for(int k=0;k<3;k++) {free((void*)in.plane[k].data);free(out.plane[k].data);}
}
