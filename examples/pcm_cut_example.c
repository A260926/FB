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

/* pcm_cut_example.c
 *
 * Cuts a PCM sample interval out of an Ogg Vorbis file without decoding and
 * re-encoding, writing the result as a standalone, playable Ogg Vorbis
 * stream.  Run as:
 *
 *   pcm_cut_example input.ogg output.ogg start_sample end_sample [serial]
 */

#include <stdio.h>
#include <stdlib.h>

#include "vorbis/vorbisfile.h"

static size_t write_callback(const void *ptr,size_t size,size_t nmemb,
                             void *datasource){
  return fwrite(ptr,size,nmemb,(FILE *)datasource);
}

int main(int argc,char **argv){
  if(argc<5){
    fprintf(stderr,
            "usage: %s input.ogg output.ogg start_sample end_sample "
            "[serial]\n",argv[0]);
    return 1;
  }

  const char *inpath=argv[1];
  const char *outpath=argv[2];
  ogg_int64_t start=(ogg_int64_t)atoll(argv[3]);
  ogg_int64_t end=(ogg_int64_t)atoll(argv[4]);
  long serial=(argc>=6? atol(argv[5]) : 0x4355544cL); /* "CUTL" */

  OggVorbis_File vf;
  int rc=ov_fopen(inpath,&vf);
  if(rc<0){
    fprintf(stderr,"could not open '%s': %d\n",inpath,rc);
    return 1;
  }
  if(!ov_seekable(&vf)){
    fprintf(stderr,"'%s' is not seekable\n",inpath);
    ov_clear(&vf);
    return 1;
  }

  FILE *out=fopen(outpath,"wb");
  if(!out){
    fprintf(stderr,"could not open '%s' for writing\n",outpath);
    ov_clear(&vf);
    return 1;
  }

  rc=ov_pcm_cut(&vf,start,end,serial,write_callback,out);
  if(rc<0){
    fprintf(stderr,"ov_pcm_cut failed for [%lld,%lld): %d\n",
            (long long)start,(long long)end,rc);
    fclose(out);
    ov_clear(&vf);
    return 1;
  }

  if(fclose(out)!=0){
    fprintf(stderr,"error closing '%s'\n",outpath);
    ov_clear(&vf);
    return 1;
  }

  printf("wrote %lld samples (%lld..%lld) to %s\n",
         (long long)(end-start),(long long)start,(long long)end,outpath);

  /* the source handle stays usable; demonstrate a normal seek/read */
  if(ov_pcm_total(&vf,-1)>start){
    rc=ov_pcm_seek(&vf,start);
    if(rc==0)
      printf("source handle still usable; seeked back to %lld\n",
             (long long)start);
  }

  ov_clear(&vf);
  return 0;
}
