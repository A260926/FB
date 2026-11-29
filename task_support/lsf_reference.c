/* GPL-3.0-or-later; test reconstruction of the specified integer mapping.
 * Reads upstream tables and specified analysis acos only. Does not call the
 * production candidate reconstruction, search, sort or arithmetic macros. */
#include <stdint.h>
#include "typedef.h"
#include "codebooks.h"
#include "basicOperationsMacros.h"
#include "g729FixedPointMath.h"
#include "lsf_reference.h"
/* Explicit floor division gives signed shift semantics without C >> negatives. */
static int64_t floor_pow2(int64_t x,unsigned n){
 int64_t d=(int64_t)1<<n;return x>=0?x/d:-((-x+d-1)/d);
}
void task_lsf_parameters(const uint8_t b[10],uint16_t p[4]){
 p[0]=b[0]>>7;p[1]=b[0]&127;p[2]=b[1]>>3;p[3]=((b[1]&7)<<2)|(b[2]>>6);
}
void task_lsf_analysis(const int16_t lsp[10],int16_t lsf[10],uint16_t w[10]){
 int t[10];for(int i=0;i<10;i++)lsf[i]=g729Acos_Q15Q13(lsp[i]);
 t[0]=lsf[1]-9221;for(int i=1;i<9;i++)t[i]=lsf[i+1]-lsf[i-1]-8192;
 t[9]=15485-lsf[8];
 for(int i=0;i<10;i++){
  int64_t v=2048;if(t[i]<=0)v+=floor_pow2(floor_pow2((int64_t)t[i]*t[i],13)*10+2,2);
  if(v>32767)v=32767;w[i]=(uint16_t)v;
 }
 w[4]=(uint16_t)floor_pow2((int64_t)w[4]*19661,14);
 w[5]=(uint16_t)floor_pow2((int64_t)w[5]*19661,14);
}
uint64_t task_lsf_cost(const uint16_t p[4],const int16_t h[4][10],
 const int16_t lsf[10],const uint16_t w[10],int16_t residual[10],int16_t stable[10]){
 int r[10],q[10];
 for(int i=0;i<10;i++)r[i]=L1[p[1]][i]+L2L3[p[i<5?2:3]][i];
 for(int pass=0;pass<2;pass++)for(int i=1;i<10;i++){
  int d=(r[i-1]-r[i]+(pass?5:10))/2;
  if(d>0){r[i-1]-=d;r[i]+=d;}
 }
 for(int i=0;i<10;i++){
  residual[i]=(int16_t)r[i];int64_t a=(int64_t)MAPredictorSum[p[0]][i]*r[i];
  for(int j=0;j<4;j++)a+=(int64_t)MAPredictor[p[0]][j][i]*h[j][i];
  q[i]=(int16_t)floor_pow2(a+16384,15);
 }
 for(int i=1;i<10;i++){int v=q[i],j=i;while(j&&q[j-1]>v){q[j]=q[j-1];j--;}q[j]=v;}
 if(q[0]<40)q[0]=40;
 for(int i=1;i<10;i++)if(q[i]-q[i-1]<321)q[i]=q[i-1]+321;
 if(q[9]>25681)q[9]=25681;
 uint64_t cost=0;for(int i=0;i<10;i++){
  stable[i]=(int16_t)q[i];int64_t d=q[i]-lsf[i];cost+=(uint64_t)w[i]*(uint64_t)(d*d);
 }
 return cost;
}
