/*****************************************************************************
 *
 *  XVID MPEG-4 VIDEO CODEC
 *  - Incremental VOP unpacker -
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
 *  You should have received a copy of the GNU General Public License
 *  along with this program ; if not, write to the Free Software
 *  Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307 USA
 *
 ****************************************************************************/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "unpacker.h"
#include "bitstream/bitstream.h"
#include "quant/quant_matrix.h"
#include "utils/mem_align.h"

/* extra bytes appended to the parse copy so the bit reader may over-read */
#define UNPACK_PARSE_PAD 8

/*****************************************************************************
 * small helpers
 ****************************************************************************/

static void *
zero_alloc(size_t size)
{
	void *p = xvid_malloc(size, CACHE_LINE);
	if (p != NULL)
		memset(p, 0, size);
	return p;
}

static unsigned char *
copy_bytes(const unsigned char *src, int length)
{
	unsigned char *p;
	if (length <= 0)
		return NULL;
	p = xvid_malloc(length, CACHE_LINE);
	if (p != NULL)
		memcpy(p, src, length);
	return p;
}

/* first start code (00 00 01 xx) at or after 'from', or -1.
 * 'code' selects the byte after 00 00 01; -1 matches any start code and
 * VIDOBJLAY_START_CODE matches the 0x20..0x2f video_object_layer range. */
static int
find_start_code(const unsigned char *buf, int length, int from, int code)
{
	int i;
	if (from < 0)
		from = 0;
	for (i = from; i + 3 < length; i++) {
		int b;
		if (!(buf[i] == 0 && buf[i + 1] == 0 && buf[i + 2] == 1))
			continue;
		b = buf[i + 3];
		if (code < 0)
			return i;
		if (code == VIDOBJLAY_START_CODE) {
			if (b >= 0x20 && b <= 0x2f)
				return i;
		} else if (b == (code & 0xff))
			return i;
	}
	return -1;
}

/* end of the VOP that starts at 'start': the next start code, else EOF.
 * The 00 00 01 bytes of the following start code are excluded. */
static int
extent_end(const unsigned char *buf, int length, int start)
{
	int next = find_start_code(buf, length, start + 4, -1);
	return (next < 0) ? length : next;
}

/* the 2-bit vop_coding_type that follows the VOP start code at 'off' */
static int
raw_coding_type(const unsigned char *buf, int off)
{
	int b0 = (off + 4) * 8;
	int v = (buf[b0 >> 3] >> (7 - (b0 & 7))) & 1;
	int b1 = b0 + 1;
	v = (v << 1) | ((buf[b1 >> 3] >> (7 - (b1 & 7))) & 1);
	return v;
}

/*****************************************************************************
 * initialization block export
 *
 * The original header bytes are copied verbatim, except that the trailing
 * 'p' of a DivX user-data packed marker is removed.  A legacy decoder then
 * follows its regular (non packed) path, while every other user data
 * string is passed through unchanged.
 ****************************************************************************/

static int
strip_packed_marker(const unsigned char *src, int length, unsigned char *dst)
{
	int i, n = length;

	memcpy(dst, src, length);

	for (i = 0; i + 4 < n; i++) {
		int s, e;

		if (dst[i] != 0 || dst[i + 1] != 0 || dst[i + 2] != 1 ||
			dst[i + 3] != (unsigned char)USERDATA_START_CODE)
			continue;

		s = i + 4;
		e = s;
		while (e < n && dst[e] >= 0x20 && dst[e] < 0x7f)
			e++;

		if (e - s >= 4 && dst[s] == 'D' && dst[s + 1] == 'i' &&
			dst[s + 2] == 'v' && dst[s + 3] == 'X' && dst[e - 1] == 'p') {
			memmove(dst + e - 1, dst + e, n - e);
			n--;
			i = e - 2;
		} else {
			i = e - 1;
		}
	}
	return n;
}

