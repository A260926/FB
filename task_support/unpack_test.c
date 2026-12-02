/*****************************************************************************
 * Task test: incremental packed-bitstream unpacker (xvid_unpack)
 *
 * Builds a short packed sequence with two continuous B groups, a packer
 * placeholder not-coded VOP and genuine still-frame not-coded VOPs, splits it
 * into container-style samples, then:
 *   - unpacks it with xvid_unpack,
 *   - checks that every delivered VOP is an exact byte range of its source
 *     sample (compressed-byte boundaries are preserved, no re-encode),
 *   - checks initialization info is exported without the DivX packed flag,
 *   - checks the placeholder yields no duplicate picture while genuine
 *     not-coded VOPs keep their own identity,
 *   - decodes the unpacked stream through the real xvid_decore and compares
 *     the displayed pictures against the original packed decode,
 *   - exercises the NEED_MARK and NEED_VOL status paths.
 ****************************************************************************/

#include "xvid.h"

#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define W 64
#define H 64
#define PICTURES 13
#define FRAME_SIZE (W * H * 3 / 2)
#define MAX_SAMPLES 32
#define MAX_OUT 128

typedef struct {
	unsigned char *data;
	int len;
	int sample;
} SAMPLE;

typedef struct {
	int flags, type, sample, segment, image_id, display_time, time_scale;
	unsigned char *bytes;
	int length;
} OUT;

static int failures;

#define CHECK(cond, ...) \
	do { \
		if (!(cond)) { \
			fprintf(stderr, "UNPACK_TEST_FAIL %s:%d: ", __FILE__, __LINE__); \
			fprintf(stderr, __VA_ARGS__); \
			fputc('\n', stderr); \
			failures++; \
		} \
	} while (0)

static void planes(xvid_image_t *im, unsigned char *buf)
{
	im->csp = XVID_CSP_PLANAR;
	im->plane[0] = buf;
	im->plane[1] = buf + W * H;
	im->plane[2] = buf + W * H + W * H / 4;
	im->stride[0] = W;
	im->stride[1] = im->stride[2] = W / 2;
}

static void fill_picture(unsigned char *buf, int picture)
{
	int p, x, y;
	for (p = 0; p < 3; p++) {
		int pw = p ? W / 2 : W, ph = p ? H / 2 : H;
		int off = p == 0 ? 0 : (p == 1 ? W * H : W * H + W * H / 4);
		for (y = 0; y < ph; y++)
			for (x = 0; x < pw; x++)
				buf[off + y * pw + x] = (unsigned char)
					((x * 17 + y * 11 + p * 43 +
					  ((x / 7 + y / 9 + picture) % 3) * 79 + picture * 7) & 255);
	}
}

/* ---- encode the fixture, collecting one container sample per encoder call ---- */

