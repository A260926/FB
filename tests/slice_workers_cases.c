/*
 * slice_workers_cases.c
 *
 * Task cases for the libmpeg2 slice worker pool. Registered through
 * task_support/check.h (driven by task_support/driver.c); this file does
 * not define main().
 *
 * Coverage:
 *   pixels   - byte-exact native YUV and custom-converter output for
 *              workers 0/1/2/4 and whole / one-byte / 37-byte / irregular
 *              input splits, plus picture metadata (tr/type/flags/tags).
 *   stripes  - ordered per-row convert callbacks, B-stripe isolation,
 *              bounded condition-variable overlap handshakes, reference
 *              tail-row barrier, queue slot reuse and stripe peak space.
 *   lifetime - worker configuration contract (-1/-2/-3), reset/close with
 *              tasks in flight, mid-picture input starvation, repeated
 *              playback and two interleaved instances.
 */

#include "task_support/check.h"

#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mpeg2.h"
#include "slice_workers_test.h"

/* ------------------------------------------------------------------ */
/* fixture constants (testdata/normal.m2v: 12 frames, 64x64 4:2:0,      */
/* four complete macroblock-row slices per picture)                    */
/* ------------------------------------------------------------------ */

#define TW 64
#define TH 64
#define TCW 32
#define TCH 32
#define NFRAMES 12
#define NSLICE_ROWS 4
#define NEVENTS (NFRAMES * NSLICE_ROWS)
#define NSETS 24
#define GUARD 24
#define PREFIX_MID_FIRST_SLICE 123	/* bytes [0,123): through the 0x02
					 * start code of slice 2 of pic 0 */
#define ROW_STRIPE_BYTES ((size_t) TW * 16 + 2 * (size_t) TCW * 8) /* 1536 */

static const uint64_t FNV_OFFSET = 1469598103934665603ULL;
static const uint64_t FNV_PRIME = 1099511628211ULL;

static uint8_t * g_data;
static size_t g_size;
static int g_fixture_loaded;

static int fixture_load(void)
{
	static const char * paths[] = {
		"testdata/normal.m2v",
		"../testdata/normal.m2v",
		"../../testdata/normal.m2v",
		NULL
	};
	int p;

	if (g_fixture_loaded)
		return 0;
	for (p = 0; paths[p]; p++) {
		FILE * f = fopen(paths[p], "rb");
		long sz;
		if (!f)
			continue;
		if (fseek(f, 0, SEEK_END) != 0) { fclose(f); continue; }
		sz = ftell(f);
		rewind(f);
		if (sz <= 0) { fclose(f); continue; }
		g_data = (uint8_t *) malloc((size_t) sz);
		if (!g_data || fread(g_data, 1, (size_t) sz, f) != (size_t) sz) {
			free(g_data); g_data = NULL; fclose(f); continue;
		}
		fclose(f);
		g_size = (size_t) sz;
		g_fixture_loaded = 1;
		printf("FIXTURE %s bytes=%zu\n", paths[p], g_size);
		return 0;
	}
	fprintf(stderr, "cannot open testdata/normal.m2v\n");
	return 1;
}

/* ------------------------------------------------------------------ */
/* captured frames and convert callback log                            */
/* ------------------------------------------------------------------ */

typedef struct {
	unsigned int tr, type, flags, tag, tag2;
	uint8_t y[TW * TH];
	uint8_t cb[TCW * TCH];
	uint8_t cr[TCW * TCH];
	uint8_t cy[TW * TH];	/* marker-transformed convert output */
	uint8_t ccb[TCW * TCH];
	uint8_t ccr[TCW * TCH];
} FrameSnap;

typedef struct {
	unsigned int v;
	unsigned int pic_tr;
	uint64_t src_hash;
} CopyEvent;

typedef struct {
	uint8_t * base[3];
	uint8_t * plane[3];
	size_t usable[3];
} GuardSet;

typedef struct ConvCtx {
	GuardSet sets[NSETS];
	int nsets;
	int custom;
	int guard_ok;
	uint8_t * dst[3];	/* current picture destination planes */
	unsigned int cur_tr;
	int starts;
	CopyEvent ev[NEVENTS * 2];
	int nev;
} ConvCtx;

typedef struct { ConvCtx * ctx; } ConvId;

static uint64_t fnv_bytes(uint64_t h, const uint8_t * p, size_t n)
{
	size_t i;
	for (i = 0; i < n; i++) {
		h ^= p[i];
		h *= FNV_PRIME;
	}
	return h;
}

static uint64_t band_src_hash(uint8_t * const * src)
{
	uint64_t h = FNV_OFFSET;
	int y, x, p;

	for (y = 0; y < 16; y++)
		for (x = 0; x < TW; x++)
			h = fnv_bytes(h, &src[0][y * TW + x], 1);
	for (p = 1; p < 3; p++) {
		for (y = 0; y < 8; y++)
			for (x = 0; x < TCW; x++)
				h = fnv_bytes(h, &src[p][y * TCW + x], 1);
	}
	return h;
}

static void conv_copy(void * id, uint8_t * const * src, unsigned int v_offset)
{
	ConvCtx * c = ((ConvId *) id)->ctx;
	unsigned int band = v_offset >> 4;
	int y, x, p;

	if (c->nev < (int) (sizeof(c->ev) / sizeof(c->ev[0]))) {
		CopyEvent * e = &c->ev[c->nev++];
		e->v = v_offset;
		e->pic_tr = c->cur_tr;
		e->src_hash = band_src_hash(src);
	}

	/* Distinct Y/Cb/Cr row content so plane or row mix-ups show up. */
	for (y = 0; y < 16; y++)
		for (x = 0; x < TW; x++)
			c->dst[0][(v_offset + (unsigned) y) * TW + x] =
				(uint8_t) (src[0][y * TW + x] ^
					   (uint8_t) (0x5A ^ (band * 0x11)));
	for (p = 1; p < 3; p++) {
		uint8_t * d = (p == 1) ? c->dst[1] : c->dst[2];
		const uint8_t * s = (p == 1) ? src[1] : src[2];
		uint8_t mark = (p == 1) ? (uint8_t) (0xA5 ^ (band * 0x22))
					: (uint8_t) (0x3C ^ (band * 0x33));
		for (y = 0; y < 8; y++)
			for (x = 0; x < TCW; x++)
				d[(v_offset / 2 + (unsigned) y) * TCW + x] =
					(uint8_t) (s[y * TCW + x] ^ mark);
	}
}

static void conv_start(void * id, const mpeg2_fbuf_t * fbuf,
		       const mpeg2_picture_t * picture,
		       const mpeg2_gop_t * gop)
{
	ConvCtx * c = ((ConvId *) id)->ctx;
	(void) gop;

	c->starts++;
	c->cur_tr = picture ? picture->temporal_reference : 0;
	c->dst[0] = fbuf->buf[0];
	c->dst[1] = fbuf->buf[1];
	c->dst[2] = fbuf->buf[2];
}

