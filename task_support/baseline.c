#include "C/src/libatrac9.h"
#include "C/src/structures.h"
#include "task_support/fixture.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define REQUIRE(x) do{if(!(x)){fprintf(stderr,"baseline failure line=%d: %s\n",__LINE__,#x);return 1;}}while(0)
int main(void){
 unsigned char cfg[4],data[1024];short a[512],b[512],fresh[512];
 fixture_config(cfg,2,1);void *h=Atrac9GetHandle(),*k=Atrac9GetHandle(),*z=Atrac9GetHandle();
 REQUIRE(h&&k&&z);REQUIRE(!Atrac9InitDecoder(h,cfg));REQUIRE(!Atrac9InitDecoder(k,cfg));REQUIRE(!Atrac9InitDecoder(z,cfg));
 Atrac9CodecInfo info;REQUIRE(!Atrac9GetCodecInfo(h,&info));REQUIRE(info.channels==2&&info.frameSamples==64&&info.framesInSuperframe==2);
 uint64_t hash=1469598103934665603ULL;unsigned nonzero=0,different=0;size_t last=0;
 for(unsigned f=0;f<12;f++){
  size_t n=(f%2)?fixture_predictive_frame(data,2,f):fixture_frame(data,2,1,f);int used=-1,used2=-1;
  REQUIRE(!Atrac9Decode(h,data,a,&used));REQUIRE(!Atrac9Decode(k,data,b,&used2));
  REQUIRE((size_t)used==n&&used2==used);REQUIRE(!memcmp(a,b,128*sizeof(short)));
  REQUIRE(((Atrac9Handle*)h)->Frame.IndexInSuperframe==(int)((f+1)%2));
  if(f==1){int u=-1;fixture_frame(data,2,1,f);REQUIRE(!Atrac9Decode(z,data,fresh,&u));for(unsigned i=0;i<128;i++)different+=a[i]!=fresh[i];}
  for(unsigned i=0;i<128;i++){nonzero+=a[i]!=0;hash^=(uint16_t)a[i];hash*=1099511628211ULL;}last=n;
 }
 REQUIRE(nonzero>100);REQUIRE(different>0);
 Atrac9ReleaseHandle(k);Atrac9ReleaseHandle(z);k=Atrac9GetHandle();z=Atrac9GetHandle();REQUIRE(k&&z);
 REQUIRE(!Atrac9InitDecoder(k,cfg));fixture_frame(data,2,1,0);int u=0,v=0;
 REQUIRE(!Atrac9InitDecoder(z,cfg));REQUIRE(!Atrac9Decode(k,data,a,&u));REQUIRE(!Atrac9Decode(z,data,b,&v));REQUIRE(!memcmp(a,b,256));
 printf("ATRAC9_BASELINE_OK frames=12 channels=%d frame_samples=%d frame_bytes=%zu nonzero=%u overlap_differences=%u hash=%016llx\n",info.channels,info.frameSamples,last,nonzero,different,(unsigned long long)hash);
 size_t pn=fixture_predictive_frame(data,2,1);data[0]&=0x7f;void *gap=Atrac9GetHandle();REQUIRE(gap);REQUIRE(!Atrac9InitDecoder(gap,cfg));int gu=-1;int gr=Atrac9Decode(gap,data,b,&gu);REQUIRE(gr!=0);
 printf("ATRAC9_DEPENDENCY_GAP_OK reused_frame_bytes=%zu header_only_rebase_rejected=1 status=%08x\n",pn,(unsigned)gr);
 Atrac9ReleaseHandle(gap);Atrac9ReleaseHandle(h);Atrac9ReleaseHandle(k);Atrac9ReleaseHandle(z);return 0;
}
