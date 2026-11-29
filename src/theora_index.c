/********************************************************************
 *                                                                  *
 * THIS FILE IS PART OF THE Ogg CONTAINER SOURCE CODE.              *
 * USE, DISTRIBUTION AND REPRODUCTION OF THIS LIBRARY SOURCE IS     *
 * GOVERNED BY A BSD-STYLE SOURCE LICENSE INCLUDED WITH THIS SOURCE *
 * IN 'COPYING'. PLEASE READ THESE TERMS BEFORE DISTRIBUTING.       *
 *                                                                  *
 ********************************************************************

 function: parse and validate chained Ogg/Theora sources and build
           recompression-free splice plans (see ogg/theora_edit.h)

 The whole source is scanned once.  Pages are read directly from the
 file so that every byte is accounted for: bad capture patterns, CRC
 mismatches, page sequence holes, orphaned continued packets,
 truncated pages and trailing garbage are all hard errors rather than
 being skipped the way a synchronizing decoder would skip them.

 ********************************************************************/

#include <stdlib.h>
#include <string.h>

#include "theora_edit_internal.h"

#define THEORA_ID_LEN 42 /* identification header size for 3.2.x */
#define THEORA_MAX_SEGMENTS 255

/* ---------------------------------------------------------------- */
/* little/big endian helpers                                        */

static uint32_t get_le32(const unsigned char *p){
  return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|
         ((uint32_t)p[3]<<24);
}

static uint64_t get_le64(const unsigned char *p){
  uint64_t v=0;
  int i;
  for(i=7;i>=0;i--)v=(v<<8)|p[i];
  return v;
}

static uint32_t get_be32(const unsigned char *p){
  return ((uint32_t)p[0]<<24)|((uint32_t)p[1]<<16)|((uint32_t)p[2]<<8)|
         (uint32_t)p[3];
}

/* ---------------------------------------------------------------- */
/* plan teardown                                                     */

static void stream_clear(ogg_theora_stream *st){
  uint64_t i;
  if(st->frames){
    for(i=0;i<st->nframes;i++)free(st->frames[i].frags);
    free(st->frames);
  }
  free(st->hdr[0]);
  free(st->hdr[1]);
  free(st->hdr[2]);
  memset(st,0,sizeof(*st));
}

void ogg_theora_plan_destroy(ogg_theora_plan *p){
  if(p){
    size_t i;
    for(i=0;i<p->nstreams;i++)stream_clear(&p->streams[i]);
    free(p->streams);
    free(p->out);
    free(p->ohdr[0]);
    free(p->ohdr[1]);
    free(p->ohdr[2]);
    free(p);
  }
}

/* ---------------------------------------------------------------- */
/* parser state                                                      */

typedef struct {
  /* current packet assembly */
  ogg_theora_frag *frags;
  size_t nfrag;
  size_t afrag;
  uint64_t psize;
  unsigned char first;   /* first byte of the current packet */
  unsigned char *bytes;  /* assembled bytes (header packets only) */
  size_t nbytes;
  size_t abytes;
  int partial;           /* current packet continues on the next page */
  /* per-stream running state */
  uint64_t npackets;     /* packets completed in the current stream */
  int64_t last_key;      /* most recent keyframe index, -1 if none */
} theora_parse;

static void parse_reset_stream(theora_parse *ps){
  ps->nfrag=0;
  ps->psize=0;
  ps->nbytes=0;
  ps->partial=0;
  ps->npackets=0;
  ps->last_key=-1;
}

/* Read one page at the current file position.
   Returns 1 on success, 0 on a clean end of file, -1 on any malformed
   or unreadable input.  hdr must hold 27+THEORA_MAX_SEGMENTS bytes. */
static int read_page(FILE *f,unsigned char *hdr,unsigned char **body,
                     size_t *bodycap,long *bodylen){
  size_t got;
  int nseg,i;
  long blen=0;

  got=fread(hdr,1,27,f);
  if(got==0)return ferror(f)?-1:0;
  if(got<27)return -1;              /* truncated page header */
  if(memcmp(hdr,"OggS",4))return -1;/* garbage between pages */
  nseg=hdr[26];
  if(nseg>0&&fread(hdr+27,1,(size_t)nseg,f)!=(size_t)nseg)return -1;
  for(i=0;i<nseg;i++)blen+=hdr[27+i];
  if((size_t)blen>*bodycap){
    unsigned char *nb=realloc(*body,(size_t)blen?(size_t)blen:1);
    if(!nb)return -1;
    *body=nb;
    *bodycap=(size_t)blen;
  }
  if(blen>0&&fread(*body,1,(size_t)blen,f)!=(size_t)blen)return -1;
  *bodylen=blen;
  return 1;
}