/*****************************************************************************
 * per-sample staged outputs
 ****************************************************************************/

typedef struct s_stage
{
	UNPACK_OUT out;
	struct s_stage *next;
} STAGE;

static void
stage_free(STAGE *s)
{
	while (s != NULL) {
		STAGE *n = s->next;
		if (s->out.bytes != NULL)
			xvid_free(s->out.bytes);
		xvid_free(s);
		s = n;
	}
}

/* returns 1 on success, 0 on failure; takes ownership of 'bytes' on success */
static int
stage_add(STAGE **head, STAGE **tail, int flags, int type, int sample,
		  int segment, uint64_t display_time, uint64_t time_scale,
		  unsigned char *bytes, int length, int image_id)
{
	STAGE *s = zero_alloc(sizeof(STAGE));
	if (s == NULL)
		return 0;
	s->out.flags = flags;
	s->out.type = type;
	s->out.sample = sample;
	s->out.segment = segment;
	s->out.image_id = image_id;
	s->out.display_time = display_time;
	s->out.time_scale = time_scale;
	s->out.bytes = bytes;
	s->out.length = length;
	s->next = NULL;
	if (*tail != NULL)
		(*tail)->next = s;
	else
		*head = s;
	*tail = s;
	return 1;
}

/*****************************************************************************
 * archive index marks
 ****************************************************************************/

static int
mark_for_sample(UNPACKER *unp, int sample, int flag)
{
	UNPACK_MARK *m;
	for (m = unp->marks; m != NULL; m = m->next) {
		if (m->sample == sample && (m->flags & flag))
			return 1;
	}
	return 0;
}

/*****************************************************************************
 * creation / destruction / marks
 ****************************************************************************/

int
unpacker_create(xvid_unpack_create_t *create)
{
	UNPACKER *unp;

	if (XVID_VERSION_MAJOR(create->version) != 1)
		return XVID_ERR_VERSION;

	unp = zero_alloc(sizeof(UNPACKER));
	if (unp == NULL)
		return XVID_ERR_MEMORY;

	unp->mat_commit = zero_alloc(sizeof(uint16_t) * 64 * 8);
	unp->mat_work = zero_alloc(sizeof(uint16_t) * 64 * 8);
	if (unp->mat_commit == NULL || unp->mat_work == NULL) {
		xvid_free(unp->mat_commit);
		xvid_free(unp->mat_work);
		xvid_free(unp);
		return XVID_ERR_MEMORY;
	}
	init_mpeg_matrix(unp->mat_commit);
	init_mpeg_matrix(unp->mat_work);

	unp->dec.mpeg_quant_matrices = unp->mat_commit;
	unp->dec.time_inc_resolution = 1;
	unp->dec.ver_id = 1;
	unp->dec.bs_version = 0xffff;

	unp->segment = -1;
	unp->next_image_id = 1;

	create->handle = unp;
	return 0;
}

int
unpacker_destroy(UNPACKER *unp)
{
	UNPACK_MARK *m;
	UNPACK_OUT *o;

	if (unp == NULL)
		return 0;

	while ((o = unp->q_head) != NULL) {
		unp->q_head = o->next;
		if (o->bytes != NULL)
			xvid_free(o->bytes);
		xvid_free(o);
	}
	while ((o = unp->delivered) != NULL) {
		unp->delivered = o->next;
		if (o->bytes != NULL)
			xvid_free(o->bytes);
		xvid_free(o);
	}
	while ((m = unp->marks) != NULL) {
		unp->marks = m->next;
		xvid_free(m);
	}
	xvid_free(unp->mat_commit);
	xvid_free(unp->mat_work);
	xvid_free(unp);
	return 0;
}

