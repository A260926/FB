/*****************************************************************************
 *
 *  XVID MPEG-4 VIDEO CODEC
 *  - Incremental VOP unpacker (internal header) -
 *
 *  This program is free software ; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation ; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY ; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 ****************************************************************************/

#ifndef _UNPACKER_H_
#define _UNPACKER_H_

#include "xvid.h"
#include "decoder.h"
#include "portab.h"

typedef struct s_unpack_out
{
	int flags;
	int type;
	int sample;
	int segment;
	int image_id;
	uint64_t display_time;
	uint64_t time_scale;
	unsigned char *bytes;
	int length;
	struct s_unpack_out *next;
} UNPACK_OUT;

typedef struct s_unpack_mark
{
	int sample;
	int flags;
	struct s_unpack_mark *next;
} UNPACK_MARK;

typedef struct
{
	DECODER dec;			/* committed header/time state (no pixel buffers) */
	uint16_t *mat_commit;	/* committed quantizer matrices */
	uint16_t *mat_work;		/* scratch matrices for a pending sample */

	int segment;			/* last accepted segment number, -1 before first */
	int vol_seen;			/* current segment has had a VOL parsed */
	int vol_exported;		/* current segment's init block already exported */

	int pending_valid;		/* a reference picture awaits presentation */
	uint64_t pending_time;	/* its presentation tick */
	int pending_id;			/* its image identity */

	int next_image_id;		/* monotonically increasing picture identity */

	int flushed;

	UNPACK_OUT *q_head, *q_tail;	/* queued outputs, delivered once */
	UNPACK_OUT *delivered;		/* read but not yet released */

	UNPACK_MARK *marks;			/* archive-index marks by sample */
} UNPACKER;

int unpacker_create(xvid_unpack_create_t *create);
int unpacker_destroy(UNPACKER *unp);
int unpacker_sample(UNPACKER *unp, xvid_unpack_sample_t *sample);
int unpacker_read(UNPACKER *unp, xvid_unpack_out_t *out);
int unpacker_flush(UNPACKER *unp);
int unpacker_mark(UNPACKER *unp, xvid_unpack_mark_t *mark);
int unpacker_release(UNPACKER *unp);

#endif /* _UNPACKER_H_ */
