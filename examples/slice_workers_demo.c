/*
 * slice_workers_demo.c
 *
 * Standalone demo for the libmpeg2 slice worker pool. It decodes
 * testdata/normal.m2v (12 progressive 64x64 4:2:0 I/P/B pictures, four
 * macroblock-row slices each) four ways:
 *
 *   workers=0 / workers=2  x  native three-plane output
 *   workers=0 / workers=2  x  mpeg2_convert start/copy callbacks
 *                             (caller-provided buffers via
 *                              mpeg2_custom_fbuf + mpeg2_set_buf)
 *
 * Every displayed frame is compared byte-for-byte (plus temporal
 * reference and coding type) across all four runs, and the convert
 * callback order is checked: one copy per macroblock row with
 * v_offset 0,16,32,48 per picture, on the mpeg2_parse() thread.
 *
 * On full success it prints exactly one line of the form
 *     SLICE_DEMO frames=<positive> native=1 converted=1
 * which task_support/run.sh greps for.
 *
 * Build (see task_support/run.sh):
 *   cc -std=c99 -pthread -I. -Iinclude -Ilibmpeg2 -Irepro \
 *      examples/slice_workers_demo.c .task-build/libmpeg2_local.a \
 *      -o .task-build/slice_workers_demo
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#include "mpeg2.h"

#define DEMO_W 64
#define DEMO_H 64
#define DEMO_CW 32
#define DEMO_CH 32
#define DEMO_FRAMES 12
#define DEMO_ROWS 4
#define DEMO_EVENTS (DEMO_FRAMES * DEMO_ROWS)
#define DEMO_SETS 16

typedef struct {
	unsigned int tr;
	unsigned int type;
	unsigned int flags;
	uint8_t y[DEMO_W * DEMO_H];
	uint8_t cb[DEMO_CW * DEMO_CH];
	uint8_t cr[DEMO_CW * DEMO_CH];
} DemoFrame;

typedef struct {
	unsigned int v_offset;
	unsigned int pic_tr;
	uint64_t src_hash;
} DemoEvent;

typedef struct DemoCtx {
	uint8_t * plane[DEMO_SETS][3];	/* caller-provided converted planes */
	int sets_used;
	uint8_t * dst[3];			/* planes of the current picture */
	unsigned int cur_tr;
	int starts;
	DemoEvent ev[DEMO_EVENTS * 2];
	int nev;
} DemoCtx;

typedef struct {
	DemoCtx * ctx;
} DemoConvId;

static uint64_t demo_band_hash(uint8_t * const * src)
{
	uint64_t h = 1469598103934665603ULL;
	int y, x, p;

	for (y = 0; y < 16; y++)
		for (x = 0; x < DEMO_W; x++)
			h = (h ^ src[0][y * DEMO_W + x]) *
			    1099511628211ULL;
	for (p = 1; p < 3; p++) {
		for (y = 0; y < 8; y++)
			for (x = 0; x < DEMO_CW; x++)
				h = (h ^ src[p][y * DEMO_CW + x]) *
				    1099511628211ULL;
	}
	return h;
}

/* Identity convert: copy the decoded row band into the caller buffer.
 * Runs on the mpeg2_parse() thread, in row order. */
static void demo_copy(void * id, uint8_t * const * src, unsigned int v_offset)
{
	DemoCtx * c = ((DemoConvId *) id)->ctx;
	int y, p;

	if (c->nev < (int) (sizeof(c->ev) / sizeof(c->ev[0]))) {
		DemoEvent * e = &c->ev[c->nev++];
		e->v_offset = v_offset;
		e->pic_tr = c->cur_tr;
		e->src_hash = demo_band_hash(src);
	}

	for (y = 0; y < 16; y++)
		memcpy(c->dst[0] + (v_offset + (unsigned) y) * DEMO_W,
		       src[0] + y * DEMO_W, DEMO_W);
	for (p = 1; p < 3; p++) {
		int chroma_rows = 8;
		for (y = 0; y < chroma_rows; y++)
			memcpy(c->dst[p] +
			       (v_offset / 2 + (unsigned) y) * DEMO_CW,
			       src[p] + y * DEMO_CW, DEMO_CW);
	}
}

static void demo_start(void * id, const mpeg2_fbuf_t * fbuf,
		       const mpeg2_picture_t * picture,
		       const mpeg2_gop_t * gop)
{
	DemoCtx * c = ((DemoConvId *) id)->ctx;

	(void) gop;
	c->starts++;
	c->cur_tr = picture ? picture->temporal_reference : 0;
	c->dst[0] = fbuf->buf[0];
	c->dst[1] = fbuf->buf[1];
	c->dst[2] = fbuf->buf[2];
}

