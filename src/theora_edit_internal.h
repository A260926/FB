/********************************************************************
 *                                                                  *
 * THIS FILE IS PART OF THE Ogg CONTAINER SOURCE CODE.              *
 * USE, DISTRIBUTION AND REPRODUCTION OF THIS LIBRARY SOURCE IS     *
 * GOVERNED BY A BSD-STYLE SOURCE LICENSE INCLUDED WITH THIS SOURCE *
 * IN 'COPYING'. PLEASE READ THESE TERMS BEFORE DISTRIBUTING.       *
 *                                                                  *
 ********************************************************************

 function: shared internals for the Theora splice planner
           (theora_index.c) and writer (theora_edit.c); not part of
           the public API

 ********************************************************************/
#ifndef OGG_THEORA_EDIT_INTERNAL_H
#define OGG_THEORA_EDIT_INTERNAL_H

#include <ogg/theora_edit.h>
#include <ogg/ogg.h>

/* A contiguous run of source-file bytes belonging to one packet.  A
   packet that spans pages is described by several fragments. */
typedef struct {
  uint64_t offset; /* absolute offset in the source file */
  uint64_t length; /* fragment length in bytes */
} ogg_theora_frag;

/* Index record for one frame (data) packet of a source stream. */
typedef struct {
  uint64_t size;          /* total packet size in bytes */
  uint32_t nfrag;         /* number of fragments */
  int keyframe;           /* nonzero for keyframes */
  ogg_theora_frag *frags; /* nfrag fragments, in order */
} ogg_theora_frame;

/* One parsed logical stream of the source. */
typedef struct {
  uint32_t serial;
  uint32_t fps_num;
  uint32_t fps_den;
  unsigned shift; /* theora keyframe granule shift */
  uint64_t nframes;
  ogg_theora_frame *frames;
  /* copies of the three header packets */
  unsigned char *hdr[3];
  uint64_t hdr_len[3];
} ogg_theora_stream;

/* One frame of the flattened output program. */
typedef struct {
  uint32_t stream;       /* source stream index */
  uint64_t frame;        /* frame index within that stream */
  ogg_int64_t granule;   /* rebased granule position for output */
} ogg_theora_outframe;

struct ogg_theora_plan {
  FILE *source; /* not owned */

  /* output stream parameters (from the first selected stream) */
  unsigned char *ohdr[3]; /* copies of the three header packets */
  size_t ohdr_len[3];
  uint32_t fps_num;
  uint32_t fps_den;
  unsigned shift;

  /* packet index of the whole source */
  size_t nstreams;
  ogg_theora_stream *streams;

  /* flattened output program */
  size_t nout;
  ogg_theora_outframe *out;
  uint64_t max_packet; /* largest output packet size */
};

#endif /* OGG_THEORA_EDIT_INTERNAL_H */
