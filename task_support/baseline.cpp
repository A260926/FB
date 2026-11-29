#include "avisynth_c.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
static AVS_Clip* evaluate(AVS_ScriptEnvironment* e,const char* script) {
 AVS_Value a=avs_new_value_string(script), v=avs_invoke(e,"Eval",a,nullptr);
 if(avs_is_error(v)){std::fprintf(stderr,"%s\n",avs_as_error(v));std::exit(2);}
 AVS_Clip* c=avs_take_clip(v,e);avs_release_value(v);return c;
}
int main(){
 AVS_ScriptEnvironment* e=avs_create_script_environment(AVISYNTH_INTERFACE_VERSION);if(!e)return 1;
 AVS_Clip* c=evaluate(e,"BlankClip(length=3,width=16,height=8,pixel_type=\"YUV444P8\",color_yuv=$4080C0).ColorYUV(off_y=10)");
 const AVS_VideoInfo* vi=avs_get_video_info(c);if(vi->num_frames!=3||vi->width!=16)return 3;
 for(int n=0;n<3;++n){AVS_VideoFrame* f=avs_get_frame(c,n);if(!f)return 4;
 int planes[]={AVS_PLANAR_Y,AVS_PLANAR_U,AVS_PLANAR_V},expect[]={74,128,192};
 for(int k=0;k<3;++k){const unsigned char* p=avs_get_read_ptr_p(f,planes[k]);int pitch=avs_get_pitch_p(f,planes[k]);
 for(int y=0;y<avs_get_height_p(f,planes[k]);++y)for(int x=0;x<avs_get_row_size_p(f,planes[k]);++x)if(p[y*pitch+x]!=expect[k]){std::fprintf(stderr,"n=%d p=%d got=%d expected=%d\n",n,k,p[y*pitch+x],expect[k]);return 5;}}
 avs_release_video_frame(f);}
 std::puts("COLORYUV_BASELINE frames=3 Y=74 U=128 V=192 checks=1152");
 std::printf("COLOR_MATCH_AVAILABLE=%d\n",avs_function_exists(e,"ColorMatch"));
 avs_release_clip(c);avs_delete_script_environment(e);return 0;
}
