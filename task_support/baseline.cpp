#include "api/zimg.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
int main(){
 const unsigned w=32,h=16; zimg_image_format src{},dst{};
 zimg_image_format_default(&src,ZIMG_API_VERSION); src.width=w;src.height=h;
 src.pixel_type=ZIMG_PIXEL_FLOAT;src.color_family=ZIMG_COLOR_RGB;src.matrix_coefficients=ZIMG_MATRIX_RGB;
 src.color_primaries=ZIMG_PRIMARIES_BT2020;src.transfer_characteristics=ZIMG_TRANSFER_ST2084;
 dst=src;dst.transfer_characteristics=ZIMG_TRANSFER_LINEAR;
 zimg_graph_builder_params par;zimg_graph_builder_params_default(&par,ZIMG_API_VERSION);par.cpu_type=ZIMG_CPU_NONE;par.nominal_peak_luminance=100;
 auto *g=zimg_filter_graph_build(&src,&dst,&par);if(!g){char e[1024];zimg_get_last_error(e,1024);puts(e);return 2;}
 float *in[3],*out[3];zimg_image_buffer_const ib{};zimg_image_buffer ob{};ib.version=ob.version=ZIMG_API_VERSION;
 for(int p=0;p<3;p++){assert(posix_memalign((void**)&in[p],64,w*h*4)==0);assert(posix_memalign((void**)&out[p],64,w*h*4)==0);for(unsigned i=0;i<w*h;i++)in[p][i]=i%w<16?0.50807842f:0.7518271f;ib.plane[p]={in[p],w*4,ZIMG_BUFFER_MAX};ob.plane[p]={out[p],w*4,ZIMG_BUFFER_MAX};}
 size_t sz;assert(zimg_filter_graph_get_tmp_size(g,&sz)==0);void *tmp;assert(posix_memalign(&tmp,64,sz?sz:64)==0);
 assert(zimg_filter_graph_process(g,&ib,&ob,tmp,nullptr,nullptr,nullptr,nullptr)==0);
 for(int p=0;p<3;p++){assert(std::fabs(out[p][0]-1.f)<0.002);assert(std::fabs(out[p][20]-10.f)<0.02);}
 printf("PQ_LINEAR normal=%.6f highlight=%.6f pixels=%u\n",out[0][0],out[0][20],w*h);puts("BASELINE_COMPLETE hdr_range_preserved=1");
 for(int p=0;p<3;p++){free(in[p]);free(out[p]);}free(tmp);zimg_filter_graph_free(g);
}
