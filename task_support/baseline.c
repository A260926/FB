#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stddef.h>
#include "adpcm-lib.h"
static void ck(int b,const char*m){if(!b){fprintf(stderr,"baseline: %s\n",m);exit(1);}}
static unsigned u16(const unsigned char*p){return p[0]|(unsigned)p[1]<<8;}
static unsigned u32(const unsigned char*p){return u16(p)|(unsigned)u16(p+2)<<16;}
static void le(FILE*f,unsigned x,int n){for(int i=0;i<n;++i){fputc(x&255,f);x>>=8;}}
static int16_t source(int i,int ch){return (int16_t)((i*(ch?313:997)%20001)-10000);}
static void generate(void){
 FILE*f=fopen(".task-build/input.wav","wb");ck(f!=NULL,"input open");
 fwrite("RIFF",1,4,f);le(f,36+530*4,4);fwrite("WAVEfmt ",1,8,f);le(f,16,4);le(f,1,2);le(f,2,2);le(f,44100,4);le(f,176400,4);le(f,4,2);le(f,16,2);fwrite("data",1,4,f);le(f,530*4,4);
 for(int i=0;i<530;++i)for(int c=0;c<2;++c)le(f,(uint16_t)source(i,c),2);
 ck(fclose(f)==0,"input close");
 /* A complete 9-frame stereo block with index 0 and zero nibbles stays constant. */
 unsigned char raw[16]={0};raw[0]=0xe8;raw[1]=3;raw[4]=0x18;raw[5]=0xfc;
 int16_t pcm[18];ck(adpcm_decode_block(pcm,raw,sizeof(raw),2)==9,"known fixture frame count");
 for(int i=0;i<9;++i){ck(pcm[i*2]==1000&&pcm[i*2+1]==-1000,"known IMA reconstruction");}
 int16_t input[34];for(int i=0;i<17;++i){input[i*2]=source(i,0);input[i*2+1]=source(i,1);}
 unsigned char a[32],b[32];size_t na=0,nb=0;void*x=adpcm_create_context(2,44100,2,NOISE_SHAPING_OFF);void*y=adpcm_create_context(2,44100,2,NOISE_SHAPING_OFF);ck(x&&y,"context");
 ck(adpcm_encode_block(x,a,&na,input,17)&&adpcm_encode_block(y,b,&nb,input,17),"encode");
 ck(na==24&&nb==na&&!memcmp(a,b,na),"deterministic standard block");
 ck((int16_t)u16(a)==input[0]&&(int16_t)u16(a+4)==input[1],"verbatim header samples");
 adpcm_free_context(x);adpcm_free_context(y);puts("KNOWN_IMA_AND_LEGACY_ENCODE_OK");
}
static size_t load(const char*path,unsigned char*b,size_t cap){FILE*f=fopen(path,"rb");ck(f!=NULL,"output open");size_t n=fread(b,1,cap,f);ck(feof(f),"fixture too large");fclose(f);return n;}
static size_t chunk(const unsigned char*b,size_t n,const char*id,unsigned*len){
 ck(n>=12&&!memcmp(b,"RIFF",4)&&!memcmp(b+8,"WAVE",4),"RIFF header");ck(u32(b+4)+8==n,"RIFF physical length");
 for(size_t p=12;p+8<=n;){unsigned z=u32(b+p+4);ck(z<=n-p-8,"chunk bounds");if(!memcmp(b+p,id,4)){*len=z;return p+8;}p+=8+z+(z&1);}
 ck(0,"chunk absent");return 0;
}
static void verify(void){
 unsigned char a[4096],b[4096];size_t n=load(".task-build/encoded.wav",a,sizeof(a));unsigned z=0;
 size_t f=chunk(a,n,"fmt ",&z);ck(z>=20&&u16(a+f)==17&&u16(a+f+2)==2&&u16(a+f+12)==256&&u16(a+f+18)==249,"IMA format");
 size_t q=chunk(a,n,"fact",&z);ck(z==4&&u32(a+q)==530,"real frame count");
 size_t d=chunk(a,n,"data",&z);ck(z==552,"legacy short physical tail");
 ck((int16_t)u16(a+d)==source(0,0)&&(int16_t)u16(a+d+256)==source(249,0),"block headers");
 n=load(".task-build/decoded.wav",b,sizeof(b));d=chunk(b,n,"data",&z);ck(z==530*4,"decoded real tail");
 for(int i=0;i<3;++i){int k=i*249;ck((int16_t)u16(b+d+k*4)==source(k,0),"exact block anchor");}
 long long energy=0;for(unsigned i=0;i<z;i+=2){int x=(int16_t)u16(b+d+i);energy+=(long long)x*x;}ck(energy>0,"decoded sound energy");
 printf("LEGACY_CLI_WAV_OK frames=530 block_frames=249 data_bytes=552 energy=%lld\n",energy);
}
int main(int argc,char**argv){ck(argc==2,"mode");if(!strcmp(argv[1],"prepare"))generate();else if(!strcmp(argv[1],"verify"))verify();else ck(0,"mode value");return 0;}
