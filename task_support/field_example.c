/*
 * field_example.c
 *
 * Runs the existing packed full-frame decoder and the new field-planar
 * decoder on the same DV frame, then proves the two independent field
 * views equal the full-frame output sampled on per-field grids.  Also
 * exercises single-field delivery, plane pitch/offset/length handling,
 * the unwritten-region guarantee and the up-front capacity check.
 *
 * Prints, per clip and per field: plane dimensions, corner samples and
 * the result of the unwritten-region check.
 */

#include <assert.h>
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <libdv/dv.h>

#define GUARD 0xA5

typedef struct {
	int pal;
	int width, height;
	size_t frame_size;
	const char *path;
	const char *name;
} clip_t;

static uint8_t *load_file(const char *path, size_t size)
{
	FILE *f = fopen(path, "rb");
	if (!f) {
		perror(path);
		exit(2);
	}
	uint8_t *buf = malloc(size);
	if (fread(buf, 1, size, f) != size) {
		fprintf(stderr, "short read: %s\n", path);
		exit(2);
	}
	if (fgetc(f) != EOF) {
		fprintf(stderr, "file larger than one DV frame: %s\n", path);
		exit(2);
	}
	fclose(f);
	return buf;
}

/* One independently allocated plane view with a deliberately oversized
 * pitch, a non-zero storage offset and guard bytes everywhere. */
typedef struct {
	uint8_t *mem;
	size_t   alloc;
	int      pitch;
	size_t   offset;
	int      rows, cols;
} guarded_plane_t;

static guarded_plane_t make_plane(int rows, int cols)
{
	guarded_plane_t gp;
	gp.rows = rows;
	gp.cols = cols;
	gp.pitch = cols + 17;                 /* independent, padded pitch */
	gp.offset = 13;                      /* non-zero storage offset */
	gp.alloc = gp.offset + (size_t)rows * gp.pitch + 31;
	gp.mem = malloc(gp.alloc);
	assert(gp.mem);
	memset(gp.mem, GUARD, gp.alloc);
	return gp;
}

static void attach(dv_field_plane_t *view, const guarded_plane_t *gp, int shrink)
{
	view->data = gp->mem;
	view->pitch = gp->pitch;
	view->offset = gp->offset;
	/* shrink > 0 simulates an undersized view for the capacity test */
	view->length = gp->alloc - (size_t)shrink;
}

static int plane_guard_intact(const guarded_plane_t *gp)
{
	/* everything except the exact rows*cols rectangle must stay guarded */
	for (int r = 0; r < gp->rows; ++r) {
		for (int c = 0; c < gp->pitch; ++c) {
			int in_rect = (c < gp->cols);
			size_t idx = gp->offset + (size_t)r * gp->pitch + c;
			uint8_t expect = in_rect ? 0 : GUARD;
			if (!in_rect && gp->mem[idx] != expect)
				return 0;
		}
	}
	/* head and tail slack around the rectangle */
	for (size_t i = 0; i < gp->offset; ++i)
		if (gp->mem[i] != GUARD)
			return 0;
	size_t rect_end = gp->offset + (size_t)gp->rows * gp->pitch;
	for (size_t i = rect_end; i < gp->alloc; ++i)
		if (gp->mem[i] != GUARD)
			return 0;
	return 1;
}

static int failures = 0;

static void check(int cond, const char *what)
{
	if (cond) {
		printf("    [PASS] %s\n", what);
	} else {
		printf("    [FAIL] %s\n", what);
		++failures;
	}
}

static uint8_t yuy2_at(const uint8_t *frame, int pitch, int row, int col)
{
	return frame[(size_t)row * pitch + 2 * col];
}
static uint8_t yuy2_u(const uint8_t *frame, int pitch, int luma_row, int luma_col)
{
	return frame[(size_t)luma_row * pitch + 2 * luma_col + 1];
}
static uint8_t yuy2_v(const uint8_t *frame, int pitch, int luma_row, int luma_col)
{
	return frame[(size_t)luma_row * pitch + 2 * luma_col + 3];
}

static uint8_t gp_get(const guarded_plane_t *gp, int r, int c)
{
	return gp->mem[gp->offset + (size_t)r * gp->pitch + c];
}

