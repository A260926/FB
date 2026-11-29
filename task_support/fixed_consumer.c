#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "ibc.h"
extern int thor_ibc_example(void);
#define R(x) do{if(!(x)){fprintf(stderr,"FIXED_IBC_FAIL %d %s\n",__LINE__,#x);return 2;}}while(0)
int main(void){
 uint8_t pixels[3][512],valid[3][512],output[3][64];uint8_t *dst[3]={output[0],output[1],output[2]};ptrdiff_t stride[3]={8,4,4};thor_ibc_plane p[3];
 for(int c=0;c<3;++c){int w=c?16:32,h=c?8:16;for(int y=0;y<h;++y)for(int x=0;x<w;++x){pixels[c][y*w+x]=(uint8_t)(17+c*41+x*3+y*5);valid[c][y*w+x]=(uint8_t)(x<(c?8:16));}p[c].samples=pixels[c];p[c].available=valid[c];p[c].stride=w;p[c].available_stride=w;p[c].width=w;p[c].height=h;}
 memset(output,0xA5,sizeof(output));R(thor_ibc_predict8(p,16,0,8,8,-8,0,dst,stride)==0);
 for(int c=0;c<3;++c){int n=c?4:8,w=c?16:32,sx=c?4:8;for(int y=0;y<n;++y)for(int x=0;x<n;++x)R(output[c][y*stride[c]+x]==pixels[c][y*w+sx+x]);}
 /* Full source validation, including uncommitted luma and chroma. */
 const int offsets[][2]={{-7,0},{-4,0},{-18,0},{0,0}};
 for(unsigned k=0;k<sizeof(offsets)/sizeof(offsets[0]);++k){memset(output,0xA5,sizeof(output));R(thor_ibc_predict8(p,16,0,8,8,offsets[k][0],offsets[k][1],dst,stride)!=0);for(int c=0;c<3;++c)for(int j=0;j<64;++j)R(output[c][j]==0xA5);}
 for(int c=0;c<3;++c){int index=c?4:8;valid[c][index]=0;memset(output,0xA5,sizeof(output));R(thor_ibc_predict8(p,16,0,8,8,-8,0,dst,stride)!=0);for(int a=0;a<3;++a)for(int j=0;j<64;++j)R(output[a][j]==0xA5);valid[c][index]=1;}
 memset(valid,0,sizeof(valid));R(thor_ibc_predict8(p,16,0,8,8,-8,0,dst,stride)!=0);
 R(thor_ibc_example()==0);puts("FIXED_IBC_API_AND_EXAMPLE_COMPLETE");return 0;
}
