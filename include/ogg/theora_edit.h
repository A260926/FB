/********************************************************************
 *                                                                  *
 * THIS FILE IS PART OF THE Ogg CONTAINER SOURCE CODE.              *
 * USE, DISTRIBUTION AND REPRODUCTION OF THIS LIBRARY SOURCE IS     *
 * GOVERNED BY A BSD-STYLE SOURCE LICENSE INCLUDED WITH THIS SOURCE *
 * IN 'COPYING'. PLEASE READ THESE TERMS BEFORE DISTRIBUTING.       *
 *                                                                  *
 ********************************************************************

 function: recompression-free Theora segment splicing over chained
           Ogg streams

 A plan describes a montage of frame-exact cuts taken from one or
 more concatenated (chained) Theora logical streams.  Building a plan
 parses and validates the whole source; writing a plan re-reads the
 selected packets from the source and re-pages them into a single new
 Theora stream whose granule positions start from zero.  No video
 data is re-encoded and no codec library beyond libogg is used.

 ********************************************************************/
#ifndef OGG_THEORA_EDIT_H
#define OGG_THEORA_EDIT_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

/* An opaque montage plan.  Created by ogg_theora_plan_create(),
   consumed by ogg_theora_plan_write(), released by
   ogg_theora_plan_destroy(). */
typedef struct ogg_theora_plan ogg_theora_plan;

/* One edit-list entry: the half-open, zero-based frame interval
   [begin, end) of the logical stream numbered `stream`.  begin must
   land exactly on a keyframe; end may fall in the middle of a GOP.
   Segments may be listed in any order and may overlap or repeat. */
typedef struct {
  uint32_t stream;
  uint64_t begin;
  uint64_t end;
} ogg_theora_cut;

/* Validate the source and build a plan.  `source` is read from the
   beginning of the file and must be seekable; the caller keeps it
   open for the lifetime of the plan.  On success *out receives the
   plan and 0 is returned.  On any failure *out is set to NULL and a
   nonzero value is returned.  *out is always cleared first. */
int ogg_theora_plan_create(FILE *source, const ogg_theora_cut *cuts,
                           size_t count, ogg_theora_plan **out);

/* Write the planned stream to `output` using `serial` as the new
   stream serial number.  Packets are re-read from the original
   source and re-paged with the libogg stream layer; each call starts
   from a fresh output state, so a plan may be written any number of
   times with different serials.  `output` must not be the same FILE
   as the plan's source.  Returns 0 on success, nonzero on failure
   (including output I/O errors, which abort immediately; bytes
   already written are left as-is and the write may simply be
   retried). */
int ogg_theora_plan_write(ogg_theora_plan *plan, FILE *output, int serial);

/* Release a plan (NULL is accepted).  Does not close the source. */
void ogg_theora_plan_destroy(ogg_theora_plan *plan);

#ifdef __cplusplus
}
#endif

#endif /* OGG_THEORA_EDIT_H */
