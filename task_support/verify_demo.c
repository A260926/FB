#include <stdio.h>
#include <stdint.h>
int main(int argc,char **argv){
 if(argc!=2)return 1;FILE *f=fopen(argv[1],"rb");if(!f)return 2;
 for(unsigned i=0;i<16855;++i){int lo=fgetc(f),hi=fgetc(f);if(lo<0||hi<0)return 3;
  int value=(int16_t)((unsigned)lo|((unsigned)hi<<8));
  int expected=(i>=8359&&i<16718)?0:(int)((i*71)%6000)-3000;
  if(value!=expected){fprintf(stderr,"DEMO_PCM_MISMATCH sample=%u got=%d expected=%d\n",i,value,expected);return 4;}
 }
 if(fgetc(f)!=EOF)return 5;fclose(f);puts("TTA_DEMO_VERIFIED samples=16855 lost_interval=[8359,16718) exact=1");return 0;
}
