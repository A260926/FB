#define CANVAS_ITY_IMPLEMENTATION
#include "src/canvas_ity.hpp"
#include <cstdio>
#include <cstdlib>
#include <algorithm>
using namespace canvas_ity;
static void draw(canvas&c){c.set_color(fill_style,0.1f,0.2f,0.3f,0.6f);c.fill_rectangle(0,0,32,24);c.save();c.begin_path();c.rectangle(1.25f,1.5f,28.5f,20.25f);c.clip();c.set_shadow_color(0.2f,0,0.6f,0.7f);c.set_shadow_blur(3.5f);c.shadow_offset_y=2.25f;c.shadow_offset_x=-0.75f;c.set_color(fill_style,1,0.3f,0.1f,0.8f);c.begin_path();c.move_to(3.25f,1.25f);c.bezier_curve_to(30.75f,3.25f,0.5f,18.25f,27.25f,20.75f);c.line_to(3.25f,20.75f);c.close_path();c.fill();c.restore();c.clear_rectangle(1.25f,15.25f,5.5f,3.5f);}
int main(){canvas legacy(32,24),banded(32,24,3);draw(legacy);draw(banded);unsigned char a[3072],b[3072];legacy.get_image_data(a,32,24,128,0,0);banded.get_image_data(b,32,24,128,0,0);int maxdiff=0,sum=0;for(int i=0;i<3072;i++){int d=std::abs((int)a[i]-(int)b[i]);maxdiff=std::max(maxdiff,d);sum+=b[i];if(d>1){std::fprintf(stderr,"bands consumer byte=%d expected=%d actual=%d\n",i,a[i],b[i]);return 2;}}if(sum<10000)return 3;std::printf("BANDS_CONSUMER pixels=768 maxdiff=%d\n",maxdiff);return 0;}