static int conv_stage(int stage, void * id, const mpeg2_sequence_t * seq,
		      int stride, uint32_t accel, void * arg,
		      mpeg2_convert_init_t * result)
{
	ConvCtx * c = (ConvCtx *) arg;
	(void) seq; (void) stride; (void) accel; (void) c;

	if (stage == MPEG2_CONVERT_SET) {
		result->id_size = sizeof(ConvId);
		result->buf_size[0] = TW * TH;
		result->buf_size[1] = TCW * TCH;
		result->buf_size[2] = TCW * TCH;
		return 0;
	}
	if (stage == MPEG2_CONVERT_START) {
		((ConvId *) id)->ctx = c;
		result->start = conv_start;
		result->copy = conv_copy;
		result->id_size = sizeof(ConvId);
		result->buf_size[0] = TW * TH;
		result->buf_size[1] = TCW * TCH;
		result->buf_size[2] = TCW * TCH;
		return 0;
	}
	if (stage == MPEG2_CONVERT_STRIDE)
		return stride > 0 ? stride : TW;
	return 0;
}

static void conv_init(ConvCtx * c, int custom)
{
	int i, p;

	memset(c, 0, sizeof(*c));
	c->custom = custom;
	if (!custom)
		return;
	for (i = 0; i < NSETS; i++) {
		static const size_t usable[3] = { TW * TH, TCW * TCH, TCW * TCH };
		GuardSet * s = &c->sets[i];
		for (p = 0; p < 3; p++) {
			size_t total = usable[p] + 2 * GUARD;
			uint8_t lead = (uint8_t) (0xA5 + p * 0x10);
			uint8_t trail = (uint8_t) (0x5A + p * 0x10);
			s->usable[p] = usable[p];
			s->base[p] = (uint8_t *) malloc(total);
			if (!s->base[p]) { fprintf(stderr, "guard alloc fail\n"); exit(2); }
			memset(s->base[p], lead, GUARD);
			memset(s->base[p] + GUARD + usable[p], trail, GUARD);
			memset(s->base[p] + GUARD, (uint8_t) (0x77 + p), usable[p]);
			s->plane[p] = s->base[p] + GUARD;
		}
		c->nsets++;
	}
}

static int conv_guards_ok(const ConvCtx * c)
{
	int i, p, g;

	if (!c->custom)
		return 1;
	for (i = 0; i < c->nsets; i++) {
		for (p = 0; p < 3; p++) {
			const GuardSet * s = &c->sets[i];
			uint8_t lead = (uint8_t) (0xA5 + p * 0x10);
			uint8_t trail = (uint8_t) (0x5A + p * 0x10);
			for (g = 0; g < GUARD; g++) {
				if (s->base[p][g] != lead ||
				    s->base[p][GUARD + s->usable[p] + g] != trail) {
					fprintf(stderr, "guard broken set=%d plane=%d g=%d\n",
						i, p, g);
					return 0;
				}
			}
		}
	}
	return 1;
}

static void conv_free(ConvCtx * c)
{
	int i, p;

	if (!c->custom)
		return;
	for (i = 0; i < c->nsets; i++)
		for (p = 0; p < 3; p++)
			free(c->sets[i].base[p]);
}

/* ------------------------------------------------------------------ */
/* decode harness                                                      */
/* ------------------------------------------------------------------ */

typedef enum { CM_ALL = 0, CM_BYTE, CM_37, CM_IRREG } ChunkMode;
typedef enum { OUT_NATIVE = 0, OUT_CONV_CUSTOM, OUT_CONV_INTERNAL } OutMode;

typedef struct {
	unsigned int workers;
	ChunkMode chunk;
	OutMode out;
} Spec;

typedef struct {
	FrameSnap fr[16];
	int nfr;
	ConvCtx conv;
	struct sw_test_stats st;
	int err;
} RunResult;

static size_t chunk_bytes(ChunkMode mode, size_t pos)
{
	static const unsigned tab[] = {
		1, 1, 2, 3, 5, 8, 13, 21, 37, 55, 1, 7, 16, 31, 64, 3
	};
	switch (mode) {
	case CM_ALL:
		return (size_t) -1;
	case CM_BYTE:
		return 1;
	case CM_37:
		return 37;
	case CM_IRREG:
	default:
		return tab[pos % (sizeof(tab) / sizeof(tab[0]))];
	}
}

static void capture_native(const mpeg2_info_t * info, FrameSnap * f)
{
	int p;

	f->tr = info->display_picture->temporal_reference;
	f->type = info->display_picture->flags & PIC_MASK_CODING_TYPE;
	f->flags = info->display_picture->flags;
	f->tag = info->display_picture->tag;
	f->tag2 = info->display_picture->tag2;
	for (p = 0; p < 3; p++) {
		size_t n = (p == 0) ? TW * TH : TCW * TCH;
		memcpy((p == 0) ? f->y : (p == 1) ? f->cb : f->cr,
		       info->display_fbuf->buf[p], n);
	}
}

static void capture_converted(const mpeg2_info_t * info, FrameSnap * f)
{
	int p;

	f->tr = info->display_picture->temporal_reference;
	f->type = info->display_picture->flags & PIC_MASK_CODING_TYPE;
	f->flags = info->display_picture->flags;
	f->tag = info->display_picture->tag;
	f->tag2 = info->display_picture->tag2;
	for (p = 0; p < 3; p++) {
		size_t n = (p == 0) ? TW * TH : TCW * TCH;
		memcpy((p == 0) ? f->cy : (p == 1) ? f->ccb : f->ccr,
		       info->display_fbuf->buf[p], n);
	}
}

/* Runs one full decode. Returns 0 on a clean run. */
static int run_decode(const Spec * spec, RunResult * res)
{
	mpeg2dec_t * d;
	const mpeg2_info_t * info;
	size_t pos = 0;
	int calls = 0;
	int setidx = 0;
	int custom_conv = (spec->out == OUT_CONV_CUSTOM);

	memset(res, 0, sizeof(*res));

	d = mpeg2_init();
	if (!d)
		return 100;
	if (mpeg2_set_slice_workers(d, spec->workers) != 0) {
		mpeg2_close(d);
		return 101;
	}
	if (spec->out != OUT_NATIVE) {
		conv_init(&res->conv, custom_conv);
		if (mpeg2_convert(d, conv_stage, &res->conv) != 0) {
			conv_free(&res->conv);
			mpeg2_close(d);
			return 102;
		}
		if (custom_conv)
			mpeg2_custom_fbuf(d, 1);
	}
	info = mpeg2_info(d);

	for (;;) {
		mpeg2_state_t s;

		if (++calls > 2000000) { res->err = 103; break; }
		s = mpeg2_parse(d);

		if (s == STATE_BUFFER) {
			size_t n;
			if (pos >= g_size)
				break;
			n = chunk_bytes(spec->chunk, pos);
			if (n > g_size - pos)
				n = g_size - pos;
			mpeg2_buffer(d, g_data + pos, g_data + pos + n);
			pos += n;
		} else if (s == STATE_SEQUENCE) {
			if (custom_conv) {
				int k;
				for (k = 0; k < 2; k++) {
					uint8_t * b[3] = {
						res->conv.sets[setidx].plane[0],
						res->conv.sets[setidx].plane[1],
						res->conv.sets[setidx].plane[2]
					};
					mpeg2_set_buf(d, b, &res->conv.sets[setidx]);
					setidx++;
				}
			}
		} else if (s == STATE_PICTURE) {
			if (custom_conv) {
				uint8_t * b[3] = {
					res->conv.sets[setidx].plane[0],
					res->conv.sets[setidx].plane[1],
					res->conv.sets[setidx].plane[2]
				};
				mpeg2_set_buf(d, b, &res->conv.sets[setidx]);
				setidx++;
			}
		} else if (s == STATE_SLICE || s == STATE_END ||
			   s == STATE_INVALID_END) {
			if (info->display_fbuf && res->nfr < 16) {
				FrameSnap * f = &res->fr[res->nfr++];
				if (spec->out == OUT_NATIVE)
					capture_native(info, f);
				else
					capture_converted(info, f);
			}
		} else if (s == STATE_INVALID) {
			res->err = 110;
			break;
		}
	}

	mpeg2_close(d);

	if (spec->out != OUT_NATIVE)
		res->conv.guard_ok = conv_guards_ok(&res->conv);
	sw_test_snapshot(&res->st);
	return res->err;
}

