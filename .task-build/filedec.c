#include "h264bsd_decoder.h"
#include <stdio.h>
#include <stdlib.h>
int main(int argc,char**argv){
 FILE*f=fopen(argv[1],"rb"); fseek(f,0,SEEK_END); long n=ftell(f); rewind(f);
 unsigned char*b=malloc(n); fread(b,1,n,f); fclose(f);
 storage_t d; h264bsdInit(&d,1);
 unsigned at=0,turns=0;
 while(at<(unsigned)n){ u32 read=0,st; if(++turns>60){printf("loop stuck at %u\n",at);break;}
  st=h264bsdDecode(&d,b+at,n-at,7,&read); at+=read;
  printf("call turn=%u at=%u read=%u st=%u\n",turns,at,read,st);
  if(st==H264BSD_ERROR) break;
  u32 id,idr,e; u8*p; while((p=h264bsdNextOutputPicture(&d,&id,&idr,&e))) printf("pic id=%u err=%u\n",id,e);
 }
 h264bsdShutdown(&d); return 0;
}
