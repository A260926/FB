/*
	Continuous-predictor sample timelines over Yamaha ADPCM-A data.

	The ADPCM-A predictor advances one nibble at a time.  Its next step
	index depends only on the current step index and the nibble, and its
	history update is an addition modulo 4096:

	    history' = (history + delta(nibble, step_index)) mod 4096
	    step'    = clamp(step_index + adjust[nibble & 7], 0, 48)

	Therefore the transition realized by any fixed nibble sequence, for a
	fixed entry step index, is an affine map on the 12 bit history ring:
	"add this constant and go to this step index".  A sequence summary is
	just 49 such entries (one per possible entry step index), and summaries
	compose in 49 tiny operations and exponentiate by squaring.  This is
	what makes a clip repeated 2^40 times seekable in bounded work without
	expanding it and without caching decoded PCM.

	Raw input bytes are copied into leaves.  Per-leaf, per-256-nibble
	transition summaries are cached (and leaf slices do not copy bytes;
	they hold their child).  The composition itself is never materialized.
*/

#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#include "yma_timeline.h"
#include "yma_codec.h"

#define YMA_MAX_BYTES 1048576u
#define YMA_MAX_DEPTH 64
#define YMA_STATES 49
#define YMA_BLOCK_NIBBLES 256u

typedef struct yma_map {
	uint8_t next[YMA_STATES];   /* entry step index -> resulting step */
	uint16_t delta[YMA_STATES]; /* ring delta (0..4095) to add */
} yma_map;

enum {
	CLIP_LEAF = 0,
	CLIP_CONCAT = 1,
	CLIP_REPEAT = 2,
	CLIP_SLICE = 3
};

struct yma_clip {
	uint32_t refs;
	uint8_t kind;
	uint8_t depth;
	uint64_t length;
	union {
		struct {
			uint8_t *bytes;
			uint32_t byte_count;
			uint64_t first_nibble; /* absolute nibble offset in bytes */
			/* lazily built, 256-nibble transition summaries */
			yma_map *blocks;
			uint8_t *block_ready;
			uint32_t block_count;
		} leaf;
		struct {
			yma_clip *a;
			yma_clip *b;
		} cat;
		struct {
			yma_clip *child;
			uint64_t times;
		} rep;
		struct {
			yma_clip *child;
			uint64_t first;
		} slice;
	} u;
	/* cached full-clip transition summary */
	yma_map full;
	uint8_t has_full;
};

struct yma_cursor {
	yma_clip *clip; /* owned reference */
	uint64_t pos;
	int16_t history;
	uint8_t step;
	yma_seek_stats stats;
};

/* --------------------------------------------------------- shared tables */

/*
	Per (step index, nibble) transition, derived once by calling the
	production yma_step with a zero history.  The recurrence itself lives
	only in yma_codec.c; these tables are a cached evaluation of it.
*/
static uint8_t state_next[YMA_STATES][16];
static uint16_t state_delta[YMA_STATES][16];
static int state_tables_ready;

static void ensure_state_tables(void)
{
	int s, n;
	if (state_tables_ready)
		return;
	for (s = 0; s < YMA_STATES; s++) {
		for (n = 0; n < 16; n++) {
			int16_t history = 0;
			uint8_t step = (uint8_t)s;
			int16_t out = yma_step((uint8_t)n, &history, &step);
			state_next[s][n] = step;
			state_delta[s][n] = (uint16_t)(out & 0x0fff);
		}
	}
	state_tables_ready = 1;
}

/* ------------------------------------------------------------ map basics */

static void map_identity(yma_map *m)
{
	int i;
	for (i = 0; i < YMA_STATES; i++) {
		m->next[i] = (uint8_t)i;
		m->delta[i] = 0;
	}
}

/*
	Apply one transition summary to a real predictor state.  This is one
	transition map entry access (delta and next come from the same entry).
*/
static void map_apply(const yma_map *m, int16_t *history, uint8_t *step,
                      yma_seek_stats *stats)
{
	uint8_t in = *step;
	uint16_t ring = (uint16_t)(((uint16_t)*history + m->delta[in]) & 0x0fff);
	/* sign extend the 12 bit ring, exactly like yma_step's out */
	*history = (int16_t)((ring & 0x0800) ? (int)(ring | 0xf000) : (int)ring);
	*step = m->next[in];
	if (stats)
		stats->map_entries++;
}