static int native_frame_eq(const FrameSnap * a, const FrameSnap * b)
{
	return a->tr == b->tr && a->type == b->type &&
	       a->flags == b->flags && a->tag == b->tag && a->tag2 == b->tag2 &&
	       memcmp(a->y, b->y, sizeof(a->y)) == 0 &&
	       memcmp(a->cb, b->cb, sizeof(a->cb)) == 0 &&
	       memcmp(a->cr, b->cr, sizeof(a->cr)) == 0;
}

static int conv_frame_eq(const FrameSnap * a, const FrameSnap * b)
{
	return a->tr == b->tr && a->type == b->type &&
	       a->flags == b->flags && a->tag == b->tag && a->tag2 == b->tag2 &&
	       memcmp(a->cy, b->cy, sizeof(a->cy)) == 0 &&
	       memcmp(a->ccb, b->ccb, sizeof(a->ccb)) == 0 &&
	       memcmp(a->ccr, b->ccr, sizeof(a->ccr)) == 0;
}

static int events_eq(const ConvCtx * a, const ConvCtx * b)
{
	int i;
	if (a->nev != b->nev)
		return 0;
	for (i = 0; i < a->nev; i++)
		if (a->ev[i].v != b->ev[i].v ||
		    a->ev[i].pic_tr != b->ev[i].pic_tr ||
		    a->ev[i].src_hash != b->ev[i].src_hash)
			return 0;
	return 1;
}

/* ------------------------------------------------------------------ */
/* handshake watchdog                                                  */
/* ------------------------------------------------------------------ */

typedef enum {
	WD_RELEASE = 0,		/* release as soon as the hold is entered */
	WD_OVERLAP,		/* wait for the other rows of the pic to finish */
	WD_BARRIER,		/* wait until the reference tail is the 8th task */
	WD_DRAIN,		/* wait until reset/close enters its drain, release */
	WD_RELEASER_DRAIN	/* only release once a drain is entered (the main
				 * thread waits for the hold itself first) */
} WdMode;

typedef struct {
	pthread_t th;
	WdMode mode;
	unsigned int pic;
	unsigned int need;
	int hold_seen;
	struct sw_test_stats st;
	uint64_t held_hash;
} Watchdog;

static void * watchdog_main(void * arg)
{
	Watchdog * w = (Watchdog *) arg;

	if (w->mode == WD_RELEASER_DRAIN) {
		/* Releaser for the reset/close cases: the main thread has
		 * already waited for the task to park at the hold; this
		 * thread unblocks it only after the drain has started, so
		 * reset/close genuinely waits for the running task. */
		w->hold_seen = sw_test_wait_drain(1, 5000) >= 1;
		sw_test_snapshot(&w->st);
		sw_test_release();
		return NULL;
	}

	if (!sw_test_wait_hold(5000)) {
		w->hold_seen = 0;
		return NULL;
	}
	w->hold_seen = 1;
	if (w->mode == WD_OVERLAP)
		sw_test_wait_pic_done(w->pic, w->need, 5000);
	else if (w->mode == WD_BARRIER)
		sw_test_wait_dispatched(8, 5000);
	else if (w->mode == WD_DRAIN)
		sw_test_wait_drain(1, 5000);
	sw_test_snapshot(&w->st);
	w->held_hash = sw_test_held_stripe_hash();
	sw_test_release();
	return NULL;
}

static int watchdog_start(Watchdog * w, WdMode mode, unsigned int pic,
			  unsigned int need)
{
	memset(w, 0, sizeof(*w));
	w->mode = mode;
	w->pic = pic;
	w->need = need;
	return pthread_create(&w->th, NULL, watchdog_main, w) == 0;
}

static void watchdog_join(Watchdog * w)
{
	pthread_join(w->th, NULL);
}

/* ------------------------------------------------------------------ */
/* group: pixels                                                       */
/* ------------------------------------------------------------------ */

static int case_pixels_native_matrix(void)
{
	RunResult ref;
	static const ChunkMode chunks[] = { CM_ALL, CM_BYTE, CM_37, CM_IRREG };
	static const unsigned workers[] = { 0, 1, 2, 4 };
	unsigned wi, ci;

	TASK_CHECK(fixture_load() == 0);
	{
		Spec s = { 0, CM_ALL, OUT_NATIVE };
		TASK_CHECK(run_decode(&s, &ref) == 0);
		TASK_CHECK(ref.nfr == NFRAMES);
	}
	for (wi = 0; wi < sizeof(workers) / sizeof(workers[0]); wi++) {
		for (ci = 0; ci < sizeof(chunks) / sizeof(chunks[0]); ci++) {
			RunResult r;
			Spec s = { workers[wi], chunks[ci], OUT_NATIVE };
			char name[64];
			snprintf(name, sizeof(name), "native w=%u chunk=%d",
				 workers[wi], (int) chunks[ci]);
			TASK_CHECK(run_decode(&s, &r) == 0);
			TASK_CHECK(r.nfr == NFRAMES);
			{
				int k, ok = (r.nfr == ref.nfr);
				for (k = 0; ok && k < ref.nfr; k++)
					ok = native_frame_eq(&r.fr[k], &ref.fr[k]);
				if (!ok)
					fprintf(stderr, "native mismatch: %s frame\n", name);
				TASK_CHECK(ok);
			}
		}
	}
	printf("PIXELS_NATIVE_MATRIX compared %zu worker/chunk runs x %d frames\n",
	       sizeof(workers) * sizeof(chunks), NFRAMES);
	return 0;
}

