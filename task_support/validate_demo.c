#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <inttypes.h>
#include "bcg729/decoder.h"
#include "lsf_reference.h"
#define HEADER "frame,L0,L1,L2,L3,cost,leaf_evaluations,pruned_candidates,bound_nodes\n"
#define NEED(c,label) do{if(!(c)){fprintf(stderr,"LSF_DEMO_FAIL %s frame=%u\n",label,n);return 1;}}while(0)
/* Reject signs, whitespace, integer overflow, extra columns and trailing text. */
static int parse_row(const char*s,uint64_t v[9]){
 for(int i=0;i<9;i++){
  if(*s<'0'||*s>'9')return 0;v[i]=0;
  do{unsigned d=(unsigned)(*s-'0');if(v[i]>(UINT64_MAX-d)/10)return 0;v[i]=v[i]*10+d;s++;}while(*s>='0'&&*s<='9');
  if(*s++!=(i==8?'\n':','))return 0;
 }
 return !*s;
}
static FILE*open_suffix(const char*p,const char*s){char name[1024];if(snprintf(name,sizeof name,"%s.%s",p,s)>=(int)sizeof name)return NULL;return fopen(name,"rb");}
int main(int argc,char**argv){
 unsigned n=0;const char*prefix=argc>1?argv[1]:".task-build/demo";
 const char*reference=argc>2?argv[2]:".task-build/reference";
 FILE*b=open_suffix(prefix,"g729"),*pcm=open_suffix(prefix,"pcm"),*csv=open_suffix(prefix,"csv");
 FILE*rb=open_suffix(reference,"g729"),*rp=open_suffix(reference,"pcm"),*rc=open_suffix(reference,"csv");
 NEED(b&&pcm&&csv&&rb&&rp&&rc,"open-files");
 char line[256],expected[256];NEED(fgets(line,sizeof line,csv)&&!strcmp(line,HEADER),"header");
 NEED(fgets(expected,sizeof expected,rc)&&!strcmp(expected,HEADER),"reference-header");
 bcg729DecoderChannelContextStruct*d=initBcg729DecoderChannel();NEED(d,"decoder");unsigned pruned_frames=0;
 for(n=0;n<16;n++){
  uint64_t v[9],rv[9];
  NEED(fgets(line,sizeof line,csv)&&parse_row(line,v),"row-syntax");
  NEED(v[0]==n&&v[1]<2&&v[2]<128&&v[3]<32&&v[4]<32&&v[6]>0&&v[6]<=262144&&v[7]<=262144&&v[6]+v[7]==262144&&(!v[7]||v[8]),"row-values");
  NEED(fgets(expected,sizeof expected,rc)&&parse_row(expected,rv),"reference-row");
  for(int j=0;j<6;j++)NEED(v[j]==rv[j],"source-statistics");
  uint8_t bits[10],refbits[10];uint16_t p[4];int16_t out[80];
  NEED(fread(bits,1,10,b)==10&&fread(refbits,1,10,rb)==10,"stream-length");
  task_lsf_parameters(bits,p);for(int j=0;j<4;j++)NEED(p[j]==v[j+1],"bitstream-parameters");
  NEED(!memcmp(bits,refbits,10),"source-bitstream");
  bcg729Decoder(d,bits,10,0,0,0,out);
  for(int j=0;j<80;j++){
   int lo=fgetc(pcm),hi=fgetc(pcm),rlo=fgetc(rp),rhi=fgetc(rp);
   NEED(lo!=EOF&&hi!=EOF&&rlo!=EOF&&rhi!=EOF,"pcm-length");
   NEED((uint16_t)(lo|(hi<<8))==(uint16_t)out[j],"decoded-pcm");
   NEED(lo==rlo&&hi==rhi,"source-pcm");
  }
  pruned_frames+=(v[7]>=1024&&v[8]>0);
 }
 NEED(pruned_frames,"pruned-frame");
 NEED(fgetc(csv)==EOF&&fgetc(rc)==EOF&&fgetc(b)==EOF&&fgetc(rb)==EOF&&fgetc(pcm)==EOF&&fgetc(rp)==EOF,"trailing-content");
 NEED(!ferror(csv)&&!ferror(rc)&&!ferror(b)&&!ferror(rb)&&!ferror(pcm)&&!ferror(rp),"read-error");
 fclose(csv);fclose(rc);fclose(b);fclose(rb);fclose(pcm);fclose(rp);closeBcg729DecoderChannel(d);
 puts("LSF_DEMO frames=16 header=exact bit_parameters=16 source_frames=16 decoded_samples=1280");return 0;
}