/* Verify the page CRC; hdr/body are the raw page bytes. */
static int check_crc(unsigned char *hdr,long hlen,unsigned char *body,
                     long blen){
  ogg_page pg;
  unsigned char saved[4];
  memcpy(saved,hdr+22,4);
  memset(hdr+22,0,4);
  pg.header=hdr;
  pg.header_len=hlen;
  pg.body=body;
  pg.body_len=blen;
  ogg_page_checksum_set(&pg);
  return memcmp(hdr+22,saved,4)?-1:0;
}

/* Validate the identification header and lift the stream parameters
   out of it.  Only Theora 3.2.1 is supported. */
static int parse_id_header(const unsigned char *b,size_t n,
                           ogg_theora_stream *st){
  uint32_t fps_num,fps_den;
  unsigned shift;
  if(n!=THEORA_ID_LEN)return -1;
  if(b[0]!=0x80||memcmp(b+1,"theora",6))return -1;
  if(b[7]!=3||b[8]!=2||b[9]!=1)return -1; /* version 3.2.1 only */
  fps_num=get_be32(b+22);
  fps_den=get_be32(b+26);
  if(!fps_num||!fps_den)return -1;        /* zero frame rate */
  shift=((unsigned)(b[40]&3)<<3)|((unsigned)b[41]>>5);
  if(shift>31)return -1;                  /* illegal shift */
  st->fps_num=fps_num;
  st->fps_den=fps_den;
  st->shift=shift;
  return 0;
}

/* A packet has been fully assembled; validate and index it. */
static int packet_done(theora_parse *ps,ogg_theora_stream *st){
  uint64_t idx=ps->npackets++;
  if(idx<3){
    /* one of the three Theora header packets */
    static const unsigned char type[3]={0x80,0x81,0x82};
    unsigned char *copy;
    if(ps->nbytes<7||ps->bytes[0]!=type[idx]||
       memcmp(ps->bytes+1,"theora",6))return -1;
    if(idx==0&&parse_id_header(ps->bytes,ps->nbytes,st))return -1;
    copy=malloc(ps->nbytes);
    if(!copy)return -1;
    memcpy(copy,ps->bytes,ps->nbytes);
    st->hdr[idx]=copy;
    st->hdr_len[idx]=ps->nbytes;
  }else{
    /* a data packet: exactly one frame */
    uint64_t n=idx-3;
    uint64_t k;
    ogg_theora_frame *nf;
    int key;
    if(ps->psize==0){
      key=0; /* zero-byte repeat frame: legal, never a keyframe */
    }else{
      if(ps->first&0x80)return -1; /* header packet inside the data */
      key=!(ps->first&0x40);
    }
    if(key){
      k=n;
      ps->last_key=(int64_t)n;
    }else{
      if(ps->last_key<0)return -1; /* frame before any keyframe */
      k=(uint64_t)ps->last_key;
    }
    /* the distance from the keyframe must fit in the granule shift */
    if(n-k>=((uint64_t)1<<st->shift))return -1;
    nf=realloc(st->frames,(size_t)(n+1)*sizeof(*st->frames));
    if(!nf)return -1;
    st->frames=nf;
    nf[n].size=ps->psize;
    nf[n].keyframe=key;
    nf[n].nfrag=(uint32_t)ps->nfrag;
    nf[n].frags=malloc(ps->nfrag*sizeof(*nf[n].frags));
    if(!nf[n].frags)return -1;
    memcpy(nf[n].frags,ps->frags,ps->nfrag*sizeof(*nf[n].frags));
    st->nframes=n+1;
  }
  ps->nfrag=0;
  ps->psize=0;
  ps->nbytes=0;
  ps->partial=0;
  return 0;
}