static int case_pixels_convert_matrix(void)
{
	RunResult ref;
	static const ChunkMode chunks[] = { CM_ALL, CM_BYTE, CM_37, CM_IRREG };
	static const unsigned workers[] = { 0, 1, 2, 4 };
	unsigned wi, ci;

	TASK_CHECK(fixture_load() == 0);
	{
		Spec s = { 0, CM_ALL, OUT_CONV_CUSTOM };
		TASK_CHECK(run_decode(&s, &ref) == 0);
		TASK_CHECK(ref.nfr == NFRAMES);
		TASK_CHECK(ref.conv.nev == NEVENTS);
		TASK_CHECK(ref.conv.starts == NFRAMES);
		TASK_CHECK(ref.conv.guard_ok);
	}
	for (wi = 0; wi < sizeof(workers) / sizeof(workers[0]); wi++) {
		for (ci = 0; ci < sizeof(chunks) / sizeof(chunks[0]); ci++) {
			RunResult r;
			Spec s = { workers[wi], chunks[ci], OUT_CONV_CUSTOM };
			int k, ok;
			TASK_CHECK(run_decode(&s, &r) == 0);
			TASK_CHECK(r.nfr == NFRAMES);
			TASK_CHECK(r.conv.nev == NEVENTS);
			TASK_CHECK(r.conv.starts == NFRAMES);
			TASK_CHECK(r.conv.guard_ok);
			ok = events_eq(&r.conv, &ref.conv);
			if (!ok)
				fprintf(stderr, "convert event log mismatch w=%u chunk=%d\n",
					workers[wi], (int) chunks[ci]);
			TASK_CHECK(ok);
			for (k = 0; k < ref.nfr; k++)
				TASK_CHECK(conv_frame_eq(&r.fr[k], &ref.fr[k]));
			conv_free(&r.conv);
		}
	}
	conv_free(&ref.conv);

	/* Existing mpeg2_convert start/copy path with library-provided
	 * output buffers (no mpeg2_custom_fbuf / mpeg2_set_buf). */
	{
		RunResult a, b;
		Spec s0 = { 0, CM_37, OUT_CONV_INTERNAL };
		Spec s2 = { 2, CM_BYTE, OUT_CONV_INTERNAL };
		TASK_CHECK(run_decode(&s0, &a) == 0);
		TASK_CHECK(run_decode(&s2, &b) == 0);
		TASK_CHECK(a.nfr == NFRAMES && b.nfr == NFRAMES);
		TASK_CHECK(a.conv.nev == NEVENTS && b.conv.nev == NEVENTS);
		TASK_CHECK(events_eq(&b.conv, &a.conv));
		{
			int k;
			for (k = 0; k < a.nfr; k++)
				TASK_CHECK(conv_frame_eq(&b.fr[k], &a.fr[k]));
		}
		conv_free(&a.conv);
		conv_free(&b.conv);
	}
	printf("PIXELS_CONVERT_MATRIX compared custom+internal convert paths\n");
	return 0;
}

static int case_pixels_metadata_identity(void)
{
	RunResult ref;
	RunResult r;
	Spec s0 = { 0, CM_IRREG, OUT_NATIVE };
	Spec s4 = { 4, CM_IRREG, OUT_NATIVE };
	int k;

	TASK_CHECK(fixture_load() == 0);
	TASK_CHECK(run_decode(&s0, &ref) == 0);
	TASK_CHECK(run_decode(&s4, &r) == 0);
	TASK_CHECK(ref.nfr == NFRAMES && r.nfr == NFRAMES);
	/* Expected display identity order from the fixture (decode order is
	 * I,P,B,B,...; display reorders to the sequence below). */
	static const unsigned expect_tr[NFRAMES] = {
		0, 1, 2, 3, 0, 1, 2, 3, 4, 5, 0, 1
	};
	static const unsigned expect_type[NFRAMES] = {
		PIC_FLAG_CODING_TYPE_I,
		PIC_FLAG_CODING_TYPE_B,
		PIC_FLAG_CODING_TYPE_B,
		PIC_FLAG_CODING_TYPE_P,
		PIC_FLAG_CODING_TYPE_B,
		PIC_FLAG_CODING_TYPE_B,
		PIC_FLAG_CODING_TYPE_I,
		PIC_FLAG_CODING_TYPE_B,
		PIC_FLAG_CODING_TYPE_B,
		PIC_FLAG_CODING_TYPE_P,
		PIC_FLAG_CODING_TYPE_B,
		PIC_FLAG_CODING_TYPE_I
	};
	for (k = 0; k < NFRAMES; k++) {
		TASK_CHECK(ref.fr[k].tr == expect_tr[k]);
		TASK_CHECK(ref.fr[k].type == expect_type[k]);
		TASK_CHECK(r.fr[k].tr == expect_tr[k]);
		TASK_CHECK(r.fr[k].type == expect_type[k]);
		TASK_CHECK(r.fr[k].flags == ref.fr[k].flags);
		TASK_CHECK(r.fr[k].tag == 0 && r.fr[k].tag2 == 0);
		TASK_CHECK(native_frame_eq(&r.fr[k], &ref.fr[k]));
	}
	printf("PIXELS_METADATA identity/tr/type/flags/tags verified for %d frames\n",
	       NFRAMES);
	return 0;
}

/* ------------------------------------------------------------------ */
/* group: stripes                                                      */
/* ------------------------------------------------------------------ */

static int case_stripes_order_and_peak(void)
{
	RunResult ref;
	static const unsigned workers[] = { 1, 2, 4 };
	unsigned wi;

	TASK_CHECK(fixture_load() == 0);
	{
		Spec s = { 0, CM_ALL, OUT_CONV_CUSTOM };
		TASK_CHECK(run_decode(&s, &ref) == 0);
		TASK_CHECK(ref.conv.nev == NEVENTS);
		/* v_offset must advance 0,16,32,48 for every picture. */
		{
			int i;
			for (i = 0; i < NEVENTS; i++)
				TASK_CHECK(ref.conv.ev[i].v ==
					   (unsigned) ((i % NSLICE_ROWS) * 16));
		}
	}
	for (wi = 0; wi < sizeof(workers) / sizeof(workers[0]); wi++) {
		RunResult r;
		Spec s = { workers[wi], CM_ALL, OUT_CONV_CUSTOM };
		size_t bound = (size_t) (2 * workers[wi]) * ROW_STRIPE_BYTES;
		sw_test_reset();
		TASK_CHECK(run_decode(&s, &r) == 0);
		TASK_CHECK(r.conv.nev == NEVENTS);
		TASK_CHECK(events_eq(&r.conv, &ref.conv));
		TASK_CHECK(r.conv.guard_ok);
		TASK_CHECK(r.st.stripe_peak_bytes > 0);
		TASK_CHECK(r.st.stripe_peak_bytes % ROW_STRIPE_BYTES == 0);
		TASK_CHECK(r.st.stripe_peak_bytes <= bound);
		TASK_CHECK(r.st.capacity_slots == 2 * workers[wi]);
		printf("STRIPE_PEAK workers=%u slots=%u extra_row_stripe_bytes=%zu "
		       "per_slot_row=%zu bound=%zu\n",
		       workers[wi], r.st.capacity_slots,
		       r.st.stripe_peak_bytes, ROW_STRIPE_BYTES, bound);
		conv_free(&r.conv);
	}
	conv_free(&ref.conv);
	return 0;
}

