/********************************************************************
 *                                                                  *
 * THIS FILE IS PART OF THE OggVorbis SOFTWARE CODEC SOURCE CODE.   *
 * USE, DISTRIBUTION AND REPRODUCTION OF THIS LIBRARY SOURCE IS     *
 * GOVERNED BY A BSD-STYLE SOURCE LICENSE INCLUDED WITH THIS SOURCE *
 * IN 'COPYING'. PLEASE READ THESE TERMS BEFORE DISTRIBUTING.       *
 *                                                                  *
 * THE OggVorbis SOURCE CODE IS (C) COPYRIGHT 1994-2015             *
 * by the Xiph.Org Foundation http://www.xiph.org/                 *
 *                                                                  *
 ********************************************************************/

/* Tests for ov_pcm_cut(): lossless cutting of a PCM interval out of a
   seekable OggVorbis file.  A C encoder builds a non-silent recording that
   contains both long and short blocks and transients; every accepted cut is
   decoded and compared against the same interval taken from a full decode
   of the source, and its Ogg pages/packets are parsed independently. */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#include "vorbis/vorbisenc.h"
#include "vorbis/vorbisfile.h"
#include "ogg/ogg.h"
#include "task_support/check.h"

#define TEST_RATE    44100
#define TEST_SAMPLES 9000
#define TEST_SERIAL  0x5151
#define OUT_SERIAL   0x7171

/* Growing memory sink for the ov_pcm_cut write callback. */
typedef struct {
  unsigned char *data;
  long           len;
  long           cap;
  int            fail_after; /* writes before failure, -1 to never fail */
  int            writes;
} sink_t;

static size_t sink_write(const void *ptr,size_t size,size_t nmemb,
                         void *datasource){
  sink_t *s=datasource;
  size_t bytes=size*nmemb;
  if(s->fail_after>=0 && s->writes>=s->fail_after)return 0;
  if(s->len+(long)bytes>s->cap){
    long newcap=s->cap? s->cap*2 : 4096;
    while(newcap<s->len+(long)bytes)newcap*=2;
    s->data=realloc(s->data,newcap);
    TASK_CHECK(s->data!=NULL);
    s->cap=newcap;
  }
  memcpy(s->data+s->len,ptr,bytes);
  s->len+=(long)bytes;
  s->writes++;
  return nmemb;
}

/* Read-only memory datasource with fread/fseek/ftell semantics. */
typedef struct {
  const unsigned char *data;
  long                 len;
  long                 pos;
} mem_t;

static size_t mem_read(void *ptr,size_t size,size_t nmemb,void *datasource){
  mem_t *m=datasource;
  size_t want=size*nmemb;
  if((size_t)m->pos+want>(size_t)m->len)want=(size_t)m->len-(size_t)m->pos;
  if(want)memcpy(ptr,m->data+m->pos,want);
  m->pos+=(long)want;
  return want/size;
}
static int mem_seek(void *datasource,ogg_int64_t offset,int whence){
  mem_t *m=datasource;
  if(whence==SEEK_SET)m->pos=offset;
  else if(whence==SEEK_CUR)m->pos+=offset;
  else m->pos=m->len+offset;
  return 0;
}
static long mem_tell(void *datasource){return ((mem_t*)datasource)->pos;}
static int mem_close(void *datasource){(void)datasource;return 0;}

/* Decode every PCM sample of an in-memory Ogg Vorbis stream. */
static long decode_memory(const unsigned char *data,long len,float **out){
  mem_t m={data,len,0};
  ov_callbacks cb={mem_read,mem_seek,mem_close,mem_tell};
  OggVorbis_File vf;
  TASK_CHECK(ov_open_callbacks(&m,&vf,NULL,0,cb)==0);
  long total=ov_pcm_total(&vf,-1);
  TASK_CHECK(total>0);
  float *pcm=malloc((size_t)total*sizeof(float));
  TASK_CHECK(pcm!=NULL);
  long got=0;
  float **p;
  int link;
  while(got<total){
    long n=ov_read_float(&vf,&p,total-got,&link);
    TASK_CHECK(n>0);
    memcpy(pcm+got,p[0],(size_t)n*sizeof(float));
    got+=n;
  }
  ov_clear(&vf);
  *out=pcm;
  return total;
}

