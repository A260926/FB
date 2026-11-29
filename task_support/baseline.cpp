#include "avilib.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
static void must(bool b){if(!b){std::fprintf(stderr,"baseline mismatch\n");std::exit(1);}}
int main(int argc,char **argv){
 must(argc==2);
 unsigned char a[12],b[12],pcm[4]={1,23,4,56},out[24]={}; for(int i=0;i<12;i++){a[i]=(unsigned char)(i+3);b[i]=(unsigned char)(99-i);}
 aviwriter_t *w=aviwriter_create();
 must(aviwriter_openDML(w,0)==1);
 must(aviwriter_set_video_props(w,0,2,2,0,12,25.0)==1);
 must(aviwriter_set_audio_props(w,1,1,1,8000,16000,16,2)==1);
 must(aviwriter_set_frame_count(w,0,4)==1);
 must(aviwriter_open(w,argv[1])==1);
 must(aviwriter_write_frame(w,0,a)==1);must(aviwriter_write_chunk(w,1,pcm,4)==1);
 must(aviwriter_write_frame(w,0,b)==1);must(aviwriter_write_chunk(w,1,pcm,4)==1);
 must(aviwriter_close(w)==1);aviwriter_destroy(w);
 avireader_t *r=avireader_create();must(avireader_open(r,argv[1])==1);
 uint32_t count=0;int32_t x=0,y=0;double rate=0;
 must(avireader_get_frame_count(r,0,&count)==1&&count==2);
 must(avireader_get_size(r,&x,&y)==1&&x==2&&y==2);
 must(avireader_get_vrate(r,&rate)==1&&std::fabs(rate-25.0)<0.001);
 must(avireader_read_frame(r,1,0,out)==12&&std::memcmp(out,b,12)==0);
 must(avireader_read_frame(r,0,0,out)==12&&std::memcmp(out,a,12)==0);
 uint32_t audio=0;must(avireader_get_frame_count(r,1,&audio)==1&&audio==2);
 must(avireader_read_frame(r,1,1,out)==4&&std::memcmp(out,pcm,4)==0);
 avireader_close(r);avireader_destroy(r);
 std::printf("AVILIB_BASELINE frames=%u size=%dx%d fps=%.3f video_bytes=24 audio_chunks=2 audio_bytes=8 reverse_read=ok\n",count,x,y,rate);
 return 0;
}