int
unpacker_mark(UNPACKER *unp, xvid_unpack_mark_t *mark)
{
	UNPACK_MARK *m;

	if (XVID_VERSION_MAJOR(mark->version) != 1)
		return XVID_ERR_VERSION;
	if (!(mark->flags & (XVID_UNPACK_MARK_LATE | XVID_UNPACK_MARK_PACKED)))
		return XVID_ERR_FAIL;

	m = zero_alloc(sizeof(UNPACK_MARK));
	if (m == NULL)
		return XVID_ERR_MEMORY;
	m->sample = mark->sample;
	m->flags = mark->flags;
	m->next = unp->marks;
	unp->marks = m;
	return 0;
}

/*****************************************************************************
 * sample processing
 ****************************************************************************/

/* Parse one container sample.  All work is staged; the committed state and
 * the output queue are only changed when the whole sample is accepted. */
int
unpacker_sample(UNPACKER *unp, xvid_unpack_sample_t *sample)
{
	DECODER work;			/* scratch copy, committed only on success */
	Bitstream bs;
	unsigned char *parse = NULL;
	STAGE *st_head = NULL, *st_tail = NULL;
	int length, rc = XVID_UNPACK_ACCEPTED;
	int new_seg, seg, vol_seen, vol_exported;
	int pending_valid, pending_id;
	uint64_t pending_time;
	int next_id;
	int need_vol = 0;
	int mark_late = 0, mark_packed = 0;

	if (XVID_VERSION_MAJOR(sample->version) != 1)
		return XVID_ERR_VERSION;

	unp->flushed = 0;
	length = sample->length;
	if (length <= 0)
		return XVID_UNPACK_ACCEPTED;

	parse = xvid_malloc(length + UNPACK_PARSE_PAD, CACHE_LINE);
	if (parse == NULL)
		return XVID_ERR_MEMORY;
	memcpy(parse, sample->bitstream, length);
	memset(parse + length, 0, UNPACK_PARSE_PAD);

	new_seg = (unp->segment < 0) || (sample->flags & XVID_UNPACK_NEW_SEGMENT);

	/* scratch decoder state, seeded from the committed state */
	work = unp->dec;
	work.mpeg_quant_matrices = unp->mat_work;
	memcpy(unp->mat_work, unp->mat_commit, sizeof(uint16_t) * 64 * 8);

	if (new_seg) {
		/* a fresh fragment starts from a clean format/timing state so that
		 * the previous segment's VOL is never guessed for this one */
		memset(&work, 0, sizeof(work));
		work.mpeg_quant_matrices = unp->mat_work;
		work.time_inc_resolution = 1;
		work.time_inc_bits = 1;
		work.ver_id = 1;
		work.bs_version = 0xffff;
		init_mpeg_matrix(unp->mat_work);
		seg = unp->segment + 1;
		vol_seen = 0;
		vol_exported = 0;
		pending_valid = 0;
		pending_time = 0;
		pending_id = 0;
	} else {
		seg = unp->segment;
		vol_seen = unp->vol_seen;
		vol_exported = unp->vol_exported;
		pending_valid = unp->pending_valid;
		pending_time = unp->pending_time;
		pending_id = unp->pending_id;
	}
	next_id = unp->next_image_id;

	/* index marks may arrive by pre-registration or with this sample */
	if (sample->flags & XVID_UNPACK_MARK_LATE)
		mark_late = 1;
	if (sample->flags & XVID_UNPACK_MARK_PACKED)
		mark_packed = 1;
	if (!mark_late)
		mark_late = mark_for_sample(unp, sample->sample, XVID_UNPACK_MARK_LATE);
	if (!mark_packed)
		mark_packed = mark_for_sample(unp, sample->sample, XVID_UNPACK_MARK_PACKED);

	BitstreamInit(&bs, parse, length);

	while ((int)(BitstreamPos(&bs) >> 3) + 4 <= length) {
		int hdr_off, ct;
		uint32_t rounding = 0, quant = 2, fcode_f = 0, fcode_b = 0;
		uint32_t dc_threshold = 0;
		WARPPOINTS gmc_warp;

		BitstreamByteAlign(&bs);
		hdr_off = BitstreamPos(&bs) >> 3;
		memset(&gmc_warp, 0, sizeof(gmc_warp));
		ct = BitstreamReadHeaders(&bs, &work, &rounding, &quant,
			&fcode_f, &fcode_b, &dc_threshold, &gmc_warp);

		if (ct == -1)
			break;

		if (ct == -2 || ct == -3) {
			/* a VOL was parsed (or the parser needs a resume after one) */
			int vol_start = find_start_code(parse, length, hdr_off,
							VIDOBJLAY_START_CODE);
			int seg_start, first_vop, block_start;

			if (vol_start < 0)
				vol_start = hdr_off;
			vol_seen = 1;

			seg_start = (new_seg && !vol_exported)
						  ? find_start_code(parse, length, 0, -1)
						  : vol_start;
			if (seg_start < 0)
				seg_start = 0;
			first_vop = find_start_code(parse, length, hdr_off, VOP_START_CODE);
			if (first_vop < 0)
				first_vop = length;

			block_start = vol_exported ? vol_start : seg_start;
			if (block_start < first_vop) {
				int ilen = first_vop - block_start;
				unsigned char *init = xvid_malloc(ilen, CACHE_LINE);
				if (init == NULL) {
					rc = XVID_ERR_MEMORY;
					goto done;
				}
				ilen = strip_packed_marker(parse + block_start, ilen, init);
				if (!stage_add(&st_head, &st_tail, XVID_UNPACK_OUT_INIT,
						XVID_TYPE_VOL, sample->sample, seg, 0, 0,
						init, ilen, 0)) {
					xvid_free(init);
					rc = XVID_ERR_MEMORY;
					goto done;
				}
				vol_exported = 1;
			}
			continue;
		}

		/* a VOP was parsed: copy its exact original byte range */
		{
			int voff = find_start_code(parse, length, hdr_off, VOP_START_CODE);
			int vend, vlen, vtype, id;
			uint64_t vtime, vscale;
			unsigned char *bytes;

			if (voff < 0 || voff >= length) {
				/* parser/byte scan desync; stop without committing */
				break;
			}
			vend = extent_end(parse, length, voff);
			vlen = vend - voff;
			if (vlen <= 0)
				break;

			vtype = raw_coding_type(parse, voff);
			vtime = work.time;
			vscale = work.time_inc_resolution;
			if (vscale <= 0)
				vscale = 1;

			if (!vol_seen) {
				/* a VOP before any VOL in a fresh fragment: refuse to
				 * guess the previous segment's format */
				need_vol = 1;
				break;
			}

			if (ct == N_VOP) {
				if (pending_valid && vtime == pending_time && !mark_late) {
					/* This not-coded VOP coincides with the pending reference.
					 * Either it releases that picture (packed placeholder), or
					 * it is a mis-recorded extension.  Drop it only when packed
					 * compatibility was really recognised or the index says so. */
					if (!mark_packed && !work.packed_mode) {
						rc = XVID_UNPACK_NEED_MARK;
						goto done;
					}
					/* synthetic release: the reference picture already owns
					 * this presentation time and identity, so emit nothing.
					 * Repeated pulls therefore never duplicate it. */
					continue;
				}

				bytes = copy_bytes(parse + voff, vlen);
				if (bytes == NULL) {
					rc = XVID_ERR_MEMORY;
					goto done;
				}
				/* a genuine still-frame extension is a presentation of its
				 * own: it always gets a fresh image identity */
				id = next_id++;
				if (!stage_add(&st_head, &st_tail,
						XVID_UNPACK_OUT_VOP | XVID_UNPACK_OUT_NOT_CODED,
						coding2type(vtype), sample->sample, seg, vtime,
						vscale, bytes, vlen, id)) {
					xvid_free(bytes);
					rc = XVID_ERR_MEMORY;
					goto done;
				}
				pending_valid = 1;
				pending_time = vtime;
				pending_id = id;
				continue;
			}

			bytes = copy_bytes(parse + voff, vlen);
			if (bytes == NULL) {
				rc = XVID_ERR_MEMORY;
				goto done;
			}
			id = next_id++;
			if (!stage_add(&st_head, &st_tail, XVID_UNPACK_OUT_VOP,
					coding2type(ct), sample->sample, seg, vtime, vscale,
					bytes, vlen, id)) {
				xvid_free(bytes);
				rc = XVID_ERR_MEMORY;
				goto done;
			}
			if (ct != B_VOP) {
				/* newest reference picture awaiting presentation */
				pending_valid = 1;
				pending_time = vtime;
				pending_id = id;
			}
		}
	}

	if (need_vol) {
		rc = XVID_UNPACK_NEED_VOL;
		goto done;
	}

	/* ---- commit atomically ---- */
	while (st_head != NULL) {
		STAGE *s = st_head;
		UNPACK_OUT *o = zero_alloc(sizeof(UNPACK_OUT));

		st_head = s->next;
		if (o == NULL) {
			xvid_free(s->out.bytes);
			xvid_free(s);
			stage_free(st_head);
			st_head = st_tail = NULL;
			rc = XVID_ERR_MEMORY;
			goto done;
		}
		*o = s->out;
		o->next = NULL;
		xvid_free(s);
		if (unp->q_tail != NULL)
			unp->q_tail->next = o;
		else
			unp->q_head = o;
		unp->q_tail = o;
	}

	{
		uint16_t *tm = unp->mat_commit;
		unp->mat_commit = unp->mat_work;
		unp->mat_work = tm;
	}
	work.mpeg_quant_matrices = unp->mat_commit;
	unp->dec = work;
	unp->dec.mpeg_quant_matrices = unp->mat_commit;

	unp->segment = seg;
	unp->vol_seen = vol_seen;
	unp->vol_exported = vol_exported;
	unp->pending_valid = pending_valid;
	unp->pending_time = pending_time;
	unp->pending_id = pending_id;
	unp->next_image_id = next_id;

done:
	if (rc != XVID_UNPACK_ACCEPTED)
		stage_free(st_head);
	xvid_free(parse);
	return rc;
}