static int demo_convert_stage(int stage, void * id,
			     const mpeg2_sequence_t * sequence, int stride,
			     uint32_t accel, void * arg,
			     mpeg2_convert_init_t * result)
{
	DemoCtx * c = (DemoCtx *) arg;

	(void) sequence; (void) stride; (void) accel; (void) c;

	if (stage == MPEG2_CONVERT_SET) {
		result->id_size = sizeof(DemoConvId);
		result->buf_size[0] = DEMO_W * DEMO_H;
		result->buf_size[1] = DEMO_CW * DEMO_CH;
		result->buf_size[2] = DEMO_CW * DEMO_CH;
		return 0;
	}
	if (stage == MPEG2_CONVERT_START) {
		((DemoConvId *) id)->ctx = c;
		result->start = demo_start;
		result->copy = demo_copy;
		result->id_size = sizeof(DemoConvId);
		result->buf_size[0] = DEMO_W * DEMO_H;
		result->buf_size[1] = DEMO_CW * DEMO_CH;
		result->buf_size[2] = DEMO_CW * DEMO_CH;
		return 0;
	}
	if (stage == MPEG2_CONVERT_STRIDE)
		return stride > 0 ? stride : DEMO_W;
	return 0;
}

static int demo_ctx_alloc(DemoCtx * c)
{
	int s;

	memset(c, 0, sizeof(*c));
	for (s = 0; s < DEMO_SETS; s++) {
		c->plane[s][0] = (uint8_t *) malloc(DEMO_W * DEMO_H);
		c->plane[s][1] = (uint8_t *) malloc(DEMO_CW * DEMO_CH);
		c->plane[s][2] = (uint8_t *) malloc(DEMO_CW * DEMO_CH);
		if (!c->plane[s][0] || !c->plane[s][1] || !c->plane[s][2])
			return -1;
		c->sets_used++;
	}
	return 0;
}

static void demo_ctx_free(DemoCtx * c)
{
	int s, p;

	for (s = 0; s < c->sets_used; s++)
		for (p = 0; p < 3; p++)
			free(c->plane[s][p]);
}

static void capture_frame(const mpeg2_info_t * info, DemoFrame * f)
{
	f->tr = info->display_picture->temporal_reference;
	f->type = info->display_picture->flags & PIC_MASK_CODING_TYPE;
	f->flags = info->display_picture->flags;
	memcpy(f->y, info->display_fbuf->buf[0], sizeof(f->y));
	memcpy(f->cb, info->display_fbuf->buf[1], sizeof(f->cb));
	memcpy(f->cr, info->display_fbuf->buf[2], sizeof(f->cr));
}

/* Decodes the whole file in one feed (the library chunks it internally).
 * Returns the number of displayed frames, or -1 on error. */
static int demo_run(const uint8_t * data, size_t size, unsigned workers,
		    int converted, DemoFrame * frames, DemoCtx * ctx)
{
	mpeg2dec_t * d;
	const mpeg2_info_t * info;
	size_t pos = 0;
	int nfr = 0;
	int setidx = 0;
	int calls = 0;

	d = mpeg2_init();
	if (!d)
		return -10;
	if (mpeg2_set_slice_workers(d, workers) != 0) {
		mpeg2_close(d);
		return -11;
	}
	if (converted) {
		if (demo_ctx_alloc(ctx) != 0) {
			mpeg2_close(d);
			return -12;
		}
		if (mpeg2_convert(d, demo_convert_stage, ctx) != 0) {
			demo_ctx_free(ctx);
			mpeg2_close(d);
			return -13;
		}
		mpeg2_custom_fbuf(d, 1);
	}
	info = mpeg2_info(d);

	for (;;) {
		mpeg2_state_t state;

		if (++calls > 1000000)
			break;
		state = mpeg2_parse(d);

		if (state == STATE_BUFFER) {
			if (pos >= size)
				break;
			mpeg2_buffer(d, (uint8_t *) data + pos,
				     (uint8_t *) data + size);
			pos = size;
		} else if (state == STATE_SEQUENCE && converted) {
			int k;
			/* Two initial buffer sets for the fbuf rotation. */
			for (k = 0; k < 2; k++) {
				uint8_t * b[3] = {
					ctx->plane[setidx][0],
					ctx->plane[setidx][1],
					ctx->plane[setidx][2]
				};
				mpeg2_set_buf(d, b, &ctx->plane[setidx]);
				setidx++;
			}
		} else if (state == STATE_PICTURE && converted) {
			uint8_t * b[3] = {
				ctx->plane[setidx][0],
				ctx->plane[setidx][1],
				ctx->plane[setidx][2]
			};
			mpeg2_set_buf(d, b, &ctx->plane[setidx]);
			setidx++;
		} else if (state == STATE_SLICE || state == STATE_END ||
			   state == STATE_INVALID_END) {
			if (info->display_fbuf && nfr < DEMO_FRAMES)
				capture_frame(info, &frames[nfr++]);
		} else if (state == STATE_INVALID) {
			fprintf(stderr, "demo: STATE_INVALID\n");
			mpeg2_close(d);
			if (converted)
				demo_ctx_free(ctx);
			return -14;
		}
	}

	mpeg2_close(d);
	return nfr;
}

