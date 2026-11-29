#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#define R(x) do{if(!(x)){fprintf(stderr,"VIDEO_IBC_FAIL %d %s\n",__LINE__,#x);exit(2);}}while(0)
static void stats(const char *path,unsigned long long v[8]){FILE*f=fopen(path,"rb");char tag[32];R(f);R(fscanf(f,"%31s",tag)==1&&!strcmp(tag,"THOR_IBC_STATS_V1"));for(int i=0;i<8;++i)R(fscanf(f,"%llu",&v[i])==1);int c;while((c=fgetc(f))!=EOF)R(c==' '||c=='\n'||c=='\r'||c=='\t');R(!ferror(f));R(fclose(f)==0);}
int main(int argc,char **argv){
 R(argc>=3);
 if(!strcmp(argv[1],"generate")){FILE*f=fopen(argv[2],"wb");R(f);for(int t=0;t<5;++t)for(int c=0;c<3;++c){int w=c?128:256,h=c?64:128,tile=c?32:64;for(int y=0;y<h;++y)for(int x=0;x<w;++x){unsigned xx=x%tile,yy=y%tile;unsigned z=xx*1103515245u+yy*12345u+xx*yy*2654435761u+c*97u;int a=24+(int)((z^(z>>13))%208);if(t&&x>w/2&&y<h/4)a=(a+t*7)%256;if(x>=2*tile&&x<3*tile&&y==h/2)a=(a+3)%256;R(fputc(a,f)!=EOF);}}R(fclose(f)==0);puts("IBC_FIXTURE frames=5 width=256 height=128");return 0;}
 R(argc==7&&!strcmp(argv[1],"check"));FILE*a=fopen(argv[2],"rb"),*b=fopen(argv[3],"rb"),*bit=fopen(argv[4],"rb");R(a&&b&&bit);char magic[8];R(fread(magic,1,8,bit)==8&&!memcmp(magic,"THORIBC1",8));R(fgetc(bit)!=EOF);R(fclose(bit)==0);size_t n=0;uint64_t sum=0;int x;while((x=fgetc(a))!=EOF){R(x==fgetc(b));++n;sum+=(unsigned)x;}R(!ferror(a)&&!ferror(b)&&fgetc(b)==EOF);R(n==245760&&sum>100000);R(fclose(a)==0&&fclose(b)==0);unsigned long long es[8],ds[8];stats(argv[5],es);stats(argv[6],ds);for(int i=0;i<8;++i)R(es[i]==ds[i]);R(es[0]==256&&es[1]==128&&es[2]==5&&es[3]>0&&es[4]>0&&es[5]>0&&es[4]+es[5]==es[3]&&(es[6]>=64||es[7]>=64));printf("FIXED_IBC_VIDEO_COMPLETE frames=5 samples=%zu checksum=%llu copies=%llu nonzero=%llu zero=%llu maxdx=%llu maxdy=%llu\n",n,(unsigned long long)sum,es[3],es[4],es[5],es[6],es[7]);return 0;
}