/* Walk the segment table of one page, assembling packets. */
static int walk_page(theora_parse *ps,ogg_theora_stream *st,
                     const unsigned char *segs,int nseg,
                     const unsigned char *body,uint64_t body_off,
                     uint32_t pageno,int *completed,uint64_t *last_idx){
  uint64_t boff=0;
  int i;
  *completed=0;
  for(i=0;i<nseg;i++){
    unsigned v=segs[i];
    if(ps->nfrag==ps->afrag){
      size_t na=ps->afrag?ps->afrag*2:16;
      ogg_theora_frag *nf=realloc(ps->frags,na*sizeof(*ps->frags));
      if(!nf)return -1;
      ps->frags=nf;
      ps->afrag=na;
    }
    ps->frags[ps->nfrag].offset=body_off+boff;
    ps->frags[ps->nfrag].length=v;
    ps->nfrag++;
    ps->psize+=v;
    if(ps->nfrag==1&&v>0)ps->first=body[boff];
    if(ps->npackets<3){
      /* keep the header packet bytes themselves */
      if(ps->nbytes+v>ps->abytes){
        size_t na=ps->abytes?ps->abytes*2:256;
        unsigned char *nb;
        while(na<ps->nbytes+v)na*=2;
        nb=realloc(ps->bytes,na);
        if(!nb)return -1;
        ps->bytes=nb;
        ps->abytes=na;
      }
      memcpy(ps->bytes+ps->nbytes,body+boff,v);
      ps->nbytes+=v;
    }
    boff+=v;
    if(v<255){
      uint64_t idx=ps->npackets;
      /* the identification header must be the only packet on the
         BOS page */
      if(idx==0&&(pageno!=0||i!=nseg-1))return -1;
      if(idx==1&&pageno==0)return -1;
      if(packet_done(ps,st))return -1;
      (*completed)++;
      *last_idx=idx;
    }else{
      ps->partial=1;
    }
  }
  return 0;
}

/* Verify the granule position of one page against the frame
   numbering of the stream: a non-negative granule belongs to the
   last packet completed on that page. */
static int check_granule(const theora_parse *ps,const ogg_theora_stream *st,
                         int64_t granule,int completed,uint64_t last_idx){
  if(!completed){
    /* no packet ends on this page: the page carries no anchor */
    return granule==-1?0:-1;
  }
  if(last_idx<3){
    /* only header packets end on this page */
    return granule==0?0:-1;
  }else{
    uint64_t n=last_idx-3;
    uint64_t k=(uint64_t)ps->last_key;
    uint64_t kbase=k+1;
    ogg_int64_t expect;
    if(ps->last_key<0)return -1;
    if(kbase>((uint64_t)INT64_MAX>>st->shift))return -1;/* granule overflow */
    expect=(ogg_int64_t)(kbase<<st->shift)+(ogg_int64_t)(n-k);
    return granule==expect?0:-1;
  }
}

/* Scan the whole source file, building the stream/frame index. */
static int plan_parse(ogg_theora_plan *p){
  theora_parse ps;
  unsigned char hdr[27+THEORA_MAX_SEGMENTS];
  unsigned char *body=NULL;
  size_t bodycap=0;
  uint64_t page_off=0;
  long cur=-1;
  uint32_t expect_pageno=0;
  int rc=-1;

  memset(&ps,0,sizeof(ps));
  parse_reset_stream(&ps);
  if(fseek(p->source,0,SEEK_SET))return -1;

  for(;;){
    long blen=0;
    long hlen;
    int r=read_page(p->source,hdr,&body,&bodycap,&blen);
    int nseg,continued,bos,eos,completed;
    int64_t granule;
    uint32_t serial,pageno;
    uint64_t last_idx=0;
    ogg_theora_stream *st;
    unsigned flags;

    if(r==0)break;
    if(r<0)goto done;
    nseg=hdr[26];
    hlen=27+nseg;
    if(hdr[4]!=0)goto done;                 /* stream structure version */
    if(check_crc(hdr,hlen,body,blen))goto done;
    flags=hdr[5];
    if(flags&~7u)goto done;                /* unknown page flags */
    continued=flags&1;
    bos=flags&2;
    eos=flags&4;
    granule=(int64_t)get_le64(hdr+6);
    serial=get_le32(hdr+14);
    pageno=get_le32(hdr+18);

    if(bos){
      ogg_theora_stream *ns;
      if(cur>=0)goto done;      /* previous stream never ended: grouped
                                   (interleaved) streams are unsupported */
      if(continued)goto done;
      if(pageno!=0)goto done;
      ns=realloc(p->streams,(p->nstreams+1)*sizeof(*p->streams));
      if(!ns)goto done;
      p->streams=ns;
      cur=(long)p->nstreams++;
      st=&p->streams[cur];
      memset(st,0,sizeof(*st));
      st->serial=serial;
      parse_reset_stream(&ps);
      expect_pageno=1;
    }else{
      if(cur<0)goto done;                 /* data before any BOS page */
      st=&p->streams[cur];
      if(serial!=st->serial)goto done;    /* interleaved foreign stream */
      if(pageno!=expect_pageno)goto done; /* page sequence hole */
      expect_pageno++;
    }

    if(continued){
      if(!ps.partial)goto done; /* orphaned continued packet */
    }else{
      if(ps.partial)goto done;  /* continuation lost */
    }

    if(walk_page(&ps,st,hdr+27,nseg,body,page_off+(uint64_t)hlen,
                 pageno,&completed,&last_idx))goto done;
    if(check_granule(&ps,st,granule,completed,last_idx))goto done;

    if(eos){
      if(ps.partial)goto done;  /* stream ends mid-packet */
      if(ps.npackets<3)goto done;/* missing Theora headers */
      cur=-1;
    }
    page_off+=(uint64_t)hlen+(uint64_t)blen;
  }
  if(cur>=0)goto done;      /* final stream has no EOS: truncated */
  if(p->nstreams==0)goto done;
  rc=0;

done:
  free(body);
  free(ps.frags);
  free(ps.bytes);
  return rc;
}

