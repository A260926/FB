#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <vector>
#include "xvc_dec_lib/xvcdec.h"
#define C(x) do{if(!(x)){std::fprintf(stderr,"LEGACY_FAIL %d %s\n",__LINE__,#x);return 2;}}while(0)
int main(){
  FILE *f=std::fopen("task_support/legacy.nals","rb"),*r=std::fopen("task_support/legacy.yuv","rb");C(f&&r);
  const auto*d=xvc_decoder_api_get();auto*p=d->parameters_create();C(d->parameters_set_default(p)==XVC_DEC_OK);p->threads=0;p->simd_mask=0;p->output_bitdepth=8;
  auto*dec=d->decoder_create(p);C(dec);auto*pic=d->picture_create(dec);C(pic);unsigned frames=0;bool ok=true;
  auto drain=[&](){while(d->decoder_get_picture(dec,pic)==XVC_DEC_OK){if(pic->stats.poc!=frames || pic->stats.width!=32 || pic->stats.height!=32)ok=false;
    for(int c=0;c<3;++c)for(int y=0;y<(c?16:32);++y)for(int x=0;x<(c?16:32);++x)if(std::fgetc(r)!=uint8_t(pic->planes[c][y*pic->stride[c]+x]))ok=false;++frames;}};
  while(true){int a=std::fgetc(f);if(a==EOF)break;uint32_t n=unsigned(a);for(int k=1;k<4;++k){int b=std::fgetc(f);C(b!=EOF);n|=uint32_t(b)<<(8*k);}C(n>0&&n<1000000);std::vector<uint8_t>v(n);C(std::fread(v.data(),1,n,f)==n);C(d->decoder_decode_nal(dec,v.data(),n,0)==XVC_DEC_OK);drain();}
  C(d->decoder_flush(dec)==XVC_DEC_OK);drain();C(ok&&frames==9&&std::fgetc(r)==EOF);int bad=-1;C(d->decoder_check_conformance(dec,&bad)==XVC_DEC_OK&&bad==0);
  d->picture_destroy(pic);d->decoder_destroy(dec);d->parameters_destroy(p);std::fclose(f);std::fclose(r);std::puts("FIXED_LEGACY_DECODE_COMPLETE");return 0;
}
