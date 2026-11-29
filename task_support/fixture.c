#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
static void require(int v){if(!v){fputs("fixture check failed\n",stderr);exit(3);}}
int main(int argc,char **argv) {
 require(argc>=3);
 if(!strcmp(argv[1],"generate")) {
  FILE *f=fopen(argv[2],"wb");require(f!=NULL);
  for(int t=0;t<5;t++)for(int c=0;c<3;c++){int w=c?32:64;for(int y=0;y<w;y++)for(int x=0;x<w;x++){
   int a=c?100+((x*3+y*7+c*23+t)%47):24+((x%16)*7+(y%16)*5+t*3)%200;require(fputc(a,f)!=EOF);
  }}require(fclose(f)==0);puts("THOR_FIXTURE frames=5 width=64 height=64");return 0;
 }
 require(argc==4 && !strcmp(argv[1],"compare"));FILE *a=fopen(argv[2],"rb"),*b=fopen(argv[3],"rb");require(a&&b);size_t n=0;uint64_t sum=0;int x,y;
 while((x=fgetc(a))!=EOF){y=fgetc(b);require(x==y);sum+=x;n++;}
 require(fgetc(b)==EOF);require(n==30720);require(sum>100000);fclose(a);fclose(b);printf("THOR_BASELINE frames=5 samples=%zu checksum=%llu equal=1\n",n,(unsigned long long)sum);return 0;
}