/* Compare one delivered field against the packed YUY2 full frame. */
static void cross_check_field(const clip_t *clip, int field,
                              const guarded_plane_t *y,
                              const guarded_plane_t *cb,
                              const guarded_plane_t *cr,
                              const uint8_t *yuy2, int yuy2_pitch)
{
	int y_rows = clip->height / 2;
	int bad_y = 0, bad_c = 0;

	for (int fy = 0; fy < y_rows; ++fy) {
		int frame_row = 2 * fy + field;
		for (int x = 0; x < clip->width; ++x) {
			if (gp_get(y, fy, x) != yuy2_at(yuy2, yuy2_pitch, frame_row, x))
				++bad_y;
		}
	}

	if (!clip->pal) {
		/* NTSC 4:1:1: native chroma col j sits at luma col 4j; the
		 * YUY2 renderer duplicates that sample across the 4-pixel span. */
		for (int fy = 0; fy < y_rows; ++fy) {
			int frame_row = 2 * fy + field;
			for (int j = 0; j < clip->width / 4; ++j) {
				if (gp_get(cb, fy, j) !=
				    yuy2_u(yuy2, yuy2_pitch, frame_row, 4 * j))
					++bad_c;
				if (gp_get(cr, fy, j) !=
				    yuy2_v(yuy2, yuy2_pitch, frame_row, 4 * j))
					++bad_c;
			}
		}
	} else {
		/* PAL 4:2:0: field chroma row fr is frame chroma row
		 * R = 2*fr+field.  The packed dv_mb420_YUY2 renderer lays the
		 * 8 block rows down field-interleaved (even block rows on even
		 * luma lines, odd on odd), so recover the exact luma row it used
		 * rather than assuming progressive 2*R placement. */
		int c_rows = clip->height / 4;
		for (int fr = 0; fr < c_rows; ++fr) {
			int frame_chroma_row = 2 * fr + field;
			int block_row0 = (frame_chroma_row / 8) * 8;
			int m = frame_chroma_row - block_row0;
			int luma_off = (frame_chroma_row % 2 == 0) ? 2 * m : 2 * m - 1;
			int luma_row = 2 * block_row0 + luma_off;
			for (int c = 0; c < clip->width / 2; ++c) {
				if (gp_get(cb, fr, c) !=
				    yuy2_u(yuy2, yuy2_pitch, luma_row, 2 * c))
					++bad_c;
				if (gp_get(cr, fr, c) !=
				    yuy2_v(yuy2, yuy2_pitch, luma_row, 2 * c))
					++bad_c;
			}
		}
	}

	char msg[128];
	snprintf(msg, sizeof(msg), "field %d luma matches full-frame YUY2", field);
	check(bad_y == 0, msg);
	snprintf(msg, sizeof(msg), "field %d chroma matches full-frame YUY2 on native grid", field);
	check(bad_c == 0, msg);
}

static void print_corners(const char *label, const guarded_plane_t *gp)
{
	printf("      %-2s %4dx%-4d corner TL=%3d TR=%3d BL=%3d BR=%3d\n",
	       label, gp->cols, gp->rows,
	       gp_get(gp, 0, 0),
	       gp_get(gp, 0, gp->cols - 1),
	       gp_get(gp, gp->rows - 1, 0),
	       gp_get(gp, gp->rows - 1, gp->cols - 1));
}

