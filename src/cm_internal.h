/*
** Internal declarations shared between the cmixer core and the retimed
** source implementation in cm_retime.c.  Not part of the public API.
*/

#ifndef CM_INTERNAL_H
#define CM_INTERNAL_H

#include "cmixer.h"

#define CM_BUFFER_SIZE    (512)
#define CM_BUFFER_MASK    (CM_BUFFER_SIZE - 1)
#define CM_FX_BITS        (12)
#define CM_FX_UNIT        (1 << CM_FX_BITS)
#define CM_FX_MASK        (CM_FX_UNIT - 1)
#define CM_FX_FROM_FLOAT(f)  ((f) * CM_FX_UNIT)

typedef struct {
  double l;
  double r;
} cm_Stereo64;

/* The cm_Source fields used by cm_retime.c. */
struct cm_Source {
  cm_Source *next;                        /* Next source in list */
  cm_Int16 buffer[CM_BUFFER_SIZE];        /* Ring buffer with raw stereo PCM */
  cm_EventHandler handler;                /* Event handler */
  void *udata;                            /* Stream's udata (from cm_SourceInfo) */
  int samplerate;                         /* Stream's native samplerate */
  int length;                             /* Stream's length in frames */
  int end;                                /* End index for the current play-through */
  int state;                              /* Current state (playing|paused|stopped) */
  cm_Int64 position;                      /* Current playhead position (fixed point) */
  int lgain, rgain;                       /* Left and right gain (fixed point) */
  int rate;                               /* Playback rate (fixed point) */
  int nextfill;                           /* Next frame idx where the buffer needs to be filled */
  int loop;                               /* Whether the source will loop when `end` is reached */
  int rewind;                             /* Whether the source will rewind before playing */
  int active;                             /* Whether the source is part of `sources` list */
  double gain;                            /* Gain set by `cm_set_gain()` */
  double pan;                             /* Pan set by `cm_set_pan()` */

  /* Baked output of a retimed source (NULL for ordinary sources).  It is
  ** stored as doubles so that several folds of the same signal can add up
  ** and later cancel against other sources without being clipped early. */
  cm_Stereo64 *baked;
  int baked_frames;
};

/* Register an error message in the mixer's global error slot. */
const char* cm_set_error(const char *msg);

/* Source construction helpers (implemented in cmixer.c). */
cm_Source* cm_source_alloc(void);
void cm_source_setup(cm_Source *src, const cm_SourceInfo *info);
int cm_master_samplerate(void);

#endif
