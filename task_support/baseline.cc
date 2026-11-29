#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <cstring>
#include <vector>
#include <map>
#include <string>
#include "xvc_enc_lib/xvcenc.h"
#include "xvc_dec_lib/xvcdec.h"
#define CHECK(x) do { if(!(x)) { std::fprintf(stderr,"baseline:%d: %s\n",__LINE__,#x); std::exit(2); } } while(0)
int main(int argc, char **argv) {
  const auto *e=xvc_encoder_api_get(); const auto *d=xvc_decoder_api_get();
  auto *ep=e->parameters_create(); CHECK(ep); CHECK(e->parameters_set_default(ep)==XVC_ENC_OK);
  ep->width=32; ep->height=32; ep->input_bitdepth=8; ep->internal_bitdepth=8;
  ep->sub_gop_length=4; ep->max_keypic_distance=64; ep->threads=0; ep->simd_mask=0; ep->qp=27; ep->speed_mode=2;
  CHECK(e->parameters_check(ep)==XVC_ENC_OK); auto *enc=e->encoder_create(ep); CHECK(enc);
  auto *rec=e->picture_create(enc); CHECK(rec);
  std::vector<std::vector<uint8_t>> nals; std::map<unsigned,std::vector<uint8_t>> refs;
  std::vector<unsigned> order;
  auto take=[&](xvc_enc_nal_unit *out,int n){
    for(int j=0;j<n;++j) { CHECK(out[j].size>0); nals.emplace_back(out[j].bytes,out[j].bytes+out[j].size);
      if(out[j].stats.nal_unit_type<16) order.push_back(out[j].stats.poc);
    }
    if(rec->size) refs[unsigned(refs.size())]=std::vector<uint8_t>(rec->pic,rec->pic+rec->size);
  };
  std::vector<uint8_t> in(1536);
  for(int f=0;f<9;++f) {
    for(int y=0;y<32;++y) for(int x=0;x<32;++x) in[y*32+x]=uint8_t(24+((x+f*2)%24)*5+y*2);
    for(int i=1024;i<1536;++i) in[i]=uint8_t(80+(i%29)+f);
    xvc_enc_nal_unit *out=nullptr;int n=0; CHECK(e->encoder_encode(enc,in.data(),&out,&n,rec)==XVC_ENC_OK);take(out,n);
  }
  for(int k=0;k<20;++k) {xvc_enc_nal_unit *out=nullptr;int n=0;auto r=e->encoder_flush(enc,&out,&n,rec);take(out,n);if(r==XVC_ENC_NO_MORE_OUTPUT)break;CHECK(r==XVC_ENC_OK);CHECK(k<19);}
  CHECK(order.size()==9);CHECK(refs.size()==9);bool reordered=false;
  for(unsigned i=0;i<order.size();++i) reordered|=order[i]!=i;CHECK(reordered);
  auto *dp=d->parameters_create();CHECK(d->parameters_set_default(dp)==XVC_DEC_OK);dp->threads=0;dp->simd_mask=0;dp->output_bitdepth=8;
  auto *dec=d->decoder_create(dp);CHECK(dec);auto *pic=d->picture_create(dec);CHECK(pic);
  unsigned frames=0;uint64_t sum=0;
  auto drain=[&](){while(d->decoder_get_picture(dec,pic)==XVC_DEC_OK) {
    CHECK(pic->stats.poc==frames); CHECK(pic->stats.width==32 && pic->stats.height==32);CHECK(pic->stats.bitdepth==8);
    const auto &v=refs.at(pic->stats.poc);CHECK(v.size()==1536);size_t k=0;
    for(int c=0;c<3;++c){int w=c?16:32,h=c?16:32;for(int y=0;y<h;++y)for(int x=0;x<w;++x){auto a=uint8_t(pic->planes[c][y*pic->stride[c]+x]);CHECK(a==v[k++]);sum+=a;}}
    ++frames;
  }};
  for(const auto &n:nals){CHECK(d->decoder_decode_nal(dec,n.data(),n.size(),0)==XVC_DEC_OK);drain();}
  CHECK(d->decoder_flush(dec)==XVC_DEC_OK);drain();CHECK(frames==9);CHECK(sum>100000);int bad=-1;CHECK(d->decoder_check_conformance(dec,&bad)==XVC_DEC_OK);CHECK(bad==0);
  std::printf("XVC_BASELINE frames=%u nals=%zu reordered=%d checksum=%llu conforming=%d\n",frames,nals.size(),int(reordered),(unsigned long long)sum,bad);
  if(argc==2) {
    auto save=[&](const char *suffix,const std::vector<uint8_t> &v){std::string path=std::string(argv[1])+suffix;FILE *f=std::fopen(path.c_str(),"wb");CHECK(f);CHECK(std::fwrite(v.data(),1,v.size(),f)==v.size());CHECK(std::fclose(f)==0);};
    std::vector<uint8_t> stream, pixels;
    for(const auto &n:nals){uint32_t z=uint32_t(n.size());for(int k=0;k<4;++k)stream.push_back(uint8_t(z>>(8*k)));stream.insert(stream.end(),n.begin(),n.end());}
    for(const auto &r:refs)pixels.insert(pixels.end(),r.second.begin(),r.second.end());
    save(".nals",stream);save(".yuv",pixels);
  }
  d->picture_destroy(pic);d->decoder_destroy(dec);d->parameters_destroy(dp);e->picture_destroy(rec);e->encoder_destroy(enc);e->parameters_destroy(ep);
}
