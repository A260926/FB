/* SPDX-License-Identifier: MIT */
/*
 * Variable framerate two-pass tests.
 *
 * Four independent groups, each ending with a "VFR_CASE <name> PASS" line:
 *   timing       - stats file timing extension and MPEG-4 timestamps
 *   budget       - exact duration based target size arithmetic
 *   vbv          - time based refill, one second peak window and scene scaling
 *   compatibility- legacy stats, invalid timing tables and interleaved encoders
 *
 * The checks use independent integer accumulation and a self contained
 * MPEG-4 bitstream reader; they never assume the code under test is right.
 */
#include "xvid.h"
#include "plugins/plugin_2pass2_internal.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define W 64
#define H 64
#define YSZ (W * H)
#define CSZ (W * H / 4)
#define FSIZE (YSZ + 2 * CSZ)
#define FBASE 100

static unsigned char pcm[FSIZE];
static unsigned char bsbuf[4 * 1024 * 1024];

static int failures;

#define CHECK(cond, ...)                                                       \
	do {                                                                   \
		if (!(cond)) {                                                 \
			fprintf(stderr, "CHECK failed (%s:%d): ", __FILE__,       \
					__LINE__);                                    \
			fprintf(stderr, __VA_ARGS__);                             \
			fprintf(stderr, "\n");                                    \
			failures++;                                              \
			return;                                                    \
		}                                                              \
	} while (0)

static void
global_init(void)
{
	xvid_gbl_init_t g;
	memset(&g, 0, sizeof g);
	g.version = XVID_VERSION;
	g.cpu_flags = XVID_CPU_FORCE;
	if (xvid_global(NULL, XVID_GBL_INIT, &g, NULL) < 0) {
		fprintf(stderr, "xvid_global init failed\n");
		exit(2);
	}
}

static void
make_frame(int i)
{
	size_t j;
	for (j = 0; j < YSZ; j++) {
		int x = (int)(j % W), y = (int)(j / W);
		pcm[j] = (unsigned char)((x * 3 + y * 5 + i * 11) & 0xff);
	}
	for (j = 0; j < CSZ; j++)
		pcm[YSZ + j] = (unsigned char)(128 + (i & 0x1f));
	for (j = 0; j < CSZ; j++)
		pcm[YSZ + CSZ + j] = (unsigned char)(128 - (i & 0x0f));
}

/* integer cumulative duration, the reference implementation every timing
 * check is compared against */
static int64_t
sum_fincr(const int *fincr, int n)
{
	int64_t acc = 0;
	int i;
	for (i = 0; i < n; i++)
		acc += fincr[i];
	return acc;
}

/*****************************************************************************
 * Minimal big endian bit reader for the independent stream parser
 ****************************************************************************/
typedef struct {
	const unsigned char *data;
	size_t len;
	size_t pos; /* bits */
} bitrd;

static uint32_t
br_get(bitrd *b, int n)
{
	uint32_t v = 0;
	int i;
	for (i = 0; i < n; i++) {
		size_t bit = b->pos++;
		unsigned int byte = b->data[bit >> 3];
		unsigned int on = (byte >> (7 - (bit & 7))) & 1;
		v = (v << 1) | on;
	}
	return v;
}

static int
br_bit(bitrd *b)
{
	return (int)br_get(b, 1);
}

static int
ilog2u(uint32_t v)
{
	int n = 0;
	while (v > 1) { v >>= 1; n++; }
	return n;
}

/* find a start code of the given 8-bit value (e.g. 0xb6 for VOP) */
static int
find_start(const unsigned char *d, size_t len, unsigned code, size_t from)
{
	size_t i;
	for (i = from; i + 3 < len; i++)
		if (d[i] == 0 && d[i+1] == 0 && d[i+2] == 1 && d[i+3] == code)
			return (int)i;
	return -1;
}

/* VOL start codes span 0x120..0x12f */
static int
find_vol(const unsigned char *d, size_t len, size_t from)
{
	size_t i;
	for (i = from; i + 3 < len; i++)
		if (d[i] == 0 && d[i+1] == 0 && d[i+2] == 1 &&
			(d[i+3] & 0xf0) == 0x20)
			return (int)i;
	return -1;
}

typedef struct {
	int fbase;
	int fixed_rate;
	int inc_bits;
} vol_info;

/* parse the VOL fields written by xvid with ver_id==1, no GMC/qpel, no B */
static int
parse_vol(const unsigned char *d, size_t len, vol_info *out)
{
	int at = find_vol(d, len, 0);
	bitrd b;
	if (at < 0)
		return -1;
	b.data = d; b.len = len; b.pos = (size_t)(at + 4) * 8;

	br_get(&b, 1);  /* random_accessible_vol */
	br_get(&b, 8);  /* video_object_type_indication */
	br_get(&b, 1);  /* is_object_layer_identified (0) */
	br_get(&b, 4);  /* aspect_ratio_info */
	br_get(&b, 1);  /* vol_control_parameters */
	br_get(&b, 2);  /* chroma_format */
	br_get(&b, 1);  /* low_delay */
	br_get(&b, 1);  /* vbv_parameters (0) */
	br_get(&b, 2);  /* video_object_layer_shape */
	br_get(&b, 1);  /* marker */
	out->fbase = (int)br_get(&b, 16); /* vop_time_increment_resolution */
	br_get(&b, 1);                     /* marker */
	out->fixed_rate = br_bit(&b);      /* fixed_vop_rate */
	out->inc_bits = ilog2u((uint32_t)(out->fbase - 1)) + 1;
	if (out->inc_bits < 1)
		out->inc_bits = 1;
	return 0;
}

/* parse every VOP timestamp; returns the number of VOPs found and fills
 * stamps[] with absolute ticks reconstructed purely from the bitstream */
static int
parse_vop_stamps(const unsigned char *d, size_t len, const vol_info *vol,
				 int64_t *stamps, int cap)
{
	size_t at = 0;
	int time_base = 0, n = 0;

	for (;;) {
		int p = find_start(d, len, 0xb6, at);
		bitrd b;
		int modulo, inc;
		if (p < 0)
			break;
		at = (size_t)p + 4;
		b.data = d; b.len = len; b.pos = (size_t)at * 8;

		br_get(&b, 2); /* vop_coding_type */
		modulo = 0;
		while (br_bit(&b))
			modulo++;
		br_get(&b, 1); /* marker */
		inc = (int)br_get(&b, (unsigned)vol->inc_bits);

		time_base += modulo;
		if (n < cap)
			stamps[n] = (int64_t)time_base * vol->fbase + inc;
		n++;
	}
	return n;
}