/*****************************************************************************
 * output delivery
 ****************************************************************************/

int
unpacker_read(UNPACKER *unp, xvid_unpack_out_t *out)
{
	UNPACK_OUT *o;

	if (XVID_VERSION_MAJOR(out->version) != 1)
		return XVID_ERR_VERSION;

	o = unp->q_head;
	if (o == NULL) {
		if (unp->flushed)
			return XVID_UNPACK_END;
		return XVID_UNPACK_EMPTY;
	}
	unp->q_head = o->next;
	if (unp->q_head == NULL)
		unp->q_tail = NULL;

	o->next = unp->delivered;
	unp->delivered = o;

	out->bitstream = o->bytes;
	out->length = o->length;
	out->flags = o->flags;
	out->type = o->type;
	out->sample = o->sample;
	out->segment = o->segment;
	out->image_id = o->image_id;
	out->display_time = (int)o->display_time;
	out->time_scale = (int)o->time_scale;
	return XVID_UNPACK_OUTPUT;
}

int
unpacker_release(UNPACKER *unp)
{
	UNPACK_OUT *o = unp->delivered;
	if (o == NULL)
		return 0;
	unp->delivered = o->next;
	if (o->bytes != NULL)
		xvid_free(o->bytes);
	xvid_free(o);
	return 0;
}

int
unpacker_flush(UNPACKER *unp)
{
	/* Mark end of input only; no trailing frame is synthesised, so repeated
	 * flush/read cycles cannot duplicate the last picture. */
	unp->flushed = 1;
	return 0;
}
