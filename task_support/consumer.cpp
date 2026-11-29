#include "avisynth_c.h"
#include <cstdio>
int main(){
 auto e=avs_create_script_environment(AVISYNTH_INTERFACE_VERSION);if(!e||!avs_function_exists(e,"ColorMatch"))return 1;
 const char* script="s=BlankClip(length=2,width=16,height=8,pixel_type=\"YUV444P8\",color_yuv=$4080C0)\nr=BlankClip(length=1,width=8,height=4,pixel_type=\"YUV444P8\",color_yuv=$60A060)\nColorMatch(s,r,strength=1.0)";
 auto a=avs_new_value_string(script);auto v=avs_invoke(e,"Eval",a,nullptr);if(avs_is_error(v)){std::fprintf(stderr,"%s\n",avs_as_error(v));return 2;}
 auto c=avs_take_clip(v,e);for(int n=0;n<2;n++){auto f=avs_get_frame(c,n);if(!f)return 3;
 int ps[]={AVS_PLANAR_Y,AVS_PLANAR_U,AVS_PLANAR_V},ex[]={96,160,96};
 for(int k=0;k<3;k++)for(int y=0;y<8;y++)for(int x=0;x<16;x++){int d=avs_get_read_ptr_p(f,ps[k])[y*avs_get_pitch_p(f,ps[k])+x]-ex[k];if(d>1||d< -1)return 4;}
 avs_release_video_frame(f);}
 avs_release_clip(c);avs_release_value(v);avs_delete_script_environment(e);std::puts("COLORMATCH_CONSUMER frames=2 PASS");return 0;
}