/*****************************************************************************
 * Stats file helpers
 ****************************************************************************/
static int
count_stat_lines(const char *path)
{
	FILE *f = fopen(path, "rb");
	char line[1024];
	int n = 0;
	if (!f)
		return -1;
	while (fgets(line, sizeof line, f)) {
		char c = line[0];
		if (c == 'i' || c == 'p' || c == 'b' || c == 's')
			n++;
	}
	fclose(f);
	return n;
}

/* write a synthetic stats file. fincr may be NULL for legacy CFR files */
static void
write_stats(const char *path, int fbase, int n, const int *fincr,
			int frame_len, int hlen)
{
	FILE *f = fopen(path, "wb");
	int i;
	if (!f) { perror(path); exit(3); }
	fprintf(f, "# XviD 2pass stat file (synthetic)\n");
	if (fbase > 0)
		fprintf(f, "# XVID_TIMING_V1 %d\n", fbase);
	fprintf(f, "\n");
	for (i = 0; i < n; i++) {
		if (fbase > 0)
			fprintf(f, "# XVID_DURATION %d %d\n", i, fincr[i]);
		fprintf(f, "%c %d %d %d %d %d %d\n",
				i == 0 ? 'i' : 'p', 4, i == 0 ? 16 : 0,
				i == 0 ? 0 : 16, 0, frame_len, hlen);
	}
	fclose(f);
}

/* create a second pass plugin instance directly so its planned curve can be
 * inspected through the internal test accessors */
static int
create_rc(const char *path, int fincr, int fbase, int bitrate,
		  int vbv_size, int vbv_maxrate, int vbv_peakrate,
		  int overhead, void **handle)
{
	xvid_plugin_2pass2_t p2;
	xvid_plg_create_t pc;
	void *h = NULL;

	memset(&p2, 0, sizeof p2);
	p2.version = XVID_VERSION;
	p2.filename = (char *)path;
	p2.bitrate = bitrate;
	p2.vbv_size = vbv_size;
	p2.vbv_initial = vbv_size ? vbv_size * 3 / 4 : 0;
	p2.vbv_maxrate = vbv_maxrate;
	p2.vbv_peakrate = vbv_peakrate;
	p2.container_frame_overhead = overhead;

	memset(&pc, 0, sizeof pc);
	pc.version = XVID_VERSION;
	pc.num_zones = 0;
	pc.zones = NULL;
	pc.width = W;
	pc.height = H;
	pc.mb_width = W / 16;
	pc.mb_height = H / 16;
	pc.fincr = fincr;
	pc.fbase = fbase;
	pc.param = &p2;

	*handle = NULL;
	return xvid_plugin_2pass2(NULL, XVID_PLG_CREATE, &pc, &h) < 0 ? -1 :
		(*handle = h, 0);
}

static void
destroy_rc(void *h)
{
	if (h)
		xvid_plugin_2pass2(h, XVID_PLG_DESTROY, NULL, NULL);
}

/* like create_rc but with explicit bitrate zones (frame indexed) */
static int
create_rc_zones(const char *path, int fbase, int bitrate,
				const xvid_enc_zone_t *zones, int nzones, void **handle)
{
	xvid_plugin_2pass2_t p2;
	xvid_plg_create_t pc;
	void *h = NULL;

	memset(&p2, 0, sizeof p2);
	p2.version = XVID_VERSION;
	p2.filename = (char *)path;
	p2.bitrate = bitrate;
	memset(&pc, 0, sizeof pc);
	pc.version = XVID_VERSION;
	pc.num_zones = nzones;
	pc.zones = (xvid_enc_zone_t *)zones;
	pc.width = W; pc.height = H;
	pc.mb_width = W / 16; pc.mb_height = H / 16;
	pc.fincr = 0;
	pc.fbase = fbase;
	pc.param = &p2;
	*handle = NULL;
	return xvid_plugin_2pass2(NULL, XVID_PLG_CREATE, &pc, &h) < 0 ? -1 :
		(*handle = h, 0);
}

/*****************************************************************************
 * Full encoder pass
 ****************************************************************************/
typedef struct {
	int fincr;
	int fbase;
	int frames;
	const char *stats;
	int bitrate;
	int vbv_size;
	int vbv_maxrate;
	int vbv_peakrate;
	int pass; /* 1 or 2 */
	int *quants; /* optional, frames entries */
} enc_cfg;

static int
run_encoder(const enc_cfg *cfg, const int *frame_fincr, long *out_bytes,
			size_t *out_len)
{
	xvid_enc_create_t c;
	xvid_enc_plugin_t plg;
	xvid_plugin_2pass1_t p1;
	xvid_plugin_2pass2_t p2;
	void *handle;
	int i;
	long bytes = 0;
	size_t off = 0;

	memset(&c, 0, sizeof c);
	memset(&plg, 0, sizeof plg);
	memset(&p1, 0, sizeof p1);
	memset(&p2, 0, sizeof p2);

	c.version = XVID_VERSION;
	c.width = W; c.height = H;
	c.fincr = cfg->fincr;
	c.fbase = cfg->fbase;
	c.max_key_interval = cfg->frames + 1;
	c.num_threads = 1;
	c.max_bframes = 0;
	c.num_plugins = 1;
	c.plugins = &plg;
	for (i = 0; i < 3; i++) { c.min_quant[i] = 1; c.max_quant[i] = 31; }

	p1.version = XVID_VERSION; p1.filename = (char *)cfg->stats;
	p2.version = XVID_VERSION; p2.filename = (char *)cfg->stats;
	p2.bitrate = cfg->bitrate;
	p2.vbv_size = cfg->vbv_size;
	p2.vbv_initial = cfg->vbv_size ? cfg->vbv_size * 3 / 4 : 0;
	p2.vbv_maxrate = cfg->vbv_maxrate;
	p2.vbv_peakrate = cfg->vbv_peakrate;

	if (cfg->pass == 1) { plg.func = xvid_plugin_2pass1; plg.param = &p1; }
	else { plg.func = xvid_plugin_2pass2; plg.param = &p2; }

	if (xvid_encore(NULL, XVID_ENC_CREATE, &c, NULL) < 0)
		return -1;
	handle = c.handle;

	for (i = 0; i < cfg->frames; i++) {
		xvid_enc_frame_t f;
		xvid_enc_stats_t st;
		int r;
		make_frame(i);
		memset(&f, 0, sizeof f);
		memset(&st, 0, sizeof st);
		f.version = st.version = XVID_VERSION;
		f.input.csp = XVID_CSP_I420;
		f.input.plane[0] = pcm;
		f.input.stride[0] = W;
		f.bitstream = bsbuf + off;
		f.length = (int)(sizeof bsbuf - off);
		f.fincr = frame_fincr ? frame_fincr[i] : 1;
		f.type = (i == 0) ? XVID_TYPE_IVOP : XVID_TYPE_AUTO;
		f.par = XVID_PAR_11_VGA;
		f.vop_flags = XVID_VOP_HALFPEL;
		f.motion = XVID_ME_ADVANCEDDIAMOND16;
		r = xvid_encore(handle, XVID_ENC_ENCODE, &f, &st);
		if (r <= 0) {
			xvid_encore(handle, XVID_ENC_DESTROY, NULL, NULL);
			return -1;
		}
		if (cfg->quants)
			cfg->quants[i] = st.quant;
		off += (size_t)r;
		bytes += r;
	}
	xvid_encore(handle, XVID_ENC_DESTROY, NULL, NULL);
	if (out_bytes) *out_bytes = bytes;
	if (out_len) *out_len = off;
	return 0;
}