/* out = m1 then m2.  out may alias m1, but never m2. */
static void map_compose(yma_map *out, const yma_map *m1, const yma_map *m2,
                        yma_seek_stats *stats)
{
	int i;
	for (i = 0; i < YMA_STATES; i++) {
		uint8_t mid = m1->next[i];
		uint16_t d1 = m1->delta[i];
		out->next[i] = m2->next[mid];
		out->delta[i] = (uint16_t)((d1 + m2->delta[mid]) & 0x0fff);
		if (stats)
			stats->map_entries += 2;
	}
}

/* out = base applied `times` times (times may be 0 -> identity). */
static void map_pow(yma_map *out, const yma_map *base, uint64_t times,
                    yma_seek_stats *stats)
{
	yma_map acc, b, tmp, sq;
	map_identity(&acc);
	b = *base;
	while (times) {
		if (times & 1) {
			/* out aliases m1 only */
			map_compose(&acc, &acc, &b, stats);
		}
		times >>= 1;
		if (times) {
			tmp = b;
			map_compose(&sq, &tmp, &tmp, stats);
			b = sq;
		}
	}
	*out = acc;
}

/* ------------------------------------------------------------ leaves */

static uint8_t leaf_nibble(const yma_clip *clip, uint64_t index)
{
	uint64_t at = clip->u.leaf.first_nibble + index;
	uint8_t byte = clip->u.leaf.bytes[at >> 1];
	return (at & 1) ? (uint8_t)(byte & 15) : (uint8_t)(byte >> 4);
}

/* Build the transition summary for `len` nibbles of a leaf (len <= 512). */
static void leaf_seq_map(const yma_clip *clip, uint64_t pos, uint64_t len,
                         yma_map *out)
{
	int entry;
	uint64_t i;
	ensure_state_tables();
	for (entry = 0; entry < YMA_STATES; entry++) {
		uint8_t step = (uint8_t)entry;
		uint16_t delta = 0;
		for (i = 0; i < len; i++) {
			uint8_t nib = leaf_nibble(clip, pos + i);
			delta = (uint16_t)((delta + state_delta[step][nib]) & 0x0fff);
			step = state_next[step][nib];
		}
		out->next[entry] = step;
		out->delta[entry] = delta;
	}
}

static int leaf_block(yma_clip *clip, uint32_t index, const yma_map **out)
{
	uint64_t pos = (uint64_t)index * YMA_BLOCK_NIBBLES;
	uint64_t len = clip->length - pos;
	if (len > YMA_BLOCK_NIBBLES)
		len = YMA_BLOCK_NIBBLES;
	if (!clip->u.leaf.blocks) {
		clip->u.leaf.blocks =
		    (yma_map *)calloc(clip->u.leaf.block_count, sizeof(yma_map));
		clip->u.leaf.block_ready =
		    (uint8_t *)calloc(clip->u.leaf.block_count, 1);
		if (!clip->u.leaf.blocks || !clip->u.leaf.block_ready) {
			free(clip->u.leaf.blocks);
			free(clip->u.leaf.block_ready);
			clip->u.leaf.blocks = NULL;
			clip->u.leaf.block_ready = NULL;
			return -1;
		}
	}
	if (!clip->u.leaf.block_ready[index]) {
		leaf_seq_map(clip, pos, len, &clip->u.leaf.blocks[index]);
		clip->u.leaf.block_ready[index] = 1;
	}
	*out = &clip->u.leaf.blocks[index];
	return 0;
}

/* Summary for a leaf subrange.  Whole 256-nibble blocks use the cache;
 * the at most two partial blocks are summarized directly. */
static int leaf_range_map(const yma_clip *clip, uint64_t first, uint64_t count,
                          yma_map *out)
{
	yma_map acc, part;
	uint64_t pos = first;
	uint64_t end = first + count;
	yma_clip *mutable_clip = (yma_clip *)clip;

	map_identity(&acc);
	if (pos & (YMA_BLOCK_NIBBLES - 1)) {
		uint64_t take = YMA_BLOCK_NIBBLES - (pos & (YMA_BLOCK_NIBBLES - 1));
		if (take > end - pos)
			take = end - pos;
		leaf_seq_map(clip, pos, take, &part);
		map_compose(&acc, &acc, &part, NULL);
		pos += take;
	}
	while (end - pos >= YMA_BLOCK_NIBBLES) {
		const yma_map *bm;
		if (leaf_block(mutable_clip, (uint32_t)(pos / YMA_BLOCK_NIBBLES),
		               &bm))
			return -1;
		map_compose(&acc, &acc, bm, NULL);
		pos += YMA_BLOCK_NIBBLES;
	}
	if (pos < end) {
		leaf_seq_map(clip, pos, end - pos, &part);
		map_compose(&acc, &acc, &part, NULL);
	}
	*out = acc;
	return 0;
}