static void write_page(FILE *f,ogg_page *og){
  fwrite(og->header,1,(size_t)og->header_len,f);
  fwrite(og->body,1,(size_t)og->body_len,f);
}

/* Deep-copy an ogg_packet payload (the source buffer is reused). */
static ogg_packet packet_copy(ogg_packet *op){
  ogg_packet r=*op;
  r.packet=malloc(op->bytes?op->bytes:1);
  if(!r.packet){fprintf(stderr,"allocation failure\n");exit(1);}
  memcpy(r.packet,op->packet,op->bytes);
  return r;
}

typedef struct {
  unsigned char *bytes;
  long           nbytes;
  float         *ref;
  long           total;
  ogg_packet    *packets;    /* 3 headers then audio packets, deep copies */
  long           npackets;
  long           naudio;
  long          *blockhalf; /* block size / 4 per audio packet */
  long          *ends;      /* exclusive contribution end per audio pkt */
  long           smallhalf;
  long           longhalf;
} fixture_t;

static fixture_t g_fx;
static int g_fx_ready=0;

static int fixture_build(fixture_t *fx){
  FILE *f=tmpfile();
  TASK_CHECK(f!=NULL);

  vorbis_info vi;
  vorbis_info_init(&vi);
  TASK_CHECK(vorbis_encode_init_vbr(&vi,1,TEST_RATE,0.2f)==0);
  vorbis_comment vc;
  vorbis_comment_init(&vc);
  vorbis_dsp_state vd;
  TASK_CHECK(vorbis_analysis_init(&vd,&vi)==0);
  vorbis_block vb;
  TASK_CHECK(vorbis_block_init(&vd,&vb)==0);

  ogg_stream_state os;
  TASK_CHECK(ogg_stream_init(&os,TEST_SERIAL)==0);
  ogg_packet header[3];
  TASK_CHECK(vorbis_analysis_headerout(&vd,&vc,header,header+1,header+2)==0);
  for(int k=0;k<3;k++){
    TASK_CHECK(ogg_stream_packetin(&os,&header[k])==0);
    ogg_page og;
    while(ogg_stream_flush(&os,&og))write_page(f,&og);
  }

  /* Alternating loud/quiet sections with abrupt onsets force the encoder
     to emit both short and long blocks, including interior long blocks. */
  float **buf=vorbis_analysis_buffer(&vd,TEST_SAMPLES);
  TASK_CHECK(buf!=NULL);
  for(int i=0;i<TEST_SAMPLES;i++){
    double x=((i/1500)%2)
      ? (0.5*sin(i*0.07)+0.3*sin(i*0.013))
      : (0.02*sin(i*0.01));
    if(i%1500<4)x=0.9;                  /* sharp onset */
    buf[0][i]=(float)x;
  }
  TASK_CHECK(vorbis_analysis_wrote(&vd,TEST_SAMPLES)==0);
  TASK_CHECK(vorbis_analysis_wrote(&vd,0)==0);

  long cap=256,na=0;
  long *bss=malloc((size_t)cap*sizeof(long));
  TASK_CHECK(bss!=NULL);
  ogg_packet op;
  int flush_index=0;
  while(vorbis_analysis_blockout(&vd,&vb)==1){
    TASK_CHECK(vorbis_analysis(&vb,NULL)==0);
    TASK_CHECK(vorbis_bitrate_addblock(&vb)==0);
    while(vorbis_bitrate_flushpacket(&vd,&op)){
      if(na==cap){
        cap*=2;
        bss=realloc(bss,(size_t)cap*sizeof(long));
        TASK_CHECK(bss!=NULL);
      }
      bss[na++]=vorbis_packet_blocksize(&vi,&op)/4;
      TASK_CHECK(ogg_stream_packetin(&os,&op)==0);
      ogg_page og;
      while(ogg_stream_pageout(&os,&og))write_page(f,&og);
      /* force several source pages so page handling is exercised */
      if(flush_index++%4==0 && !op.e_o_s){
        if(ogg_stream_flush(&os,&og))write_page(f,&og);
      }
    }
  }
  ogg_page tail;
  while(ogg_stream_flush(&os,&tail))write_page(f,&tail);

  fflush(f);
  fseek(f,0,SEEK_END);
  long nbytes=ftell(f);
  fseek(f,0,SEEK_SET);
  unsigned char *bytes=malloc((size_t)nbytes);
  TASK_CHECK(bytes!=NULL);
  TASK_CHECK(fread(bytes,1,(size_t)nbytes,f)==(size_t)nbytes);
  fclose(f);

  /* independently parse every packet out of the source bytes */
  ogg_sync_state sync;
  ogg_sync_init(&sync);
  memcpy(ogg_sync_buffer(&sync,nbytes),bytes,nbytes);
  ogg_sync_wrote(&sync,nbytes);
  ogg_stream_state st;
  ogg_stream_init(&st,TEST_SERIAL);
  ogg_packet *packets=malloc((size_t)(3+na)*sizeof(ogg_packet));
  TASK_CHECK(packets!=NULL);
  long np=0;
  ogg_page pg;
  while(ogg_sync_pageout(&sync,&pg)>0){
    if(ogg_page_serialno(&pg)!=TEST_SERIAL)continue;
    TASK_CHECK(ogg_stream_pagein(&st,&pg)==0);
    ogg_packet parsed;
    while(ogg_stream_packetout(&st,&parsed)>0)
      packets[np++]=packet_copy(&parsed);
  }
  TASK_CHECK(np==na+3);
  ogg_stream_clear(&st);
  ogg_sync_clear(&sync);

  long *ends=malloc((size_t)na*sizeof(long));
  TASK_CHECK(ends!=NULL);
  /* bss[i] already holds blocksize/4; the first packet contributes one
     half-block, later packets contribute the two adjacent half-block sum */
  ends[0]=bss[0];
  for(long i=1;i<na;i++)
    ends[i]=ends[i-1]+bss[i-1]+bss[i];

  fx->bytes=bytes;
  fx->nbytes=nbytes;
  fx->packets=packets;
  fx->npackets=np;
  fx->naudio=na;
  fx->blockhalf=bss;
  fx->ends=ends;
  fx->smallhalf=vorbis_info_blocksize(&vi,0)/4;
  fx->longhalf=vorbis_info_blocksize(&vi,1)/4;
  fx->total=decode_memory(bytes,nbytes,&fx->ref);
  TASK_CHECK(fx->total==TEST_SAMPLES);

  int saw_long=0,saw_short=0;
  for(long i=0;i<na;i++){
    if(bss[i]==fx->longhalf)saw_long=1;
    if(bss[i]==fx->smallhalf)saw_short=1;
  }
  TASK_CHECK(saw_long&&saw_short);

  ogg_stream_clear(&os);
  vorbis_block_clear(&vb);
  vorbis_dsp_clear(&vd);
  vorbis_comment_clear(&vc);
  vorbis_info_clear(&vi);
  return 0;
}

