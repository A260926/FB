#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "flvmeta.h"
#include "info.h"
int main(void) {
    flv_stream *f;
    flv_info info;
    flvmeta_opts opts;
    amf_data *event,*data,*v;
    memset(&opts,0,sizeof opts);opts.input_file="task_assets/red.flv";
    f=flv_open(opts.input_file);assert(f);
    assert(get_flv_info(f,&info,&opts)==0);
    assert(info.have_video && !info.have_audio && info.video_width==32 && info.video_height==32);
    assert(info.last_timestamp==300);flv_close(f);
    amf_data_free(info.keyframes);amf_data_free(info.original_on_metadata);
    f=flv_open(".task-build/updated.flv");assert(f);
    assert(flv_read_header(f,&info.header)==0);
    { flv_tag t; int found=0;
      while(flv_read_tag(f,&t)==0){
        if(t.type!=FLV_TAG_TYPE_META)continue;
        assert(flv_read_metadata(f,&event,&data)==0);
        v=amf_object_get(data,"width");assert(v && amf_number_get_value(v)==32);
        v=amf_object_get(data,"height");assert(v && amf_number_get_value(v)==32);
        v=amf_object_get(data,"duration");assert(v && fabs(amf_number_get_value(v)-0.4)<1e-9);
        amf_data_free(event);amf_data_free(data);found=1;break;
      }
      assert(found);
    }
    flv_close(f);
    puts("FLVMETA_BASELINE width=32 height=32 last_dts=300 duration=0.4 metadata=verified");
    return 0;
}
