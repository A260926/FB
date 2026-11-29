#include <stdio.h>
#include <stdlib.h>
int main(int argc,char**argv){if(argc!=2)return 2;FILE*f=fopen(argv[1],"rb");if(!f)return 3;int w,h,m;char magic[3];if(fscanf(f,"%2s%d%d%d",magic,&w,&h,&m)!=4||magic[0]!='P'||magic[1]!='5'||w!=320||h!=180||m!=255)return 4;int c=fgetc(f);if(c!='\n')return 5;int hits=0;for(int i=0;i<w*h;i++){c=fgetc(f);if(c!=0&&c!=255)return 6;hits+=c==255;}if(fgetc(f)!=EOF||!hits)return 7;fclose(f);return 0;}
