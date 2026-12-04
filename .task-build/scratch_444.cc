#include "xvc_enc_lib/xvcenc.h"
#include "xvc_dec_lib/xvcdec.h"
#include "xvc_common_lib/joint_chroma.h"
#include <cstring>
#include <cstdio>
#include <vector>
static void need(bool b,const char*m){if(!b){std::fprintf(stderr,"SCRATCH FAIL %s\n",m);std::exit(2);}}
int main(){
  const int W=64,H=64;
  const size_t frame=W*H*3; // 8-bit I444 compact
  const xvc_encoder_api* a=xvc_encoder_api_get();
  xvc_encoder_parameters* p=a->parameters_create();
  need(a->parameters_set_default(p)==XVC_ENC_OK,"default");
  p->width=W;p->height=H;p->input_bitdepth=8;p->internal_bitdepth=8;
  p->chroma_format=XVC_ENC_CHROMA_FORMAT_444;p->sub_gop_length=4;
  p->max_keypic_distance=64;p->num_ref_pics=2;p->threads=0;p->simd_mask=0;
  p->qp=32;p->speed_mode=2;p->leading_pictures=0;
  need(xvc_encoder_set_joint_chroma(p,1)==XVC_ENC_OK,"setter");
  need(a->parameters_check(p)==XVC_ENC_OK,"check 444");
  xvc_encoder* e=a->encoder_create(p);need(e!=0,"create");
  std::vector<std::vector<unsigned char>> nals;
  std::vector<std::vector<unsigned char>> rec;
  std::vector<unsigned char> in(frame);
  for(int t=0;t<5;t++){
    for(int pl=0;pl<3;pl++)for(int y=0;y<H;y++)for(int x=0;x<W;x++){
      int v=40+((x+3*t+2*y+pl*17)%48)*4;
      if(pl==1) v=128+(((x+2*t+y)%40)-20);
      if(pl==2) v=128+(((x-y+2*t+64)%40)-20);
      in[pl*W*H+y*W+x]=(unsigned char)(v<0?0:v>255?255:v);
    }
    xvc_enc_nal_unit* n=0;int cn=0;xvc_enc_pic_buffer pic={0,0};
    need(a->encoder_encode(e,in.data(),&n,&cn,&pic)==XVC_ENC_OK,"enc");
    for(int i=0;i<cn;i++)nals.emplace_back(n[i].bytes,n[i].bytes+n[i].size);
    if(pic.size){need(pic.size==frame,"rec size 444");rec.emplace_back(pic.pic,pic.pic+pic.size);}
  }
  for(int k=0;k<32;k++){xvc_enc_nal_unit* n=0;int cn=0;xvc_enc_pic_buffer pic={0,0};
    auto rc=a->encoder_flush(e,&n,&cn,&pic);need(rc==XVC_ENC_OK||rc==XVC_ENC_NO_MORE_OUTPUT,"flush");
    for(int i=0;i<cn;i++)nals.emplace_back(n[i].bytes,n[i].bytes+n[i].size);
    if(pic.size)rec.emplace_back(pic.pic,pic.pic+pic.size);
    if(rc==XVC_ENC_NO_MORE_OUTPUT)break;}
  need(rec.size()==5,"rec count");
  a->encoder_destroy(e);a->parameters_destroy(p);
  const xvc_decoder_api* d=xvc_decoder_api_get();
  xvc_decoder_parameters* dp=d->parameters_create();
  d->parameters_set_default(dp);
  dp->threads=0;dp->simd_mask=0;dp->output_bitdepth=8;dp->output_width=W;dp->output_height=H;
  dp->output_chroma_format=XVC_DEC_CHROMA_FORMAT_444;dp->dither=0;
  xvc_decoder* dec=d->decoder_create(dp);need(dec,"dec create");
  size_t cnt=0;
  auto drain=[&](){for(;;){xvc_decoded_picture pic{};auto rc=d->decoder_get_picture(dec,&pic);
    if(rc==XVC_DEC_NO_DECODED_PIC)break;need(rc==XVC_DEC_OK,"get pic");
    need(pic.stats.width==W&&pic.stats.height==H&&pic.stats.conforming,"stats");
    need(pic.size==frame,"dec size 444");
    need(cnt<rec.size()&&std::memcmp(pic.bytes,rec[cnt].data(),frame)==0,"pixels");
    cnt++;}};
  for(auto&nal:nals){need(d->decoder_decode_nal(dec,nal.data(),nal.size(),0)==XVC_DEC_OK,"decode");drain();}
  need(d->decoder_flush(dec)==XVC_DEC_OK,"dec flush");drain();
  need(cnt==5,"dec count");
  d->decoder_destroy(dec);d->parameters_destroy(dp);
  const auto&st=xvc::JointChromaGetStats();
  std::printf("SCRATCH_444_OK nals=%zu dec_joint=%llu dec_indep=%llu\n",nals.size(),
    (unsigned long long)st.decoder_modes[1],(unsigned long long)st.decoder_modes[0]);
  return 0;
}