static int case_stripes_overlap_handshake(void)
{
	RunResult ref;
	static const unsigned workers[] = { 2, 4 };
	unsigned wi;

	TASK_CHECK(fixture_load() == 0);
	{
		Spec s = { 0, CM_ALL, OUT_CONV_CUSTOM };
		TASK_CHECK(run_decode(&s, &ref) == 0);
		TASK_CHECK(ref.conv.nev == NEVENTS);
	}
	/* Picture ordinal 2 is the first B picture (stream order
	 * I0,P1,B1@ord2,B2@ord3); arm its first row (slice code 1). */
	for (wi = 0; wi < sizeof(workers) / sizeof(workers[0]); wi++) {
		RunResult r;
		Watchdog wd;
		Spec s = { workers[wi], CM_ALL, OUT_CONV_CUSTOM };
		int k;

		sw_test_reset();
		sw_test_arm_hold(2, 1);
		TASK_CHECK(watchdog_start(&wd, WD_OVERLAP, 2, NSLICE_ROWS - 1));
		TASK_CHECK(run_decode(&s, &r) == 0);
		watchdog_join(&wd);

		TASK_CHECK(wd.hold_seen);
		/* At least two slices genuinely executed concurrently. */
		TASK_CHECK(wd.st.peak_active >= 2);
		TASK_CHECK(wd.st.overlap_starts >= 1);
		/* The other three rows of the held B picture finished while
		 * row 0 was parked. */
		TASK_CHECK(wd.st.pic_completed[2] >= NSLICE_ROWS - 1);
		/* Ordered publication and content identical to sync. */
		TASK_CHECK(r.nfr == NFRAMES);
		TASK_CHECK(r.conv.nev == NEVENTS);
		TASK_CHECK(events_eq(&r.conv, &ref.conv));
		for (k = 0; k < ref.nfr; k++)
			TASK_CHECK(conv_frame_eq(&r.fr[k], &ref.fr[k]));
		/* The parked B stripe hash equals the published row and the
		 * synchronous reference event (event index 8 = ord2 row0). */
		TASK_CHECK(wd.held_hash == ref.conv.ev[8].src_hash);
		TASK_CHECK(wd.held_hash == r.conv.ev[8].src_hash);
		TASK_CHECK(r.conv.guard_ok);
		printf("OVERLAP_HANDSHAKE w=%u peak_active=%u overlap_starts=%llu "
		       "held_hash=%016llx\n",
		       workers[wi], wd.st.peak_active,
		       (unsigned long long) wd.st.overlap_starts,
		       (unsigned long long) wd.held_hash);
		conv_free(&r.conv);
	}
	conv_free(&ref.conv);
	return 0;
}

static int case_stripes_ref_tail_barrier(void)
{
	RunResult ref;
	RunResult r;
	Watchdog wd;
	Spec s0 = { 0, CM_ALL, OUT_CONV_CUSTOM };
	Spec s2 = { 2, CM_ALL, OUT_CONV_CUSTOM };
	int k;

	TASK_CHECK(fixture_load() == 0);
	TASK_CHECK(run_decode(&s0, &ref) == 0);
	/* Picture ordinal 1 is the P reference (tr=3); park its tail row
	 * (slice code 4) after the row pixels are complete. */
	sw_test_reset();
	sw_test_arm_hold(1, 4);
	TASK_CHECK(watchdog_start(&wd, WD_BARRIER, 0, 0));
	TASK_CHECK(run_decode(&s2, &r) == 0);
	watchdog_join(&wd);

	TASK_CHECK(wd.hold_seen);
	/* While the P tail is held the parser must not have finished the P
	 * picture or started the successor B picture (ordinal 2). */
	TASK_CHECK(wd.st.pictures_started == 2);
	TASK_CHECK(wd.st.pictures_finished == 1);
	TASK_CHECK(wd.st.dispatched >= 8);
	TASK_CHECK(wd.st.pic_dispatched[2] == 0);
	/* After release the whole stream still decodes identically. */
	TASK_CHECK(r.nfr == NFRAMES);
	TASK_CHECK(events_eq(&r.conv, &ref.conv));
	for (k = 0; k < ref.nfr; k++)
		TASK_CHECK(conv_frame_eq(&r.fr[k], &ref.fr[k]));
	TASK_CHECK(r.conv.guard_ok);
	printf("REF_TAIL_BARRIER at hold: started=%llu finished=%llu "
	       "dispatched=%llu successor_slices=%u\n",
	       (unsigned long long) wd.st.pictures_started,
	       (unsigned long long) wd.st.pictures_finished,
	       (unsigned long long) wd.st.dispatched,
	       wd.st.pic_dispatched[2]);
	conv_free(&r.conv);
	conv_free(&ref.conv);
	return 0;
}

static int case_stripes_slot_reuse(void)
{
	RunResult ref;
	RunResult r;
	Watchdog wd;
	Spec s0 = { 0, CM_ALL, OUT_CONV_CUSTOM };
	Spec s1 = { 1, CM_ALL, OUT_CONV_CUSTOM };
	int k;

	TASK_CHECK(fixture_load() == 0);
	TASK_CHECK(run_decode(&s0, &ref) == 0);
	/* W=1 -> cap = 2 slots; park the first row of pic 0 so the third
	 * dispatch must wait for ordered publication and recycle a slot. */
	sw_test_reset();
	sw_test_arm_hold(0, 1);
	TASK_CHECK(watchdog_start(&wd, WD_RELEASE, 0, 0));
	TASK_CHECK(run_decode(&s1, &r) == 0);
	watchdog_join(&wd);

	TASK_CHECK(wd.hold_seen);
	TASK_CHECK(r.st.capacity_slots == 2);
	TASK_CHECK(r.st.peak_occupancy <= 2);
	TASK_CHECK(r.st.cap_waits >= 1);
	TASK_CHECK(r.st.slot_reuses >= 1);
	TASK_CHECK(r.nfr == NFRAMES);
	TASK_CHECK(events_eq(&r.conv, &ref.conv));
	for (k = 0; k < ref.nfr; k++)
		TASK_CHECK(conv_frame_eq(&r.fr[k], &ref.fr[k]));
	TASK_CHECK(r.conv.guard_ok);
	printf("SLOT_REUSE w=1 cap=2 peak_occ=%u cap_waits=%llu reuses=%llu\n",
	       r.st.peak_occupancy, (unsigned long long) r.st.cap_waits,
	       (unsigned long long) r.st.slot_reuses);
	conv_free(&r.conv);
	conv_free(&ref.conv);
	return 0;
}

/* ------------------------------------------------------------------ */
/* group: lifetime                                                     */
/* ------------------------------------------------------------------ */