static int fx_get(fixture_t **out){
  if(!g_fx_ready){
    int rc=fixture_build(&g_fx);
    if(rc)return rc;
    g_fx_ready=1;
  }
  *out=&g_fx;
  return 0;
}

static int run_cut(fixture_t *fx,long start,long end,sink_t *sink){
  int rc_cut;
  mem_t m={fx->bytes,fx->nbytes,0};
  ov_callbacks cb={mem_read,mem_seek,mem_close,mem_tell};
  OggVorbis_File vf;
  TASK_CHECK(ov_open_callbacks(&m,&vf,NULL,0,cb)==0);
  if(sink->fail_after==0)sink->fail_after=-1; /* memset default: never fail */
  rc_cut=ov_pcm_cut(&vf,start,end,OUT_SERIAL,sink_write,sink);
  ov_clear(&vf);
  return rc_cut;
}

/* Independent Ogg parse of a cut.  Verifies serial number, contiguous page
   sequence, byte-for-byte payload identity against the source packets, a
   single EOS packet carrying the output length, and (when a head trim is
   expected) exactly one non-EOS granule marker. */
static int check_framing(fixture_t *fx,const unsigned char *cut,long cutlen,
                         long first,long last,long want_eos,
                         int expect_head_marker){
  ogg_sync_state sync;
  ogg_sync_init(&sync);
  memcpy(ogg_sync_buffer(&sync,cutlen),cut,cutlen);
  ogg_sync_wrote(&sync,cutlen);
  ogg_stream_state st;
  ogg_stream_init(&st,OUT_SERIAL);

  ogg_page pg;
  long pageno=0;
  long header_seen=0,audio_seen=0;
  int head_markers=0,eos_count=0;
  int audio_page_count=0;
  while(ogg_sync_pageout(&sync,&pg)>0){
    TASK_CHECK(ogg_page_serialno(&pg)==OUT_SERIAL);
    TASK_CHECK(ogg_page_pageno(&pg)==pageno);
    pageno++;
    TASK_CHECK(ogg_stream_pagein(&st,&pg)==0);
    if(!(pg.header[5]&0x02))audio_page_count++;
    ogg_packet op;
    while(ogg_stream_packetout(&st,&op)>0){
      long src_index;
      if(header_seen<3){
        src_index=header_seen;
        header_seen++;
      }else{
        src_index=3+first+audio_seen;
        audio_seen++;
      }
      TASK_CHECK(src_index<fx->npackets);
      ogg_packet *src=&fx->packets[src_index];
      /* payload reused byte-for-byte */
      TASK_CHECK(op.bytes==src->bytes);
      TASK_CHECK(memcmp(op.packet,src->packet,(size_t)op.bytes)==0);

      if(src_index>=3){ /* audio packets only; header pages carry gran 0 */
        if(op.e_o_s){
          TASK_CHECK(op.granulepos==want_eos);
          eos_count++;
        }else if(op.granulepos>=0){
          head_markers++;
        }
      }
    }
  }
  TASK_CHECK(header_seen==3);
  TASK_CHECK(audio_seen==last-first+1);
  TASK_CHECK(eos_count==1);
  if(expect_head_marker)TASK_CHECK(head_markers==1);
  TASK_CHECK(audio_page_count>=1);

  ogg_stream_clear(&st);
  ogg_sync_clear(&sync);
  return 0;
}

