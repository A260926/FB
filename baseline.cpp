#define CANVAS_ITY_IMPLEMENTATION
#include "src/canvas_ity.hpp"
#include <cstdio>
#include <cmath>
#include <cstdlib>
using namespace canvas_ity;
#define C(x) do{if(!(x)){std::fprintf(stderr,"baseline:%d\n",__LINE__);return 1;}}while(0)
int main(){
 canvas c(24,24);c.set_color(fill_style,1,0.2f,0.1f,1);c.begin_path();
 c.move_to(3.25f,3.25f);c.bezier_curve_to(17.75f,0.25f,23.25f,13.75f,16.75f,20.25f);
 c.line_to(3.25f,20.25f);c.close_path();c.fill();
 unsigned char a[24*24*4];c.get_image_data(a,24,24,24*4,0,0);int sum=0,partial=0;
 for(int i=0;i<24*24;i++){sum+=a[4*i+3];if(a[4*i+3]>0&&a[4*i+3]<255)partial++;}
 C(sum>40000&&sum<100000);C(partial>15);C(a[(10*24+8)*4+3]==255);C(a[(0*24+23)*4+3]==0);
 std::FILE *f=std::fopen(".task-build/baseline.ppm","wb");C(f);std::fprintf(f,"P6\n24 24\n255\n");for(int i=0;i<24*24;i++)C(std::fwrite(a+4*i,1,3,f)==3);C(std::fclose(f)==0);
 canvas d(3,2);d.begin_path();d.rectangle(0.25f,0,1.5f,2);d.clip();d.set_color(fill_style,1,1,1,1);d.fill_rectangle(0,0,3,2);unsigned char b[24];d.get_image_data(b,3,2,12,0,0);C(b[3]>=190&&b[3]<=192);C(b[7]>=190&&b[7]<=192);C(b[11]==0);
 std::printf("CANVAS_BASELINE alpha_sum=%d partial=%d clip=%d,%d,%d frame=24x24\n",sum,partial,b[3],b[7],b[11]);return 0;
}