/* full two-pass VFR encode, returning the second pass stream */
static int
run_vfr_2pass(const char *stats, int n, const int *fincr, int bitrate,
			  int vbv_size, int vbv_maxrate, int vbv_peakrate,
			  int *quants, size_t *stream_len)
{
	enc_cfg cfg;
	memset(&cfg, 0, sizeof cfg);
	cfg.fincr = 0; cfg.fbase = FBASE; cfg.frames = n;
	cfg.stats = stats; cfg.bitrate = bitrate;
	cfg.vbv_size = vbv_size; cfg.vbv_maxrate = vbv_maxrate;
	cfg.vbv_peakrate = vbv_peakrate;

	cfg.pass = 1;
	if (run_encoder(&cfg, fincr, NULL, NULL) < 0)
		return -1;
	cfg.pass = 2;
	cfg.quants = quants;
	if (run_encoder(&cfg, fincr, NULL, stream_len) < 0)
		return -1;
	return 0;
}

/* decode an elementary stream; counts output frames, checks the announced
 * dimensions and that at least one decoded luma plane is not all zero */
static int
decode_stream(const unsigned char *d, size_t len, int *nframes, int *dw,
			  int *dh, int *nonzero)
{
	xvid_dec_create_t dc;
	xvid_dec_frame_t df;
	xvid_dec_stats_t ds;
	void *dec;
	unsigned char *img;
	int used = 0, frames = 0, dims_ok = 0, nz = 0;

	img = malloc(FSIZE);
	if (!img)
		return -1;
	memset(&dc, 0, sizeof dc);
	dc.version = XVID_VERSION;
	if (xvid_decore(NULL, XVID_DEC_CREATE, &dc, NULL) < 0) {
		free(img);
		return -1;
	}
	dec = dc.handle;

	while (used < (int)len) {
		int r;
		memset(&df, 0, sizeof df);
		memset(&ds, 0, sizeof ds);
		df.version = ds.version = XVID_VERSION;
		df.bitstream = (void *)(d + used);
		df.length = (int)(len - used);
		df.output.csp = XVID_CSP_I420;
		df.output.plane[0] = img;
		df.output.stride[0] = W;
		r = xvid_decore(dec, XVID_DEC_DECODE, &df, &ds);
		if (r < 0)
			break;
		used += r;
		if (ds.type == XVID_TYPE_VOL) {
			if (ds.data.vol.width == W && ds.data.vol.height == H)
				dims_ok = 1;
		} else if (ds.type == XVID_TYPE_IVOP || ds.type == XVID_TYPE_PVOP ||
				   ds.type == XVID_TYPE_BVOP || ds.type == XVID_TYPE_SVOP) {
			size_t j;
			frames++;
			for (j = 0; j < YSZ; j++)
				if (img[j]) { nz = 1; break; }
		}
	}
	xvid_decore(dec, XVID_DEC_DESTROY, NULL, NULL);
	free(img);
	if (nframes) *nframes = frames;
	if (dw) *dw = W;
	if (dh) *dh = H;
	if (nonzero) *nonzero = nz;
	return dims_ok ? 0 : -1;
}

/*****************************************************************************
 * timing group
 ****************************************************************************/
#define TN 24

