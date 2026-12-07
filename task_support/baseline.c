#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "vpx/vpx_encoder.h"
#include "vpx/vpx_decoder.h"
#include "vpx/vp8cx.h"
#include "vpx/vp8dx.h"
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"baseline failed line=%d: %s\n",__LINE__,#x); exit(1); } } while(0)
static void fill(vpx_image_t *im,int k) {
  for(int p=0;p<3;p++) for(int y=0;y<(p?24:48);y++) for(int x=0;x<(p?32:64);x++)
    im->planes[p][y*im->stride[p]+x]=(unsigned char)((17*x+11*y+29*p+67*k)&255);
}
static void compare(vpx_image_t *a,vpx_image_t *b) {
  CHECK(a && b && a->d_w==64 && a->d_h==48);
  for(int p=0;p<3;p++) for(int y=0;y<(p?24:48);y++) CHECK(!memcmp(a->planes[p]+a->stride[p]*y,b->planes[p]+b->stride[p]*y,p?32:64));
}
int main(void) {
  vpx_codec_ctx_t enc={0},dec={0}; vpx_codec_enc_cfg_t cfg;
  CHECK(vpx_codec_enc_config_default(vpx_codec_vp9_cx(),&cfg,0)==VPX_CODEC_OK);
  cfg.g_w=64;cfg.g_h=48;cfg.g_timebase.num=1;cfg.g_timebase.den=30;cfg.g_threads=1;cfg.g_lag_in_frames=0;cfg.kf_mode=VPX_KF_DISABLED;
  CHECK(vpx_codec_enc_init(&enc,vpx_codec_vp9_cx(),&cfg,0)==VPX_CODEC_OK);
  CHECK(vpx_codec_control(&enc,VP9E_SET_LOSSLESS,1)==VPX_CODEC_OK);
  vpx_codec_dec_cfg_t dc={0}; dc.threads=1;
  CHECK(vpx_codec_dec_init(&dec,vpx_codec_vp9_dx(),&dc,0)==VPX_CODEC_OK);
  vpx_image_t *im=vpx_img_alloc(NULL,VPX_IMG_FMT_I420,64,48,1); CHECK(im);
  unsigned char *packets[2]={0};size_t sizes[2]={0};
  for(int k=0;k<2;k++) {
    fill(im,k);CHECK(vpx_codec_encode(&enc,im,k,1,VPX_EFLAG_FORCE_KF,VPX_DL_REALTIME)==VPX_CODEC_OK);
    vpx_codec_iter_t ci=NULL;const vpx_codec_cx_pkt_t *pkt;
    while((pkt=vpx_codec_get_cx_data(&enc,&ci))) if(pkt->kind==VPX_CODEC_CX_FRAME_PKT) { CHECK(!packets[k]); sizes[k]=pkt->data.frame.sz;packets[k]=malloc(sizes[k]);CHECK(packets[k]);memcpy(packets[k],pkt->data.frame.buf,sizes[k]); }
    CHECK(packets[k]);CHECK(vpx_codec_decode(&dec,packets[k],(unsigned)sizes[k],NULL,0)==VPX_CODEC_OK);
    vpx_codec_iter_t it=NULL;vpx_image_t *out=vpx_codec_get_frame(&dec,&it);compare(out,im);CHECK(!vpx_codec_get_frame(&dec,&it));
  }
  unsigned char ref=0x88;CHECK(vpx_codec_decode(&dec,&ref,1,NULL,0)==VPX_CODEC_OK);vpx_codec_iter_t it=NULL;compare(vpx_codec_get_frame(&dec,&it),im);CHECK(!vpx_codec_get_frame(&dec,&it));
  size_t total=sizes[0]+sizes[1]+10;unsigned char *batch=malloc(total);CHECK(batch);memcpy(batch,packets[0],sizes[0]);memcpy(batch+sizes[0],packets[1],sizes[1]);size_t at=sizes[0]+sizes[1];batch[at++]=0xd9;
  for(int k=0;k<2;k++) for(int b=0;b<4;b++)batch[at++]=(unsigned char)(sizes[k]>>(8*b));batch[at++]=0xd9;CHECK(at==total);
  CHECK(vpx_codec_decode(&dec,batch,(unsigned)total,NULL,0)==VPX_CODEC_OK);it=NULL;compare(vpx_codec_get_frame(&dec,&it),im);CHECK(!vpx_codec_get_frame(&dec,&it));
  puts("VP9_BASELINE_OK width=64 height=48 lossless=1 sequential=2 batch_visible=1 repeated_reference=1");
  free(batch);free(packets[0]);free(packets[1]);vpx_img_free(im);CHECK(vpx_codec_destroy(&dec)==VPX_CODEC_OK);CHECK(vpx_codec_destroy(&enc)==VPX_CODEC_OK);return 0;
}