/* Run a cut expected to succeed; validate length, exact PCM and framing. */
static int cut_and_check(fixture_t *fx,long start,long end){
  sink_t sink;
  memset(&sink,0,sizeof(sink));
  TASK_CHECK(run_cut(fx,start,end,&sink)==0);

  float *cut;
  long n=decode_memory(sink.data,sink.len,&cut);
  TASK_CHECK(n==end-start);
  for(long i=0;i<n;i++)
    TASK_CHECK(fabsf(cut[i]-fx->ref[start+i])<2e-6f);

  long sounding=0;
  while(sounding<fx->naudio && fx->ends[sounding]<=start)sounding++;
  TASK_CHECK(sounding<fx->naudio);
  long last=0;
  while(last<fx->naudio && fx->ends[last]<end)last++;
  TASK_CHECK(last<fx->naudio);
  long warm=sounding-1;
  long first=(warm>=0?warm:0);
  TASK_CHECK(check_framing(fx,sink.data,sink.len,first,last,end-start,
                           warm>=0)==0);

  free(cut);
  free(sink.data);
  return 0;
}

/* find a short/short warm+sounding pair at or after the hint index;
   returns -1 if none exists */
static long find_short_pair(fixture_t *fx,long hint){
  long w=hint;
  while(w+1<fx->naudio &&
        (fx->blockhalf[w]!=fx->smallhalf ||
         fx->blockhalf[w+1]!=fx->smallhalf))
    w++;
  if(w+1>=fx->naudio)return -1;
  return w;
}

/* ---------------- Overlap group ---------------- */

static int case_overlap_interior(void){
  fixture_t *fx; TASK_CHECK(fx_get(&fx)==0);
  long warm=find_short_pair(fx,0);
  TASK_CHECK(warm>=0);
  long start=fx->ends[warm]+37;           /* non-boundary head */
  long last=warm+5;
  while(last<fx->naudio &&
        fx->ends[last]-fx->smallhalf < start+400)
    last++;
  TASK_CHECK(last<fx->naudio);
  long end=fx->ends[last]-fx->smallhalf-20;
  TASK_CHECK(cut_and_check(fx,start,end)==0);
  return 0;
}