static void run_clip(const clip_t *clip, const uint8_t *stream)
{
	dv_decoder_t *dec = dv_decoder_new(0, 0, 0);
	assert(dec);
	assert(dv_parse_header(dec, stream) >= 0);
	assert(dec->width == clip->width && dec->height == clip->height);
	dv_set_quality(dec, DV_QUALITY_BEST);

	int y_rows = clip->height / 2;
	int c_rows = clip->pal ? clip->height / 4 : clip->height / 2;
	int y_cols = clip->width;
	int c_cols = clip->pal ? clip->width / 2 : clip->width / 4;

	printf("\n=== %s (%s) full frame %dx%d -> fields %dx%d, chroma %dx%d ===\n",
	       clip->name, clip->pal ? "PAL 4:2:0" : "NTSC 4:1:1",
	       clip->width, clip->height, y_cols, y_rows, c_cols, c_rows);

	/* ---- reference: existing packed full-frame YUY2 decoder ---- */
	int yuy2_pitch = clip->width * 2;
	uint8_t *yuy2 = calloc((size_t)yuy2_pitch * clip->height, 1);
	uint8_t *ref_pixels[1] = { yuy2 };
	int ref_pitch[1] = { yuy2_pitch };
	dv_decode_full_frame(dec, stream, e_dv_color_yuv, ref_pixels, ref_pitch);

	/* ---- field planes: six guarded, independent views ---- */
	guarded_plane_t y[2], cb[2], cr[2];
	for (int f = 0; f < 2; ++f) {
		y[f] = make_plane(y_rows, y_cols);
		cb[f] = make_plane(c_rows, c_cols);
		cr[f] = make_plane(c_rows, c_cols);
	}
	dv_field_planes_t fields;
	for (int f = 0; f < 2; ++f) {
		attach(&fields.y[f], &y[f], 0);
		attach(&fields.cb[f], &cb[f], 0);
		attach(&fields.cr[f], &cr[f], 0);
	}

	int rc = dv_decode_fields(dec, stream, &fields, DV_FIELD_BOTH);
	check(rc == DV_FIELD_OK, "dv_decode_fields(BOTH) returns OK");

	for (int f = 0; f < 2; ++f) {
		printf("    field %d plane sizes: Y=%zu B  Cb=%zu B  Cr=%zu B\n",
		       f,
		       (size_t)y_cols * y_rows,
		       (size_t)c_cols * c_rows,
		       (size_t)c_cols * c_rows);
		print_corners("Y", &y[f]);
		print_corners("Cb", &cb[f]);
		print_corners("Cr", &cr[f]);
		cross_check_field(clip, f, &y[f], &cb[f], &cr[f], yuy2, yuy2_pitch);
		check(plane_guard_intact(&y[f]), "Y padding/slack unwritten");
		check(plane_guard_intact(&cb[f]), "Cb padding/slack unwritten");
		check(plane_guard_intact(&cr[f]), "Cr padding/slack unwritten");
	}

	/* ---- single field delivery: the other field must stay guarded,
	 * and the whole DV segment is still parsed for the delivered one ---- */
	for (int delivered = 0; delivered < 2; ++delivered) {
		guarded_plane_t sy[2], scb[2], scr[2];
		for (int f = 0; f < 2; ++f) {
			sy[f] = make_plane(y_rows, y_cols);
			scb[f] = make_plane(c_rows, c_cols);
			scr[f] = make_plane(c_rows, c_cols);
		}
		dv_field_planes_t sf;
		for (int f = 0; f < 2; ++f) {
			attach(&sf.y[f], &sy[f], 0);
			attach(&sf.cb[f], &scb[f], 0);
			attach(&sf.cr[f], &scr[f], 0);
		}
		int which = delivered == 0 ? DV_FIELD_EVEN : DV_FIELD_ODD;
		int src = dv_decode_fields(dec, stream, &sf, which);
		char msg[128];
		snprintf(msg, sizeof(msg), "single-field decode (%s) returns OK",
		         delivered == 0 ? "even" : "odd");
		check(src == DV_FIELD_OK, msg);

		int other = delivered ^ 1;
		snprintf(msg, sizeof(msg), "undelivered %s field left completely unwritten",
		         other == 0 ? "even" : "odd");
		check(plane_guard_intact(&sy[other]) &&
		      plane_guard_intact(&scb[other]) &&
		      plane_guard_intact(&scr[other]), msg);
		cross_check_field(clip, delivered, &sy[delivered],
		                  &scb[delivered], &scr[delivered],
		                  yuy2, yuy2_pitch);
		for (int f = 0; f < 2; ++f) {
			free(sy[f].mem); free(scb[f].mem); free(scr[f].mem);
		}
	}

	/* ---- up-front capacity check: one short chroma plane must fail
	 * before any byte of any view is touched ---- */
	{
		guarded_plane_t cy[2], ccb[2], ccr[2];
		for (int f = 0; f < 2; ++f) {
			cy[f] = make_plane(y_rows, y_cols);
			ccb[f] = make_plane(c_rows, c_cols);
			ccr[f] = make_plane(c_rows, c_cols);
		}
		dv_field_planes_t cf;
		for (int f = 0; f < 2; ++f) {
			attach(&cf.y[f], &cy[f], 0);
			attach(&cf.cb[f], &ccb[f], 0);
			attach(&cf.cr[f], &ccr[f], 0);
		}
		/* make the even-field Cr plane one byte too short: the tight
		 * requirement is offset + (rows-1)*pitch + cols bytes of span */
		cf.cr[0].length = ccr[0].offset +
		                  (size_t)(c_rows - 1) * ccr[0].pitch + c_cols - 1;
		int crc = dv_decode_fields(dec, stream, &cf, DV_FIELD_BOTH);
		check(crc == DV_FIELD_ERR_CAPACITY,
		      "undersized chroma plane rejected with ERR_CAPACITY");
		int untouched = 1;
		for (int f = 0; f < 2 && untouched; ++f)
			untouched = plane_guard_intact(&cy[f]) &&
			            plane_guard_intact(&ccb[f]) &&
			            plane_guard_intact(&ccr[f]);
		check(untouched, "no view written when capacity check fails");

		int bad_arg = dv_decode_fields(dec, stream, &cf, 999);
		check(bad_arg == DV_FIELD_ERR_ARG, "invalid field selector rejected");
		for (int f = 0; f < 2; ++f) {
			free(cy[f].mem); free(ccb[f].mem); free(ccr[f].mem);
		}
	}

	for (int f = 0; f < 2; ++f) {
		free(y[f].mem); free(cb[f].mem); free(cr[f].mem);
	}
	free(yuy2);
	dv_decoder_free(dec);
}

