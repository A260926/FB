#include "xvc_enc_lib/xvcenc.h"
#include "xvc_dec_lib/xvcdec.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include <fstream>
#include <algorithm>
#ifdef TASK_JOINT
#include "xvc_common_lib/joint_chroma.h"
#endif
static void need(bool b, const char *m) { if(!b){std::fprintf(stderr,"smoke: %s\n",m);std::exit(2);} }
struct Result { std::vector<std::vector<unsigned char> > nals, rec; };
static Result encode(bool joint) {
  const xvc_encoder_api *a=xvc_encoder_api_get();
  xvc_encoder_parameters *p=a->parameters_create(); need(p!=NULL,"parameters");
  need(a->parameters_set_default(p)==XVC_ENC_OK,"defaults");
  p->width=64;p->height=64;p->input_bitdepth=8;p->internal_bitdepth=8;
  p->chroma_format=XVC_ENC_CHROMA_FORMAT_420;p->sub_gop_length=4;
  p->max_keypic_distance=64;p->num_ref_pics=2;p->threads=0;p->simd_mask=0;
  p->qp=32;p->speed_mode=2;p->leading_pictures=0;
#ifdef TASK_JOINT
  need(xvc_encoder_set_joint_chroma(NULL,1)==XVC_ENC_INVALID_ARGUMENT,"null setter");
  need(xvc_encoder_set_joint_chroma(p,joint?1:0)==XVC_ENC_OK,"enable tool");
  need(xvc_encoder_set_joint_chroma(p,2)==XVC_ENC_INVALID_ARGUMENT,"invalid setter");
#else
  need(!joint,"baseline mode");
#endif
  need(a->parameters_check(p)==XVC_ENC_OK,"parameters check");
  xvc_encoder *e=a->encoder_create(p);need(e!=NULL,"encoder create");
  Result r; std::vector<unsigned char> in(64*64*3/2);
  auto collect=[&](xvc_enc_nal_unit *n,int count,const xvc_enc_pic_buffer &pic) {
    for(int i=0;i<count;i++){need(n[i].size>0,"empty nal");r.nals.push_back(std::vector<unsigned char>(n[i].bytes,n[i].bytes+n[i].size));}
    if(pic.size) {need(pic.size==in.size(),"encoder rec size");r.rec.push_back(std::vector<unsigned char>(pic.pic,pic.pic+pic.size));}
  };
  for(int t=0;t<5;t++) {
    for(int y=0;y<64;y++)for(int x=0;x<64;x++)in[y*64+x]=static_cast<unsigned char>(32+((x+3*t+2*y)%48)*4);
    for(int y=0;y<32;y++)for(int x=0;x<32;x++) {
      int v=40+((x+2*y+t)%40)*4;
      in[4096+y*32+x]=static_cast<unsigned char>(v);
      in[5120+y*32+x]=static_cast<unsigned char>(std::min(255,v+((x+y)%3)-1));
    }
    xvc_enc_nal_unit *n=NULL;int count=0;xvc_enc_pic_buffer pic={NULL,0};
    need(a->encoder_encode(e,in.data(),&n,&count,&pic)==XVC_ENC_OK,"encode");collect(n,count,pic);
  }
  bool done=false;
  for(int k=0;k<32;k++) {
    xvc_enc_nal_unit *n=NULL;int count=0;xvc_enc_pic_buffer pic={NULL,0};
    xvc_enc_return_code c=a->encoder_flush(e,&n,&count,&pic);
    need(c==XVC_ENC_OK||c==XVC_ENC_NO_MORE_OUTPUT,"flush status");collect(n,count,pic);
    if(c==XVC_ENC_NO_MORE_OUTPUT){done=true;break;}
  }
  need(done&&r.rec.size()==5&&r.nals.size()>=6,"encoder counts");
  a->encoder_destroy(e);a->parameters_destroy(p);return r;
}
static void decode(const Result &r) {
  const xvc_decoder_api *a=xvc_decoder_api_get();xvc_decoder_parameters *p=a->parameters_create();
  need(a->parameters_set_default(p)==XVC_DEC_OK,"decoder defaults");
  p->threads=0;p->simd_mask=0;p->output_bitdepth=8;p->output_width=64;p->output_height=64;
  p->output_chroma_format=XVC_DEC_CHROMA_FORMAT_420;p->dither=0;
  xvc_decoder *d=a->decoder_create(p);need(d!=NULL,"decoder create");
  size_t count=0;
  auto drain=[&]() {
    for(;;){xvc_decoded_picture pic={};xvc_dec_return_code c=a->decoder_get_picture(d,&pic);
      if(c==XVC_DEC_NO_DECODED_PIC)break;need(c==XVC_DEC_OK,"get picture");
      need(count<r.rec.size()&&pic.size==r.rec[count].size(),"decoded count/size");
      need(pic.stats.width==64&&pic.stats.height==64&&pic.stats.conforming,"decoded format/checksum");
      need(std::memcmp(pic.bytes,r.rec[count].data(),pic.size)==0,"encoder decoder pixels");count++;
    }
  };
  for(size_t i=0;i<r.nals.size();i++){need(a->decoder_decode_nal(d,r.nals[i].data(),r.nals[i].size(),0)==XVC_DEC_OK,"decode nal");drain();}
  need(a->decoder_flush(d)==XVC_DEC_OK,"decoder flush");drain();need(count==5,"decoded five pictures");
  size_t nonzero=0;for(auto &frame:r.rec)for(auto b:frame)nonzero+=(b!=0);need(nonzero>20000,"nonzero reconstructed samples");
  std::printf("XVC_CODEC_OK frames=%zu nals=%zu nonzero=%zu\n",count,r.nals.size(),nonzero);
  a->decoder_destroy(d);a->parameters_destroy(p);
}
int main(int argc,char **argv){need(argc==2,"output prefix");
#ifdef TASK_JOINT
  int a,b,u,v; xvc::JointChromaForward(-5,2,&a,&b); need(a==-7&&b==-2,"forward negative floor"); xvc::JointChromaInverse(a,b,&u,&v); need(u==-5&&v==2,"inverse pair");
  Result old=encode(false);decode(old);Result r=encode(true);decode(r);
  need(old.nals!=r.nals,"new syntax must change actual stream");
#else
  Result r=encode(false);decode(r);
#endif
  std::ofstream bit(std::string(argv[1])+".bin",std::ios::binary),raw(std::string(argv[1])+".yuv",std::ios::binary);
  for(auto &n:r.nals){uint32_t len=static_cast<uint32_t>(n.size());bit.write(reinterpret_cast<const char*>(&len),sizeof(len));bit.write(reinterpret_cast<const char*>(n.data()),n.size());}
  for(auto &f:r.rec)raw.write(reinterpret_cast<const char*>(f.data()),f.size());
  need(bit.good()&&raw.good(),"artifact writes");
#ifdef TASK_JOINT
  std::puts("JOINT_PUBLIC_CONSUMER_COMPLETE");
#endif
}
