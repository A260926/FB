#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
int main(int argc,char**argv){
 if(argc!=2)return 1;FILE*f=fopen(argv[1],"rb");if(!f)return 2;
 unsigned packets=0,markers=0;int seq0=-1;uint32_t previous_ts=0;int frames=0;
 for(;;){int a=fgetc(f);if(a==EOF)break;int b=fgetc(f),c=fgetc(f),d=fgetc(f);if(b<0||c<0||d<0)return 3;
 uint32_t n=(uint32_t)a<<24|(uint32_t)b<<16|(uint32_t)c<<8|d;if(n<17||n>65535)return 4;
 unsigned char*p=malloc(n);if(!p||fread(p,1,n,f)!=n)return 5;
 int seq=(p[2]<<8)|p[3];uint32_t ts=(uint32_t)p[4]<<24|(uint32_t)p[5]<<16|(uint32_t)p[6]<<8|p[7];
 if(p[0]!=0x80||(p[1]&127)!=31||(seq0>=0&&seq!=((seq0+1)&65535)))return 6;
 if(!packets||ts!=previous_ts){frames++;previous_ts=ts;}seq0=seq;markers+=p[1]>>7;packets++;free(p);
 }
 fclose(f);if(frames!=2||markers!=2||packets<2)return 7;printf("H261_RTP_EXAMPLE_OK frames=2 markers=2 packets=%u\n",packets);return 0;
}
