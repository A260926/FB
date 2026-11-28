/*****************************************************************************
 *
 *  Xvid Bit Rate Controller Library
 *  - VBR 2 pass bitrate controller, test accessors -
 *
 *  These helpers let the in-tree VFR tests (tests/vfr_2pass.c) inspect the
 *  second pass rate controller state (planned curve, timing table, VBV
 *  status) without exposing the whole context layout. They are not an
 *  installed, public API. The handle is the value returned by
 *  xvid_plugin_2pass2(..., XVID_PLG_CREATE, ...) through param2.
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 ****************************************************************************/

#ifndef _PLUGIN_2PASS2_INTERNAL_H_
#define _PLUGIN_2PASS2_INTERNAL_H_

#include "../portab.h"
#include "../xvid.h"

/* Stats file timing extension magic strings */
#define VFR_TIMING_MAGIC   "# XVID_TIMING_V1"
#define VFR_DURATION_MAGIC "# XVID_DURATION"

/* VBV check return flags */
#define VBV_COMPLIANT 0
#define VBV_UNDERFLOW 1  /* video buffer runs empty */
#define VBV_OVERFLOW  2  /* doesn't exist for VBR encoding */
#define VBV_PEAKRATE  4  /* peak bitrate (within 1s) violated */

/* timing/table introspection */
int      xvid_rc2_test_is_vfr(void * handle);
int      xvid_rc2_test_num_frames(void * handle);
int64_t  xvid_rc2_test_fincr(void * handle, int frame);
int64_t  xvid_rc2_test_tstart(void * handle, int frame);
int64_t  xvid_rc2_test_total_fincr(void * handle);
uint64_t xvid_rc2_test_target(void * handle);

/* planned curve (post scaling) */
int      xvid_rc2_test_scaled_length(void * handle, int frame);
int      xvid_rc2_test_stat_length(void * handle, int frame);
int      xvid_rc2_test_stat_type(void * handle, int frame);
/* test only: force a planned frame size so the VBV time model can be driven
 * with deterministic inputs */
void     xvid_rc2_test_set_scaled_length(void * handle, int frame, int len);

/* run the VBV check / scaling against the current planned curve */
int      xvid_rc2_test_check_vbv(void * handle);
int      xvid_rc2_test_scale_vbv(void * handle);

#endif /* _PLUGIN_2PASS2_INTERNAL_H_ */