static int case_overlap_boundary(void){
  fixture_t *fx; TASK_CHECK(fx_get(&fx)==0);
  long warm=find_short_pair(fx,0);
  TASK_CHECK(warm>=0);
  long start=fx->ends[warm];             /* exactly on a boundary */
  long last=warm+4;
  while(last<fx->naudio &&
        fx->ends[last]-fx->smallhalf < start+500)
    last++;
  TASK_CHECK(last<fx->naudio);
  long end=fx->ends[last]-fx->smallhalf-10;
  TASK_CHECK(cut_and_check(fx,start,end)==0);
  return 0;
}

/* ---------------- Pages group ---------------- */

static int case_page_layout(void){
  fixture_t *fx; TASK_CHECK(fx_get(&fx)==0);
  long warm=find_short_pair(fx,0);
  TASK_CHECK(warm>=0);
  long start=fx->ends[warm]+11;
  long last=warm+6;
  while(last<fx->naudio &&
        fx->ends[last]-fx->smallhalf < start+700)
    last++;
  TASK_CHECK(last<fx->naudio);
  long end=fx->ends[last]-fx->smallhalf-5;
  TASK_CHECK(cut_and_check(fx,start,end)==0);
  return 0;
}

/* A long block inside the retained body (not at the head) must cut exactly
   and survive the page reorganization. */
static int case_long_block_in_body(void){
  fixture_t *fx; TASK_CHECK(fx_get(&fx)==0);
  long warm=find_short_pair(fx,0);
  TASK_CHECK(warm>=0);
  long start=fx->ends[warm]+23;
  long last=warm+3;
  int have_long=0;
  while(last<fx->naudio){
    if(fx->blockhalf[last]==fx->longhalf)have_long=1;
    long end=fx->ends[last]-fx->smallhalf-3;
    if(have_long && end>start+300){
      TASK_CHECK(cut_and_check(fx,start,end)==0);
      return 0;
    }
    last++;
  }
  TASK_CHECK(0);
  return 0;
}

/* A cut ending on the source's final packet, exercising its existing tail
   trim (the encoder already trims encoder delay/padding). */
static int case_source_end_trim(void){
  fixture_t *fx; TASK_CHECK(fx_get(&fx)==0);
  long warm=find_short_pair(fx,0);
  TASK_CHECK(warm>=0);
  long start=fx->ends[warm]+15;
  long last=fx->naudio-1;
  long end=fx->total-40;
  if(end>fx->ends[last]-fx->smallhalf)
    end=fx->ends[last]-fx->smallhalf;
  TASK_CHECK(end>start);
  TASK_CHECK(cut_and_check(fx,start,end)==0);
  return 0;
}

/* ---------------- Unsupported group ---------------- */

static int case_same_contribution(void){
  fixture_t *fx; TASK_CHECK(fx_get(&fx)==0);
  long warm=find_short_pair(fx,0);
  TASK_CHECK(warm>=0);
  long start=fx->ends[warm]+5;
  long end=fx->ends[warm]+40;            /* still inside warm contribution */
  sink_t sink;
  memset(&sink,0,sizeof(sink));
  TASK_CHECK(run_cut(fx,start,end,&sink)==OV_EINVAL);
  TASK_CHECK(sink.len==0);
  free(sink.data);
  return 0;
}

static int case_bad_ranges(void){
  fixture_t *fx; TASK_CHECK(fx_get(&fx)==0);
  sink_t sink;
  memset(&sink,0,sizeof(sink));
  mem_t m={fx->bytes,fx->nbytes,0};
  ov_callbacks cb={mem_read,mem_seek,mem_close,mem_tell};
  OggVorbis_File vf;
  TASK_CHECK(ov_open_callbacks(&m,&vf,NULL,0,cb)==0);
  TASK_CHECK(ov_pcm_cut(&vf,100,100,OUT_SERIAL,sink_write,&sink)==OV_EINVAL);
  TASK_CHECK(ov_pcm_cut(&vf,200,100,OUT_SERIAL,sink_write,&sink)==OV_EINVAL);
  TASK_CHECK(ov_pcm_cut(&vf,-1,100,OUT_SERIAL,sink_write,&sink)==OV_EINVAL);
  TASK_CHECK(ov_pcm_cut(&vf,0,fx->total+1,OUT_SERIAL,sink_write,&sink)==OV_EINVAL);
  TASK_CHECK(ov_pcm_cut(&vf,0,0,OUT_SERIAL,sink_write,&sink)==OV_EINVAL);
  TASK_CHECK(sink.len==0);
  ov_clear(&vf);
  free(sink.data);
  return 0;
}

