#define PDMP3_HEADER_ONLY
#include "pdmp3.c"
#include "frame_fixture.h"
#include <stdio.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"BASELINE_FAIL %d %s\n",__LINE__,#x);return 1;} } while(0)
int main(void) {
 unsigned char input[5000],pcm[4608];size_t n=0,done=0;long energy=0,rate=0;int channels=0,enc=0;
 for(unsigned i=0;i<9;i++)n+=fixture_frame(input+n,0,2,i&1,i%3==0,i);
 pdmp3_handle *d=pdmp3_new(NULL,NULL);CHECK(d);CHECK(pdmp3_open_feed(d)==PDMP3_OK);
 CHECK(pdmp3_feed(d,input,n)==PDMP3_OK);
 for(unsigned k=0;k<2;k++) {int rc=pdmp3_read(d,pcm,sizeof(pcm),&done);CHECK(rc==PDMP3_OK||rc==PDMP3_NEW_FORMAT);CHECK(done==sizeof(pcm));
  for(size_t i=0;i<done;i+=2){int16_t v;memcpy(&v,pcm+i,2);energy+=v<0?-(long)v:v;}}
 CHECK(pdmp3_getformat(d,&rate,&channels,&enc)==PDMP3_OK);CHECK(rate==44100&&channels==2&&enc==PDMP3_ENC_SIGNED_16);CHECK(energy>1000);
 printf("PDMP3_PRODUCTION frames=2304 channels=%d rate=%ld abs_sum=%ld\n",channels,rate,energy);pdmp3_delete(d);
 puts("PDMP3_BASELINE_OK nonzero=1 physical_frames=2");return 0;
}
