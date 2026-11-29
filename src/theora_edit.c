/********************************************************************
 *                                                                  *
 * THIS FILE IS PART OF THE Ogg CONTAINER SOURCE CODE.              *
 * USE, DISTRIBUTION AND REPRODUCTION OF THIS LIBRARY SOURCE IS     *
 * GOVERNED BY A BSD-STYLE SOURCE LICENSE INCLUDED WITH THIS SOURCE *
 * IN 'COPYING'. PLEASE READ THESE TERMS BEFORE DISTRIBUTING.       *
 *                                                                  *
 ********************************************************************

 function: write a Theora splice plan as a fresh Ogg stream

 The selected packets are re-read from the original source file and
 re-paged with the libogg stream layer (ogg_stream_packetin /
 ogg_stream_pageout / ogg_stream_flush); source pages are never
 copied and checksums are never patched.  Every call initializes a
 brand new output state, so one plan can be written repeatedly with
 different serial numbers, and a failed write (for example an output
 I/O error) can simply be retried from the start of the plan.

 ********************************************************************/

#include <stdlib.h>
#include <string.h>

#include "theora_edit_internal.h"

/* Emit one page; any short write is an immediate I/O error. */
static int write_page(FILE *f,const ogg_page *pg){
  if(pg->header_len>0&&
     fwrite(pg->header,1,(size_t)pg->header_len,f)!=(size_t)pg->header_len)
    return -1;
  if(pg->body_len>0&&
     fwrite(pg->body,1,(size_t)pg->body_len,f)!=(size_t)pg->body_len)
    return -1;
  return 0;
}

/* Re-read one packet's bytes from the source file into buf. */
static int read_packet(FILE *f,const ogg_theora_frame *fr,unsigned char *buf){
  uint64_t off=0;
  uint32_t i;
  for(i=0;i<fr->nfrag;i++){
    const ogg_theora_frag *g=&fr->frags[i];
    if(!g->length)continue;
    if(fseek(f,(long)g->offset,SEEK_SET))return -1;
    if(fread(buf+off,1,(size_t)g->length,f)!=(size_t)g->length)return -1;
    off+=g->length;
  }
  return 0;
}

int ogg_theora_plan_write(ogg_theora_plan *plan,FILE *output,int serial){
  ogg_stream_state os;
  ogg_page pg;
  ogg_packet op;
  unsigned char *buf;
  size_t i;
  int rc=1;

  if(!plan||!output)return 1;
  if(output==plan->source)return 1;
  if(ogg_stream_init(&os,serial))return 1;
  buf=malloc(plan->max_packet?(size_t)plan->max_packet:1);
  if(!buf){
    ogg_stream_clear(&os);
    return 1;
  }

  /* the three headers of the first selected stream; the first page
     carries the identification header alone (BOS) */
  for(i=0;i<3;i++){
    memset(&op,0,sizeof(op));
    op.packet=plan->ohdr[i];
    op.bytes=(long)plan->ohdr_len[i];
    op.granulepos=0;
    if(ogg_stream_packetin(&os,&op))goto done;
    if(i==0){
      while(ogg_stream_flush(&os,&pg))
        if(write_page(output,&pg))goto done;
    }
  }
  while(ogg_stream_flush(&os,&pg))
    if(write_page(output,&pg))goto done;

  /* the frame program; every packet keeps its original bytes and
     gets its rebased granule position, and only the final data
     packet is marked end-of-stream */
  for(i=0;i<plan->nout;i++){
    const ogg_theora_outframe *of=&plan->out[i];
    const ogg_theora_frame *fr=&plan->streams[of->stream].frames[of->frame];
    if(read_packet(plan->source,fr,buf))goto done;
    memset(&op,0,sizeof(op));
    op.packet=buf;
    op.bytes=(long)fr->size;
    op.granulepos=of->granule;
    op.e_o_s=(i+1==plan->nout);
    if(ogg_stream_packetin(&os,&op))goto done;
    while(ogg_stream_pageout(&os,&pg))
      if(write_page(output,&pg))goto done;
  }
  while(ogg_stream_flush(&os,&pg))
    if(write_page(output,&pg))goto done;
  rc=0;

done:
  free(buf);
  ogg_stream_clear(&os);
  return rc;
}
