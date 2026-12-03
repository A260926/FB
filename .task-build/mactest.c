#include <stdio.h>
#include <string.h>
typedef struct { unsigned char d[4096]; unsigned n; } LB;
static LB b; static unsigned char stream[16384]; static unsigned used;
#define LB_BIT(x) do{ if(b.n<sizeof(b.d)*8){ b.d[b.n/8]|=((x)&1u)<<(7-b.n%8); b.n++; } }while(0)
#define LB_BITS(x,n) do{ unsigned _n=(n),_x=(x); while(_n) LB_BIT((_x>>(--_n))&1u); }while(0)
#define LB_UE(x) do{ unsigned _y=(x)+1,_n=0,_t=_y; while(_t>>=1)_n++; for(unsigned _i=0;_i<_n;_i++)LB_BIT(0); LB_BITS(_y,_n+1); }while(0)
#define LB_SE(x) LB_UE((x)<=0?(unsigned)(-2*(x)):(unsigned)(2*(x)-1))
#define LB_TRAIL() do{ LB_BIT(1); while(b.n%8) LB_BIT(0); }while(0)
#define LB_NAL(hdr) do{ fprintf(stderr,"NAL %02x pre n=%u\n",(unsigned)(hdr),b.n); \
 stream[used++]=0;stream[used++]=0;stream[used++]=1;stream[used++]=(hdr); \
 unsigned z=0; for(unsigned i=0;i<b.n/8;i++){ unsigned x=b.d[i]; if(z==2&&x<=3){stream[used++]=3;z=0;} stream[used++]=x; z=x==0?z+1:0; } \
 fprintf(stderr,"NAL %02x done used=%u\n",(unsigned)(hdr),used); memset(&b,0,sizeof b); }while(0)
int main(void){
 fprintf(stderr,"MACT START\n");
 static unsigned char expected[384];
 for(unsigned i=0;i<384;i++) expected[i]=(unsigned char)(i<256?32+(i%16)*7+(i/16)*3:i<320?64+(i-256)*2:192-(i-320));
 memset(&b,0,sizeof b);
 fprintf(stderr,"before SPS bits\n");
 LB_BITS(66,8); LB_BITS(0,8); LB_BITS(10,8); LB_UE(0); LB_UE(0); LB_UE(2); LB_UE(1); LB_BIT(0); LB_UE(0); LB_UE(0); LB_BIT(1); LB_BIT(1); LB_BIT(0); LB_BIT(0); LB_TRAIL(); fprintf(stderr,"SPS bits done n=%u\n",b.n); LB_NAL(0x67);
 LB_UE(0); LB_UE(0); LB_BIT(0); LB_BIT(0); LB_UE(0); LB_UE(0); LB_UE(0); LB_BIT(0); LB_BITS(0,2); LB_SE(0); LB_SE(0); LB_SE(0); LB_BIT(1); LB_BIT(1); LB_BIT(0); LB_TRAIL(); LB_NAL(0x68);
 LB_UE(0); LB_UE(2); LB_UE(0); LB_BITS(0,4); LB_UE(0); LB_BIT(0); LB_BIT(0); LB_SE(0); LB_UE(1); LB_UE(25);
 while(b.n%8) LB_BIT(0);
 for(unsigned i=0;i<384;i++) LB_BITS(expected[i],8);
 LB_TRAIL(); LB_NAL(0x65);
 LB_UE(0); LB_UE(0); LB_UE(0); LB_BITS(1,4); LB_BIT(0); LB_BIT(0); LB_BIT(0); LB_SE(0); LB_UE(1); LB_UE(1); LB_TRAIL(); LB_NAL(0x41);
 fprintf(stderr,"BUILD OK used=%u\n",used);
 return 0;
}