/* ------------------------------------------------------- clip summaries */

static int range_map(const yma_clip *clip, uint64_t first, uint64_t count,
                     yma_map *out);

static int clip_full_map(const yma_clip *clip, yma_map *out)
{
	yma_clip *mutable_clip = (yma_clip *)clip;
	yma_map built;

	if (clip->has_full) {
		*out = clip->full;
		return 0;
	}

	switch (clip->kind) {
	case CLIP_LEAF:
		if (leaf_range_map(clip, 0, clip->length, &built))
			return -1;
		break;
	case CLIP_CONCAT: {
		yma_map ma, mb;
		if (clip_full_map(clip->u.cat.a, &ma))
			return -1;
		if (clip_full_map(clip->u.cat.b, &mb))
			return -1;
		map_compose(&built, &ma, &mb, NULL);
		break;
	}
	case CLIP_REPEAT: {
		yma_map child;
		if (clip->u.rep.times == 0 ||
		    clip->u.rep.child->length == 0) {
			map_identity(&built);
			break;
		}
		if (clip_full_map(clip->u.rep.child, &child))
			return -1;
		map_pow(&built, &child, clip->u.rep.times, NULL);
		break;
	}
	case CLIP_SLICE:
		if (range_map(clip->u.slice.child, clip->u.slice.first,
		              clip->length, &built))
			return -1;
		break;
	default:
		return -1;
	}

	mutable_clip->full = built;
	mutable_clip->has_full = 1;
	*out = built;
	return 0;
}

/* Summary for an arbitrary subrange of a clip. */
static int range_map(const yma_clip *clip, uint64_t first, uint64_t count,
                     yma_map *out)
{
	if (count == 0) {
		map_identity(out);
		return 0;
	}
	if (first == 0 && count == clip->length)
		return clip_full_map(clip, out);

	switch (clip->kind) {
	case CLIP_LEAF:
		return leaf_range_map(clip, first, count, out);

	case CLIP_CONCAT: {
		const yma_clip *a = clip->u.cat.a;
		const yma_clip *b = clip->u.cat.b;
		uint64_t alen = a->length;
		if (first >= alen)
			return range_map(b, first - alen, count, out);
		if (count <= alen - first)
			return range_map(a, first, count, out);
		{
			uint64_t n1 = alen - first;
			yma_map ma, mb;
			if (range_map(a, first, n1, &ma))
				return -1;
			if (range_map(b, 0, count - n1, &mb))
				return -1;
			map_compose(out, &ma, &mb, NULL);
			return 0;
		}
	}

	case CLIP_REPEAT: {
		const yma_clip *child = clip->u.rep.child;
		uint64_t len = child->length;
		uint64_t r, rest, full, tail;
		yma_map acc, part;
		if (len == 0) {
			map_identity(out);
			return 0;
		}
		r = first % len;
		rest = count;
		if (rest <= len - r)
			return range_map(child, r, rest, out);

		if (range_map(child, r, len - r, &acc))
			return -1;
		rest -= len - r;
		full = rest / len;
		tail = rest % len;
		if (full) {
			yma_map childmap, power;
			if (clip_full_map(child, &childmap))
				return -1;
			map_pow(&power, &childmap, full, NULL);
			/* acc is both destination and first operand: safe. */
			map_compose(&acc, &acc, &power, NULL);
		}
		if (tail) {
			if (range_map(child, 0, tail, &part))
				return -1;
			map_compose(&acc, &acc, &part, NULL);
		}
		*out = acc;
		return 0;
	}

	case CLIP_SLICE:
		return range_map(clip->u.slice.child,
		                 clip->u.slice.first + first, count, out);
	}
	return -1;
}

/* ---------------------------------------------------------- leaf data */

static uint32_t block_count_for(uint64_t length)
{
	return (uint32_t)((length + YMA_BLOCK_NIBBLES - 1) / YMA_BLOCK_NIBBLES);
}

/* ------------------------------------------------------------ clip API */

static yma_clip *clip_alloc(uint8_t kind, uint64_t length)
{
	yma_clip *clip = (yma_clip *)calloc(1, sizeof(*clip));
	if (!clip)
		return NULL;
	clip->refs = 1;
	clip->kind = kind;
	clip->length = length;
	return clip;
}