static int build_samples(SAMPLE *samples, int max)
{
	xvid_gbl_init_t g = {0};
	xvid_enc_create_t create = {0};
	unsigned char *stream;
	unsigned char input[FRAME_SIZE];
	int i, count = 0;
	static const int types[PICTURES] = {
		XVID_TYPE_IVOP, XVID_TYPE_BVOP, XVID_TYPE_BVOP, XVID_TYPE_PVOP,
		XVID_TYPE_BVOP, XVID_TYPE_BVOP, XVID_TYPE_PVOP,
		XVID_TYPE_BVOP, XVID_TYPE_BVOP, XVID_TYPE_PVOP,
		XVID_TYPE_PVOP, XVID_TYPE_PVOP, XVID_TYPE_PVOP
	};

	g.version = XVID_VERSION;
	g.cpu_flags = XVID_CPU_FORCE;
	if (xvid_global(NULL, XVID_GBL_INIT, &g, NULL) != 0)
		return -1;

	create.version = XVID_VERSION;
	create.width = W;
	create.height = H;
	create.profile = 0xf5;
	create.fincr = 1;
	create.fbase = 25;
	create.max_key_interval = 1000;
	create.max_bframes = 2;
	create.num_threads = 1;
	create.num_slices = 2;
	create.global = XVID_GLOBAL_PACKED;
	create.frame_drop_ratio = 100; /* let static frames become N-VOPs */
	if (xvid_encore(NULL, XVID_ENC_CREATE, &create, NULL) != 0)
		return -1;

	stream = malloc(262144);
	if (stream == NULL)
		return -1;

	for (i = 0; i < PICTURES && count < max; i++) {
		xvid_enc_frame_t frame = {0};
		xvid_enc_stats_t stats = {0};
		int picture = i;

		/* frames from index 9 on are a repeated still picture, which the
		 * encoder turns into genuine not-coded (still) VOPs */
		if (picture >= 9)
			picture = 9;
		fill_picture(input, picture);

		frame.version = stats.version = XVID_VERSION;
		frame.bitstream = stream;
		frame.length = 262144;
		frame.type = types[i];
		frame.quant = 4;
		frame.vop_flags = XVID_VOP_HALFPEL | XVID_VOP_HQACPRED;
		frame.motion = XVID_ME_ADVANCEDDIAMOND16;
		planes(&frame.input, input);

		{
			int len = xvid_encore(create.handle, XVID_ENC_ENCODE, &frame, &stats);
			if (len > 0) {
				samples[count].data = malloc(len);
				if (samples[count].data == NULL)
					return -1;
				memcpy(samples[count].data, stream, len);
				samples[count].len = len;
				samples[count].sample = count;
				count++;
			}
		}
	}
	/* flush the delayed B-frames and the final placeholder */
	for (i = 0; i < 8 && count < max; i++) {
		xvid_enc_frame_t frame = {0};
		xvid_enc_stats_t stats = {0};
		int len;
		frame.version = stats.version = XVID_VERSION;
		frame.bitstream = stream;
		frame.length = 262144;
		frame.input.csp = XVID_CSP_NULL;
		len = xvid_encore(create.handle, XVID_ENC_ENCODE, &frame, &stats);
		if (len > 0) {
			samples[count].data = malloc(len);
			if (samples[count].data == NULL)
				return -1;
			memcpy(samples[count].data, stream, len);
			samples[count].len = len;
			samples[count].sample = count;
			count++;
		} else if (len == XVID_ERR_END)
			break;
	}

	xvid_encore(create.handle, XVID_ENC_DESTROY, NULL, NULL);
	free(stream);
	return count;
}

/* ---- unpack and collect ---- */

static int collect(void *handle, OUT *outs, int *nouts)
{
	*nouts = 0;
	for (;;) {
		xvid_unpack_out_t o = {0};
		int r;
		o.version = XVID_VERSION;
		r = xvid_unpack(handle, XVID_UNPACK_READ, &o, NULL);
		if (r != XVID_UNPACK_OUTPUT)
			return r;
		outs[*nouts].flags = o.flags;
		outs[*nouts].type = o.type;
		outs[*nouts].sample = o.sample;
		outs[*nouts].segment = o.segment;
		outs[*nouts].image_id = o.image_id;
		outs[*nouts].display_time = o.display_time;
		outs[*nouts].time_scale = o.time_scale;
		outs[*nouts].length = o.length;
		outs[*nouts].bytes = malloc(o.length);
		if (outs[*nouts].bytes == NULL)
			return XVID_ERR_MEMORY;
		memcpy(outs[*nouts].bytes, o.bitstream, o.length);
		xvid_unpack(handle, XVID_UNPACK_RELEASE, NULL, NULL);
		(*nouts)++;
	}
}

/* the DivX user-data "packed" flag byte is the trailing 'p' */
static int has_divx_packed(const unsigned char *b, int len)
{
	int i;
	for (i = 0; i + 3 < len; i++) {
		if (b[i] == 0 && b[i + 1] == 0 && b[i + 2] == 1 && b[i + 3] == 0xb2) {
			int e = i + 4;
			while (e < len && b[e])
				e++;
			if (e - i - 4 >= 4 && b[i + 4] == 'D' && b[i + 5] == 'i' &&
				b[i + 6] == 'v' && b[i + 7] == 'X' && b[e - 1] == 'p')
				return 1;
		}
	}
	return 0;
}

/* ---- decode helpers ---- */