static int frames_equal(const DemoFrame * a, const DemoFrame * b)
{
	return a->tr == b->tr && a->type == b->type &&
	       a->flags == b->flags &&
	       memcmp(a->y, b->y, sizeof(a->y)) == 0 &&
	       memcmp(a->cb, b->cb, sizeof(a->cb)) == 0 &&
	       memcmp(a->cr, b->cr, sizeof(a->cr)) == 0;
}

static int event_order_ok(const DemoCtx * ctx)
{
	int i;

	if (ctx->nev != DEMO_EVENTS)
		return 0;
	for (i = 0; i < DEMO_EVENTS; i++) {
		if (ctx->ev[i].v_offset !=
		    (unsigned) ((i % DEMO_ROWS) * 16))
			return 0;
	}
	return 1;
}

int main(int argc, char ** argv)
{
	FILE * f;
	long sz;
	uint8_t * data;
	DemoFrame native0[DEMO_FRAMES], native2[DEMO_FRAMES];
	DemoFrame conv0[DEMO_FRAMES], conv2[DEMO_FRAMES];
	DemoCtx ctx0, ctx2;
	int n0, n2, c0, c2;
	int k, ok = 1;

	if (argc != 2) {
		fprintf(stderr, "usage: %s <normal.m2v>\n", argv[0]);
		return 2;
	}
	f = fopen(argv[1], "rb");
	if (!f) {
		fprintf(stderr, "demo: cannot open %s\n", argv[1]);
		return 2;
	}
	if (fseek(f, 0, SEEK_END) != 0)
		return 2;
	sz = ftell(f);
	rewind(f);
	if (sz <= 0)
		return 2;
	data = (uint8_t *) malloc((size_t) sz);
	if (!data || fread(data, 1, (size_t) sz, f) != (size_t) sz) {
		fprintf(stderr, "demo: read failed\n");
		return 2;
	}
	fclose(f);

	mpeg2_accel(0);

	n0 = demo_run(data, (size_t) sz, 0, 0, native0, NULL);
	n2 = demo_run(data, (size_t) sz, 2, 0, native2, NULL);
	c0 = demo_run(data, (size_t) sz, 0, 1, conv0, &ctx0);
	c2 = demo_run(data, (size_t) sz, 2, 1, conv2, &ctx2);

	printf("DEMO runs: native w0=%d w2=%d converted w0=%d w2=%d\n",
	       n0, n2, c0, c2);
	printf("DEMO callbacks: w0 starts=%d events=%d order=%s; "
	       "w2 starts=%d events=%d order=%s\n",
	       ctx0.starts, ctx0.nev, event_order_ok(&ctx0) ? "ok" : "BAD",
	       ctx2.starts, ctx2.nev, event_order_ok(&ctx2) ? "ok" : "BAD");

	if (n0 != DEMO_FRAMES || n2 != DEMO_FRAMES ||
	    c0 != DEMO_FRAMES || c2 != DEMO_FRAMES) {
		fprintf(stderr, "DEMO FAIL: frame counts\n");
		ok = 0;
	}
	for (k = 0; ok && k < DEMO_FRAMES; k++) {
		if (!frames_equal(&native2[k], &native0[k])) {
			fprintf(stderr, "DEMO FAIL: native w2 differs frame %d\n", k);
			ok = 0;
		}
		if (!frames_equal(&conv2[k], &conv0[k])) {
			fprintf(stderr, "DEMO FAIL: converted w2 differs frame %d\n", k);
			ok = 0;
		}
		/* Identity conversion must reproduce the native YUV. */
		if (!frames_equal(&conv0[k], &native0[k])) {
			fprintf(stderr, "DEMO FAIL: convert/native differs frame %d\n", k);
			ok = 0;
		}
	}
	if (ok && (!event_order_ok(&ctx0) || !event_order_ok(&ctx2) ||
		   ctx0.starts != DEMO_FRAMES || ctx2.starts != DEMO_FRAMES ||
		   ctx0.nev != DEMO_EVENTS || ctx2.nev != DEMO_EVENTS)) {
		fprintf(stderr, "DEMO FAIL: callback order/count\n");
		ok = 0;
	}
	/* The worker run's per-row source hashes must match the sync run. */
	if (ok) {
		int i;
		for (i = 0; i < DEMO_EVENTS; i++) {
			if (ctx2.ev[i].src_hash != ctx0.ev[i].src_hash ||
			    ctx2.ev[i].pic_tr != ctx0.ev[i].pic_tr) {
				fprintf(stderr, "DEMO FAIL: event %d differs\n", i);
				ok = 0;
				break;
			}
		}
	}

	demo_ctx_free(&ctx0);
	demo_ctx_free(&ctx2);
	free(data);

	if (!ok) {
		printf("SLICE_DEMO failed\n");
		return 1;
	}
	printf("DEMO all frames content/identity/callback-order consistent\n");
	printf("SLICE_DEMO frames=%d native=1 converted=1\n", DEMO_FRAMES);
	return 0;
}