static yma_clip *clip_hold(yma_clip *clip)
{
	clip->refs++;
	return clip;
}

static int depth_allows(uint8_t child_depth)
{
	return child_depth < YMA_MAX_DEPTH;
}

yma_clip *yma_clip_new(const uint8_t *data, size_t bytes, uint64_t first_nibble,
                       uint64_t count)
{
	yma_clip *clip;
	uint64_t total_nibbles;

	if (bytes > YMA_MAX_BYTES)
		return NULL;
	if (bytes != 0 && !data)
		return NULL;
	total_nibbles = (uint64_t)bytes * 2;
	if (first_nibble > total_nibbles)
		return NULL;
	if (count > total_nibbles - first_nibble)
		return NULL;

	clip = clip_alloc(CLIP_LEAF, count);
	if (!clip)
		return NULL;
	clip->depth = 1;
	if (bytes != 0 && count != 0) {
		char *copy = (char *)malloc(bytes);
		if (!copy) {
			free(clip);
			return NULL;
		}
		memcpy(copy, data, bytes);
		clip->u.leaf.bytes = (uint8_t *)copy;
		clip->u.leaf.byte_count = (uint32_t)bytes;
		clip->u.leaf.first_nibble = first_nibble;
		clip->u.leaf.block_count = block_count_for(count);
	}
	return clip;
}

void yma_clip_release(yma_clip *clip)
{
	if (!clip)
		return;
	if (--clip->refs != 0)
		return;
	switch (clip->kind) {
	case CLIP_LEAF:
		free(clip->u.leaf.bytes);
		free(clip->u.leaf.blocks);
		free(clip->u.leaf.block_ready);
		break;
	case CLIP_CONCAT:
		yma_clip_release(clip->u.cat.a);
		yma_clip_release(clip->u.cat.b);
		break;
	case CLIP_REPEAT:
		yma_clip_release(clip->u.rep.child);
		break;
	case CLIP_SLICE:
		yma_clip_release(clip->u.slice.child);
		break;
	}
	free(clip);
}

uint64_t yma_clip_length(const yma_clip *clip)
{
	return clip ? clip->length : 0;
}

yma_clip *yma_clip_concat(const yma_clip *a, const yma_clip *b)
{
	yma_clip *clip;
	uint64_t length;

	if (!a || !b)
		return NULL;
	if (a->length > UINT64_MAX - b->length)
		return NULL;
	if (!depth_allows(a->depth) || !depth_allows(b->depth))
		return NULL;
	length = a->length + b->length;
	clip = clip_alloc(CLIP_CONCAT, length);
	if (!clip)
		return NULL;
	clip->depth = (uint8_t)(1 + (a->depth > b->depth ? a->depth : b->depth));
	clip->u.cat.a = clip_hold((yma_clip *)a);
	clip->u.cat.b = clip_hold((yma_clip *)b);
	return clip;
}

yma_clip *yma_clip_repeat(const yma_clip *a, uint64_t times)
{
	yma_clip *clip;
	uint64_t length;

	if (!a)
		return NULL;
	if (times != 0 && a->length > UINT64_MAX / times)
		return NULL;
	if (!depth_allows(a->depth))
		return NULL;
	length = a->length * times;
	clip = clip_alloc(CLIP_REPEAT, length);
	if (!clip)
		return NULL;
	clip->depth = (uint8_t)(1 + a->depth);
	clip->u.rep.child = clip_hold((yma_clip *)a);
	clip->u.rep.times = times;
	return clip;
}

yma_clip *yma_clip_slice(const yma_clip *a, uint64_t first, uint64_t count)
{
	yma_clip *clip;

	if (!a)
		return NULL;
	if (first > a->length)
		return NULL;
	if (count > a->length - first)
		return NULL;
	if (!depth_allows(a->depth))
		return NULL;
	clip = clip_alloc(CLIP_SLICE, count);
	if (!clip)
		return NULL;
	clip->depth = (uint8_t)(1 + a->depth);
	clip->u.slice.child = clip_hold((yma_clip *)a);
	clip->u.slice.first = first;
	return clip;
}

/* ------------------------------------------------------------ cursor */

/*
	Compute the predictor state after decoding the first `position` nibbles
	of `clip`.  The prefix is summarized by the same range-transition
	machinery used for seek, so repeated structure is folded, never walked.
*/
static int advance_prefix(const yma_clip *clip, uint64_t position,
                          int16_t *history, uint8_t *step,
                          yma_seek_stats *stats)
{
	yma_map map;

	if (position == 0)
		return 0;
	/* Summary construction is intentionally not charged; applying the
	 * finished prefix map to the real state is one entry access. */
	if (range_map(clip, 0, position, &map))
		return -1;
	map_apply(&map, history, step, stats);
	return 0;
}

