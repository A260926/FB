#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>
#include "vorbis/vorbisenc.h"
#include "vorbis/vorbisfile.h"
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"baseline failed line=%d: %s\n",__LINE__,#x); exit(1); } } while(0)
static void page(FILE *f,ogg_page *p){CHECK(fwrite(p->header,1,(size_t)p->header_len,f)==(size_t)p->header_len);CHECK(fwrite(p->body,1,(size_t)p->body_len,f)==(size_t)p->body_len);}
int main(void){
  enum{N=12000}; FILE *f=tmpfile();CHECK(f);vorbis_info vi;vorbis_info_init(&vi);CHECK(!vorbis_encode_init_vbr(&vi,1,48000,0.3f));
  vorbis_comment vc;vorbis_comment_init(&vc);vorbis_comment_add_tag(&vc,"ENCODER","baseline");vorbis_dsp_state vd;CHECK(!vorbis_analysis_init(&vd,&vi));vorbis_block vb;CHECK(!vorbis_block_init(&vd,&vb));ogg_stream_state os;CHECK(!ogg_stream_init(&os,73));ogg_packet h[3];CHECK(!vorbis_analysis_headerout(&vd,&vc,h,h+1,h+2));for(int k=0;k<3;k++)CHECK(!ogg_stream_packetin(&os,h+k));ogg_page og;while(ogg_stream_flush(&os,&og))page(f,&og);
  float **buf=vorbis_analysis_buffer(&vd,N);CHECK(buf);for(int i=0;i<N;i++){double x=0.28*sin(i*0.071)+0.12*sin(i*i*0.000027);if((i/900)%2)x*=0.04;if(i%1400<12)x+=0.42;buf[0][i]=(float)x;}
  CHECK(!vorbis_analysis_wrote(&vd,N));CHECK(!vorbis_analysis_wrote(&vd,0));int packets=0;long lo=0,hi=0;ogg_packet op;
  while(vorbis_analysis_blockout(&vd,&vb)==1){CHECK(!vorbis_analysis(&vb,NULL));CHECK(!vorbis_bitrate_addblock(&vb));while(vorbis_bitrate_flushpacket(&vd,&op)){long bs=vorbis_packet_blocksize(&vi,&op);CHECK(bs>0);if(!lo||bs<lo)lo=bs;if(bs>hi)hi=bs;packets++;CHECK(!ogg_stream_packetin(&os,&op));while(ogg_stream_pageout(&os,&og))page(f,&og);}}
  while(ogg_stream_flush(&os,&og))page(f,&og);CHECK(packets>3&&hi>lo);CHECK(!fseek(f,0,SEEK_SET));
  OggVorbis_File vf;CHECK(!ov_open(f,&vf,NULL,0));CHECK(ov_pcm_total(&vf,-1)==N);float pcm[N];int have=0,link=0;float **p;long n;
  while((n=ov_read_float(&vf,&p,257,&link))>0){CHECK(have+n<=N);memcpy(pcm+have,p[0],(size_t)n*sizeof(float));have+=(int)n;}CHECK(n==0&&have==N);
  double energy=0;for(int i=0;i<N;i++){CHECK(isfinite(pcm[i]));energy+=pcm[i]*pcm[i];}CHECK(energy/N>0.001&&energy/N<0.2);CHECK(!ov_pcm_seek(&vf,4000));int got=0;while(got<257){n=ov_read_float(&vf,&p,257-got,&link);CHECK(n>0&&n<=257-got);for(int i=0;i<n;i++)CHECK(fabs(p[0][i]-pcm[4000+got+i])<0.00001);got+=(int)n;}n=got;
  printf("VORBIS_BASELINE_OK pcm=%d packets=%d block_min=%ld block_max=%ld seek_frames=%ld\n",have,packets,lo,hi,n);
  CHECK(!ov_clear(&vf));ogg_stream_clear(&os);vorbis_block_clear(&vb);vorbis_dsp_clear(&vd);vorbis_comment_clear(&vc);vorbis_info_clear(&vi);return 0;
}
