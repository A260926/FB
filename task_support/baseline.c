#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#define CHECK(c) do{if(!(c)){fprintf(stderr,"baseline fail: %s\n",#c);exit(1);}}while(0)
static long size(const char*p){FILE*f=fopen(p,"rb");CHECK(f);CHECK(!fseek(f,0,SEEK_END));long n=ftell(f);fclose(f);return n;}
int main(void){
 FILE*f=fopen(".task-build/input.yuv","wb");CHECK(f);for(int frame=0;frame<3;frame++)for(int plane=0;plane<3;plane++){int w=plane?64:128,h=plane?32:64;for(int y=0;y<h;y++)for(int x=0;x<w;x++){unsigned char v=plane?(unsigned char)(96+plane*20):((x*3+y*5+frame*11)%160+48);CHECK(fwrite(&v,1,1,f)==1);}}CHECK(!fclose(f));
 CHECK(system(".task-build/Thorenc -if .task-build/input.yuv -of .task-build/legacy.bit -rf .task-build/rec.yuv -width 128 -height 64 -n 3 -qp 30 -encoder_speed 2 -max_delta_qp 0 -cdef 0 > .task-build/encode.log 2>&1")==0);
 CHECK(system(".task-build/Thordec .task-build/legacy.bit .task-build/decoded.yuv > .task-build/decode.log 2>&1")==0);
 CHECK(size(".task-build/rec.yuv")==36864);CHECK(size(".task-build/decoded.yuv")==36864);CHECK(size(".task-build/legacy.bit")>50);
 FILE*a=fopen(".task-build/rec.yuv","rb"),*b=fopen(".task-build/decoded.yuv","rb");CHECK(a&&b);uint64_t sum=0;int c,d;while((c=fgetc(a))!=EOF){d=fgetc(b);CHECK(c==d);sum+=c;}CHECK(fgetc(b)==EOF);fclose(a);fclose(b);CHECK(sum>1000000);
 printf("THOR_BASELINE frames=3 yuv_bytes=36864 encoded_bytes=%ld reconstruction_equal=1 pixel_sum=%llu\n",size(".task-build/legacy.bit"),(unsigned long long)sum);return 0;}