static int case_lifetime_config_api(void)
{
	mpeg2dec_t * d;
	RunResult r;
	Spec s2 = { 2, CM_ALL, OUT_NATIVE };

	TASK_CHECK(fixture_load() == 0);

	d = mpeg2_init();
	TASK_CHECK(d != NULL);
	TASK_CHECK(mpeg2_get_slice_workers(d) == 0);
	TASK_CHECK(mpeg2_set_slice_workers(d, 1) == 0);
	TASK_CHECK(mpeg2_get_slice_workers(d) == 1);
	TASK_CHECK(mpeg2_set_slice_workers(d, 2) == 0);
	TASK_CHECK(mpeg2_get_slice_workers(d) == 2);
	TASK_CHECK(mpeg2_set_slice_workers(d, 4) == 0);
	TASK_CHECK(mpeg2_get_slice_workers(d) == 4);
	TASK_CHECK(mpeg2_set_slice_workers(d, 0) == 0);
	TASK_CHECK(mpeg2_get_slice_workers(d) == 0);

	/* Illegal values: -1, setting unchanged. */
	TASK_CHECK(mpeg2_set_slice_workers(d, 5) == -1);
	TASK_CHECK(mpeg2_set_slice_workers(d, 0xffffffffu) == -1);
	TASK_CHECK(mpeg2_get_slice_workers(d) == 0);

	/* Configure 2, then deliver input: config locks with -2. */
	TASK_CHECK(mpeg2_set_slice_workers(d, 2) == 0);
	mpeg2_buffer(d, g_data, g_data + 64);
	TASK_CHECK(mpeg2_set_slice_workers(d, 3) == -2);
	TASK_CHECK(mpeg2_get_slice_workers(d) == 2);

	/* Non-full reset keeps the lock and retains the configuration. */
	mpeg2_reset(d, 0);
	TASK_CHECK(mpeg2_get_slice_workers(d) == 2);
	TASK_CHECK(mpeg2_set_slice_workers(d, 3) == -2);

	/* Full reset reopens the window; reconfigure 2 -> 3. */
	mpeg2_reset(d, 1);
	TASK_CHECK(mpeg2_get_slice_workers(d) == 2);
	TASK_CHECK(mpeg2_set_slice_workers(d, 3) == 0);
	TASK_CHECK(mpeg2_get_slice_workers(d) == 3);
	mpeg2_close(d);
	TASK_CHECK(sw_test_pools_alive() == 0);

	/* Thread start failure (-3): first create fails for a 2-worker
	 * pool; old config (0) preserved, no half pool left. */
	sw_test_reset();
	d = mpeg2_init();
	sw_test_force_create_fail(1);
	TASK_CHECK(mpeg2_set_slice_workers(d, 2) == -3);
	TASK_CHECK(mpeg2_get_slice_workers(d) == 0);
	TASK_CHECK(sw_test_pools_alive() == 0);
	sw_test_force_create_fail(0);
	mpeg2_close(d);

	/* Failure on the second thread of a 4-worker pool cleans up the
	 * already-started thread. */
	d = mpeg2_init();
	sw_test_force_create_fail(2);
	TASK_CHECK(mpeg2_set_slice_workers(d, 4) == -3);
	TASK_CHECK(mpeg2_get_slice_workers(d) == 0);
	TASK_CHECK(sw_test_pools_alive() == 0);
	sw_test_force_create_fail(0);
	mpeg2_close(d);
	TASK_CHECK(sw_test_pools_alive() == 0);

	/* After a failed start the library still decodes correctly in the
	 * default synchronous configuration. */
	TASK_CHECK(run_decode(&s2, &r) == 0);
	TASK_CHECK(r.nfr == NFRAMES);
	printf("LIFETIME_CONFIG_API return codes and -3 cleanup verified\n");
	return 0;
}

/* Drive a decoder through the prefix that stops right after dispatching
 * slice 1 of picture 0, returning STATE_BUFFER. The converter setup hooks
 * (if any) are driven by the caller via setup callback. */
typedef void (* PrefixSetupFn)(mpeg2dec_t * d, void * ctx, int state);

static int drive_prefix(mpeg2dec_t * d, ConvCtx * conv, int * saw_buffer)
{
	const mpeg2_info_t * info = mpeg2_info(d);
	int calls = 0;
	int setidx = 0;

	(void) info;
	*saw_buffer = 0;
	for (;;) {
		mpeg2_state_t s;
		if (++calls > 100000)
			return 200;
		s = mpeg2_parse(d);
		if (s == STATE_BUFFER) {
			*saw_buffer = 1;
			return 0;
		}
		if (conv && s == STATE_SEQUENCE) {
			int k;
			for (k = 0; k < 2; k++) {
				uint8_t * b[3] = {
					conv->sets[setidx].plane[0],
					conv->sets[setidx].plane[1],
					conv->sets[setidx].plane[2]
				};
				mpeg2_set_buf(d, b, &conv->sets[setidx]);
				setidx++;
			}
		}
		if (conv && s == STATE_PICTURE) {
			uint8_t * b[3] = {
				conv->sets[setidx].plane[0],
				conv->sets[setidx].plane[1],
				conv->sets[setidx].plane[2]
			};
			mpeg2_set_buf(d, b, &conv->sets[setidx]);
			setidx++;
		}
		if (s == STATE_INVALID)
			return 201;
	}
}

/* Full replay loop on an existing decoder (used after reset), collecting
 * snapshots into res. */
static int drive_replay(mpeg2dec_t * d, OutMode out, RunResult * res)
{
	const mpeg2_info_t * info = mpeg2_info(d);
	size_t pos = 0;
	int calls = 0;
	int setidx = 0;
	ConvCtx * conv = (out != OUT_NATIVE) ? &res->conv : NULL;

	for (;;) {
		mpeg2_state_t s;
		if (++calls > 2000000)
			return 210;
		s = mpeg2_parse(d);
		if (s == STATE_BUFFER) {
			size_t n;
			if (pos >= g_size)
				break;
			n = g_size - pos;	/* whole remainder */
			mpeg2_buffer(d, g_data + pos, g_data + pos + n);
			pos += n;
		} else if (conv && s == STATE_SEQUENCE) {
			int k;
			for (k = 0; k < 2; k++) {
				uint8_t * b[3] = {
					conv->sets[setidx].plane[0],
					conv->sets[setidx].plane[1],
					conv->sets[setidx].plane[2]
				};
				mpeg2_set_buf(d, b, &conv->sets[setidx]);
				setidx++;
			}
		} else if (conv && s == STATE_PICTURE) {
			uint8_t * b[3] = {
				conv->sets[setidx].plane[0],
				conv->sets[setidx].plane[1],
				conv->sets[setidx].plane[2]
			};
			mpeg2_set_buf(d, b, &conv->sets[setidx]);
			setidx++;
		} else if (s == STATE_SLICE || s == STATE_END ||
			   s == STATE_INVALID_END) {
			if (info->display_fbuf && res->nfr < 16) {
				FrameSnap * f = &res->fr[res->nfr++];
				if (out == OUT_NATIVE)
					capture_native(info, f);
				else
					capture_converted(info, f);
			}
		} else if (s == STATE_INVALID) {
			return 211;
		}
	}
	return 0;
}

