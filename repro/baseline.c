#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "theora/theoraenc.h"
#include "theora/theoradec.h"
int main(void) {
 th_info info, di; th_comment comment, dc; th_setup_info *setup=NULL;
 th_enc_ctx *enc; th_dec_ctx *dec=NULL; ogg_packet p;
 th_ycbcr_buffer in,out; unsigned char y[4096],cb[1024],cr[1024];
 uint64_t sum=0; int headers=0, frames=0, inter=0;
 th_info_init(&info); th_info_init(&di); th_comment_init(&comment); th_comment_init(&dc);
 info.frame_width=info.pic_width=64; info.frame_height=info.pic_height=64;
 info.fps_numerator=25;info.fps_denominator=1;info.aspect_numerator=info.aspect_denominator=1;
 info.pixel_fmt=TH_PF_420; info.quality=32;info.keyframe_granule_shift=6;
 enc=th_encode_alloc(&info);assert(enc);
 while(th_encode_flushheader(enc,&comment,&p)>0){assert(th_decode_headerin(&di,&dc,&setup,&p)>0);headers++;}
 assert(headers==3);
 assert(th_encode_ctl(enc,TH_ENCCTL_SET_HUFFMAN_CODES,(void*)TH_VP31_HUFF_CODES,sizeof(th_huff_code)*TH_NHUFFMAN_TABLES*TH_NDCT_TOKENS)==TH_EINVAL);
 dec=th_decode_alloc(&di,setup);assert(dec);th_setup_free(setup);
 int pp=0;assert(th_decode_ctl(dec,TH_DECCTL_SET_PPLEVEL,&pp,sizeof(pp))==0);
 in[0]=(th_img_plane){64,64,64,y};in[1]=(th_img_plane){32,32,32,cb};in[2]=(th_img_plane){32,32,32,cr};
 for(int f=0;f<8;f++){
  for(int i=0;i<4096;i++)y[i]=(unsigned char)(40+((i%64)/8+(i/64)/8)*10+((i%64+f*2)%19)*2);
  memset(cb,90+f,1024);memset(cr,160-f,1024);
  assert(th_encode_ycbcr_in(enc,in)==0);
  while(th_encode_packetout(enc,f==7,&p)>0){
   inter+=!th_packet_iskeyframe(&p);assert(th_decode_packetin(dec,&p,NULL)>=0);assert(th_decode_ycbcr_out(dec,out)==0);
   for(int plane=0;plane<3;plane++)for(int r=0;r<out[plane].height;r++)for(int c=0;c<out[plane].width;c++)sum+=out[plane].data[r*out[plane].stride+c];
   frames++;
  }
 }
 assert(frames==8&&inter>0&&sum==6246808);
 printf("THEORA_BASELINE headers=%d frames=%d inter=%d pixel_sum=%llu locked_huffman=1\n",headers,frames,inter,(unsigned long long)sum);
 th_decode_free(dec);th_encode_free(enc);th_info_clear(&info);th_info_clear(&di);th_comment_clear(&comment);th_comment_clear(&dc);return 0;
}