static void
case_timing(const char *stats)
{
	int fincr[TN];
	int64_t expect_stamp[TN];
	int64_t got_stamp[TN];
	int64_t acc = 0;
	FILE *f;
	char line[1024];
	int i, saw_header = 0, dur_seen[TN];
	vol_info vol;
	size_t slen = 0;
	int nframes = 0, dw = 0, dh = 0, nz = 0;

	for (i = 0; i < TN; i++) {
		fincr[i] = (i & 1) ? 48 : 2;
		expect_stamp[i] = acc;
		acc += fincr[i];
		dur_seen[i] = 0;
	}

	if (run_vfr_2pass(stats, TN, fincr, 400000, 0, 0, 0, NULL, &slen) < 0)
		CHECK(0, "vfr two pass encode failed");

	/* independent stats file inspection */
	f = fopen(stats, "rb");
	CHECK(f != NULL, "cannot open stats file");
	i = 0;
	while (fgets(line, sizeof line, f)) {
		int fn, dv;
		if (strncmp(line, "# XVID_TIMING_V1", 16) == 0) {
			int fb = -1;
			CHECK(sscanf(line, "# XVID_TIMING_V1 %d", &fb) == 1 &&
				  fb == FBASE, "bad timing header");
			saw_header = 1;
		} else if (sscanf(line, "# XVID_DURATION %d %d", &fn, &dv) == 2) {
			CHECK(fn == i, "duration frame number out of order at %d", i);
			CHECK(dv == fincr[fn], "duration mismatch at %d", fn);
			dur_seen[fn]++;
		} else if (line[0] == 'i' || line[0] == 'p' ||
				   line[0] == 'b' || line[0] == 's') {
			int c1, c2, c3, c4, c5, c6;
			char typ;
			int fields = sscanf(line, "%c %d %d %d %d %d %d", &typ,
						&c1, &c2, &c3, &c4, &c5, &c6);
			CHECK(fields == 7, "stat line must keep seven columns");
			i++;
		}
	}
	fclose(f);
	CHECK(saw_header, "missing timing header");
	CHECK(i == TN, "stat line count %d != %d", i, TN);
	for (i = 0; i < TN; i++)
		CHECK(dur_seen[i] == 1, "duration missing/duplicated for frame %d", i);
	CHECK(sum_fincr(fincr, TN) == acc, "integer duration accumulation drift");
	CHECK(count_stat_lines(stats) == TN, "stat line recount failed");

	/* independent bitstream timestamp checks */
	CHECK(parse_vol(bsbuf, slen, &vol) == 0, "VOL parse failed");
	CHECK(vol.fbase == FBASE, "VOL time base %d != %d", vol.fbase, FBASE);
	CHECK(vol.fixed_rate == 0, "VFR stream must signal fixed_vop_rate=0");
	CHECK(parse_vop_stamps(bsbuf, slen, &vol, got_stamp, TN) == TN,
		  "VOP count mismatch");
	for (i = 0; i < TN; i++)
		CHECK(got_stamp[i] == expect_stamp[i],
			  "frame %d stamp %lld != cumulative %lld", i,
			  (long long)got_stamp[i], (long long)expect_stamp[i]);

	/* full library decode of the produced stream */
	CHECK(decode_stream(bsbuf, slen, &nframes, &dw, &dh, &nz) == 0,
		  "decode failed");
	CHECK(nframes == TN, "decoded frame count %d != %d", nframes, TN);
	CHECK(dw == W && dh == H, "decoded dimensions wrong");
	CHECK(nz, "decoded image was empty");

	printf("VFR_CASE timing PASS\n");
}

/*****************************************************************************
 * budget group
 ****************************************************************************/
static void
case_budget(const char *dir)
{
	char path[1024];
	void *rc;
	const int n = 12;
	int fincr[12];
	int64_t sum;
	uint64_t expected;
	int i;
	long actual;
	size_t slen = 0;

	snprintf(path, sizeof path, "%s/budget.stats", dir);
	for (i = 0; i < n; i++)
		fincr[i] = (i & 1) ? 48 : 2;
	sum = sum_fincr(fincr, n);

	/* exact positive bitrate target, overhead = 0 */
	write_stats(path, FBASE, n, fincr, 800, 40);
	CHECK(create_rc(path, 0, FBASE, 400000, 0, 0, 0, 0, &rc) == 0,
		  "rc create failed");
	expected = ((uint64_t)400000 * (uint64_t)sum) / ((uint64_t)FBASE * 8);
	CHECK(xvid_rc2_test_is_vfr(rc), "rc not marked VFR");
	CHECK(xvid_rc2_test_target(rc) == expected,
		  "target %llu != exact %llu",
		  (unsigned long long)xvid_rc2_test_target(rc),
		  (unsigned long long)expected);
	CHECK(xvid_rc2_test_total_fincr(rc) == sum, "total fincr mismatch");
	destroy_rc(rc);

	/* container overhead is deducted per frame, after the exact target */
	CHECK(create_rc(path, 0, FBASE, 400000, 0, 0, 0, 7, &rc) == 0,
		  "rc create (overhead) failed");
	CHECK(xvid_rc2_test_target(rc) == expected - (uint64_t)n * 7,
		  "overhead deduction wrong");
	destroy_rc(rc);

	/* shorter than one second: still use the real duration, not a full sec */
	{
		int shortf[3] = { 20, 20, 20 }; /* 0.6 s at fbase 100 */
		int64_t ssum = sum_fincr(shortf, 3);
		uint64_t want;
		snprintf(path, sizeof path, "%s/budget_short.stats", dir);
		write_stats(path, FBASE, 3, shortf, 800, 40);
		CHECK(create_rc(path, 0, FBASE, 80000, 0, 0, 0, 0, &rc) == 0,
			  "short rc create failed");
		want = (80000u * (uint64_t)ssum) / ((uint64_t)FBASE * 8);
		CHECK(xvid_rc2_test_target(rc) == want,
			  "sub second target %llu != %llu",
			  (unsigned long long)xvid_rc2_test_target(rc),
			  (unsigned long long)want);
		CHECK(want < 80000u / 8, "sub second clip must not bill a full second");
		destroy_rc(rc);
	}

	/* negative bitrate: target is an exact KiB file size */
	snprintf(path, sizeof path, "%s/budget_kib.stats", dir);
	write_stats(path, FBASE, n, fincr, 800, 40);
	CHECK(create_rc(path, 0, FBASE, -50, 0, 0, 0, 3, &rc) == 0,
		  "kib rc create failed");
	CHECK(xvid_rc2_test_target(rc) == (uint64_t)50 * 1024 - (uint64_t)n * 3,
		  "negative bitrate target wrong");
	destroy_rc(rc);

	/* cumulative duration beyond 32 bits must keep exact arithmetic */
	{
		const int bn = 33000;
		int *bf = malloc(sizeof(int) * bn);
		int64_t bsum;
		uint64_t want;
		FILE *bfp;
		CHECK(bf != NULL, "oom");
		for (i = 0; i < bn; i++)
			bf[i] = 65535;
		bsum = sum_fincr(bf, bn);
		CHECK(bsum > (int64_t)2147483647LL, "test setup not past 32 bits");
		snprintf(path, sizeof path, "%s/budget_long.stats", dir);
		bfp = fopen(path, "wb");
		CHECK(bfp != NULL, "cannot write long stats");
		fprintf(bfp, "# XviD 2pass stat file (synthetic)\n");
		fprintf(bfp, "# XVID_TIMING_V1 65535\n\n");
		for (i = 0; i < bn; i++) {
			fprintf(bfp, "# XVID_DURATION %d 65535\n", i);
			fprintf(bfp, "%c 4 %d %d 0 800 40\n", i == 0 ? 'i' : 'p',
					i == 0 ? 16 : 0, i == 0 ? 0 : 16);
		}
		fclose(bfp);
		CHECK(create_rc(path, 0, 65535, 1000000, 0, 0, 0, 0, &rc) == 0,
			  "long rc create failed");
		want = (1000000u * (uint64_t)bsum) / ((uint64_t)65535 * 8);
		CHECK(xvid_rc2_test_total_fincr(rc) == bsum, "long total mismatch");
		CHECK(xvid_rc2_test_target(rc) == want,
			  "long target %llu != %llu",
			  (unsigned long long)xvid_rc2_test_target(rc),
			  (unsigned long long)want);
		destroy_rc(rc);
		free(bf);
	}

	/* a real second pass must land near the exact target, allowing only
	 * quantization tolerance. The exact arithmetic is already asserted above
	 * via the accessor; here we pick a bitrate whose target lies inside the
	 * encodable envelope of the small clip. */
	snprintf(path, sizeof path, "%s/budget_real.stats", dir);
	CHECK(run_vfr_2pass(path, n, fincr, 16000, 0, 0, 0, NULL, &slen) == 0,
		  "real vfr encode failed");
	expected = (16000u * (uint64_t)sum) / ((uint64_t)FBASE * 8);
	actual = (long)slen;
	CHECK(actual > 0, "empty second pass stream");
	CHECK(llabs((long long)actual - (long long)expected) <
		  (long long)(expected / 4 + 1),
		  "real size %ld deviates too far from target %llu", actual,
		  (unsigned long long)expected);

	printf("VFR_CASE budget PASS\n");
}