/* Emit exactly `count` consecutive decoded nibbles, starting at clip
 * position `position`, into out[*index..].  This walks the actual
 * structure and steps the real predictor, one production step per
 * output sample; it never performs a seek. */
static void emit_range(const yma_clip *clip, uint64_t position, uint64_t count,
                       int16_t *history, uint8_t *step, int16_t *out,
                       size_t *index, yma_seek_stats *stats)
{
	if (count == 0)
		return;

	switch (clip->kind) {
	case CLIP_LEAF: {
		uint64_t i;
		for (i = 0; i < count; i++) {
			uint8_t nib = leaf_nibble(clip, position + i);
			yma_step(nib, history, step);
			out[*index] = (int16_t)((uint16_t)*history << 4);
			(*index)++;
			stats->scalar_steps++;
		}
		break;
	}
	case CLIP_CONCAT: {
		uint64_t alen = clip->u.cat.a->length;
		if (position < alen) {
			uint64_t take = alen - position;
			if (take > count)
				take = count;
			emit_range(clip->u.cat.a, position, take, history, step, out,
			           index, stats);
			count -= take;
			position = 0;
		} else {
			position -= alen;
		}
		if (count)
			emit_range(clip->u.cat.b, position, count, history, step,
			           out, index, stats);
		break;
	}
	case CLIP_REPEAT: {
		const yma_clip *child = clip->u.rep.child;
		uint64_t len = child->length;
		uint64_t done = 0;
		if (len == 0)
			return;
		while (done < count) {
			uint64_t at = position + done;
			uint64_t r = at % len;
			uint64_t take = len - r;
			if (take > count - done)
				take = count - done;
			emit_range(child, r, take, history, step, out, index, stats);
			done += take;
		}
		break;
	}
	case CLIP_SLICE:
		emit_range(clip->u.slice.child, clip->u.slice.first + position,
		           count, history, step, out, index, stats);
		break;
	}
}

yma_cursor *yma_cursor_new(const yma_clip *clip)
{
	yma_cursor *cursor;
	if (!clip)
		return NULL;
	cursor = (yma_cursor *)calloc(1, sizeof(*cursor));
	if (!cursor)
		return NULL;
	cursor->clip = clip_hold((yma_clip *)clip);
	cursor->pos = 0;
	cursor->history = 0;
	cursor->step = 0;
	return cursor;
}

void yma_cursor_free(yma_cursor *cursor)
{
	if (!cursor)
		return;
	yma_clip_release(cursor->clip);
	free(cursor);
}

int yma_cursor_seek(yma_cursor *cursor, uint64_t position)
{
	yma_seek_stats stats;
	int16_t history = 0;
	uint8_t step = 0;

	if (!cursor)
		return -1;
	if (position > cursor->clip->length)
		return -1;

	stats.scalar_steps = 0;
	stats.map_entries = 0;
	if (advance_prefix(cursor->clip, position, &history, &step, &stats))
		return -1;

	cursor->pos = position;
	cursor->history = history;
	cursor->step = step;
	cursor->stats = stats;
	return 0;
}

uint64_t yma_cursor_tell(const yma_cursor *cursor)
{
	return cursor ? cursor->pos : 0;
}

int yma_cursor_read(yma_cursor *cursor, int16_t *out, size_t capacity,
                    size_t *written)
{
	uint64_t remaining, want;
	yma_seek_stats stats;
	int16_t history;
	uint8_t step;
	size_t index = 0;

	if (!cursor || !written)
		return -1;
	if (capacity != 0 && !out)
		return -1;

	remaining = cursor->clip->length - cursor->pos;
	want = (uint64_t)capacity;
	if (want > remaining)
		want = remaining;

	stats.scalar_steps = 0;
	stats.map_entries = 0;
	history = cursor->history;
	step = cursor->step;
	emit_range(cursor->clip, cursor->pos, want, &history, &step, out,
	           &index, &stats);

	cursor->pos += (uint64_t)index;
	cursor->history = history;
	cursor->step = step;
	cursor->stats = stats;
	*written = index;
	return 0;
}

void yma_cursor_stats(const yma_cursor *cursor, yma_seek_stats *stats)
{
	if (!cursor || !stats)
		return;
	*stats = cursor->stats;
}
