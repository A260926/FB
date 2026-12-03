#include "h264bsd_cavlc.c"
#include <stdio.h>
static void pbin(u32 c,int L){ for(int i=L-1;i>=0;i--) putchar(((c>>i)&1)?'1':'0'); }
int main(void){
  for(int tc=1;tc<=3;tc++) for(int z=0;z<=3;z++){
    for(int L=1;L<=9;L++){ u32 c; int found=0;
      for(c=0;c<(1u<<L);c++){ u32 bits=c<<(9-L); u32 v=DecodeTotalZeros(bits,tc,1);
        if(!v) continue; u32 len=v&0xF, info=(v>>4)&0xF;
        if(len==(u32)L && info==(u32)z){ printf("CTZ(tc=%d,z=%d,\"",tc,z); pbin(c,L); printf("\");\n"); found=1; break; } }
      if(found) break;
    }
  }
  return 0;
}