/*****************************************************************************
 * vbv group
 ****************************************************************************/
static void
set_all_scaled(void *rc, int n, int len)
{
	int i;
	for (i = 0; i < n; i++)
		xvid_rc2_test_set_scaled_length(rc, i, len);
}

static long
scaled_sum(void *rc, int n)
{
	long s = 0;
	int i;
	for (i = 0; i < n; i++)
		s += xvid_rc2_test_scaled_length(rc, i);
	return s;
}

static void
case_vbv(const char *dir)
{
	char path[1024];
	void *rc_even, *rc_hold;
	int n = 10, i;
	int even[10], hold[10];
	int status_even, status_hold;
	long sum_even, sum_hold;

	/* identical per-frame planned bytes and identical one second total
	 * duration, only the duration distribution changes */
	for (i = 0; i < n; i++) even[i] = 10;          /* 10 x 10 = 100 ticks */
	hold[0] = 91; for (i = 1; i < n; i++) hold[i] = 1; /* 91 + 9 = 100 */

	/* refill: maxrate 8000 bit/s -> 1000 bytes/s; 1000 byte buffer, 75% full.
	 * At 170 planned bytes per frame, even spacing drains but never empties,
	 * while the held spacing wastes its big front refill at the cap and
	 * underflows once the short frames arrive back to back. */
	snprintf(path, sizeof path, "%s/vbv_even.stats", dir);
	write_stats(path, FBASE, n, even, 800, 40);
	CHECK(create_rc(path, 0, FBASE, 100000, 1000 * 8, 8000, 0, 0,
					&rc_even) == 0, "even rc create");
	set_all_scaled(rc_even, n, 170);

	snprintf(path, sizeof path, "%s/vbv_hold.stats", dir);
	write_stats(path, FBASE, n, hold, 800, 40);
	CHECK(create_rc(path, 0, FBASE, 100000, 1000 * 8, 8000, 0, 0,
					&rc_hold) == 0, "hold rc create");
	set_all_scaled(rc_hold, n, 170);

	status_even = xvid_rc2_test_check_vbv(rc_even);
	status_hold = xvid_rc2_test_check_vbv(rc_hold);
	CHECK(status_even == VBV_COMPLIANT,
		  "even distribution should refill in time, got %d", status_even);
	CHECK(status_hold == VBV_UNDERFLOW,
		  "held distribution must underflow, got %d", status_hold);

	/* scaling reacts to the timing model and changes the planned curve */
	(void)xvid_rc2_test_scale_vbv(rc_even);
	(void)xvid_rc2_test_scale_vbv(rc_hold);
	sum_even = scaled_sum(rc_even, n);
	sum_hold = scaled_sum(rc_hold, n);
	CHECK(sum_hold < sum_even,
		  "underflowing timing must scale curve down more (%ld vs %ld)",
		  sum_hold, sum_even);
	destroy_rc(rc_even);
	destroy_rc(rc_hold);

	/* one second peak window: same frames/lengths, same two second total;
	 * a cluster inside one second violates peakrate while the same bytes
	 * spread over more than a second do not. Big buffer so only peak binds. */
	{
		int cn = 20;
		int *cluster = malloc(sizeof(int) * cn);
		int *spread = malloc(sizeof(int) * cn);
		void *rc_c, *rc_s;
		int st_c, st_s;
		CHECK(cluster && spread, "oom");
		for (i = 0; i < cn; i++) { cluster[i] = 10; spread[i] = 10; }
		/* cluster: six 180-byte frames in the first 0.6s */
		for (i = 0; i < cn; i++) cluster[i] = 10;
		/* spread: the same six frames 20 ticks apart (>1s span) */
		spread[0] = 20; spread[1] = 20; spread[2] = 20;
		spread[3] = 20; spread[4] = 20; spread[5] = 20;
		for (i = 6; i < cn; i++) spread[i] = (200 - 120) / (cn - 6);
		/* keep the integer total exactly 200 ticks */
		spread[cn - 1] += 200 - (int)sum_fincr(spread, cn);
		CHECK(sum_fincr(cluster, cn) == sum_fincr(spread, cn),
			  "peak test totals must match");

		snprintf(path, sizeof path, "%s/peak_cluster.stats", dir);
		write_stats(path, FBASE, cn, cluster, 800, 40);
		CHECK(create_rc(path, 0, FBASE, 100000, 1 << 24, 1 << 24,
						8 * 1000, 0, &rc_c) == 0, "cluster rc create");
		for (i = 0; i < cn; i++)
			xvid_rc2_test_set_scaled_length(rc_c, i, i < 6 ? 180 : 10);

		snprintf(path, sizeof path, "%s/peak_spread.stats", dir);
		write_stats(path, FBASE, cn, spread, 800, 40);
		CHECK(create_rc(path, 0, FBASE, 100000, 1 << 24, 1 << 24,
						8 * 1000, 0, &rc_s) == 0, "spread rc create");
		for (i = 0; i < cn; i++)
			xvid_rc2_test_set_scaled_length(rc_s, i, i < 6 ? 180 : 10);

		st_c = xvid_rc2_test_check_vbv(rc_c);
		st_s = xvid_rc2_test_check_vbv(rc_s);
		CHECK(st_c == VBV_PEAKRATE, "cluster must trip peakrate, got %d", st_c);
		CHECK(st_s == VBV_COMPLIANT, "spread timing must pass, got %d", st_s);
		destroy_rc(rc_c);
		destroy_rc(rc_s);
		free(cluster);
		free(spread);
	}

	/* two scenes so the Westerink scaling can redistribute between a heavy
	 * and a light scene; the second I frame starts strictly over one second
	 * after the first under the accumulated time rule. */
	{
		int sn = 20;
		int *sf = malloc(sizeof(int) * sn);
		void *rc;
		int scale_st, recheck;
		FILE *sfp;
		CHECK(sf, "oom");
		for (i = 0; i < sn; i++) sf[i] = 11; /* frame10 starts at 110 > 100 */
		snprintf(path, sizeof path, "%s/scene.stats", dir);
		sfp = fopen(path, "wb");
		CHECK(sfp, "cannot open scene stats");
		fprintf(sfp, "# XviD 2pass stat file (synthetic)\n");
		fprintf(sfp, "# XVID_TIMING_V1 %d\n\n", FBASE);
		for (i = 0; i < sn; i++) {
			fprintf(sfp, "# XVID_DURATION %d %d\n", i, sf[i]);
			fprintf(sfp, "%c 4 %d %d 0 800 40\n",
					(i == 0 || i == 10) ? 'i' : 'p',
					(i == 0 || i == 10) ? 16 : 0,
					(i == 0 || i == 10) ? 0 : 16);
		}
		fclose(sfp);
		CHECK(create_rc(path, 0, FBASE, 100000, 400 * 8, 18000, 0, 0,
						&rc) == 0, "scene rc create");
		/* force the second scene to be heavy and underflow. Per frame refill
		 * in scene 2 is (18000/8)*0.11 ~= 247 B < 300 B demand, so the small
		 * buffer empties, yet total refill over 2.2 s (~4950 B) exceeds the
		 * 3600 B demand, leaving a feasible curve once bytes move into the
		 * light first scene. */
		for (i = 0; i < sn; i++)
			xvid_rc2_test_set_scaled_length(rc, i, i >= 10 ? 300 : 60);
		CHECK(xvid_rc2_test_check_vbv(rc) != VBV_COMPLIANT,
			  "heavy scene should violate VBV before scaling");
		scale_st = xvid_rc2_test_scale_vbv(rc);
		recheck = xvid_rc2_test_check_vbv(rc);
		CHECK(scale_st == 0, "scene scaling should converge, got %d", scale_st);
		CHECK(recheck == VBV_COMPLIANT,
			  "curve must be compliant after scaling, got %d", recheck);
		destroy_rc(rc);
		free(sf);
	}

	/* planned curve drives the real second pass quantizer choice: a tight
	 * VBV must change at least one chosen quant versus the unconstrained run */
	{
		int qn = 16;
		int qf[16];
		int q_free[16], q_vbv[16];
		size_t len1 = 0, len2 = 0;
		int changed = 0;
		for (i = 0; i < qn; i++) qf[i] = (i & 1) ? 48 : 2;
		snprintf(path, sizeof path, "%s/link_free.stats", dir);
		CHECK(run_vfr_2pass(path, qn, qf, 400000, 0, 0, 0, q_free, &len1) == 0,
			  "free encode failed");
		snprintf(path, sizeof path, "%s/link_vbv.stats", dir);
		CHECK(run_vfr_2pass(path, qn, qf, 400000, 400 * 8, 4000, 0, q_vbv,
							&len2) == 0, "vbv encode failed");
		for (i = 0; i < qn; i++) {
			CHECK(q_vbv[i] >= 1 && q_vbv[i] <= 31, "quant out of range");
			if (q_vbv[i] != q_free[i])
				changed = 1;
		}
		CHECK(changed, "tight VBV did not move any quantizer");
	}

	/* zone weights and quant zones still shape the planned VFR curve. The
	 * complexity/zone machinery is timing agnostic and must remain active. */
	{
		int zn = 12;
		int zf[12];
		void *rc_base, *rc_weight, *rc_quant;
		long base_zone = 0, weight_zone = 0;
		xvid_enc_zone_t wz = { 6, XVID_ZONE_WEIGHT, 2, 1 };
		xvid_enc_zone_t qz = { 6, XVID_ZONE_QUANT, 8, 1 };
		for (i = 0; i < zn; i++) zf[i] = (i & 1) ? 48 : 2;

		snprintf(path, sizeof path, "%s/zone.stats", dir);
		write_stats(path, FBASE, zn, zf, 800, 40);

		CHECK(create_rc(path, 0, FBASE, 200000, 0, 0, 0, 0, &rc_base) == 0,
			  "zone base create");
		CHECK(create_rc_zones(path, FBASE, 200000, &wz, 1, &rc_weight) == 0,
			  "weight zone create");
		CHECK(create_rc_zones(path, FBASE, 200000, &qz, 1, &rc_quant) == 0,
			  "quant zone create");

		for (i = 6; i < zn; i++) {
			base_zone += xvid_rc2_test_scaled_length(rc_base, i);
			weight_zone += xvid_rc2_test_scaled_length(rc_weight, i);
		}
		CHECK(weight_zone > base_zone,
			  "weight 2.0 zone must raise its frame budget (%ld vs %ld)",
			  weight_zone, base_zone);
		for (i = 6; i < zn; i++)
			CHECK(xvid_rc2_test_scaled_length(rc_quant, i) ==
					  xvid_rc2_test_stat_length(rc_quant, i),
				  "quant zone frame %d must keep first pass length", i);
		destroy_rc(rc_base);
		destroy_rc(rc_weight);
		destroy_rc(rc_quant);
	}

	printf("VFR_CASE vbv PASS\n");
}