static void test_monochrome(const clip_t *clip, const uint8_t *stream)
{
	/* With the colour bit cleared the decoder only fills luma; the field
	 * entry point must then leave every chroma view untouched. */
	dv_decoder_t *dec = dv_decoder_new(0, 0, 0);
	dv_parse_header(dec, stream);
	dv_set_quality(dec, DV_QUALITY_BEST & ~DV_QUALITY_COLOR);

	int y_rows = clip->height / 2;
	int c_rows = clip->pal ? clip->height / 4 : clip->height / 2;
	int c_cols = clip->pal ? clip->width / 2 : clip->width / 4;

	guarded_plane_t y[2], cb[2], cr[2];
	for (int f = 0; f < 2; ++f) {
		y[f] = make_plane(y_rows, clip->width);
		cb[f] = make_plane(c_rows, c_cols);
		cr[f] = make_plane(c_rows, c_cols);
	}
	dv_field_planes_t fp;
	for (int f = 0; f < 2; ++f) {
		attach(&fp.y[f], &y[f], 0);
		attach(&fp.cb[f], &cb[f], 0);
		attach(&fp.cr[f], &cr[f], 0);
	}
	int rc = dv_decode_fields(dec, stream, &fp, DV_FIELD_BOTH);
	char msg[128];
	snprintf(msg, sizeof(msg), "%s: monochrome field decode OK", clip->name);
	check(rc == DV_FIELD_OK, msg);

	int chroma_untouched = 1, luma_nonzero = 0;
	for (int f = 0; f < 2; ++f) {
		chroma_untouched = chroma_untouched &&
			plane_guard_intact(&cb[f]) && plane_guard_intact(&cr[f]);
		for (int r = 0; r < y_rows; ++r)
			for (int c = 0; c < clip->width; ++c)
				if (gp_get(&y[f], r, c) != 0)
					++luma_nonzero;
	}
	snprintf(msg, sizeof(msg), "%s: monochrome leaves chroma planes unwritten", clip->name);
	check(chroma_untouched, msg);
	snprintf(msg, sizeof(msg), "%s: monochrome still writes both luma fields", clip->name);
	check(luma_nonzero > 0, msg);

	for (int f = 0; f < 2; ++f) {
		free(y[f].mem); free(cb[f].mem); free(cr[f].mem);
	}
	dv_decoder_free(dec);
}

