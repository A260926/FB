#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include "src/vgmstream.h"
#include "src/layout/layout.h"
#include "src/util/layout_utils.h"
#include "src/base/render.h"
#include "src/base/seek.h"
#include "src/base/sbuf.h"
#include "src/streamfile.h"
#define REQUIRE(x) do { if(!(x)) {fprintf(stderr,"baseline failed line %d\n",__LINE__);exit(2);} } while(0)
static void u16(FILE*f,unsigned v){fputc(v&255,f);fputc((v>>8)&255,f);}
static void u32(FILE*f,unsigned v){u16(f,v);u16(f,v>>16);}
static int value(int seg,int i){return seg?1000+i*7:-400+i*10;}
static void wave(const char*path,int n,int seg){FILE*f=fopen(path,"wb");int i;REQUIRE(f);fwrite("RIFF",1,4,f);u32(f,36+2*n);fwrite("WAVEfmt ",1,8,f);u32(f,16);u16(f,1);u16(f,1);u32(f,32000);u32(f,64000);u16(f,2);u16(f,16);fwrite("data",1,4,f);u32(f,n*2);for(i=0;i<n;i++)u16(f,(uint16_t)value(seg,i));REQUIRE(!fclose(f));}
static VGMSTREAM* load(const char*p){STREAMFILE*sf=open_stdio_streamfile(p);VGMSTREAM*v;REQUIRE(sf);v=init_vgmstream_from_STREAMFILE(sf);close_streamfile(sf);REQUIRE(v);return v;}
int main(void){
 segmented_layout_data*d;VGMSTREAM*v;sbuf_t sb;int16_t out[128];int i;
 wave(".task-build/a.wav",32,0);wave(".task-build/b.wav",24,1);
 d=init_layout_segmented(2);REQUIRE(d);d->segments[0]=load(".task-build/a.wav");d->segments[1]=load(".task-build/b.wav");REQUIRE(setup_layout_segmented(d));
 v=allocate_segmented_vgmstream(d,1,1,1);REQUIRE(v);setup_vgmstream(v);REQUIRE(v->sample_rate==32000&&v->num_samples==56&&v->loop_start_sample==32&&v->loop_end_sample==56);
 sbuf_init_s16(&sb,out,72,1);REQUIRE(render_main(&sb,v)>=0);REQUIRE(sb.filled==72);
 for(i=0;i<72;i++){int pos=i<56?i:32+(i-56)%24;REQUIRE(out[i]==(pos<32?value(0,pos):value(1,pos-32)));}
 reset_vgmstream(v);seek_vgmstream(v,35);sbuf_init_s16(&sb,out,9,1);REQUIRE(render_main(&sb,v)>=0);for(i=0;i<9;i++)REQUIRE(out[i]==value(1,i+3));
 printf("BASELINE_SEGMENTS_OK rate=32000 length=56 loop=[32,56) rendered=72 exact_pcm=1 seek=35\n");close_vgmstream(v);
 d=init_layout_segmented(2);REQUIRE(d);d->segments[0]=load(".task-build/a.wav");d->segments[1]=load(".task-build/b.wav");REQUIRE(setup_layout_segmented(d));v=allocate_segmented_vgmstream(d,0,0,0);REQUIRE(v);setup_vgmstream(v);
 {segmented_layout_data*outer=init_layout_segmented(2);REQUIRE(outer);outer->segments[0]=v;outer->segments[1]=load(".task-build/a.wav");REQUIRE(setup_layout_segmented(outer));v=allocate_segmented_vgmstream(outer,0,0,0);REQUIRE(v);setup_vgmstream(v);}
 REQUIRE(v->num_samples==88);sbuf_init_s16(&sb,out,88,1);REQUIRE(render_main(&sb,v)>=0);REQUIRE(sb.filled==88);for(i=0;i<88;i++)REQUIRE(out[i]==(i<32?value(0,i):i<56?value(1,i-32):value(0,i-56)));
 printf("BASELINE_NESTED_OK length=88 flattened_pcm=1\n");close_vgmstream(v);return 0;
}