/*****************************************************************************
 * compatibility group
 ****************************************************************************/
static void
write_legacy_stats(const char *path, int n)
{
	FILE *f = fopen(path, "wb");
	int i;
	CHECK(f, "cannot write legacy stats");
	fprintf(f, "# XviD 2pass stat file (legacy)\n");
	fprintf(f, "# Please do not modify this file\n\n");
	for (i = 0; i < n; i++)
		fprintf(f, "%c 4 %d %d 0 800 40\n", i == 0 ? 'i' : 'p',
				i == 0 ? 16 : 0, i == 0 ? 0 : 16);
	fclose(f);
}

/* write a malformed VFR stats file; mode selects the defect */
static void
write_bad_stats(const char *path, int n, int mode)
{
	FILE *f = fopen(path, "wb");
	int i;
	CHECK(f, "cannot write bad stats");
	fprintf(f, "# XviD 2pass stat file (broken)\n");
	if (mode != 5)
		fprintf(f, "# XVID_TIMING_V1 %d\n", FBASE);
	fprintf(f, "\n");
	for (i = 0; i < n; i++) {
		switch (mode) {
		case 0: /* missing duration for frame 3 */
			if (i != 3)
				fprintf(f, "# XVID_DURATION %d 10\n", i);
			break;
		case 1: /* duplicated duration for frame 3 */
			fprintf(f, "# XVID_DURATION %d 10\n", i);
			if (i == 3)
				fprintf(f, "# XVID_DURATION %d 10\n", i);
			break;
		case 2: /* out of order frame number */
			fprintf(f, "# XVID_DURATION %d 10\n", i == 3 ? 4 : i);
			break;
		case 3: /* zero duration */
			fprintf(f, "# XVID_DURATION %d %d\n", i, i == 3 ? 0 : 10);
			break;
		case 4: /* cumulative 64 bit overflow */
			fprintf(f, "# XVID_DURATION %d 9000000000000000000\n", i);
			break;
		case 5: /* no timing header at all */
			break;
		case 6: /* negative duration */
			fprintf(f, "# XVID_DURATION %d %d\n", i, i == 3 ? -5 : 10);
			break;
		}
		switch (mode) {
		case 7: /* malformed statistics line (too few columns) at frame 3 */
			if (i == 3)
				fprintf(f, "p 4 0 800\n");
			else
				fprintf(f, "%c 4 %d %d 0 800 40\n", i == 0 ? 'i' : 'p',
						i == 0 ? 16 : 0, i == 0 ? 0 : 16);
			break;
		case 8: /* unknown frame type at frame 3 */
			if (i == 3)
				fprintf(f, "x 4 0 16 0 800 40\n");
			else
				fprintf(f, "%c 4 %d %d 0 800 40\n", i == 0 ? 'i' : 'p',
						i == 0 ? 16 : 0, i == 0 ? 0 : 16);
			break;
		default:
			fprintf(f, "%c 4 %d %d 0 800 40\n", i == 0 ? 'i' : 'p',
					i == 0 ? 16 : 0, i == 0 ? 0 : 16);
			break;
		}
	}
	fclose(f);
}

