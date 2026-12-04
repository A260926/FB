#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include "enc/input_stream.h"
#include "types.h"
extern void create_yuv_frame_lbd(yuv_frame_t*,int,int,int,int,int,int,int);
extern void close_yuv_frame_lbd(yuv_frame_t*);

static int expected_y(int x,int y,int n){int v=x*3+y*2+n*17; if(x>n*3&&x<n*3+12)v+=40; return v&255;}

int main(int argc,char**argv){
  const char*path=argv[1];
  stream_geo_t geo; memset(&geo,0,sizeof geo);
  geo.width=64;geo.height=64;geo.frame_rate=30;geo.subsample=420;geo.input_bitdepth=8;
  char err[256]={0};
  stream_window_t*w=NULL;
  int rc=stream_window_create(&w,path,&geo,3,err,sizeof err);
  printf("create rc=%d err=%s cap=%d geo=%dx%d y4m=%d bd=%d\n",rc,err,stream_window_capacity(w),geo.width,geo.height,geo.is_y4m,geo.input_bitdepth);
  if(rc!=STREAM_OK)return 1;
  yuv_frame_t f; memset(&f,0,sizeof f);
  create_yuv_frame_lbd(&f,64,64,420,0,0,8,8);
  printf("dst stride_y=%d stride_c=%d y=%p\n",f.stride_y,f.stride_c,(void*)f.y);
  for(int n=0;n<5;n++){
    int r=stream_window_fetch(w,n,&f);
    printf("n=%d fetch=%d y[1]=%d(exp %d) y[5*s+10]=%d(exp %d) y[63*s+63]=%d(exp %d) u0=%d(exp %d)\n",
      n,r,f.y[1],expected_y(1,0,n),
      f.y[10*f.stride_y+10],expected_y(10,5,n),
      f.y[63*f.stride_y+63],expected_y(63,63,n),
      f.u[0],(96+n*2)&255);
  }
  close_yuv_frame_lbd(&f);
  stream_window_destroy(w);
  return 0;
}