static int case_lifetime_reset_native(void)
{
	RunResult ref;
	mpeg2dec_t * d;
	Watchdog wd;
	int saw = 0;
	Spec sref = { 2, CM_ALL, OUT_NATIVE };

	TASK_CHECK(fixture_load() == 0);
	TASK_CHECK(run_decode(&sref, &ref) == 0);

	d = mpeg2_init();
	TASK_CHECK(d != NULL);
	TASK_CHECK(mpeg2_set_slice_workers(d, 2) == 0);
	sw_test_reset();
	sw_test_arm_task_hold(0, 1);	/* native path: block after slice done */
	/* Releaser unblocks the parked task once reset's drain is waiting. */
	TASK_CHECK(watchdog_start(&wd, WD_RELEASER_DRAIN, 0, 0));

	mpeg2_buffer(d, g_data, g_data + PREFIX_MID_FIRST_SLICE);
	TASK_CHECK(drive_prefix(d, NULL, &saw) == 0);
	TASK_CHECK(saw);
	/* Deterministically wait until the worker has dequeued the task
	 * and parked it at the completion barrier before resetting. */
	TASK_CHECK(sw_test_wait_hold(5000));

	/* Reset must drain the running (parked) task; the releaser releases
	 * it only after the drain event, so the return cannot race the task. */
	mpeg2_reset(d, 1);
	watchdog_join(&wd);
	{
		struct sw_test_stats st;
		sw_test_snapshot(&st);
		TASK_CHECK(st.holds_entered >= 1);
		TASK_CHECK(st.drain_events >= 1);
	}

	{
		RunResult rep;
		memset(&rep, 0, sizeof(rep));
		TASK_CHECK(drive_replay(d, OUT_NATIVE, &rep) == 0);
		TASK_CHECK(rep.nfr == NFRAMES);
		{
			int k, ok = 1;
			for (k = 0; k < NFRAMES; k++)
				ok = ok && native_frame_eq(&rep.fr[k], &ref.fr[k]);
			TASK_CHECK(ok);
		}
	}
	mpeg2_close(d);
	TASK_CHECK(sw_test_pools_alive() == 0);
	printf("LIFETIME_RESET_NATIVE drained held task and replayed %d frames\n",
	       NFRAMES);
	return 0;
}

static int case_lifetime_reset_convert_discard(void)
{
	RunResult ref;
	RunResult abandoned;
	RunResult replay;
	mpeg2dec_t * d;
	Watchdog wd;
	int saw = 0;
	Spec sref = { 2, CM_ALL, OUT_CONV_CUSTOM };

	TASK_CHECK(fixture_load() == 0);
	TASK_CHECK(run_decode(&sref, &ref) == 0);

	d = mpeg2_init();
	TASK_CHECK(d != NULL);
	TASK_CHECK(mpeg2_set_slice_workers(d, 2) == 0);
	conv_init(&abandoned.conv, 1);
	TASK_CHECK(mpeg2_convert(d, conv_stage, &abandoned.conv) == 0);
	mpeg2_custom_fbuf(d, 1);

	sw_test_reset();
	sw_test_arm_hold(0, 1);
	TASK_CHECK(watchdog_start(&wd, WD_RELEASER_DRAIN, 0, 0));

	mpeg2_buffer(d, g_data, g_data + PREFIX_MID_FIRST_SLICE);
	TASK_CHECK(drive_prefix(d, &abandoned.conv, &saw) == 0);
	TASK_CHECK(saw);
	/* The abandoned half picture must not have published any row. */
	TASK_CHECK(abandoned.conv.nev == 0);
	TASK_CHECK(abandoned.conv.starts == 1);
	/* Wait until the first row's convert shim is parked (task running). */
	TASK_CHECK(sw_test_wait_hold(5000));
	TASK_CHECK(abandoned.conv.nev == 0);

	mpeg2_reset(d, 1);
	watchdog_join(&wd);
	{
		struct sw_test_stats st;
		sw_test_snapshot(&st);
		TASK_CHECK(st.holds_entered >= 1);
		TASK_CHECK(st.drain_events >= 1);
	}

	/* Full reset dropped the convert registration; re-register and
	 * replay the whole stream with fresh buffers. */
	memset(&replay, 0, sizeof(replay));
	conv_init(&replay.conv, 1);
	TASK_CHECK(mpeg2_convert(d, conv_stage, &replay.conv) == 0);
	mpeg2_custom_fbuf(d, 1);
	TASK_CHECK(drive_replay(d, OUT_CONV_CUSTOM, &replay) == 0);
	TASK_CHECK(replay.nfr == NFRAMES);
	TASK_CHECK(replay.conv.nev == NEVENTS);
	TASK_CHECK(events_eq(&replay.conv, &ref.conv));
	{
		int k;
		for (k = 0; k < NFRAMES; k++)
			TASK_CHECK(conv_frame_eq(&replay.fr[k], &ref.fr[k]));
	}
	replay.conv.guard_ok = conv_guards_ok(&replay.conv);
	TASK_CHECK(replay.conv.guard_ok);

	mpeg2_close(d);
	conv_free(&abandoned.conv);
	conv_free(&replay.conv);
	conv_free(&ref.conv);
	TASK_CHECK(sw_test_pools_alive() == 0);
	printf("LIFETIME_RESET_CONVERT_DISCARD no partial publish; replay matched\n");
	return 0;
}

static int case_lifetime_close_with_task(void)
{
	mpeg2dec_t * d;
	ConvCtx conv;
	Watchdog wd;
	int saw = 0;

	TASK_CHECK(fixture_load() == 0);
	d = mpeg2_init();
	TASK_CHECK(d != NULL);
	TASK_CHECK(mpeg2_set_slice_workers(d, 2) == 0);
	conv_init(&conv, 1);
	TASK_CHECK(mpeg2_convert(d, conv_stage, &conv) == 0);
	mpeg2_custom_fbuf(d, 1);

	sw_test_reset();
	sw_test_arm_hold(0, 1);
	TASK_CHECK(watchdog_start(&wd, WD_RELEASER_DRAIN, 0, 0));

	mpeg2_buffer(d, g_data, g_data + PREFIX_MID_FIRST_SLICE);
	TASK_CHECK(drive_prefix(d, &conv, &saw) == 0);
	TASK_CHECK(saw);
	/* Wait until the task is parked at the row shim (really running). */
	TASK_CHECK(sw_test_wait_hold(5000));

	/* close must join the pool and收束 the parked task; the releaser
	 * unblocks it once the close drain is entered. */
	mpeg2_close(d);
	watchdog_join(&wd);
	{
		struct sw_test_stats st;
		sw_test_snapshot(&st);
		TASK_CHECK(st.holds_entered >= 1);
		TASK_CHECK(st.drain_events >= 1);
	}
	TASK_CHECK(sw_test_pools_alive() == 0);
	conv_free(&conv);
	printf("LIFETIME_CLOSE_WITH_TASK close drained running task\n");
	return 0;
}

