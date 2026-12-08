#include <yajl/yajl_parse.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int nop(void*c){return 1;}
static int bb(void*c,int v){return 1;}
static int ii(void*c,long long v){return 1;}
static int dd(void*c,double v){return 1;}
static int ss(void*c,const unsigned char*s,size_t l){return 1;}
static yajl_callbacks cbs={nop,bb,ii,dd,0,ss,nop,ss,nop,nop,nop};
static unsigned long st=7;
static unsigned long xr(void){st^=st<<13;st^=st>>7;st^=st<<17;return st;}
int main(void){
  static const char alphabet[]="{}\"[]:,tfnrue0123456789.-+\\/ \n\t";
  unsigned char buf[512];
  for(int trial=0;trial<200000;trial++){
    size_t len=1+xr()%sizeof(buf);
    for(size_t i=0;i<len;i++){
      if(xr()%4==0) buf[i]=(unsigned char)(xr()&0xFF);
      else buf[i]=(unsigned char)alphabet[xr()%(sizeof(alphabet)-1)];
    }
    for(int cfg=0;cfg<6;cfg++){
      yajl_handle h=yajl_alloc(&cbs,0,0);
      if(cfg&1)yajl_config(h,yajl_allow_comments,1);
      if(cfg&2)yajl_config(h,yajl_allow_multiple_values,1);
      if(cfg&4)yajl_config(h,yajl_allow_partial_values,1);
      size_t off=0; yajl_status s=yajl_status_ok;
      while(off<len && s==yajl_status_ok){
        size_t b=1+xr()%8; if(b>len-off)b=len-off;
        s=yajl_parse(h,buf+off,b); off+=b;
      }
      if(s==yajl_status_ok) yajl_complete_parse(h);
      yajl_free(h);
    }
  }
  printf("garbage stress: 200000 trials x 6 configs, no crash\n");
  return 0;
}
