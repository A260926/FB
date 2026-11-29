#include "neaacdec.h"
#include "aac_fixture.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define MUST(x) do { if(!(x)) {fprintf(stderr,"BASELINE_FAIL line=%d %s\n",__LINE__,#x);return 1;} } while(0)
static NeAACDecHandle open_mono(void) {
  NeAACDecHandle h=NeAACDecOpen(); unsigned char asc[]={0x12,0x08};
  unsigned long rate=0; unsigned char channels=0;
  if(!h) return NULL;
  NeAACDecConfigurationPtr c=NeAACDecGetCurrentConfiguration(h); c->outputFormat=FAAD_FMT_FLOAT;
  if(!NeAACDecSetConfiguration(h,c)||NeAACDecInit2(h,asc,2,&rate,&channels)||rate!=44100||channels!=1) {NeAACDecClose(h);return NULL;}
  return h;
}
int main(void) {
  unsigned char data[128]; float external[1024]; double energy=0;
  NeAACDecHandle a=open_mono(), b=open_mono(); MUST(a&&b);
  unsigned long total=0;
  for(unsigned f=0;f<8;f++) {
    size_t n=fixture_mono(data,176+4*(f%3)); NeAACDecFrameInfo ia,ib;
    float *pa=NeAACDecDecode(a,&ia,data,n); void *out=external;
    float *pb=NeAACDecDecode2(b,&ib,data,n,&out,sizeof(external));
    MUST(!ia.error&&!ib.error&&pa&&pb); MUST(ia.channels==1&&ia.samplerate==44100);
    MUST(ia.bytesconsumed==n&&ib.bytesconsumed==n); MUST(ia.samples==ib.samples);
    MUST(ia.samples==(f?1024:0));
    for(unsigned long i=0;i<ia.samples;i++) {MUST(isfinite(pa[i])&&pa[i]==pb[i]); energy+=(double)pa[i]*pa[i];}
    total+=ia.samples;
  }
  printf("AAC_ENERGY %.9g\n",energy); MUST(total==7168&&isfinite(energy)&&energy>0.0001);
  printf("AAC_BASELINE frames=8 samples=%lu nonzero=1 decode2_equal=1\n",total);
  NeAACDecClose(a); NeAACDecClose(b);
  a=open_mono(); MUST(a); NeAACDecFrameInfo info;
  size_t n=fixture_cce(data); (void)NeAACDecDecode(a,&info,data,n);
  printf("CCE_EXISTING error=%u samples=%lu\n",info.error,info.samples);
  /* Observation only: a completed implementation may turn this into success. */
  NeAACDecClose(a); return 0;
}