static int case_lifetime_starvation_resume(void)
{
	RunResult ref;
	RunResult r;
	Spec s0 = { 0, CM_ALL, OUT_NATIVE };
	mpeg2dec_t * d;
	const mpeg2_info_t * info;
	int calls = 0;
	int rest_fed = 0;
	int nfr = 0;

	TASK_CHECK(fixture_load() == 0);
	TASK_CHECK(run_decode(&s0, &ref) == 0);

	d = mpeg2_init();
	TASK_CHECK(d != NULL);
	TASK_CHECK(mpeg2_set_slice_workers(d, 2) == 0);
	info = mpeg2_info(d);
	mpeg2_buffer(d, g_data, g_data + PREFIX_MID_FIRST_SLICE);

	for (;;) {
		mpeg2_state_t s;
		if (++calls > 2000000) { TASK_CHECK(0); break; }
		s = mpeg2_parse(d);
		if (s == STATE_BUFFER) {
			if (!rest_fed) {
				mpeg2_buffer(d, g_data + PREFIX_MID_FIRST_SLICE,
					     g_data + g_size);
				rest_fed = 1;
			} else {
				break;
			}
		} else if (s == STATE_SLICE || s == STATE_END ||
			   s == STATE_INVALID_END) {
			if (info->display_fbuf && nfr < 16) {
				FrameSnap f;
				capture_native(info, &f);
				r.fr[nfr++] = f;
			}
		} else if (s == STATE_INVALID) {
			TASK_CHECK(0);
		}
	}
	mpeg2_close(d);
	r.nfr = nfr;
	TASK_CHECK(rest_fed);
	TASK_CHECK(nfr == NFRAMES);
	{
		int k, ok = 1;
		for (k = 0; k < NFRAMES; k++)
			ok = ok && native_frame_eq(&r.fr[k], &ref.fr[k]);
		TASK_CHECK(ok);
	}
	printf("LIFETIME_STARVATION mid-picture input gap resumed and matched\n");
	return 0;
}

static int case_lifetime_repeat_playback(void)
{
	RunResult ref;
	mpeg2dec_t * d;
	int pass;

	TASK_CHECK(fixture_load() == 0);
	{
		Spec s = { 2, CM_ALL, OUT_NATIVE };
		TASK_CHECK(run_decode(&s, &ref) == 0);
	}
	d = mpeg2_init();
	TASK_CHECK(d != NULL);
	TASK_CHECK(mpeg2_set_slice_workers(d, 2) == 0);
	for (pass = 0; pass < 3; pass++) {
		RunResult rep;
		memset(&rep, 0, sizeof(rep));
		if (pass > 0)
			mpeg2_reset(d, 1);
		TASK_CHECK(mpeg2_get_slice_workers(d) == 2);	/* reset keeps cfg */
		TASK_CHECK(drive_replay(d, OUT_NATIVE, &rep) == 0);
		TASK_CHECK(rep.nfr == NFRAMES);
		{
			int k, ok = 1;
			for (k = 0; k < NFRAMES; k++)
				ok = ok && native_frame_eq(&rep.fr[k], &ref.fr[k]);
			TASK_CHECK(ok);
		}
	}
	mpeg2_close(d);
	TASK_CHECK(sw_test_pools_alive() == 0);
	printf("LIFETIME_REPEAT_PLAYBACK 3 passes on one instance matched\n");
	return 0;
}

static int case_lifetime_two_instances(void)
{
	RunResult ref;
	mpeg2dec_t * a, * b;
	const mpeg2_info_t * ia, * ib;
	size_t pa = 0, pb = 0;
	int done_a = 0, done_b = 0;
	FrameSnap fa[16], fb[16];
	int na = 0, nb = 0, calls = 0;

	TASK_CHECK(fixture_load() == 0);
	{
		Spec s = { 0, CM_ALL, OUT_NATIVE };
		TASK_CHECK(run_decode(&s, &ref) == 0);
	}

	a = mpeg2_init();
	b = mpeg2_init();
	TASK_CHECK(a != NULL && b != NULL);
	TASK_CHECK(mpeg2_set_slice_workers(a, 2) == 0);
	TASK_CHECK(mpeg2_set_slice_workers(b, 4) == 0);
	ia = mpeg2_info(a);
	ib = mpeg2_info(b);
	TASK_CHECK(sw_test_pools_alive() == 2);

	while (!done_a || !done_b) {
		if (++calls > 4000000) { TASK_CHECK(0); break; }
		if (!done_a) {
			mpeg2_state_t s = mpeg2_parse(a);
			if (s == STATE_BUFFER) {
				if (pa >= g_size)
					done_a = 1;
				else {
					size_t n = 37;
					if (n > g_size - pa) n = g_size - pa;
					mpeg2_buffer(a, g_data + pa, g_data + pa + n);
					pa += n;
				}
			} else if ((s == STATE_SLICE || s == STATE_END ||
				    s == STATE_INVALID_END) && ia->display_fbuf && na < 16) {
				capture_native(ia, &fa[na++]);
			} else if (s == STATE_INVALID) {
				TASK_CHECK(0);
			}
		}
		if (!done_b) {
			mpeg2_state_t s = mpeg2_parse(b);
			if (s == STATE_BUFFER) {
				if (pb >= g_size)
					done_b = 1;
				else {
					size_t n = 13;
					if (n > g_size - pb) n = g_size - pb;
					mpeg2_buffer(b, g_data + pb, g_data + pb + n);
					pb += n;
				}
			} else if ((s == STATE_SLICE || s == STATE_END ||
				    s == STATE_INVALID_END) && ib->display_fbuf && nb < 16) {
				capture_native(ib, &fb[nb++]);
			} else if (s == STATE_INVALID) {
				TASK_CHECK(0);
			}
		}
	}
	mpeg2_close(a);
	mpeg2_close(b);
	TASK_CHECK(sw_test_pools_alive() == 0);
	TASK_CHECK(na == NFRAMES && nb == NFRAMES);
	{
		int k, oka = 1, okb = 1;
		for (k = 0; k < NFRAMES; k++) {
			oka = oka && native_frame_eq(&fa[k], &ref.fr[k]);
			okb = okb && native_frame_eq(&fb[k], &ref.fr[k]);
		}
		TASK_CHECK(oka);
		TASK_CHECK(okb);
	}
	printf("LIFETIME_TWO_INSTANCES interleaved w=2/w=4 both matched\n");
	return 0;
}

/* ------------------------------------------------------------------ */
/* case registry (driven by task_support/driver.c)                    */
/* ------------------------------------------------------------------ */

const struct task_case task_cases[] = {
	{ "pixels",   "native_matrix",          case_pixels_native_matrix },
	{ "pixels",   "convert_matrix",         case_pixels_convert_matrix },
	{ "pixels",   "metadata_identity",      case_pixels_metadata_identity },
	{ "stripes",  "order_and_peak",         case_stripes_order_and_peak },
	{ "stripes",  "overlap_handshake",      case_stripes_overlap_handshake },
	{ "stripes",  "ref_tail_barrier",       case_stripes_ref_tail_barrier },
	{ "stripes",  "slot_reuse",             case_stripes_slot_reuse },
	{ "lifetime", "config_api",             case_lifetime_config_api },
	{ "lifetime", "reset_native_drain",     case_lifetime_reset_native },
	{ "lifetime", "reset_convert_discard",  case_lifetime_reset_convert_discard },
	{ "lifetime", "close_with_task",        case_lifetime_close_with_task },
	{ "lifetime", "starvation_resume",      case_lifetime_starvation_resume },
	{ "lifetime", "repeat_playback",       case_lifetime_repeat_playback },
	{ "lifetime", "two_instances",          case_lifetime_two_instances },
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
