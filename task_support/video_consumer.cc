#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <cstring>
#include <vector>
#include <map>
#include <string>
#include "xvc_common_lib/bilateral_refine.h"
#include "xvc_enc_lib/xvcenc.h"
#include "xvc_dec_lib/xvcdec.h"
#define CHECK(x) do { if(!(x)) { std::fprintf(stderr,"baseline:%d: %s\n",__LINE__,#x); std::exit(2); } } while(0)
int main(int argc, char **argv) {
  const auto *e=xvc_encoder_api_get(); const auto *d=xvc_decoder_api_get();
  auto *ep=e->parameters_create(); CHECK(ep); CHECK(e->parameters_set_default(ep)==XVC_ENC_OK);
  CHECK(ep->bilateral_refine==0);
  ep->width=64; ep->height=64; ep->input_bitdepth=8; ep->internal_bitdepth=8;
  ep->sub_gop_length=4; ep->max_keypic_distance=64; ep->threads=0; ep->simd_mask=0; ep->qp=27; ep->speed_mode=2;
  ep->bilateral_refine=-1;CHECK(e->parameters_check(ep)!=XVC_ENC_OK);
  ep->bilateral_refine=2;CHECK(e->parameters_check(ep)!=XVC_ENC_OK);
  ep->bilateral_refine=1;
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
  std::vector<uint8_t> in(6144);
  for(int f=0;f<9;++f) {
    for(int y=0;y<64;++y)for(int x=0;x<64;++x){int xx=(x+((y/16)%2?f*2:-f*2)+128)%64;in[y*64+x]=uint8_t(24+((xx*17+y*29+(xx*y)%37+((f+x/8)%3)*7)%208));}
    for(int i=4096;i<6144;++i)in[i]=uint8_t(64+(i*7+i/32+f*3)%128);
    xvc_enc_nal_unit *out=nullptr;int n=0; CHECK(e->encoder_encode(enc,in.data(),&out,&n,rec)==XVC_ENC_OK);take(out,n);
  }
  for(int k=0;k<20;++k) {xvc_enc_nal_unit *out=nullptr;int n=0;auto r=e->encoder_flush(enc,&out,&n,rec);take(out,n);if(r==XVC_ENC_NO_MORE_OUTPUT)break;CHECK(r==XVC_ENC_OK);CHECK(k<19);}
  CHECK(order.size()==9);CHECK(refs.size()==9);bool reordered=false;
  for(unsigned i=0;i<order.size();++i) reordered|=order[i]!=i;CHECK(reordered);
  auto *dp=d->parameters_create();CHECK(d->parameters_set_default(dp)==XVC_DEC_OK);dp->threads=0;dp->simd_mask=0;dp->output_bitdepth=8;
  auto *dec=d->decoder_create(dp);CHECK(dec);auto *pic=d->picture_create(dec);CHECK(pic);
  unsigned frames=0;uint64_t sum=0;std::vector<uint8_t> decoded;
  auto drain=[&](){while(d->decoder_get_picture(dec,pic)==XVC_DEC_OK) {
    CHECK(pic->stats.poc==frames); CHECK(pic->stats.width==64 && pic->stats.height==64);CHECK(pic->stats.bitdepth==8);
    const auto &v=refs.at(pic->stats.poc);CHECK(v.size()==6144);size_t k=0;
    for(int c=0;c<3;++c){int w=c?32:64,h=c?32:64;for(int y=0;y<h;++y)for(int x=0;x<w;++x){auto a=uint8_t(pic->planes[c][y*pic->stride[c]+x]);CHECK(a==v[k++]);sum+=a;decoded.push_back(a);}}
    ++frames;
  }};
  for(const auto &n:nals){CHECK(d->decoder_decode_nal(dec,n.data(),n.size(),0)==XVC_DEC_OK);drain();}
  CHECK(d->decoder_flush(dec)==XVC_DEC_OK);drain();CHECK(frames==9);CHECK(sum>100000);int bad=-1;CHECK(d->decoder_check_conformance(dec,&bad)==XVC_DEC_OK);CHECK(bad==0);
  xvc_bilateral_stats es={},ds={};
  CHECK(xvc_encoder_get_bilateral_stats(enc,&es)==0);CHECK(xvc_decoder_get_bilateral_stats(dec,&ds)==0);
  CHECK(es.eligible_blocks>0 && es.refined_blocks>0 && es.nonzero_offsets>0 && es.residual_blocks>0 && es.base_mv_changes==0);
  CHECK(ds.eligible_blocks==es.eligible_blocks && ds.refined_blocks==es.refined_blocks && ds.nonzero_offsets==es.nonzero_offsets && ds.residual_blocks==es.residual_blocks && ds.base_mv_changes==0);
  std::printf("REFINE_STATS eligible=%llu refined=%llu nonzero=%llu residual=%llu base_changes=%llu\n",(unsigned long long)es.eligible_blocks,(unsigned long long)es.refined_blocks,(unsigned long long)es.nonzero_offsets,(unsigned long long)es.residual_blocks,(unsigned long long)es.base_mv_changes);
  CHECK(nals[0].size()>=8);unsigned major=(unsigned(nals[0][4])<<8)|nals[0][5];CHECK(major>2);
  std::printf("FIXED_REFINE_VIDEO frames=%u nals=%zu reordered=%d checksum=%llu conforming=%d\n",frames,nals.size(),int(reordered),(unsigned long long)sum,bad);
  if(argc==2) {
    auto save=[&](const char *suffix,const std::vector<uint8_t> &v){std::string path=std::string(argv[1])+suffix;FILE *f=std::fopen(path.c_str(),"wb");CHECK(f);CHECK(std::fwrite(v.data(),1,v.size(),f)==v.size());CHECK(std::fclose(f)==0);};
    std::vector<uint8_t> stream, pixels;
    for(const auto &n:nals){uint32_t z=uint32_t(n.size());for(int k=0;k<4;++k)stream.push_back(uint8_t(z>>(8*k)));stream.insert(stream.end(),n.begin(),n.end());}
    for(const auto &r:refs)pixels.insert(pixels.end(),r.second.begin(),r.second.end());
    save(".nals",stream);save(".recon.yuv",pixels);save(".decoded.yuv",decoded);
  }
  CHECK(argc==2);std::puts("FIXED_REFINE_VIDEO_COMPLETE");
  d->picture_destroy(pic);d->decoder_destroy(dec);d->parameters_destroy(dp);e->picture_destroy(rec);e->encoder_destroy(enc);e->parameters_destroy(ep);
}