static int case_long_preroll_rejected(void){
  fixture_t *fx; TASK_CHECK(fx_get(&fx)==0);
  long warm=0;
  while(warm+1<fx->naudio &&
        fx->blockhalf[warm]!=fx->longhalf)
    warm++;
  TASK_CHECK(warm+1<fx->naudio);
  long start=fx->ends[warm]+10;
  long end=start+800;
  sink_t sink;
  memset(&sink,0,sizeof(sink));
  TASK_CHECK(run_cut(fx,start,end,&sink)==OV_EINVAL);
  free(sink.data);
  return 0;
}

/* A failing write callback returns OV_EREAD and leaves the source handle
   usable for a subsequent ov_pcm_seek()/read. */
static int case_write_fail_reseek(void){
  fixture_t *fx; TASK_CHECK(fx_get(&fx)==0);
  long warm=find_short_pair(fx,0);
  TASK_CHECK(warm>=0);
  long start=fx->ends[warm]+9;
  long last=warm+5;
  while(last<fx->naudio &&
        fx->ends[last]-fx->smallhalf < start+500)
    last++;
  TASK_CHECK(last<fx->naudio);
  long end=fx->ends[last]-fx->smallhalf-8;

  mem_t m={fx->bytes,fx->nbytes,0};
  ov_callbacks cb={mem_read,mem_seek,mem_close,mem_tell};
  OggVorbis_File vf;
  TASK_CHECK(ov_open_callbacks(&m,&vf,NULL,0,cb)==0);

  sink_t sink;
  memset(&sink,0,sizeof(sink));
  sink.fail_after=2;
  TASK_CHECK(ov_pcm_cut(&vf,start,end,OUT_SERIAL,sink_write,&sink)==OV_EREAD);
  free(sink.data);

  /* a second, untouched handle over the same source gives the reference for
     what a seek to 'start' must produce */
  mem_t m2={fx->bytes,fx->nbytes,0};
  OggVorbis_File ref_vf;
  TASK_CHECK(ov_open_callbacks(&m2,&ref_vf,NULL,0,cb)==0);

  TASK_CHECK(ov_pcm_seek(&vf,start)==0);
  TASK_CHECK(ov_pcm_seek(&ref_vf,start)==0);
  float **p,**rp;
  int link,rlink;
  long got=0;
  double maxerr=0;
  while(got<200){
    long n=ov_read_float(&vf,&p,200-got,&link);
    long rn2=ov_read_float(&ref_vf,&rp,200-got,&rlink);
    TASK_CHECK(n>0 && n==rn2);
    for(long i=0;i<n;i++){
      double e=fabs(p[0][i]-rp[0][i]);
      if(e>maxerr)maxerr=e;
      got++;
    }
  }
  TASK_CHECK(got==200&&maxerr==0.0);
  ov_clear(&vf);
  ov_clear(&ref_vf);
  return 0;
}

const struct task_case task_cases[] = {
  {"Overlap","overlap_interior",        case_overlap_interior},
  {"Overlap","overlap_boundary",        case_overlap_boundary},
  {"Pages",  "page_layout",             case_page_layout},
  {"Pages",  "long_block_in_body",      case_long_block_in_body},
  {"Pages",  "source_end_trim",         case_source_end_trim},
  {"Unsupported","same_contribution",   case_same_contribution},
  {"Unsupported","bad_ranges",          case_bad_ranges},
  {"Unsupported","long_preroll_rejected",case_long_preroll_rejected},
  {"Unsupported","write_fail_reseek",   case_write_fail_reseek},
};
const size_t task_case_count=sizeof(task_cases)/sizeof(task_cases[0]);