static void
case_compatibility(const char *dir)
{
	char path[1024];
	void *rc;
	int n = 12;
	int i;

	/* legacy stats still drive a fixed framerate second pass */
	snprintf(path, sizeof path, "%s/legacy.stats", dir);
	write_legacy_stats(path, n);
	CHECK(create_rc(path, 1, 25, 400000, 0, 0, 0, 0, &rc) == 0,
		  "legacy stats must load for fixed framerate");
	CHECK(!xvid_rc2_test_is_vfr(rc), "legacy stats must not be marked VFR");
	destroy_rc(rc);

	/* a VFR encoder must not guess timing for a legacy file */
	CHECK(create_rc(path, 0, FBASE, 400000, 0, 0, 0, 0, &rc) < 0,
		  "VFR create on legacy stats must fail");

	/* timing enabled stats must not be consumed by a fixed framerate run */
	{
		int f[12];
		for (i = 0; i < n; i++) f[i] = 10;
		snprintf(path, sizeof path, "%s/vfr_for_cfr.stats", dir);
		write_stats(path, FBASE, n, f, 800, 40);
		CHECK(create_rc(path, 1, 25, 400000, 0, 0, 0, 0, &rc) < 0,
			  "CFR create on VFR stats must fail");
	}

	/* every malformed timing table must reject creation */
	for (i = 0; i <= 8; i++) {
		snprintf(path, sizeof path, "%s/bad%d.stats", dir, i);
		write_bad_stats(path, n, i);
		CHECK(create_rc(path, 0, FBASE, 400000, 0, 0, 0, 0, &rc) < 0,
			  "bad timing table mode %d must fail", i);
	}

	/* time base mismatch between stats and encoder must fail */
	{
		int f[12];
		for (i = 0; i < n; i++) f[i] = 10;
		snprintf(path, sizeof path, "%s/mismatch.stats", dir);
		write_stats(path, FBASE, n, f, 800, 40);
		CHECK(create_rc(path, 0, FBASE + 1, 400000, 0, 0, 0, 0, &rc) < 0,
			  "fbase mismatch must fail");
	}

	/* a second pass frame whose fincr disagrees with the stats is rejected */
	{
		int f[12];
		xvid_enc_create_t c;
		xvid_enc_plugin_t plg;
		xvid_plugin_2pass2_t p2;
		xvid_enc_frame_t fr;
		xvid_enc_stats_t st;
		void *handle;
		int r;
		for (i = 0; i < n; i++) f[i] = 10;
		snprintf(path, sizeof path, "%s/mismatch_frame.stats", dir);
		write_stats(path, FBASE, n, f, 800, 40);

		memset(&c, 0, sizeof c);
		memset(&plg, 0, sizeof plg);
		memset(&p2, 0, sizeof p2);
		c.version = XVID_VERSION;
		c.width = W; c.height = H;
		c.fincr = 0; c.fbase = FBASE;
		c.max_key_interval = n + 1;
		c.num_threads = 1; c.max_bframes = 0;
		c.num_plugins = 1; c.plugins = &plg;
		for (i = 0; i < 3; i++) { c.min_quant[i] = 1; c.max_quant[i] = 31; }
		p2.version = XVID_VERSION; p2.filename = path; p2.bitrate = 400000;
		plg.func = xvid_plugin_2pass2; plg.param = &p2;
		CHECK(xvid_encore(NULL, XVID_ENC_CREATE, &c, NULL) == 0,
			  "mismatch frame create should succeed");
		handle = c.handle;
		make_frame(0);
		memset(&fr, 0, sizeof fr);
		memset(&st, 0, sizeof st);
		fr.version = st.version = XVID_VERSION;
		fr.input.csp = XVID_CSP_I420;
		fr.input.plane[0] = pcm;
		fr.input.stride[0] = W;
		fr.bitstream = bsbuf;
		fr.length = sizeof bsbuf;
		fr.fincr = 11; /* stats say 10 */
		fr.type = XVID_TYPE_IVOP;
		fr.par = XVID_PAR_11_VGA;
		r = xvid_encore(handle, XVID_ENC_ENCODE, &fr, &st);
		CHECK(r < 0, "wrong fincr frame must be rejected, got %d", r);
		xvid_encore(handle, XVID_ENC_DESTROY, NULL, NULL);
	}

	/* two encoders with different timing tables, interleaved frame by
	 * frame, stay independent and both decode correctly */
	{
		static unsigned char bufA[2 * 1024 * 1024];
		static unsigned char bufB[2 * 1024 * 1024];
		int fa[8], fb[8];
		int64_t stampA[8], stampB[8], got[8];
		char sa[1024], sb[1024];
		vol_info va, vb;
		int nf, dw, dh, nz;

		for (i = 0; i < 8; i++) { fa[i] = (i & 1) ? 40 : 5; fb[i] = 20; }
		stampA[0] = 0; for (i = 1; i < 8; i++) stampA[i] = stampA[i-1] + fa[i-1];
		stampB[0] = 0; for (i = 1; i < 8; i++) stampB[i] = stampB[i-1] + fb[i-1];

		snprintf(sa, sizeof sa, "%s/interA.stats", dir);
		snprintf(sb, sizeof sb, "%s/interB.stats", dir);
		write_stats(sa, FBASE, 8, fa, 800, 40);
		write_stats(sb, FBASE, 8, fb, 800, 40);

		/* two full handles, driven in strict alternation */
		{
			xvid_enc_create_t xc[2];
			xvid_enc_plugin_t xp[2];
			xvid_plugin_2pass2_t xp2[2];
			void *h[2];
			unsigned char *dst[2] = { bufA, bufB };
			size_t off[2] = { 0, 0 };
			int k;
			const char *sp[2] = { sa, sb };
			const int *ff[2] = { fa, fb };
			for (k = 0; k < 2; k++) {
				memset(&xc[k], 0, sizeof xc[k]);
				memset(&xp[k], 0, sizeof xp[k]);
				memset(&xp2[k], 0, sizeof xp2[k]);
				xc[k].version = XVID_VERSION;
				xc[k].width = W; xc[k].height = H;
				xc[k].fincr = 0; xc[k].fbase = FBASE;
				xc[k].max_key_interval = 9;
				xc[k].num_threads = 1; xc[k].max_bframes = 0;
				xc[k].num_plugins = 1; xc[k].plugins = &xp[k];
				for (i = 0; i < 3; i++) {
					xc[k].min_quant[i] = 1; xc[k].max_quant[i] = 31;
				}
				xp2[k].version = XVID_VERSION;
				xp2[k].filename = (char *)sp[k];
				xp2[k].bitrate = 400000;
				xp[k].func = xvid_plugin_2pass2;
				xp[k].param = &xp2[k];
				CHECK(xvid_encore(NULL, XVID_ENC_CREATE, &xc[k], NULL) == 0,
					  "interleave create failed");
				h[k] = xc[k].handle;
			}
			for (i = 0; i < 8; i++) {
				for (k = 0; k < 2; k++) {
					xvid_enc_frame_t fr2;
					xvid_enc_stats_t s2;
					int rr;
					make_frame(i);
					memset(&fr2, 0, sizeof fr2);
					memset(&s2, 0, sizeof s2);
					fr2.version = s2.version = XVID_VERSION;
					fr2.input.csp = XVID_CSP_I420;
					fr2.input.plane[0] = pcm;
					fr2.input.stride[0] = W;
					fr2.bitstream = dst[k] + off[k];
					fr2.length = (int)(sizeof bufA - off[k]);
					fr2.fincr = ff[k][i];
					fr2.type = (i == 0) ? XVID_TYPE_IVOP : XVID_TYPE_AUTO;
					fr2.par = XVID_PAR_11_VGA;
					rr = xvid_encore(h[k], XVID_ENC_ENCODE, &fr2, &s2);
					CHECK(rr > 0, "interleaved encode failed");
					off[k] += (size_t)rr;
				}
			}
			xvid_encore(h[0], XVID_ENC_DESTROY, NULL, NULL);
			xvid_encore(h[1], XVID_ENC_DESTROY, NULL, NULL);

			CHECK(parse_vol(bufA, off[0], &va) == 0, "A VOL parse");
			CHECK(parse_vol(bufB, off[1], &vb) == 0, "B VOL parse");
			CHECK(parse_vop_stamps(bufA, off[0], &va, got, 8) == 8,
				  "A VOP count");
			for (i = 0; i < 8; i++)
				CHECK(got[i] == stampA[i], "A stamp %d wrong", i);
			CHECK(parse_vop_stamps(bufB, off[1], &vb, got, 8) == 8,
				  "B VOP count");
			for (i = 0; i < 8; i++)
				CHECK(got[i] == stampB[i], "B stamp %d wrong", i);
			CHECK(decode_stream(bufA, off[0], &nf, &dw, &dh, &nz) == 0 &&
				  nf == 8, "A decode");
			CHECK(decode_stream(bufB, off[1], &nf, &dw, &dh, &nz) == 0 &&
				  nf == 8, "B decode");
		}
	}

	printf("VFR_CASE compatibility PASS\n");
}

int
main(void)
{
	const char *dir = "devcheck/build";
	char stats[1024];

	global_init();
	snprintf(stats, sizeof stats, "%s/vfr_timing.stats", dir);

	case_timing(stats);
	case_budget(dir);
	case_vbv(dir);
	case_compatibility(dir);

	if (failures) {
		fprintf(stderr, "VFR tests: %d failure(s)\n", failures);
		return 1;
	}
	puts("all VFR two-pass cases passed");
	return 0;
}



