#include <cstdint>
#include <cstdio>
#include "xvc_common_lib/bilateral_refine.h"
extern int bilateral_refine_example(void);
#define REQUIRE(x) do { if(!(x)){std::fprintf(stderr,"FIXED_FAIL %d %s\n",__LINE__,#x);return 2;} } while(0)
int main() {
  uint16_t a[9][64],b[9][64];const uint16_t *p[9],*q[9];
  for(int k=0;k<9;++k){p[k]=a[k];q[k]=b[k];for(int j=0;j<64;++j){a[k][j]=100+j;b[k][j]=a[k][j];}}
  auto v=xvc::SelectBilateralOffset(p,q,8,8,8);
  REQUIRE(v.dx==0 && v.dy==0 && v.sad==0);
  for(int k=0;k<9;++k)for(int j=0;j<64;++j)b[k][j]=a[k][j]+3;
  b[6][0]=a[6][0]+1;for(int j=1;j<64;++j)b[6][j]=a[6][j];
  v=xvc::SelectBilateralOffset(p,q,8,8,8);
  REQUIRE(v.dx==-1 && v.dy==1 && v.sad==1);
  for(int k=0;k<9;++k)for(int j=0;j<64;++j)b[k][j]=a[k][j]+2;
  for(int j=0;j<64;++j){b[0][j]=a[0][j];b[8][j]=a[8][j];}
  v=xvc::SelectBilateralOffset(p,q,8,5,3);
  REQUIRE(v.dx==-1 && v.dy==-1 && v.sad==0);
  REQUIRE(bilateral_refine_example()==0);
  std::puts("FIXED_REFINE_API_AND_EXAMPLE_COMPLETE");return 0;
}