static int decode_samples_lowdelay(SAMPLE *samples, int n, unsigned char frames[][FRAME_SIZE])
{
	xvid_dec_create_t dc = {0};
	unsigned char scratch[FRAME_SIZE];
	int i, k = 0;
	dc.version = XVID_VERSION;
	dc.width = W;
	dc.height = H;
	if (xvid_decore(NULL, XVID_DEC_CREATE, &dc, NULL) != 0)
		return -1;
	for (i = 0; i < n; i++) {
		int off = 0;
		while (off < samples[i].len) {
			xvid_dec_frame_t f = {0};
			xvid_dec_stats_t s = {0};
			int used;
			f.version = s.version = XVID_VERSION;
			f.bitstream = samples[i].data + off;
			f.length = samples[i].len - off;
			f.general = XVID_LOWDELAY;
			f.output.csp = XVID_CSP_PLANAR;
			f.output.plane[0] = k < MAX_OUT ? frames[k] : scratch;
			f.output.plane[1] = f.output.plane[0] + W * H;
			f.output.plane[2] = f.output.plane[0] + W * H + W * H / 4;
			f.output.stride[0] = W;
			f.output.stride[1] = f.output.stride[2] = W / 2;
			used = xvid_decore(dc.handle, XVID_DEC_DECODE, &f, &s);
			if (used < 0 || used == 0)
				break;
			off += used;
			if (s.type > 0 && s.type != XVID_TYPE_VOL) {
				if (k < MAX_OUT)
					k++;
			}
		}
	}
	xvid_decore(dc.handle, XVID_DEC_DESTROY, NULL, NULL);
	return k;
}

static int decode_out_lowdelay(OUT *outs, int n, unsigned char frames[][FRAME_SIZE])
{
	xvid_dec_create_t dc = {0};
	unsigned char scratch[FRAME_SIZE];
	int i, k = 0;
	dc.version = XVID_VERSION;
	dc.width = W;
	dc.height = H;
	if (xvid_decore(NULL, XVID_DEC_CREATE, &dc, NULL) != 0)
		return -1;
	/* initialization info first, then VOPs in delivery order */
	for (i = 0; i < n; i++) {
		int off = 0;
		if (!(outs[i].flags & (XVID_UNPACK_OUT_INIT | XVID_UNPACK_OUT_VOP)))
			continue;
		while (off < outs[i].length) {
			xvid_dec_frame_t f = {0};
			xvid_dec_stats_t s = {0};
			int used;
			f.version = s.version = XVID_VERSION;
			f.bitstream = outs[i].bytes + off;
			f.length = outs[i].length - off;
			f.output.csp = XVID_CSP_PLANAR;
			f.output.plane[0] = k < MAX_OUT ? frames[k] : scratch;
			f.output.plane[1] = f.output.plane[0] + W * H;
			f.output.plane[2] = f.output.plane[0] + W * H + W * H / 4;
			f.output.stride[0] = W;
			f.output.stride[1] = f.output.stride[2] = W / 2;
			used = xvid_decore(dc.handle, XVID_DEC_DECODE, &f, &s);
			if (used < 0 || used == 0)
				break;
			off += used;
			if (s.type > 0 && s.type != XVID_TYPE_VOL) {
				if (k < MAX_OUT)
					k++;
			}
		}
	}
	/* Regular (non packed) decoding keeps one reference picture pending; a
	 * decoder flush presents that last picture once.  The unpacker itself
	 * never synthesises a trailing VOP, so this cannot duplicate any output. */
	for (;;) {
		xvid_dec_frame_t f = {0};
		xvid_dec_stats_t s = {0};
		int used;
		f.version = s.version = XVID_VERSION;
		f.length = -1;
		f.output.csp = XVID_CSP_PLANAR;
		f.output.plane[0] = k < MAX_OUT ? frames[k] : scratch;
		f.output.plane[1] = f.output.plane[0] + W * H;
		f.output.plane[2] = f.output.plane[0] + W * H + W * H / 4;
		f.output.stride[0] = W;
		f.output.stride[1] = f.output.stride[2] = W / 2;
		used = xvid_decore(dc.handle, XVID_DEC_DECODE, &f, &s);
		if (used < 0)
			break;
		if (s.type > 0 && s.type != XVID_TYPE_VOL && k < MAX_OUT)
			k++;
	}
	xvid_decore(dc.handle, XVID_DEC_DESTROY, NULL, NULL);
	return k;
}

