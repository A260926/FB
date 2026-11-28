/* SPDX-License-Identifier: MIT */
/*
 * VFR two-pass encoding example.
 *
 * Generates an I420 clip made of short moving frames alternating with long
 * static (held) frames, runs both two-pass passes in variable framerate mode
 * and writes the MPEG-4 elementary stream together with the first pass stats
 * file. The resulting stream is decoded again with the library decoder.
 *
 * Build only needs a C compiler and the system libraries; see devcheck/build.sh.
 */
#include "xvid.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define W 64
#define H 64
#define FRAMES 24
#define FBASE 100

/* every even frame is a short moving frame, every odd frame a long hold */
#define SHORT_FINCR 2
#define LONG_FINCR  48

static unsigned char pcm[W * H * 3 / 2];

static void
make_frame(int i)
{
	size_t y = (size_t)W * H;
	size_t c = y / 4;
	size_t j;

	/* moving frames change every time, held frames reproduce a fixed picture */
	int phase = (i & 1) ? 0 : i;

	for (j = 0; j < y; j++) {
		int xx = (int)(j % W);
		int yy = (int)(j / W);
		pcm[j] = (unsigned char)((xx * 3 + yy * 5 + phase * 11) & 0xff);
	}
	for (j = 0; j < c; j++)
		pcm[y + j] = (unsigned char)(128 + (phase & 0x1f));
	for (j = 0; j < c; j++)
		pcm[y + c + j] = (unsigned char)(128 - (phase & 0x0f));
}

static int
fincr_of(int i)
{
	return (i & 1) ? LONG_FINCR : SHORT_FINCR;
}

/* total stream duration in time base ticks, accumulated in integer math */
static int64_t
total_duration(void)
{
	int64_t acc = 0;
	int i;
	for (i = 0; i < FRAMES; i++)
		acc += fincr_of(i);
	return acc;
}

static int
run_pass(int pass, const char *stats_path, unsigned char *stream,
		 size_t stream_cap, long *total_bytes)
{
	xvid_enc_create_t create;
	xvid_enc_plugin_t plugin;
	xvid_plugin_2pass1_t p1;
	xvid_plugin_2pass2_t p2;
	void *handle = NULL;
	int i;
	long off = 0;

	memset(&create, 0, sizeof create);
	memset(&plugin, 0, sizeof plugin);
	memset(&p1, 0, sizeof p1);
	memset(&p2, 0, sizeof p2);

	create.version = XVID_VERSION;
	create.width = W;
	create.height = H;
	create.fincr = 0;                 /* variable framerate */
	create.fbase = FBASE;             /* caller supplied time base */
	create.max_key_interval = FRAMES;
	create.num_threads = 1;
	create.max_bframes = 0;
	create.num_plugins = 1;
	create.plugins = &plugin;

	p1.version = XVID_VERSION;
	p1.filename = (char *)stats_path;
	p2.version = XVID_VERSION;
	p2.filename = (char *)stats_path;
	p2.bitrate = 400000;

	if (pass == 1) {
		plugin.func = xvid_plugin_2pass1;
		plugin.param = &p1;
	} else {
		plugin.func = xvid_plugin_2pass2;
		plugin.param = &p2;
	}

	for (i = 0; i < 3; i++) {
		create.min_quant[i] = 1;
		create.max_quant[i] = 31;
	}

	if (xvid_encore(NULL, XVID_ENC_CREATE, &create, NULL) < 0) {
		fprintf(stderr, "pass %d create failed\n", pass);
		return -1;
	}
	handle = create.handle;

	for (i = 0; i < FRAMES; i++) {
		xvid_enc_frame_t frame;
		xvid_enc_stats_t st;
		int r;

		make_frame(i);
		memset(&frame, 0, sizeof frame);
		memset(&st, 0, sizeof st);
		frame.version = XVID_VERSION;
		frame.input.csp = XVID_CSP_I420;
		frame.input.plane[0] = pcm;
		frame.input.stride[0] = W;
		frame.bitstream = stream + off;
		frame.length = (int)(stream_cap - (size_t)off);
		frame.fincr = fincr_of(i);
		frame.type = (i == 0) ? XVID_TYPE_IVOP : XVID_TYPE_AUTO;
		frame.par = XVID_PAR_11_VGA;
		frame.vop_flags = XVID_VOP_HALFPEL;
		frame.motion = XVID_ME_ADVANCEDDIAMOND16;
		st.version = XVID_VERSION;

		r = xvid_encore(handle, XVID_ENC_ENCODE, &frame, &st);
		if (r <= 0) {
			fprintf(stderr, "pass %d encode frame %d failed: %d\n", pass, i, r);
			xvid_encore(handle, XVID_ENC_DESTROY, NULL, NULL);
			return -1;
		}
		off += r;
	}

	xvid_encore(handle, XVID_ENC_DESTROY, NULL, NULL);
	*total_bytes = off;
	return 0;
}