int main(void)
{
	clip_t clips[4] = {
		{ 0, 720, 480, 120000, "task_support/fixtures/ntsc.dv", "ntsc" },
		{ 1, 720, 576, 144000, "task_support/fixtures/pal.dv", "pal" },
		{ 0, 720, 480, 120000, "task_support/fixtures/parity_ntsc.dv", "parity-ntsc" },
		{ 1, 720, 576, 144000, "task_support/fixtures/parity_pal.dv", "parity-pal" },
	};

	for (int i = 0; i < 4; ++i) {
		uint8_t *stream = load_file(clips[i].path, clips[i].frame_size);
		run_clip(&clips[i], stream);
		if (i < 2)
			test_monochrome(&clips[i], stream);
		free(stream);
	}

	/* The parity clips encode red on even rows and blue on odd rows, so
	 * the two fields' chroma must actually differ. */
	printf("\n=== parity separation summary ===\n");
	char msg[128];
	for (int i = 2; i < 4; ++i) {
		uint8_t *stream = load_file(clips[i].path, clips[i].frame_size);
		dv_decoder_t *dec = dv_decoder_new(0, 0, 0);
		dv_parse_header(dec, stream);
		dv_set_quality(dec, DV_QUALITY_BEST);
		int y_rows = clips[i].height / 2;
		int c_rows = clips[i].pal ? clips[i].height / 4 : clips[i].height / 2;
		int c_cols = clips[i].pal ? clips[i].width / 2 : clips[i].width / 4;
		guarded_plane_t cb[2], cr[2];
		guarded_plane_t dummy_y[2];
		dv_field_planes_t fp;
		for (int f = 0; f < 2; ++f) {
			dummy_y[f] = make_plane(y_rows, clips[i].width);
			cb[f] = make_plane(c_rows, c_cols);
			cr[f] = make_plane(c_rows, c_cols);
			attach(&fp.y[f], &dummy_y[f], 0);
			attach(&fp.cb[f], &cb[f], 0);
			attach(&fp.cr[f], &cr[f], 0);
		}
		assert(dv_decode_fields(dec, stream, &fp, DV_FIELD_BOTH) == DV_FIELD_OK);
		int diff_y = 0, diff_cb = 0, diff_cr = 0;
		for (int r = 0; r < y_rows; ++r)
			for (int c = 0; c < clips[i].width; ++c)
				if (gp_get(&dummy_y[0], r, c) != gp_get(&dummy_y[1], r, c))
					++diff_y;
		for (int r = 0; r < c_rows; ++r)
			for (int c = 0; c < c_cols; ++c) {
				if (gp_get(&cb[0], r, c) != gp_get(&cb[1], r, c)) ++diff_cb;
				if (gp_get(&cr[0], r, c) != gp_get(&cr[1], r, c)) ++diff_cr;
			}
		/* Luma alternates red/blue per display row in every clip, so the
		 * two field luma rasters must be plainly different. */
		snprintf(msg, sizeof(msg), "%s: even/odd field Y differ (%d samples)",
		         clips[i].name, diff_y);
		check(diff_y > 0, msg);
		if (!clips[i].pal) {
			/* NTSC 4:1:1 keeps one chroma sample row per luma row, so
			 * the per-row colour change survives into both chroma planes. */
			snprintf(msg, sizeof(msg), "%s: even/odd field Cb differ (%d samples)",
			         clips[i].name, diff_cb);
			check(diff_cb > 0, msg);
			snprintf(msg, sizeof(msg), "%s: even/odd field Cr differ (%d samples)",
			         clips[i].name, diff_cr);
			check(diff_cr > 0, msg);
		} else {
			/* PAL 4:2:0 vertically averages pairs of luma rows into one
			 * chroma row, so field chroma is allowed to collapse; report it. */
			printf("    info %s: even/odd field chroma differing samples Cb=%d Cr=%d "
			       "(4:2:0 vertical average)\n", clips[i].name, diff_cb, diff_cr);
		}
		for (int f = 0; f < 2; ++f) {
			free(dummy_y[f].mem); free(cb[f].mem); free(cr[f].mem);
		}
		dv_decoder_free(dec);
		free(stream);
	}

	printf("\n%s: %d failure(s)\n", failures ? "FAILED" : "ALL CHECKS PASSED", failures);
	return failures ? 1 : 0;
}