static void free_outs(OUT *outs, int n)
{
	int i;
	for (i = 0; i < n; i++)
		free(outs[i].bytes);
}

static void free_samples(SAMPLE *s, int n)
{
	int i;
	for (i = 0; i < n; i++)
		free(s[i].data);
}

int main(void)
{
	SAMPLE samples[MAX_SAMPLES];
	OUT outs[MAX_OUT];
	unsigned char (*ref)[FRAME_SIZE];
	unsigned char (*got)[FRAME_SIZE];
	int nsamples, nouts, nref, ngot;
	int i, j;
	int init_seen = 0, notcoded = 0;
	int bytes_ok = 1;

	nsamples = build_samples(samples, MAX_SAMPLES);
	if (nsamples <= 0) {
		fprintf(stderr, "UNPACK_TEST_FAIL could not build fixture\n");
		return 1;
	}

	/* ---- main unpack pass: the archive index marks nothing; the DivX
	 * packed user-data is present, so the placeholder can be dropped ---- */
	{
		xvid_unpack_create_t uc = {0};
		void *handle;
		int k;
		uc.version = XVID_VERSION;
		if (xvid_unpack(NULL, XVID_UNPACK_CREATE, &uc, NULL) != 0) {
			fprintf(stderr, "UNPACK_TEST_FAIL create\n");
			return 1;
		}
		handle = uc.handle;
		nouts = 0;
		for (i = 0; i < nsamples; i++) {
			xvid_unpack_sample_t s = {0};
			OUT tmp[MAX_OUT];
			int nt = 0, rc;
			s.version = XVID_VERSION;
			s.sample = samples[i].sample;
			s.bitstream = samples[i].data;
			s.length = samples[i].len;
			rc = xvid_unpack(handle, XVID_UNPACK_SAMPLE, &s, NULL);
			CHECK(rc == XVID_UNPACK_ACCEPTED, "sample %d rc=%d", i, rc);
			collect(handle, tmp, &nt);
			for (k = 0; k < nt && nouts < MAX_OUT; k++)
				outs[nouts++] = tmp[k];
		}
		CHECK(xvid_unpack(handle, XVID_UNPACK_FLUSH, NULL, NULL) == 0, "flush");
		{
			OUT tmp[MAX_OUT];
			int nt = 0, k;
			int r = collect(handle, tmp, &nt);
			CHECK(r == XVID_UNPACK_END, "drain end rc=%d", r);
			for (k = 0; k < nt && nouts < MAX_OUT; k++)
				outs[nouts++] = tmp[k];
		}
		CHECK(xvid_unpack(handle, XVID_UNPACK_DESTROY, NULL, NULL) == 0, "destroy");
	}

	/* ---- structure and byte-boundary checks ---- */
	for (i = 0; i < nouts; i++) {
		if (outs[i].flags & XVID_UNPACK_OUT_INIT) {
			init_seen++;
			CHECK(!has_divx_packed(outs[i].bytes, outs[i].length),
				  "init block still carries the DivX packed flag");
			CHECK(outs[i].bytes[0] == 0 && outs[i].bytes[1] == 0 &&
				  outs[i].bytes[2] == 1, "init block does not start with a start code");
			continue;
		}
		if (outs[i].flags & XVID_UNPACK_OUT_NOT_CODED) {
			notcoded++;
			CHECK(outs[i].image_id > 0, "genuine not-coded VOP has no identity");
		}
		if (outs[i].flags & XVID_UNPACK_OUT_VOP) {
			/* the exact original byte range must occur in the source sample */
			int found = 0;
			for (j = 0; j < nsamples && !found; j++) {
				int off;
				if (samples[j].sample != outs[i].sample)
					continue;
				for (off = 0; off + outs[i].length <= samples[j].len; off++) {
					if (memcmp(samples[j].data + off, outs[i].bytes, outs[i].length) == 0) {
						found = 1;
						break;
					}
				}
			}
			if (!found) {
				fprintf(stderr, "UNPACK_TEST_FAIL VOP sample=%d len=%d is not an original byte range\n",
						outs[i].sample, outs[i].length);
				bytes_ok = 0;
			}
		}
	}
	CHECK(init_seen >= 1, "no initialization info exported");
	CHECK(bytes_ok, "compressed byte boundaries were not preserved");
	CHECK(notcoded >= 2, "expected at least two genuine not-coded VOPs, got %d", notcoded);

	/* no picture identity may be delivered twice */
	for (i = 0; i < nouts; i++) {
		if (!(outs[i].flags & XVID_UNPACK_OUT_VOP))
			continue;
		for (j = i + 1; j < nouts; j++) {
			if (!(outs[j].flags & XVID_UNPACK_OUT_VOP))
				continue;
			CHECK(outs[i].image_id != outs[j].image_id ||
				  outs[i].segment != outs[j].segment ||
				  outs[i].display_time != outs[j].display_time,
				  "duplicate picture identity %d", outs[i].image_id);
		}
	}

	/* ---- decode the original packed stream and the unpacked stream ---- */
	ref = malloc(sizeof(*ref) * MAX_OUT);
	got = malloc(sizeof(*got) * MAX_OUT);
	if (ref == NULL || got == NULL)
		return 1;
	nref = decode_samples_lowdelay(samples, nsamples, ref);
	ngot = decode_out_lowdelay(outs, nouts, got);
	CHECK(nref > 0 && ngot > 0, "decode produced no frames (%d/%d)", nref, ngot);

	{
		int lim = nref < ngot ? nref : ngot;
		int differ = 0;
		for (i = 0; i < lim; i++)
			if (memcmp(ref[i], got[i], FRAME_SIZE) != 0)
				differ++;
		CHECK(differ == 0, "%d of %d displayed pictures differ", differ, lim);
		/* no extra picture may be produced from flush */
		CHECK(nref == ngot, "display count differs: original=%d unpacked=%d", nref, ngot);
		printf("UNPACK_TEST frames=%d init=%d not_coded=%d samples=%d\n",
			   ngot, init_seen, notcoded, nsamples);
	}

	/* ---- ambiguity (NEED_MARK) and segment (NEED_VOL) status paths ----
	 * Strip the DivX packed marker from the first sample so packed mode can
	 * no longer be proven.  The placeholder sample must then report
	 * NEED_MARK before committing anything; a PACKED mark resolves it without
	 * producing a duplicate picture.  A fresh segment that starts on a B-VOP
	 * with no VOL must report NEED_VOL instead of reusing the old format. */
	{
		unsigned char *stripped;
		int slen = samples[0].len, k, saw_mark = 0, leaked = 0;
		xvid_unpack_create_t uc = {0};
		void *handle;

		stripped = malloc(slen);
		memcpy(stripped, samples[0].data, slen);
		for (k = 0; k + 3 < slen; k++) {
			if (stripped[k] == 0 && stripped[k + 1] == 0 &&
				stripped[k + 2] == 1 && stripped[k + 3] == 0xb2) {
				int e = k + 4;
				while (e < slen && stripped[e])
					e++;
				if (e - k - 4 >= 4 && stripped[k + 4] == 'D' &&
					stripped[k + 5] == 'i' && stripped[k + 6] == 'v' &&
					stripped[k + 7] == 'X' && stripped[e - 1] == 'p') {
					memmove(stripped + e - 1, stripped + e, slen - e);
					slen--;
					break;
				}
			}
		}

		uc.version = XVID_VERSION;
		if (xvid_unpack(NULL, XVID_UNPACK_CREATE, &uc, NULL) != 0)
			return 1;
		handle = uc.handle;

		for (i = 0; i < nsamples; i++) {
			xvid_unpack_sample_t s = {0};
			int rc;
			s.version = XVID_VERSION;
			s.sample = samples[i].sample;
			s.bitstream = (i == 0) ? stripped : samples[i].data;
			s.length = (i == 0) ? slen : samples[i].len;

			rc = xvid_unpack(handle, XVID_UNPACK_SAMPLE, &s, NULL);
			if (rc == XVID_UNPACK_NEED_MARK) {
				xvid_unpack_mark_t m = {0};
				int coalesced = 0;
				saw_mark++;
				/* a rejected sample must not have queued any output: drain
				 * whatever is pending (from previous accepted samples only)
				 * before retrying */
				for (;;) {
					xvid_unpack_out_t o = {0};
					o.version = XVID_VERSION;
					if (xvid_unpack(handle, XVID_UNPACK_READ, &o, NULL) != XVID_UNPACK_OUTPUT)
						break;
					if (o.sample == s.sample)
						coalesced++; /* output attributed to rejected sample */
					xvid_unpack(handle, XVID_UNPACK_RELEASE, NULL, NULL);
				}
				CHECK(coalesced == 0, "rejected sample %d leaked %d outputs",
					  s.sample, coalesced);
				m.version = XVID_VERSION;
				m.sample = s.sample;
				m.flags = XVID_UNPACK_MARK_PACKED;
				CHECK(xvid_unpack(handle, XVID_UNPACK_MARK, &m, NULL) == 0,
					  "mark registration");
				rc = xvid_unpack(handle, XVID_UNPACK_SAMPLE, &s, NULL);
				/* a packer placeholder produces no new picture */
				CHECK(rc == XVID_UNPACK_ACCEPTED, "retry after mark rc=%d", rc);
			}
			CHECK(rc == XVID_UNPACK_ACCEPTED, "stripped pass sample %d rc=%d", i, rc);
			/* drain and discard; only checking status semantics here */
			for (;;) {
				xvid_unpack_out_t o = {0};
				o.version = XVID_VERSION;
				if (xvid_unpack(handle, XVID_UNPACK_READ, &o, NULL) != XVID_UNPACK_OUTPUT)
					break;
				if (o.flags & XVID_UNPACK_OUT_INIT)
					leaked++; /* count of init blocks seen on this pass */
				xvid_unpack(handle, XVID_UNPACK_RELEASE, NULL, NULL);
			}
		}
		CHECK(saw_mark >= 1, "no NEED_MARK for an unproven placeholder");
		CHECK(leaked >= 1, "stripped pass exported no init");
		xvid_unpack(handle, XVID_UNPACK_DESTROY, NULL, NULL);
		free(stripped);
	}

	{ /* fresh segment starting on a B-VOP with no VOL */
		xvid_unpack_create_t uc = {0};
		void *handle;
		xvid_unpack_sample_t s = {0};
		int rc;
		uc.version = XVID_VERSION;
		if (xvid_unpack(NULL, XVID_UNPACK_CREATE, &uc, NULL) != 0)
			return 1;
		handle = uc.handle;
		/* find a sample that starts with a B-VOP (coding type 2) */
		for (i = 0; i < nsamples; i++) {
			if (samples[i].data[0] == 0 && samples[i].data[1] == 0 &&
				samples[i].data[2] == 1 && samples[i].data[3] == 0xb6) {
				int bit = 4 * 8;
				int ctype = (samples[i].data[bit >> 3] >> (7 - (bit & 7))) & 1;
				ctype = (ctype << 1) |
					((samples[i].data[(bit + 1) >> 3] >> (7 - ((bit + 1) & 7))) & 1);
				if (ctype == 2) /* B_VOP */
					break;
			}
		}
		s.version = XVID_VERSION;
		s.sample = 500;
		s.bitstream = samples[i].data;
		s.length = samples[i].len;
		s.flags = XVID_UNPACK_NEW_SEGMENT;
		rc = xvid_unpack(handle, XVID_UNPACK_SAMPLE, &s, NULL);
		CHECK(rc == XVID_UNPACK_NEED_VOL, "VOP-only new segment rc=%d", rc);
		xvid_unpack(handle, XVID_UNPACK_DESTROY, NULL, NULL);
	}

	free(ref);
	free(got);
	free_outs(outs, nouts);
	free_samples(samples, nsamples);

	if (failures == 0)
		printf("UNPACK_TEST_OK\n");
	return failures ? 1 : 0;
}
