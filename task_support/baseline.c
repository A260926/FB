#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "voAAC.h"
#include "cmnMemory.h"
static VO_AUDIO_CODECAPI api;
static VO_MEM_OPERATOR mem;
static VO_HANDLE create(void){VO_HANDLE h=0;VO_CODEC_INIT_USERDATA u={0};u.memflag=VO_IMF_USERMEMOPERATOR;u.memData=&mem;assert(api.Init(&h,VO_AUDIO_CodingAAC,&u)==VO_ERR_NONE&&h);return h;}
static unsigned bit(const unsigned char *p,unsigned off,unsigned n){unsigned x=0;while(n--)x=x*2+((p[off/8]>>(7-off%8))&1),off++;return x;}
static unsigned run(int ch,unsigned char *all){
 VO_HANDLE h=create();AACENC_PARAM p={0};p.sampleRate=48000;p.bitRate=ch*64000;p.nChannels=ch;p.adtsUsed=1;assert(api.SetParam(h,VO_PID_AAC_ENCPARAM,&p)==VO_ERR_NONE);
 unsigned used=0;uint32_t rand=1;int16_t pcm[2048];unsigned char out[20480];
 for(unsigned f=0;f<24;f++){
  for(int i=0;i<1024*ch;i++){rand=rand*1664525u+1013904223u;pcm[i]=(int16_t)((int)((rand>>19)&8191)-4096+((i*31+(int)f*77)%12000)-6000);}
  VO_CODECBUFFER in={0},ob={0};VO_AUDIO_OUTPUTINFO info={0};in.Buffer=(VO_PBYTE)pcm;in.Length=1024*ch*2;assert(api.SetInputData(h,&in)==VO_ERR_NONE);ob.Buffer=out;ob.Length=sizeof out;assert(api.GetOutputData(h,&ob,&info)==VO_ERR_NONE);assert(ob.Length>9&&out[0]==255&&(out[1]&0xf6)==0xf0);assert(bit(out,30,13)==ob.Length&&bit(out,23,3)==(unsigned)ch);assert(bit(out+7,0,3)==(unsigned)(ch==2));memcpy(all+used,out,ob.Length);used+=ob.Length;
 }
 assert(api.Uninit(h)==VO_ERR_NONE);return used;
}
int main(void){assert(voGetAACEncAPI(&api)==VO_ERR_NONE);mem.Alloc=cmnMemAlloc;mem.Copy=cmnMemCopy;mem.Free=cmnMemFree;mem.Set=cmnMemSet;mem.Check=cmnMemCheck;
 unsigned char *a=malloc(1000000),*b=malloc(1000000);for(int ch=1;ch<=2;ch++){unsigned x=run(ch,a),y=run(ch,b);assert(x==y&&!memcmp(a,b,x));printf("VOAAC_BASELINE channels=%d frames=24 bytes=%u deterministic=1 adts=ok\n",ch,x);}
 VO_HANDLE h=create();AACENC_PARAM p={0};p.sampleRate=48000;p.bitRate=144000;p.nChannels=3;p.adtsUsed=1;unsigned status=api.SetParam(h,VO_PID_AAC_ENCPARAM,&p);printf("VOAAC_CAPABILITY channels=3 status=0x%08x supported=%d\n",status,status==VO_ERR_NONE);assert(api.Uninit(h)==VO_ERR_NONE);free(a);free(b);return 0;}
