#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <inttypes.h>
#include "typedef.h"
#include "bcg729/lsfSearch.h"
#include "input.h"
#include "lsf_reference.h"
#include "first_frame.h"
#define REQUIRE(c,label) do{if(!(c)){fprintf(stderr,"LSF_API_FAIL %s frame=%u\n",label,n);return 1;}}while(0)
#define CSV_HEADER "frame,L0,L1,L2,L3,cost,leaf_evaluations,pruned_candidates,bound_nodes\n"
int main(int argc,char**argv){
 unsigned n=0,pruned=0,nonzero=0;char path[1024];
 const char*prefix=argc>1?argv[1]:".task-build/reference";
 bcg729EncoderChannelContextStruct*e=initBcg729EncoderChannel(0);
 bcg729DecoderChannelContextStruct*d=initBcg729DecoderChannel();
 REQUIRE(e&&d,"allocation");bcg729LSFSearchStats s,saved;memset(&s,0,sizeof s);
 REQUIRE(!bcg729EncoderGetLSFSearchStats(e,&s)&&!s.valid,"new-valid");
 memset(&s,0xa5,sizeof s);saved=s;
 REQUIRE(bcg729EncoderGetLSFSearchStats(NULL,&s)==-1&&!memcmp(&s,&saved,sizeof s),"null-get-atomic");
 REQUIRE(bcg729EncoderGetLSFSearchStats(e,NULL)==-1,"null-out");
 REQUIRE(bcg729EncoderSetLSFSearch(NULL,1)==-1,"null-set");
 REQUIRE(!bcg729EncoderSetLSFSearch(e,1),"enable");
 REQUIRE(!bcg729EncoderGetLSFSearchStats(e,&s)&&!s.valid,"setter-valid");
 REQUIRE(bcg729EncoderSetLSFSearch(e,2)==-1&&bcg729EncoderSetLSFSearch(e,-1)==-1,"invalid-mode");
 REQUIRE(!bcg729EncoderGetLSFSearchStats(e,&s)&&!s.valid,"invalid-preserves-reset");
 /* Also bind the documented old-vs-exact witness to the real default encoder. */
 bcg729EncoderChannelContextStruct*old=initBcg729EncoderChannel(0);
 REQUIRE(old,"old-allocation");int16_t x0[80],h0[4][10],a0[10],r0[10],q0[10];uint16_t w0[10],p0[4];uint8_t b0[10],len0;
 memcpy(h0,old->previousqLSF,sizeof h0);task_input(0,x0);bcg729Encoder(old,x0,b0,&len0);
 task_lsf_parameters(b0,p0);task_lsf_analysis(old->previousLSPCoefficients,a0,w0);
 REQUIRE(len0==10&&!memcmp(p0,task_first_old,sizeof p0),"default-witness-parameters");
 REQUIRE(task_lsf_cost(p0,h0,a0,w0,r0,q0)==TASK_FIRST_OLD_COST,"default-witness-cost");
 closeBcg729EncoderChannel(old);
 snprintf(path,sizeof path,"%s.g729",prefix);FILE*bits=fopen(path,"wb");
 snprintf(path,sizeof path,"%s.pcm",prefix);FILE*pcm=fopen(path,"wb");
 snprintf(path,sizeof path,"%s.csv",prefix);FILE*csv=fopen(path,"wb");REQUIRE(bits&&pcm&&csv,"open-reference");
 REQUIRE(fputs(CSV_HEADER,csv)>=0,"write-header");
 for(n=0;n<16;n++){
  int16_t in[80],out[80],h[4][10],lsf[10],residual[10],stable[10];uint16_t w[10],p[4];uint8_t bs[10],len=0;
  memcpy(h,e->previousqLSF,sizeof h);task_input(n,in);bcg729Encoder(e,in,bs,&len);REQUIRE(len==10,"speech-length");
  REQUIRE(!bcg729EncoderGetLSFSearchStats(e,&s)&&s.valid==1,"speech-valid");
  task_lsf_parameters(bs,p);REQUIRE(!memcmp(p,s.parameters,sizeof p),"bitstream-parameters");
  REQUIRE(s.leaf_evaluations>0&&s.leaf_evaluations<=262144&&s.pruned_candidates<=262144&&s.leaf_evaluations+s.pruned_candidates==262144,"accounting");
  REQUIRE(!s.pruned_candidates||s.bound_nodes>0,"bound-nodes");
  task_lsf_analysis(e->previousLSPCoefficients,lsf,w);
  uint64_t cost=task_lsf_cost(p,h,lsf,w,residual,stable);
  REQUIRE(s.cost==cost,"chosen-cost");
  if(n==0){
   REQUIRE(!memcmp(lsf,task_first_lsf,sizeof lsf)&&!memcmp(w,task_first_weights,sizeof w),"analysis-witness");
   REQUIRE(!memcmp(p,task_first_best,sizeof p)&&cost==TASK_FIRST_COST,"exact-first-frame");
  }
  REQUIRE(!memcmp(residual,e->previousqLSF[0],sizeof residual),"winner-residual");
  for(int j=1;j<4;j++)REQUIRE(!memcmp(e->previousqLSF[j],h[j-1],sizeof h[0]),"single-history-commit");
  bcg729Decoder(d,bs,len,0,0,0,out);
  REQUIRE(!memcmp(stable,d->lastqLSF,sizeof stable),"stable-decode");
  REQUIRE(!memcmp(e->previousqLSF,d->previousLCodeWord,sizeof e->previousqLSF)&&!memcmp(e->previousqLSPCoefficients,d->previousqLSP,sizeof d->previousqLSP),"decoder-history");
  saved=s;REQUIRE(bcg729EncoderSetLSFSearch(e,9)==-1,"invalid-active-mode");
  memset(&s,0,sizeof s);REQUIRE(!bcg729EncoderGetLSFSearchStats(e,&s),"get-after-invalid");
  REQUIRE(s.valid==saved.valid&&!memcmp(s.parameters,saved.parameters,sizeof s.parameters)&&s.cost==saved.cost&&s.leaf_evaluations==saved.leaf_evaluations&&s.pruned_candidates==saved.pruned_candidates&&s.bound_nodes==saved.bound_nodes,"invalid-active-stats");
  pruned+=(s.pruned_candidates>=1024&&s.bound_nodes>0);
  REQUIRE(fwrite(bs,1,10,bits)==10,"write-bits");
  for(int j=0;j<80;j++){uint16_t v=(uint16_t)out[j];nonzero+=(out[j]!=0);REQUIRE(fputc(v&255,pcm)!=EOF&&fputc(v>>8,pcm)!=EOF,"write-pcm");}
  REQUIRE(fprintf(csv,"%u,%u,%u,%u,%u,%"PRIu64",%"PRIu64",%"PRIu64",%"PRIu64"\n",n,p[0],p[1],p[2],p[3],s.cost,s.leaf_evaluations,s.pruned_candidates,s.bound_nodes)>0,"write-csv");
 }
 REQUIRE(!fclose(bits)&&!fclose(pcm)&&!fclose(csv),"close-reference");
 REQUIRE(pruned&&nonzero>100,"pruning-and-audio");
 REQUIRE(!bcg729EncoderSetLSFSearch(e,0)&&!bcg729EncoderGetLSFSearchStats(e,&s)&&!s.valid,"disable-valid");
 REQUIRE(!bcg729EncoderSetLSFSearch(e,1)&&!bcg729EncoderGetLSFSearchStats(e,&s)&&!s.valid,"reenable-valid");
 closeBcg729EncoderChannel(e);closeBcg729DecoderChannel(d);
 printf("LSF_API frames=16 costs=16 bit_parameters=16 history_matches=16 witness=1 pruned_frames=%u nonzero=%u\n",pruned,nonzero);return 0;
}