/* ---------------------------------------------------------------- */
/* cut list validation and output program                            */

static int plan_build(ogg_theora_plan *p,const ogg_theora_cut *cuts,
                      size_t count){
  uint32_t ref;
  const ogg_theora_stream *rs;
  unsigned shift;
  uint64_t total=0;
  uint64_t n=0;
  int64_t k=-1;
  size_t i;

  if(!cuts||!count)return -1;
  ref=cuts[0].stream;
  if(ref>=p->nstreams)return -1;
  rs=&p->streams[ref];
  shift=rs->shift;

  for(i=0;i<count;i++){
    const ogg_theora_cut *c=&cuts[i];
    const ogg_theora_stream *st;
    if(c->stream>=p->nstreams)return -1;
    st=&p->streams[c->stream];
    if(c->begin>=c->end)return -1;      /* empty or inverted segment */
    if(c->end>st->nframes)return -1;    /* out of range */
    if(!st->frames[c->begin].keyframe)return -1;/* begin must be a keyframe */
    if(c->stream!=ref){
      /* identification and setup must match the first selected
         stream byte for byte; the comment header may differ */
      if(st->hdr_len[0]!=rs->hdr_len[0]||
         memcmp(st->hdr[0],rs->hdr[0],(size_t)rs->hdr_len[0]))return -1;
      if(st->hdr_len[2]!=rs->hdr_len[2]||
         memcmp(st->hdr[2],rs->hdr[2],(size_t)rs->hdr_len[2]))return -1;
    }
    total+=c->end-c->begin;
    if(total>(uint64_t)SIZE_MAX/sizeof(ogg_theora_outframe))return -1;
  }

  p->out=malloc((size_t)total*sizeof(*p->out));
  if(!p->out)return -1;
  for(i=0;i<count;i++){
    const ogg_theora_cut *c=&cuts[i];
    const ogg_theora_stream *st=&p->streams[c->stream];
    uint64_t f;
    for(f=c->begin;f<c->end;f++){
      const ogg_theora_frame *fr=&st->frames[f];
      uint64_t kbase;
      ogg_int64_t granule;
      if(fr->keyframe)k=(int64_t)n;
      /* k is never negative here: every segment opens with a keyframe */
      kbase=(uint64_t)k+1;
      if(kbase>((uint64_t)INT64_MAX>>shift))return -1;
      granule=(ogg_int64_t)(kbase<<shift)+(ogg_int64_t)(n-(uint64_t)k);
      p->out[n].stream=c->stream;
      p->out[n].frame=f;
      p->out[n].granule=granule;
      if(fr->size>p->max_packet)p->max_packet=fr->size;
      n++;
    }
  }
  p->nout=(size_t)n;

  /* the output keeps the three headers of the first selected stream */
  for(i=0;i<3;i++){
    p->ohdr[i]=malloc((size_t)rs->hdr_len[i]);
    if(!p->ohdr[i])return -1;
    memcpy(p->ohdr[i],rs->hdr[i],(size_t)rs->hdr_len[i]);
    p->ohdr_len[i]=(size_t)rs->hdr_len[i];
  }
  p->fps_num=rs->fps_num;
  p->fps_den=rs->fps_den;
  p->shift=rs->shift;

  /* the per-stream header copies were only needed for validation;
     the plan keeps just the index, the byte ranges and the three
     output headers */
  for(i=0;i<p->nstreams;i++){
    ogg_theora_stream *st=&p->streams[i];
    int j;
    for(j=0;j<3;j++){
      free(st->hdr[j]);
      st->hdr[j]=NULL;
      st->hdr_len[j]=0;
    }
  }
  return 0;
}

/* ---------------------------------------------------------------- */

int ogg_theora_plan_create(FILE *source,const ogg_theora_cut *cuts,
                           size_t count,ogg_theora_plan **out){
  ogg_theora_plan *p;
  if(!out)return 1;
  *out=NULL;
  if(!source||!cuts||!count)return 1;
  p=calloc(1,sizeof(*p));
  if(!p)return 1;
  p->source=source;
  if(plan_parse(p))goto fail;
  if(plan_build(p,cuts,count))goto fail;
  *out=p;
  return 0;
fail:
  ogg_theora_plan_destroy(p);
  return 1;
}