/* decode the whole elementary stream and report what came out */
static int
decode_stream(const unsigned char *stream, long stream_len)
{
	xvid_dec_create_t dcreate;
	xvid_dec_frame_t dframe;
	xvid_dec_stats_t dstats;
	void *dec = NULL;
	unsigned char *img;
	int used = 0, frames = 0, got_dims = 0, nonzero = 0;

	img = malloc((size_t)W * H * 3 / 2);
	if (!img)
		return -1;

	memset(&dcreate, 0, sizeof dcreate);
	dcreate.version = XVID_VERSION;
	if (xvid_decore(NULL, XVID_DEC_CREATE, &dcreate, NULL) < 0) {
		free(img);
		return -1;
	}
	dec = dcreate.handle;

	while (used < stream_len) {
		int r;
		memset(&dframe, 0, sizeof dframe);
		memset(&dstats, 0, sizeof dstats);
		dframe.version = XVID_VERSION;
		dframe.bitstream = (void *)(stream + used);
		dframe.length = stream_len - used;
		dframe.output.csp = XVID_CSP_I420;
		dframe.output.plane[0] = img;
		dframe.output.stride[0] = W;
		dstats.version = XVID_VERSION;

		r = xvid_decore(dec, XVID_DEC_DECODE, &dframe, &dstats);
		if (r < 0)
			break;
		used += r;

		if (dstats.type == XVID_TYPE_VOL) {
			if (dstats.data.vol.width != W || dstats.data.vol.height != H) {
				fprintf(stderr, "decoded dimensions %dx%d != %dx%d\n",
						dstats.data.vol.width, dstats.data.vol.height, W, H);
				break;
			}
			got_dims = 1;
		} else if (dstats.type == XVID_TYPE_IVOP ||
				   dstats.type == XVID_TYPE_PVOP ||
				   dstats.type == XVID_TYPE_BVOP ||
				   dstats.type == XVID_TYPE_SVOP) {
			size_t j;
			frames++;
			for (j = 0; j < (size_t)W * H; j++) {
				if (img[j] != 0) {
					nonzero = 1;
					break;
				}
			}
		}
	}

	xvid_decore(dec, XVID_DEC_DESTROY, NULL, NULL);
	free(img);

	if (frames != FRAMES || !got_dims || !nonzero) {
		fprintf(stderr, "decode check failed: frames=%d dims=%d nonzero=%d\n",
				frames, got_dims, nonzero);
		return -1;
	}
	printf("VFR example decoded %d frames at %dx%d, non-empty images confirmed\n",
			frames, W, H);
	return 0;
}

int
main(int argc, char **argv)
{
	const char *dir = (argc > 1) ? argv[1] : "devcheck/build";
	char stats_path[1024];
	char stream_path[1024];
	long p1_bytes = 0, p2_bytes = 0;
	FILE *f;
	unsigned char *buf;
	size_t cap = 4 * 1024 * 1024;
	xvid_gbl_init_t ginit;

	snprintf(stats_path, sizeof stats_path, "%s/vfr_example.stats", dir);
	snprintf(stream_path, sizeof stream_path, "%s/vfr_example.m4v", dir);

	memset(&ginit, 0, sizeof ginit);
	ginit.version = XVID_VERSION;
	ginit.cpu_flags = XVID_CPU_FORCE;
	if (xvid_global(NULL, XVID_GBL_INIT, &ginit, NULL) < 0)
		return 1;

	buf = malloc(cap);
	if (!buf)
		return 2;

	if (run_pass(1, stats_path, buf, cap, &p1_bytes) < 0)
		return 3;
	if (run_pass(2, stats_path, buf, cap, &p2_bytes) < 0)
		return 4;

	f = fopen(stream_path, "wb");
	if (!f) {
		perror(stream_path);
		return 5;
	}
	if (fwrite(buf, 1, (size_t)p2_bytes, f) != (size_t)p2_bytes) {
		fprintf(stderr, "short write to %s\n", stream_path);
		fclose(f);
		return 6;
	}
	fclose(f);

	printf("VFR example: %d frames, time base %d, total duration %lld ticks\n",
			FRAMES, FBASE, (long long)total_duration());
	printf("wrote stats '%s' and stream '%s' (%ld bytes)\n",
			stats_path, stream_path, p2_bytes);

	if (decode_stream(buf, p2_bytes) < 0)
		return 7;

	free(buf);
	return 0;
}
