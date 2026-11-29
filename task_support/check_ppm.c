#include <stdio.h>
#include <stdlib.h>
int main(int argc,char**argv){
 if(argc!=2)return 1;FILE*f=fopen(argv[1],"rb");if(!f)return 2;
 char m[3];int w,h,v;if(fscanf(f,"%2s%d%d%d",m,&w,&h,&v)!=4||m[0]!='P'||m[1]!='6'||w!=640||h!=360||v!=255)return 3;
 int c=fgetc(f);if(c!='\n')return 4;unsigned red=0,blue=0;
 for(int i=0;i<w*h;i++){int r=fgetc(f),g=fgetc(f),b=fgetc(f);if(b<0)return 5;if(r>g+20&&r>b+20)red++;if(b>g+20&&b>r+20)blue++;}
 if(fgetc(f)!=EOF||!red||!blue)return 6;fclose(f);printf("KARAOKE_EXAMPLE_OK red=%u blue=%u\n",red,blue);return 0;
}
