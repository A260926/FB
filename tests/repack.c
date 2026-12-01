/*
 * tests/repack.c -- acceptance and characterization tests for
 * Atrac9Repack (compression-domain ATRAC9 superframe regrouping).
 *
 * Registered with task_support/check.h into the three groups required by
 * task_support/driver.c: dependencies, coding, atomic. This file defines
 * task_cases/task_case_count and no main().
 */

#include "task_support/check.h"

#include "C/src/libatrac9.h"
#include "C/src/structures.h"
#include "C/src/repack.h"
#include "C/src/scale_factors.h"
#include "C/src/bit_reader.h"
#include "C/src/bit_allocation.h"
#include "C/src/huffCodes.h"
#include "C/src/tables.h"
#include "C/src/utility.h"
#include "task_support/fixture.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ================================================================== */
/* Small test bit writer / config helpers                              */
/* ================================================================== */

typedef struct {
	unsigned char *p;
	size_t cap;
	size_t nbits;
	int err;
} TB;

static void tb_put(TB *w, unsigned value, int n)
{
	int i;
	if (w->err) return;
	if (w->nbits + (size_t)n > w->cap * 8u) { w->err = 1; return; }
	for (i = n - 1; i >= 0; --i) {
		unsigned bit = (value >> i) & 1u;
		if (bit) w->p[w->nbits >> 3] |=
			(unsigned char)(1u << (7 - (w->nbits & 7)));
		w->nbits++;
	}
}

static void tb_huff(TB *w, const HuffmanCodebook *h, int sym)
{
	if (sym < 0 || sym >= h->Length || h->Bits[sym] == 0) { w->err = 1; return; }
	tb_put(w, (unsigned)h->Codes[sym], h->Bits[sym]);
}

static void tb_align(TB *w) { while (w->nbits & 7u) tb_put(w, 0, 1); }
static size_t tb_bytes(const TB *w) { return (w->nbits + 7) / 8; }

static void t_cfg(unsigned char c[4], unsigned rate, unsigned cci,
                  unsigned frame_bytes, unsigned sfi)
{
	TB w;
	memset(c, 0, 4);
	w.p = c; w.cap = 4; w.nbits = 0; w.err = 0;
	tb_put(&w, 0xFE, 8);
	tb_put(&w, rate, 4);
	tb_put(&w, cci, 3);
	tb_put(&w, 0, 1);                 /* validation bit */
	tb_put(&w, frame_bytes - 1u, 11);
	tb_put(&w, sfi, 2);
	tb_put(&w, 0, 3);                 /* unused trailing bits */
}

static unsigned cfg_field(const unsigned char *c, int pos, int n)
{
	unsigned v = 0;
	int i;
	for (i = 0; i < n; ++i) {
		int bp = pos + i;
		v = (v << 1) | ((c[bp >> 3] >> (7 - (bp & 7))) & 1u);
	}
	return v;
}

static int bit_cmp(const unsigned char *a, size_t abit,
                   const unsigned char *b, size_t bbit, int nbits)
{
	int i;
	for (i = 0; i < nbits; ++i) {
		int ba = (a[(abit + (size_t)i) >> 3] >> (7 - ((abit + (size_t)i) & 7))) & 1;
		int bb = (b[(bbit + (size_t)i) >> 3] >> (7 - ((bbit + (size_t)i) & 7))) & 1;
		if (ba != bb) return 1;
	}
	return 0;
}

/* ================================================================== */
/* Shared decode/compare harness                                       */
/* ================================================================== */

#define MAX_FRAMES 64
#define MAX_PCM_SHORTS (8 * 256)

typedef struct {
	int pcm_diff;
	int state_diff;
	int span_diff;
	int flag_diff;
	int decode_error;
	int frames_checked;
	size_t max_packet_used;   /* largest decoded content length of a target packet */
	int tail_nonzero;         /* nonzero padding bytes after frame content */
} CmpResult;

static void compare_state(Atrac9Handle *ho, Atrac9Handle *hn,
                         unsigned target, unsigned g, CmpResult *r)
{
	Frame *fo = &ho->Frame;
	Frame *fn = &hn->Frame;
	int bc = fo->Config->ChannelConfig.BlockCount;
	int b, c;

	for (b = 0; b < bc; ++b) {
		Block *bo = &fo->Blocks[b];
		Block *bn = &fn->Blocks[b];
		int u, coeff_end;

		if (bo->BlockType != bn->BlockType ||
		    bo->BandCount != bn->BandCount ||
		    bo->StereoBand != bn->StereoBand ||
		    bo->QuantizationUnitCount != bn->QuantizationUnitCount ||
		    bo->StereoQuantizationUnit != bn->StereoQuantizationUnit ||
		    bo->GradientMode != bn->GradientMode ||
		    bo->GradientStartUnit != bn->GradientStartUnit ||
		    bo->GradientStartValue != bn->GradientStartValue ||
		    bo->GradientEndUnit != bn->GradientEndUnit ||
		    bo->GradientEndValue != bn->GradientEndValue ||
		    bo->GradientBoundary != bn->GradientBoundary ||
		    bo->PrimaryChannelIndex != bn->PrimaryChannelIndex ||
		    bo->HasJointStereoSigns != bn->HasJointStereoSigns ||
		    bo->ChannelCount != bn->ChannelCount) {
			printf("  state block %d header mismatch g=%u\n", b, g);
			r->state_diff++;
		}

		if (bn->ReuseBandParams != 0) {
			printf("  repacked block %d still reuses bands g=%u\n", b, g);
			r->state_diff++;
		}
		if (bn->FirstInSuperframe != ((g % (1u << target)) == 0)) {
			printf("  repacked first flag wrong g=%u b=%d first=%d\n",
			       g, b, bn->FirstInSuperframe);
			r->flag_diff++;
		}

		for (u = bn->StereoQuantizationUnit; u < bn->QuantizationUnitCount; ++u) {
			if (bo->JointStereoSigns[u] != bn->JointStereoSigns[u]) {
				printf("  joint sign mismatch g=%u b=%d u=%d\n", g, b, u);
				r->state_diff++;
			}
		}

		coeff_end = QuantUnitToCoeffIndex[bn->QuantizationUnitCount];
		for (c = 0; c < bn->ChannelCount; ++c) {
			Channel *co = &bo->Channels[c];
			Channel *cn = &bn->Channels[c];
			int i;
			for (u = 0; u < bn->QuantizationUnitCount; ++u) {
				if (co->ScaleFactors[u] != cn->ScaleFactors[u]) {
					printf("  SF mismatch g=%u b=%d c=%d u=%d: %d vs %d\n",
					       g, b, c, u, co->ScaleFactors[u], cn->ScaleFactors[u]);
					r->state_diff++;
				}
				if (co->Precisions[u] != cn->Precisions[u] ||
				    co->PrecisionsFine[u] != cn->PrecisionsFine[u] ||
				    co->CodebookSet[u] != cn->CodebookSet[u]) {
					printf("  quant idx mismatch g=%u b=%d c=%d u=%d\n", g, b, c, u);
					r->state_diff++;
				}
			}
			for (i = 0; i < coeff_end; ++i) {
				if (co->QuantizedSpectra[i] != cn->QuantizedSpectra[i] ||
				    co->QuantizedSpectraFine[i] != cn->QuantizedSpectraFine[i]) {
					printf("  spectrum coeff mismatch g=%u b=%d c=%d i=%d\n",
					       g, b, c, i);
					r->state_diff++;
				}
			}
		}
	}
}

/* Compare a repacked stream against the original frame sequence by decoding
   both through the public API in lockstep and checking PCM + decoded state.
   Also compare the verbatim spectrum bit spans via the inspect helper. */
static CmpResult compare_streams(const char *label,
                                 const unsigned char *cfg,
                                 const unsigned char *input, size_t input_bytes,
                                 const unsigned char *ocfg,
                                 const unsigned char *out, size_t out_bytes,
                                 unsigned target, unsigned nframes,
                                 int check_bit_spans)
{
	CmpResult r;
	void *ho = Atrac9GetHandle();
	void *hn = Atrac9GetHandle();
	Atrac9CodecInfo io, in;
	short pcm_o[MAX_PCM_SHORTS], pcm_n[MAX_PCM_SHORTS];
	unsigned orig_sfi = cfg_field(cfg, 27, 2);
	unsigned orig_frames = 1u << orig_sfi;
	unsigned orig_fbytes = cfg_field(cfg, 16, 11) + 1u;
	size_t orig_pkt = (size_t)orig_fbytes * orig_frames;
	unsigned new_fbytes = cfg_field(ocfg, 16, 11) + 1u;
	unsigned new_frames = 1u << target;
	size_t new_pkt = (size_t)new_fbytes * new_frames;
	size_t orig_off = 0, new_off = 0;
	unsigned cur_orig_sf = 0, cur_new_sf = 0;
	unsigned g;

	memset(&r, 0, sizeof(r));
	if (!ho || !hn) { r.decode_error = 99; return r; }
	if (Atrac9InitDecoder(ho, (unsigned char *)cfg) != 0 ||
	    Atrac9InitDecoder(hn, (unsigned char *)ocfg) != 0) {
		printf("[%s] decoder init failed\n", label);
		r.decode_error = 99;
		Atrac9ReleaseHandle(ho); Atrac9ReleaseHandle(hn);
		return r;
	}
	Atrac9GetCodecInfo(ho, &io);
	Atrac9GetCodecInfo(hn, &in);
	if (io.channels != in.channels || io.frameSamples != in.frameSamples) {
		printf("[%s] codec info mismatch %d/%d vs %d/%d\n", label,
		       io.channels, io.frameSamples, in.channels, in.frameSamples);
		r.state_diff++;
	}

	for (g = 0; g < nframes; ++g) {
		int uo = 0, un = 0;
		int ro, rn;
		int i, nshort;

		if (g % orig_frames == 0) { cur_orig_sf = g / orig_frames; orig_off = 0; }
		if (g % new_frames == 0) { cur_new_sf = g / new_frames; new_off = 0; }

		ro = Atrac9Decode(ho, input + cur_orig_sf * orig_pkt + orig_off,
		                  pcm_o, &uo);
		rn = Atrac9Decode(hn, out + cur_new_sf * new_pkt + new_off,
		                  pcm_n, &un);
		if (ro != 0 || rn != 0) {
			printf("[%s] decode fail g=%u ro=%d rn=%d uo=%d un=%d\n",
			       label, g, ro, rn, uo, un);
			r.decode_error++;
			break;
		}
		orig_off += (size_t)uo;
		new_off += (size_t)un;
		r.frames_checked++;

		nshort = io.channels * io.frameSamples;
		for (i = 0; i < nshort; ++i)
			if (pcm_o[i] != pcm_n[i]) { r.pcm_diff++; break; }
		compare_state((Atrac9Handle *)ho, (Atrac9Handle *)hn, target, g, &r);

		if (g % new_frames == new_frames - 1) {
			size_t pkt_base = cur_new_sf * new_pkt;
			size_t tail;
			if (new_off > r.max_packet_used) r.max_packet_used = new_off;
			for (tail = new_off; tail < new_pkt; ++tail)
				if (out[pkt_base + tail] != 0) { r.tail_nonzero++; break; }
		}
	}

	if (check_bit_spans && r.decode_error == 0) {
		unsigned s;
		for (s = 0; s < nframes / orig_frames; ++s) {
			RpFrameInfo of[8];
			int ocnt = 0, k;
			if (At9RepackInspectSuperframe(cfg, input + s * orig_pkt, orig_pkt,
			                              of, 8, &ocnt) != RP_OK) {
				printf("[%s] inspect original sf %u failed\n", label, s);
				r.span_diff++;
				continue;
			}
			for (k = 0; k < (int)orig_frames; ++k) {
				unsigned gg = s * orig_frames + (unsigned)k;
				unsigned tg = gg / new_frames;
				unsigned ff = gg % new_frames;
				RpFrameInfo nf[8];
				int ncnt = 0;
				int b;
				if (At9RepackInspectSuperframe(ocfg, out + tg * new_pkt, new_pkt,
				                              nf, 8, &ncnt) != RP_OK) {
					printf("[%s] inspect repacked sf %u failed\n", label, tg);
					r.span_diff++;
					continue;
				}
				for (b = 0; b < of[k].block_count; ++b) {
					int c;
					for (c = 0; c < of[k].blocks[b].channel_count; ++c) {
						int os = of[k].blocks[b].spectrum_start_bit[c];
						int oe = of[k].blocks[b].spectrum_end_bit[c];
						int ns = nf[ff].blocks[b].spectrum_start_bit[c];
						int ne = nf[ff].blocks[b].spectrum_end_bit[c];
						if (oe - os != ne - ns ||
						    bit_cmp(input + s * orig_pkt, (size_t)os,
						            out + tg * new_pkt, (size_t)ns, oe - os)) {
							printf("[%s] spectrum span mismatch g=%u b=%d c=%d\n",
							       label, gg, b, c);
							r.span_diff++;
						}
					}
				}
			}
		}
	}

	Atrac9ReleaseHandle(ho);
	Atrac9ReleaseHandle(hn);
	(void)input_bytes;
	(void)out_bytes;
	return r;
}

/* ================================================================== */
/* Fixture stream assembly (provided fixture.h material)               */
/* ================================================================== */

static size_t build_fixture_pairs(unsigned char *buf, size_t cap, int pairs,
                                 unsigned char cfg[4], unsigned Fcfg, unsigned sfi)
{
	unsigned pkt = (size_t)Fcfg * (1u << sfi);
	int s;
	t_cfg(cfg, 8, 1, Fcfg, sfi); /* rate 8 (high), dual mono cci=1 */
	if ((size_t)pairs * pkt > cap) return 0;
	memset(buf, 0, (size_t)pairs * pkt);
	for (s = 0; s < pairs; ++s) {
		unsigned char fr[1024];
		size_t n0, n1;
		n0 = fixture_frame(fr, 2, 1, (unsigned)(2 * s));
		memcpy(buf + (size_t)s * pkt, fr, n0);
		n1 = fixture_predictive_frame(fr, 2, (unsigned)(2 * s + 1));
		memcpy(buf + (size_t)s * pkt + n0, fr, n1);
	}
	return (size_t)pairs * pkt;
}

/* Run Atrac9Repack for one target and run the full comparison harness. */
static int repack_and_check(const char *label, const unsigned char *cfg,
                           const unsigned char *input, size_t inbytes,
                           unsigned target, unsigned nframes,
                           int bit_spans, size_t out_cap_hint,
                           unsigned char *ocfg_out, size_t *ob_out)
{
	unsigned char ocfg[4];
	unsigned char *out;
	size_t cap = out_cap_hint ? out_cap_hint : (size_t)1 << 20;
	size_t ob = 0;
	int rc;
	CmpResult cr;

	out = calloc(1, cap + 64);
	if (!out) { printf("[%s] alloc fail\n", label); return 1; }
	rc = Atrac9Repack(cfg, input, inbytes, target, out, cap, &ob, ocfg);
	if (rc != 0) {
		printf("[%s] Atrac9Repack target=%u failed rc=%d\n", label, target, rc);
		free(out);
		return 1;
	}
	if (ob == 0 || ob > cap) {
		printf("[%s] bad output_bytes=%zu cap=%zu\n", label, ob, cap);
		free(out);
		return 1;
	}
	/* Shared config must encode exactly the requested target index and a
	   FrameBytes in 1..2048; packet size must match output total. Every
	   other config bit must be preserved from the input config. */
	{
		unsigned sfi = cfg_field(ocfg, 27, 2);
		unsigned F = cfg_field(ocfg, 16, 11) + 1;
		unsigned tf = 1u << target;
		unsigned char expected[4];
		int b;
		if (sfi != target || F < 1 || F > 2048 || ob != (size_t)nframes * F) {
			printf("[%s] config/size bad sfi=%u F=%u ob=%zu n*F=%zu\n",
			       label, sfi, F, ob, (size_t)nframes * F);
			free(out);
			return 1;
		}
		memcpy(expected, cfg, 4);
		{
			unsigned raw = F - 1;
			for (b = 0; b < 11; ++b) {
				int pos = 16 + b;
				unsigned bit = (raw >> (10 - b)) & 1u;
				unsigned char mask = (unsigned char)(1u << (7 - (pos & 7)));
				if (bit) expected[pos >> 3] |= mask;
				else expected[pos >> 3] &= (unsigned char)~mask;
			}
			for (b = 0; b < 2; ++b) {
				int pos = 27 + b;
				unsigned bit = (target >> (1 - b)) & 1u;
				unsigned char mask = (unsigned char)(1u << (7 - (pos & 7)));
				if (bit) expected[pos >> 3] |= mask;
				else expected[pos >> 3] &= (unsigned char)~mask;
			}
		}
		if (memcmp(expected, ocfg, 4) != 0) {
			printf("[%s] config not preserved: got %02x%02x%02x%02x want %02x%02x%02x%02x\n",
			       label, ocfg[0], ocfg[1], ocfg[2], ocfg[3],
			       expected[0], expected[1], expected[2], expected[3]);
			free(out);
			return 1;
		}
		(void)tf;
	}
	cr = compare_streams(label, cfg, input, inbytes, ocfg, out, ob,
	                     target, nframes, bit_spans);
	if (ocfg_out) memcpy(ocfg_out, ocfg, 4);
	if (ob_out) *ob_out = ob;
	free(out);
	if (cr.decode_error || cr.pcm_diff || cr.state_diff || cr.span_diff ||
	    cr.flag_diff || cr.tail_nonzero || cr.frames_checked != (int)nframes) {
		printf("[%s] compare bad: frames=%d pcm=%d state=%d span=%d flag=%d tail=%d dec=%d\n",
		       label, cr.frames_checked, cr.pcm_diff, cr.state_diff,
		       cr.span_diff, cr.flag_diff, cr.tail_nonzero, cr.decode_error);
		return 1;
	}
	/* Minimal FrameBytes black-box check: the longest target packet's
	   decoded content must fit F*tf and the previous smaller FrameBytes
	   (F-1)*tf must not. F==1 trivially satisfies the lower bound. */
	{
		unsigned F = cfg_field(ocfg, 16, 11) + 1;
		unsigned tf = 1u << target;
		if (cr.max_packet_used > (size_t)F * tf ||
		    (F > 1 && cr.max_packet_used <= (size_t)(F - 1) * tf)) {
			printf("[%s] FrameBytes not minimal: F=%u tf=%u max_packet_used=%zu\n",
			       label, F, tf, cr.max_packet_used);
			return 1;
		}
	}
	return 0;
}

/* ================================================================== */
/* Case group: dependencies                                           */
/* ================================================================== */

static int case_dep_fixture_all_targets(void)
{
	static unsigned char input[8 * 256];
	unsigned char cfg[4];
	size_t inbytes = build_fixture_pairs(input, sizeof(input), 8, cfg, 128, 1);
	TASK_CHECK(inbytes == 8 * 256);
	TASK_CHECK(inbytes == sizeof(input));
	/* 16 frames divide evenly into 1/2/4/8 per superframe. */
	for (unsigned t = 0; t < 4; ++t) {
		TASK_CHECK(repack_and_check("fixture16", cfg, input, inbytes,
		                           t, 16, 1, 0, 0, 0) == 0);
	}
	return 0;
}

/* ------------------------------------------------------------------ */
/* Custom valid frame builder for mono-low-rate / stereo scenarios     */
/* ------------------------------------------------------------------ */

typedef struct {
	unsigned rate;
	unsigned cci;
	int first;                 /* FirstInSuperframe for every block */
	int reuse[RP_MAX_BLOCKS];  /* ReuseBandParams */
	int band_count[RP_MAX_BLOCKS];
	int stereo_band[RP_MAX_BLOCKS];
	int grad_mode[RP_MAX_BLOCKS];
	int gsu[RP_MAX_BLOCKS], gsv[RP_MAX_BLOCKS];
	int geu[RP_MAX_BLOCKS], gev[RP_MAX_BLOCKS];
	int gbound[RP_MAX_BLOCKS];
	int primary[RP_MAX_BLOCKS];
	int jsign_present[RP_MAX_BLOCKS];
	int jsigns[RP_MAX_BLOCKS][RP_MAX_UNITS];
	int sf_mode[RP_MAX_BLOCKS][RP_MAX_CHANNELS]; /* 0..3 source field mode */
	int sf[RP_MAX_BLOCKS][RP_MAX_CHANNELS][RP_MAX_UNITS];
	int sf_E[RP_MAX_BLOCKS];
	const int *prev_sf[RP_MAX_BLOCKS][RP_MAX_CHANNELS];
	int prev_q[RP_MAX_BLOCKS];
	unsigned spec_seed;
} GenFrame;

/* Emit a scale-factor field whose reconstructed values equal plan->sf.
   Only the simple, explicitly-valid parameterizations used by the tests
   are supported. */
static void gen_emit_sf(TB *w, const GenFrame *gf, int b, int c)
{
	int E = gf->sf_E[b];
	int mode = gf->sf_mode[b][c];
	int i;

	if (c == 0 && mode == 1) {
		/* CLC, L=5: mode 01, selector 11, E raw 5-bit values. */
		tb_put(w, 1, 2); tb_put(w, 3, 2);
		for (i = 0; i < E; ++i) tb_put(w, (unsigned)gf->sf[b][c][i], 5);
		return;
	}
	if ((c == 0 && mode == 2) || (c == 1 && mode == 3)) {
		/* Time distance to same-channel previous frame; the scenarios
		   keep sequences equal -> B2 symbol 0 (1-bit code "0"), L=2. */
		if (gf->prev_sf[b][c] == 0 ||
		    memcmp(gf->prev_sf[b][c], gf->sf[b][c], E * sizeof(int)) != 0) {
			w->err = 1;
			return;
		}
		tb_put(w, (unsigned)mode, 2); tb_put(w, 0, 2);
		for (i = 0; i < E; ++i)
			tb_huff(w, &HuffmanScaleFactorsSigned[2], 0);
		return;
	}
	if (c == 0 && mode == 3) {
		/* Time delta-with-baseline, zero chains: offset base 0
		   (raw 16), L=1 selector 0, chain0 raw 0, A1 zero deltas. */
		tb_put(w, 3, 2); tb_put(w, 16, 5); tb_put(w, 0, 2);
		tb_put(w, 0, 1);
		for (i = 1; i < E; ++i) tb_huff(w, &HuffmanScaleFactorsUnsigned[1], 0);
		return;
	}
	if (c == 1 && mode == 1) {
		/* Distance to current channel 0, L=5 (B5 covers all diffs). */
		tb_put(w, 1, 2); tb_put(w, 3, 2);
		for (i = 0; i < E; ++i) {
			int diff = (gf->sf[b][1][i] - gf->sf[b][0][i]) & 31;
			tb_huff(w, &HuffmanScaleFactorsSigned[5], diff);
		}
		return;
	}
	if (c == 1 && mode == 2) {
		/* Delta with current ch0 baseline; scenarios keep them equal. */
		if (memcmp(gf->sf[b][1], gf->sf[b][0], E * sizeof(int)) != 0) {
			w->err = 1;
			return;
		}
		tb_put(w, 2, 2); tb_put(w, 16, 5); tb_put(w, 0, 2);
		tb_put(w, 0, 1);
		for (i = 1; i < E; ++i) tb_huff(w, &HuffmanScaleFactorsUnsigned[1], 0);
		return;
	}
	/* Fallback: CLC-style intra field (only valid for channel 0 syntax;
	   callers must not request this for channel 1). */
	if (c != 0) { w->err = 1; return; }
	tb_put(w, 1, 2); tb_put(w, 3, 2);
	for (i = 0; i < E; ++i) tb_put(w, (unsigned)gf->sf[b][c][i], 5);
}

/* Emit a valid spectral region using the real precision/codebook rules.
   Huffman units get repeated valid symbol codes; raw units get deterministic
   signed-width bits; fine units get their overflow bits. */
static void gen_emit_spectrum(TB *w, const GenFrame *gf, int b, int c)
{
	Block blk;
	Channel ch;
	int prec[30], fine[30], cs[RP_MAX_UNITS];
	int Q = BandToQuantUnitCount[gf->band_count[b]];
	int stereo_q = BandToQuantUnitCount[gf->stereo_band[b]];
	int coded = (gf->cci == 2 && gf->primary[b] != c) ? stereo_q : Q;
	int high = gf->rate > 7;
	int max_huff = MaxHuffPrecision[high];
	int i;

	memset(&blk, 0, sizeof(blk));
	blk.QuantizationUnitCount = Q;
	blk.GradientMode = gf->grad_mode[b];
	blk.GradientStartUnit = gf->gsu[b];
	blk.GradientStartValue = gf->gsv[b];
	blk.GradientEndUnit = gf->geu[b];
	blk.GradientEndValue = gf->gev[b];
	blk.GradientBoundary = gf->gbound[b];
	CreateGradient(&blk);
	memset(&ch, 0, sizeof(ch));
	ch.Block = &blk;
	memcpy(ch.ScaleFactors, gf->sf[b][c], sizeof(int) * RP_MAX_UNITS);
	CalculateMask(&ch);
	CalculatePrecisions(&ch);
	memcpy(prec, ch.Precisions, sizeof(prec));
	memcpy(fine, ch.PrecisionsFine, sizeof(fine));

	memset(cs, 0, sizeof(cs));
	if (coded > 1 && !high) {
		int sft[RP_MAX_UNITS];
		int original, avg = 0;
		memcpy(sft, gf->sf[b][c], sizeof(sft));
		original = sft[coded];
		sft[coded] = sft[coded - 1];
		if (coded > 12) { for (i = 0; i < 12; ++i) avg += sft[i]; avg = (avg + 6) / 12; }
		for (i = 8; i < coded; ++i) {
			int mn = Min(sft[i-1], sft[i+1]);
			if (sft[i]-mn >= 3 || sft[i]-sft[i-1]+sft[i]-sft[i+1] >= 3) cs[i] = 1;
		}
		for (i = 12; i < coded; ++i) if (!cs[i]) {
			int mn = Min(sft[i-1], sft[i+1]);
			if (sft[i]-mn >= 2 && sft[i] >= avg - (QuantUnitToCoeffCount[i] == 16 ? 1 : 0)) cs[i] = 1;
		}
		sft[coded] = original;
	}

	for (i = 0; i < coded; ++i) {
		int subN = QuantUnitToCoeffCount[i];
		int precision = prec[i] + 1;
		if (precision <= max_huff) {
			const HuffmanCodebook *h =
				&HuffmanSpectrum[cs[i]][precision][QuantUnitToCodebookIndex[i]];
			int groups = subN >> h->ValueCountPower;
			int sym = 0, j;
			if (h->Length == 0) { w->err = 1; return; }
			while (sym < h->Length && h->Bits[sym] == 0) ++sym;
			for (j = 0; j < groups; ++j) tb_huff(w, h, sym);
		} else {
			int first = QuantUnitToCoeffIndex[i];
			int last = QuantUnitToCoeffIndex[i + 1];
			int j;
			for (j = first; j < last; ++j) {
				unsigned v = (unsigned)((j * 13 + i * 7 + gf->spec_seed + c * 17 + b * 3) &
				                       ((1u << precision) - 1u));
				tb_put(w, v, precision);
			}
		}
	}
	for (i = 0; i < coded; ++i) {
		if (fine[i] > 0) {
			int bits = fine[i] + 1;
			int first = QuantUnitToCoeffIndex[i];
			int last = QuantUnitToCoeffIndex[i + 1];
			int j;
			for (j = first; j < last; ++j) {
				unsigned v = (unsigned)((j * 5 + i * 11 + gf->spec_seed) &
				                       ((1u << bits) - 1u));
				tb_put(w, v, bits);
			}
		}
	}
}

/* Build one complete frame; returns its byte length (already block aligned). */
static size_t gen_build_frame(unsigned char out[2048], const GenFrame *gf)
{
	TB w;
	int b;
	memset(out, 0, 2048);
	w.p = out; w.cap = 2048; w.nbits = 0; w.err = 0;

	for (b = 0; b < (gf->cci == 0 ? 1 : gf->cci == 1 ? 2 : 1); ++b) {
		int nch = (gf->cci == 2) ? 2 : 1;
		int c;
		tb_put(&w, gf->first ? 0 : 1, 1);   /* raw !FirstInSuperframe */
		tb_put(&w, gf->reuse[b] ? 1 : 0, 1);
		if (!gf->reuse[b]) {
			int min_band = MinBandCount[gf->rate > 7];
			tb_put(&w, (unsigned)(gf->band_count[b] - min_band), 4);
			if (gf->cci == 2)
				tb_put(&w, (unsigned)(gf->stereo_band[b] - min_band), 4);
			tb_put(&w, 0, 1); /* BandExtensionEnabled */
		}
		tb_put(&w, (unsigned)gf->grad_mode[b], 2);
		if (gf->grad_mode[b] > 0) {
			tb_put(&w, (unsigned)gf->gsu[b], 5);
			tb_put(&w, (unsigned)gf->gsv[b], 5);
		} else {
			tb_put(&w, (unsigned)gf->gsu[b], 6);
			tb_put(&w, (unsigned)(gf->geu[b] - 1), 6);
			tb_put(&w, (unsigned)gf->gsv[b], 5);
			tb_put(&w, (unsigned)gf->gev[b], 5);
		}
		tb_put(&w, (unsigned)gf->gbound[b], 4);
		if (gf->cci == 2) {
			int sq = BandToQuantUnitCount[gf->stereo_band[b]];
			int qq = BandToQuantUnitCount[gf->band_count[b]];
			int i;
			tb_put(&w, (unsigned)gf->primary[b], 1);
			tb_put(&w, (unsigned)gf->jsign_present[b], 1);
			if (gf->jsign_present[b])
				for (i = sq; i < qq; ++i)
					tb_put(&w, (unsigned)gf->jsigns[b][i], 1);
		}
		tb_put(&w, 0, 1); /* HasExtensionData */
		/* Syntax order is per channel: scale-factor field then that
		   channel's coarse/fine spectral region. */
		for (c = 0; c < nch; ++c) {
			gen_emit_sf(&w, gf, b, c);
			gen_emit_spectrum(&w, gf, b, c);
		}
		tb_align(&w);
		if (w.err) return 0;
	}
	return tb_bytes(&w);
}

/* Decode a built frame with a fresh or persistent handle and check the
   reconstructed SF match the plan (validates the test encoder). */
static int gen_validate_frame(const unsigned char *cfg, const unsigned char *frame,
                              size_t n, const GenFrame *gf, int frame_index,
                              void *handle)
{
	short pcm[MAX_PCM_SHORTS];
	int used = 0;
	(void)cfg;
	int r = Atrac9Decode(handle, frame, pcm, &used);
	if (r != 0 || (size_t)used != n) {
		printf("gen validate fail idx=%d r=%d used=%d n=%zu\n", frame_index, r, used, n);
		return 1;
	}
	{
		Atrac9Handle *h = (Atrac9Handle *)handle;
		int b, nb = (gf->cci == 0 ? 1 : gf->cci == 1 ? 2 : 1);
		for (b = 0; b < nb; ++b) {
			int nch = (gf->cci == 2) ? 2 : 1;
			int c;
			for (c = 0; c < nch; ++c) {
				int u;
				for (u = 0; u < gf->sf_E[b]; ++u)
					if (h->Frame.Blocks[b].Channels[c].ScaleFactors[u] !=
					    gf->sf[b][c][u]) {
						printf("gen SF mismatch idx=%d b=%d c=%d u=%d got %d want %d\n",
						       frame_index, b, c, u,
						       h->Frame.Blocks[b].Channels[c].ScaleFactors[u],
						       gf->sf[b][c][u]);
						return 1;
					}
			}
		}
	}
	return 0;
}

static int case_dep_mono_lowrate_huffman(void)
{
	enum { NF = 8, PKT = 256 };
	static unsigned char input[NF * PKT];
	unsigned char cfg[4], ocfg[4];
	void *h;
	size_t ob = 0;
	int g;
	t_cfg(cfg, 0 /* 11025, low rate, 64 samples */, 0 /* mono */, PKT, 0);
	memset(input, 0, sizeof(input));
	h = Atrac9GetHandle();
	TASK_CHECK(h && Atrac9InitDecoder(h, cfg) == 0);

	for (g = 0; g < NF; ++g) {
		GenFrame gf;
		unsigned char frame[2048];
		size_t n;
		memset(&gf, 0, sizeof(gf));
		gf.rate = 0; gf.cci = 0; gf.first = 1; gf.spec_seed = (unsigned)g * 13u;
		gf.band_count[0] = 3 + (g % 3);   /* bands 3,4,5 -> E 10,12,13 */
		gf.sf_E[0] = BandToQuantUnitCount[gf.band_count[0]];
		gf.grad_mode[0] = 0;
		gf.gsu[0] = 0; gf.geu[0] = 1;
		/* Alternate Huffman-friendly (P small) and fine-bit frames. */
		if (g == 7) { gf.gsv[0] = 0; gf.gev[0] = 0; for (int u = 0; u < gf.sf_E[0]; ++u) gf.sf[0][0][u] = 20 + (u % 10); }
		else { gf.gsv[0] = 12; gf.gev[0] = 12; for (int u = 0; u < gf.sf_E[0]; ++u) gf.sf[0][0][u] = 14 + (u % 3); }
		gf.gbound[0] = 0;
		gf.sf_mode[0][0] = 1; /* CLC L5 */
		n = gen_build_frame(frame, &gf);
		TASK_CHECK(n > 0 && n <= PKT);
		TASK_CHECK(gen_validate_frame(cfg, frame, n, &gf, g, h) == 0);
		memcpy(input + (size_t)g * PKT, frame, n);
	}
	Atrac9ReleaseHandle(h);

	for (unsigned t = 0; t < 3; ++t) { /* NF=8 divides 1,2,4; t=3 also */
		TASK_CHECK(repack_and_check("mono-huff", cfg, input, sizeof(input),
		                           t, NF, 1, 0, ocfg, &ob) == 0);
	}
	/* target 3 (8 frames) exactly matches the whole sequence. */
	TASK_CHECK(repack_and_check("mono-huff-t3", cfg, input, sizeof(input),
	                           3, NF, 1, 0, ocfg, &ob) == 0);
	return 0;
}

static int case_dep_stereo_joint_current(void)
{
	enum { NF = 8, PKT = 512 };
	static unsigned char input[NF * PKT];
	unsigned char cfg[4], ocfg[4];
	void *h;
	size_t ob = 0;
	int g;
	t_cfg(cfg, 0 /* low rate -> Huffman spectrum */, 2 /* one Stereo block */, PKT, 0);
	memset(input, 0, sizeof(input));
	h = Atrac9GetHandle();
	TASK_CHECK(h && Atrac9InitDecoder(h, cfg) == 0);

	for (g = 0; g < NF; ++g) {
		GenFrame gf;
		unsigned char frame[2048];
		size_t n;
		int b = 0, c, u;
		memset(&gf, 0, sizeof(gf));
		gf.rate = 0; gf.cci = 2; gf.first = 1; gf.spec_seed = 100u + (unsigned)g;
		gf.band_count[b] = 4;                 /* raw 1 + minBand 3 */
		gf.stereo_band[b] = (g & 1) ? 3 : 4;  /* vary stereo cutoff */
		gf.sf_E[b] = BandToQuantUnitCount[gf.band_count[b]];
		gf.grad_mode[b] = 0; gf.gsu[b] = 0; gf.geu[b] = 1;
		gf.gsv[b] = 12; gf.gev[b] = 12;
		gf.gbound[b] = 0;
		gf.primary[b] = (g & 1);
		gf.jsign_present[b] = 1;
		{
			int sq = BandToQuantUnitCount[gf.stereo_band[b]];
			int q = gf.sf_E[b];
			for (u = sq; u < q; ++u) gf.jsigns[b][u] = (u + g) & 1;
		}
		for (u = 0; u < gf.sf_E[b]; ++u)
			gf.sf[b][0][u] = 18 + (u % 4);
		if (g & 1) {
			/* ch1 mode 1: distance to current ch0 with arbitrary diffs */
			for (u = 0; u < gf.sf_E[b]; ++u)
				gf.sf[b][1][u] = 22 + (u % 5);
			gf.sf_mode[b][1] = 1;
		} else {
			/* ch1 mode 2: delta with current ch0 on equal sequence */
			memcpy(gf.sf[b][1], gf.sf[b][0], gf.sf_E[b] * sizeof(int));
			gf.sf_mode[b][1] = 2;
		}
		gf.sf_mode[b][0] = 1;                 /* ch0 CLC */
		(void)c;
		n = gen_build_frame(frame, &gf);
		TASK_CHECK(n > 0 && n <= PKT);
		TASK_CHECK(gen_validate_frame(cfg, frame, n, &gf, g, h) == 0);
		memcpy(input + (size_t)g * PKT, frame, n);
	}
	Atrac9ReleaseHandle(h);

	for (unsigned t = 0; t < 4; ++t)
		TASK_CHECK(repack_and_check("stereo", cfg, input, sizeof(input),
		                           t, NF, 1, 0, ocfg, &ob) == 0);
	return 0;
}

/* Source sequences containing original mode-3 time prediction and band
   count changes across reuse boundaries. */
static int case_dep_mode3_and_band_changes(void)
{
	/* --- Part 1: dual-mono pairs with a mode-3 reuse second frame --- */
	{
		enum { PAIRS = 2, PKT = 256, NF = 2 * PAIRS };
		static unsigned char input[PAIRS * PKT];
		unsigned char cfg[4], ocfg[4];
		size_t ob = 0;
		int s;
		t_cfg(cfg, 8, 1, 128, 1);
		memset(input, 0, sizeof(input));
		for (s = 0; s < PAIRS; ++s) {
			unsigned char ordinary[1024], reuse[2048];
			size_t n0, n1;
			GenFrame gf;
			int b, u;
			n0 = fixture_frame(ordinary, 2, 1, (unsigned)(2 * s));
			memcpy(input + (size_t)s * PKT, ordinary, n0);

			memset(&gf, 0, sizeof(gf));
			gf.rate = 8; gf.cci = 1; gf.first = 0; gf.reuse[0] = gf.reuse[1] = 1;
			gf.spec_seed = 77u + (unsigned)s;
			for (b = 0; b < 2; ++b) {
				gf.band_count[b] = 1;
				gf.sf_E[b] = BandToQuantUnitCount[1]; /* 4 */
				gf.grad_mode[b] = 0; gf.gsu[b] = 0; gf.geu[b] = 1;
				gf.gsv[b] = 20; gf.gev[b] = 20; gf.gbound[b] = 0;
				for (u = 0; u < gf.sf_E[b]; ++u) gf.sf[b][0][u] = 30;
				gf.sf_mode[b][0] = 3; /* ch0 mode3 time delta */
				gf.prev_sf[b][0] = gf.sf[b][0]; /* previous frame SF == 30 */
				gf.prev_q[b] = 4;
			}
			n1 = gen_build_frame(reuse, &gf);
			TASK_CHECK(n1 > 0 && n0 + n1 <= PKT);
			memcpy(input + (size_t)s * PKT + n0, reuse, n1);
		}
		for (unsigned t = 0; t < 3; ++t) /* NF=4 -> 1,2,4 */
			TASK_CHECK(repack_and_check("mode3", cfg, input, sizeof(input),
			                           t, NF, 1, 0, ocfg, &ob) == 0);
	}

	/* --- Part 2: mono low-rate pairs with changing band counts and
	       reuse mode-2 second frames; forces alignment-length variation. --- */
	{
		enum { PAIRS = 4, F_CFG = 320, PACK = F_CFG * 2, NF = 2 * PAIRS };
		static unsigned char input[PAIRS * PACK];
		unsigned char cfg[4], ocfg[4];
		size_t ob = 0;
		int s;
		t_cfg(cfg, 0, 0, F_CFG, 1); /* orig 2 frames/sf, packet 640 */
		memset(input, 0, sizeof(input));
		for (s = 0; s < PAIRS; ++s) {
			GenFrame first, second;
			unsigned char f1[2048], f2[2048];
			size_t n1, n2;
			int bands = 3 + s;          /* 3,4,5,6 */
			int E = BandToQuantUnitCount[bands];
			memset(&first, 0, sizeof(first));
			first.rate = 0; first.cci = 0; first.first = 1;
			first.band_count[0] = bands; first.sf_E[0] = E;
			first.grad_mode[0] = 0; first.gsu[0] = 0; first.geu[0] = 1;
			first.gsv[0] = 12; first.gev[0] = 12;
			for (int u = 0; u < E; ++u) first.sf[0][0][u] = 15 + (u % 4);
			first.sf_mode[0][0] = 1;
			first.spec_seed = (unsigned)s;
			n1 = gen_build_frame(f1, &first);
			TASK_CHECK(n1 > 0 && n1 <= PACK);
			memcpy(input + (size_t)s * PACK, f1, n1);

			memset(&second, 0, sizeof(second));
			second.rate = 0; second.cci = 0; second.first = 0;
			second.reuse[0] = 1;
			second.band_count[0] = bands; second.sf_E[0] = E;
			second.grad_mode[0] = 0; second.gsu[0] = 0; second.geu[0] = 1;
			second.gsv[0] = 12; second.gev[0] = 12;
			memcpy(second.sf[0][0], first.sf[0][0], E * sizeof(int));
			second.sf_mode[0][0] = 2; /* original mode 2 time distance */
			second.prev_sf[0][0] = first.sf[0][0];
			second.prev_q[0] = E;
			second.spec_seed = 50u + (unsigned)s;
			n2 = gen_build_frame(f2, &second);
			TASK_CHECK(n2 > 0 && n1 + n2 <= PACK);
			memcpy(input + (size_t)s * PACK + n1, f2, n2);
		}
		for (unsigned t = 0; t < 4; ++t) /* NF=8 -> 1,2,4,8 */
			TASK_CHECK(repack_and_check("bandchange", cfg, input, sizeof(input),
			                           t, NF, 1, 0, ocfg, &ob) == 0);
	}
	return 0;
}

static int case_dep_tail_margin_and_zero_fill(void)
{
	/* Large original tail margin (fixture F=128 vs ~70 byte pair) and a
	   tight packet (F just above content) both must work; output packets
	   must be zero padded to FrameBytes*frames. */
	enum { PAIRS = 4 };
	static unsigned char big[PAIRS * 256];
	unsigned char cfg[4], ocfg[4];
	size_t ob = 0;
	TASK_CHECK(build_fixture_pairs(big, sizeof(big), PAIRS, cfg, 128, 1) == sizeof(big));
	TASK_CHECK(repack_and_check("tail-big", cfg, big, sizeof(big), 0,
	                           2 * PAIRS, 1, 0, ocfg, &ob) == 0);

	/* Tight original FrameBytes: rebuild with F=48 (packet 96) which still
	   holds a fixture pair (~70 bytes) with modest margin. */
	{
		static unsigned char tight[PAIRS * 96];
		unsigned char cfg2[4], ocfg2[4];
		size_t ob2 = 0;
		TASK_CHECK(build_fixture_pairs(tight, sizeof(tight), PAIRS, cfg2, 48, 1)
		           == sizeof(tight));
		TASK_CHECK(repack_and_check("tail-tight", cfg2, tight, sizeof(tight), 1,
		                           2 * PAIRS, 1, 0, ocfg2, &ob2) == 0);
	}
	return 0;
}

/* 256-sample frames at a high sample-rate index (rate 13 = 128 kHz):
   direct-write spectra (no Huffman), wide band/quant-unit counts. */
static int case_dep_frame256_highrate(void)
{
	enum { NF = 8, PKT = 1024 };
	static unsigned char input[NF * PKT];
	unsigned char cfg[4], ocfg[4];
	void *h;
	size_t ob = 0;
	int g;
	static const int bands[NF] = { 8, 10, 12, 14, 16, 12, 10, 8 };
	t_cfg(cfg, 13 /* 128000 Hz, frameSamples=256, high-rate raw spectra */,
	      0 /* mono */, PKT, 0);
	memset(input, 0, sizeof(input));
	h = Atrac9GetHandle();
	TASK_CHECK(h && Atrac9InitDecoder(h, cfg) == 0);
	{
		Atrac9CodecInfo info;
		TASK_CHECK(Atrac9GetCodecInfo(h, &info) == 0);
		TASK_CHECK(info.frameSamples == 256 && info.channels == 1);
	}
	for (g = 0; g < NF; ++g) {
		GenFrame gf;
		unsigned char frame[2048];
		size_t n;
		int b = 0, u;
		memset(&gf, 0, sizeof(gf));
		gf.rate = 13; gf.cci = 0; gf.first = 1; gf.spec_seed = 200u + (unsigned)g;
		gf.band_count[b] = bands[g];
		gf.sf_E[b] = BandToQuantUnitCount[gf.band_count[b]];
		gf.grad_mode[b] = 0; gf.gsu[b] = 0; gf.geu[b] = 1;
		gf.gsv[b] = 10; gf.gev[b] = 10; gf.gbound[b] = 0;
		for (u = 0; u < gf.sf_E[b]; ++u) gf.sf[b][0][u] = 12 + (u % 6);
		gf.sf_mode[b][0] = 1;
		n = gen_build_frame(frame, &gf);
		TASK_CHECK(n > 0 && n <= PKT);
		TASK_CHECK(gen_validate_frame(cfg, frame, n, &gf, g, h) == 0);
		memcpy(input + (size_t)g * PKT, frame, n);
	}
	Atrac9ReleaseHandle(h);
	for (unsigned t = 0; t < 4; ++t)
		TASK_CHECK(repack_and_check("frame256", cfg, input, sizeof(input),
		                           t, NF, 1, 0, ocfg, &ob) == 0);
	return 0;
}

/* ================================================================== */
/* Case group: coding -- independent exhaustive SF field check         */
/* ================================================================== */

struct sf_scenario {
	int ch;
	int E;
	int allow_time;
	int qprev;
	int target[RP_MAX_UNITS];
	int tbase[RP_MAX_UNITS];
	int cur0[RP_MAX_UNITS];
	int expect_tie;
};

/* Oracle: decode a candidate field with the REAL library ReadScaleFactors. */
static int oracle_sf(const struct sf_scenario *sc, const unsigned char *bits,
                     int nbits, int *consumed, int *out_sf)
{
	unsigned char buf[160];
	Block blk;
	Channel *ch;
	BitReaderCxt br;
	At9Status st;
	int nbytes = (nbits + 7) / 8;
	if (nbytes > (int)sizeof(buf)) return -1;
	memset(buf, 0, sizeof(buf));
	memcpy(buf, bits, (size_t)nbytes);
	memset(&blk, 0, sizeof(blk));
	blk.ExtensionUnit = sc->E;
	blk.QuantizationUnitCount = sc->E;
	blk.QuantizationUnitsPrev = sc->qprev;
	blk.FirstInSuperframe = !sc->allow_time;
	blk.ChannelCount = 2;
	blk.Channels[0].Block = &blk;
	blk.Channels[1].Block = &blk;
	memcpy(blk.Channels[0].ScaleFactors, sc->cur0, sizeof(int) * RP_MAX_UNITS);
	ch = &blk.Channels[sc->ch];
	ch->Block = &blk;
	ch->ChannelIndex = sc->ch;
	memcpy(ch->ScaleFactorsPrev, sc->tbase, sizeof(int) * RP_MAX_UNITS);
	InitBitReaderCxt(&br, buf);
	st = ReadScaleFactors(ch, &br);
	*consumed = br.Position;
	memcpy(out_sf, ch->ScaleFactors, sizeof(int) * sc->E);
	return st == ERR_SUCCESS ? 0 : (int)st;
}

static int lex_bits_less(const unsigned char *a, int na,
                         const unsigned char *b, int nb)
{
	int i;
	if (na != nb) return na < nb;
	for (i = 0; i < na; ++i) {
		int ba = (a[i >> 3] >> (7 - (i & 7))) & 1;
		int bb = (b[i >> 3] >> (7 - (i & 7))) & 1;
		if (ba != bb) return ba < bb;
	}
	return 0;
}

/* Independent brute-force enumerator over every legal parameter tuple for
   the scenario; every candidate is accepted only via the real decoder.
   Returns the lex-smallest shortest matching field in best_*. */
static int brute_best_sf(const struct sf_scenario *sc,
                         unsigned char *best, int *best_len, int *candidates,
                         int *tie_count)
{
	unsigned char cbuf[160];
	int have = 0, ties = 0;
	int mode, p, i;
	*candidates = 0; *tie_count = 0;

	for (mode = 0; mode < 4; ++mode) {
		/* Skip modes forbidden by the new-boundary rule / channel syntax. */
		if (sc->ch == 0 && (mode == 2 || mode == 3) && !sc->allow_time) continue;
		if (sc->ch == 1 && mode == 3 && !sc->allow_time) continue;
		if (sc->ch == 0 && mode == 1) {
			/* CLC: enumerate selector + base + raw values derived target. */
			for (p = 0; p < 4; ++p) {
				int L = p + 2, range = 1 << L;
				int nb = (L < 5) ? 32 : 1;
				int bv;
				for (bv = 0; bv < nb; ++bv) {
					int ok = 1, sf[RP_MAX_UNITS], consumed;
					int st;
					TB w;
					memset(cbuf, 0, sizeof(cbuf));
					w.p = cbuf; w.cap = sizeof(cbuf); w.nbits = 0; w.err = 0;
					tb_put(&w, 1, 2); tb_put(&w, (unsigned)p, 2);
					if (L < 5) tb_put(&w, (unsigned)bv, 5);
					for (i = 0; i < sc->E; ++i) {
						int v = sc->target[i] - bv;
						if (v < 0 || v >= range) { ok = 0; break; }
						tb_put(&w, (unsigned)v, L);
					}
					if (!ok || w.err) continue;
					(*candidates)++;
					st = oracle_sf(sc, cbuf, (int)w.nbits, &consumed, sf);
					if (st != 0 || consumed != (int)w.nbits) continue;
					for (i = 0; i < sc->E; ++i) if (sf[i] != sc->target[i]) { ok = 0; break; }
					if (!ok) continue;
					if (have && (int)w.nbits == *best_len) ties++;
					if (!have || (int)w.nbits < *best_len ||
					    ((int)w.nbits == *best_len &&
					     lex_bits_less(cbuf, (int)w.nbits, best, *best_len))) {
						memcpy(best, cbuf, (w.nbits + 7) / 8);
						*best_len = (int)w.nbits; have = 1;
					}
				}
			}
			continue;
		}
		if (sc->ch == 1 && (mode == 1 || mode == 2)) {
			/* Current-channel-0 prediction. */
			if (mode == 1) {
				for (p = 0; p < 4; ++p) {
					int L = p + 2;
					const HuffmanCodebook *h = &HuffmanScaleFactorsSigned[L];
					int ok = 1, sf[RP_MAX_UNITS], consumed;
					TB w;
					memset(cbuf, 0, sizeof(cbuf));
					w.p = cbuf; w.cap = sizeof(cbuf); w.nbits = 0; w.err = 0;
					tb_put(&w, 1, 2); tb_put(&w, (unsigned)p, 2);
					for (i = 0; i < sc->E; ++i) {
						int diff = (sc->target[i] - sc->cur0[i]) & 31;
						int half = 1 << (L - 1), d, sym;
						if (diff < half) d = diff;
						else if (diff >= 32 - half) d = diff - 32;
						else { ok = 0; break; }
						sym = d & ((1 << L) - 1);
						if (sym >= h->Length || h->Bits[sym] == 0) { ok = 0; break; }
						tb_huff(&w, h, sym);
					}
					if (!ok || w.err) continue;
					(*candidates)++;
					if (oracle_sf(sc, cbuf, (int)w.nbits, &consumed, sf) != 0 ||
					    consumed != (int)w.nbits) continue;
					for (i = 0; i < sc->E; ++i) if (sf[i] != sc->target[i]) { ok = 0; break; }
					if (!ok) continue;
					if (have && (int)w.nbits == *best_len) ties++;
					if (!have || (int)w.nbits < *best_len ||
					    ((int)w.nbits == *best_len &&
					     lex_bits_less(cbuf, (int)w.nbits, best, *best_len))) {
						memcpy(best, cbuf, (w.nbits + 7) / 8);
						*best_len = (int)w.nbits; have = 1;
					}
				}
			} else {
				for (p = 0; p < 32; ++p) {
					int base = p - 16, sel;
					for (sel = 0; sel < 4; ++sel) {
						int L = sel + 1, range = 1 << L;
						const HuffmanCodebook *h = &HuffmanScaleFactorsUnsigned[L];
						int chain[RP_MAX_UNITS], ok = 1, sf[RP_MAX_UNITS], consumed;
						TB w;
						memset(cbuf, 0, sizeof(cbuf));
						w.p = cbuf; w.cap = sizeof(cbuf); w.nbits = 0; w.err = 0;
						tb_put(&w, 2, 2); tb_put(&w, (unsigned)p, 5); tb_put(&w, (unsigned)sel, 2);
						for (i = 0; i < sc->E; ++i) {
							chain[i] = sc->target[i] - base - sc->cur0[i];
							if (chain[i] < 0 || chain[i] >= range) { ok = 0; break; }
						}
						if (!ok) continue;
						tb_put(&w, (unsigned)chain[0], L);
						for (i = 1; i < sc->E; ++i) {
							int d = (chain[i] - chain[i-1]) & (range - 1);
							if (d >= h->Length || h->Bits[d] == 0) { ok = 0; break; }
							tb_huff(&w, h, d);
						}
						if (!ok || w.err) continue;
						(*candidates)++;
						if (oracle_sf(sc, cbuf, (int)w.nbits, &consumed, sf) != 0 ||
						    consumed != (int)w.nbits) continue;
						for (i = 0; i < sc->E; ++i) if (sf[i] != sc->target[i]) { ok = 0; break; }
						if (!ok) continue;
						if (have && (int)w.nbits == *best_len) ties++;
						if (!have || (int)w.nbits < *best_len ||
						    ((int)w.nbits == *best_len &&
						     lex_bits_less(cbuf, (int)w.nbits, best, *best_len))) {
							memcpy(best, cbuf, (w.nbits + 7) / 8);
							*best_len = (int)w.nbits; have = 1;
						}
					}
				}
			}
			continue;
		}
		if (mode == 0) {
			/* VLC delta + weights, both channels. */
			int wi, bv;
			for (wi = 0; wi < 8; ++wi)
				for (bv = 0; bv < 32; ++bv) {
					int sel;
					for (sel = 0; sel < 4; ++sel) {
						int L = sel + 3, range = 1 << L;
						const HuffmanCodebook *h = &HuffmanScaleFactorsUnsigned[L];
						int chain[RP_MAX_UNITS], ok = 1, sf[RP_MAX_UNITS], consumed;
						TB w;
						memset(cbuf, 0, sizeof(cbuf));
						w.p = cbuf; w.cap = sizeof(cbuf); w.nbits = 0; w.err = 0;
						tb_put(&w, 0, 2); tb_put(&w, (unsigned)wi, 3);
						tb_put(&w, (unsigned)bv, 5); tb_put(&w, (unsigned)sel, 2);
						for (i = 0; i < sc->E; ++i) {
							chain[i] = sc->target[i] - bv + ScaleFactorWeights[wi][i];
							if (chain[i] < 0 || chain[i] >= range) { ok = 0; break; }
						}
						if (!ok) continue;
						tb_put(&w, (unsigned)chain[0], L);
						for (i = 1; i < sc->E; ++i) {
							int d = (chain[i] - chain[i-1]) & (range - 1);
							if (d >= h->Length || h->Bits[d] == 0) { ok = 0; break; }
							tb_huff(&w, h, d);
						}
						if (!ok || w.err) continue;
						(*candidates)++;
						if (oracle_sf(sc, cbuf, (int)w.nbits, &consumed, sf) != 0 ||
						    consumed != (int)w.nbits) continue;
						for (i = 0; i < sc->E; ++i) if (sf[i] != sc->target[i]) { ok = 0; break; }
						if (!ok) continue;
						if (have && (int)w.nbits == *best_len) ties++;
						if (!have || (int)w.nbits < *best_len ||
						    ((int)w.nbits == *best_len &&
						     lex_bits_less(cbuf, (int)w.nbits, best, *best_len))) {
							memcpy(best, cbuf, (w.nbits + 7) / 8);
							*best_len = (int)w.nbits; have = 1;
						}
					}
				}
			continue;
		}
		/* Time distance (ch0 mode2 / ch1 mode3) and time delta-base
		   (ch0 mode3); ch1 mode3 is distance. */
		if (mode == 2 && sc->ch == 0) {
			for (p = 0; p < 4; ++p) {
				int L = p + 2;
				const HuffmanCodebook *h = &HuffmanScaleFactorsSigned[L];
				int uc = Min(sc->E, sc->qprev), ok = 1, sf[RP_MAX_UNITS], consumed;
				TB w;
				memset(cbuf, 0, sizeof(cbuf));
				w.p = cbuf; w.cap = sizeof(cbuf); w.nbits = 0; w.err = 0;
				tb_put(&w, 2, 2); tb_put(&w, (unsigned)p, 2);
				for (i = 0; i < uc; ++i) {
					int diff = (sc->target[i] - sc->tbase[i]) & 31;
					int half = 1 << (L - 1), d, sym;
					if (diff < half) d = diff;
					else if (diff >= 32 - half) d = diff - 32;
					else { ok = 0; break; }
					sym = d & ((1 << L) - 1);
					if (sym >= h->Length || h->Bits[sym] == 0) { ok = 0; break; }
					tb_huff(&w, h, sym);
				}
				if (!ok) continue;
				for (i = uc; i < sc->E; ++i) tb_put(&w, (unsigned)sc->target[i], 5);
				if (w.err) continue;
				(*candidates)++;
				if (oracle_sf(sc, cbuf, (int)w.nbits, &consumed, sf) != 0 ||
				    consumed != (int)w.nbits) continue;
				for (i = 0; i < sc->E; ++i) if (sf[i] != sc->target[i]) { ok = 0; break; }
				if (!ok) continue;
				if (have && (int)w.nbits == *best_len) ties++;
				if (!have || (int)w.nbits < *best_len ||
				    ((int)w.nbits == *best_len &&
				     lex_bits_less(cbuf, (int)w.nbits, best, *best_len))) {
					memcpy(best, cbuf, (w.nbits + 7) / 8);
					*best_len = (int)w.nbits; have = 1;
				}
			}
			continue;
		}
		if (mode == 3 && sc->ch == 0) {
			for (p = 0; p < 32; ++p) {
				int base = p - 16, sel;
				for (sel = 0; sel < 4; ++sel) {
					int L = sel + 1, range = 1 << L;
					const HuffmanCodebook *h = &HuffmanScaleFactorsUnsigned[L];
					int uc = Min(sc->E, sc->qprev), chain[RP_MAX_UNITS];
					int ok = 1, sf[RP_MAX_UNITS], consumed;
					TB w;
					memset(cbuf, 0, sizeof(cbuf));
					w.p = cbuf; w.cap = sizeof(cbuf); w.nbits = 0; w.err = 0;
					tb_put(&w, 3, 2); tb_put(&w, (unsigned)p, 5); tb_put(&w, (unsigned)sel, 2);
					for (i = 0; i < uc; ++i) {
						chain[i] = sc->target[i] - base - sc->tbase[i];
						if (chain[i] < 0 || chain[i] >= range) { ok = 0; break; }
					}
					if (!ok) continue;
					tb_put(&w, (unsigned)chain[0], L);
					for (i = 1; i < uc; ++i) {
						int d = (chain[i] - chain[i-1]) & (range - 1);
						if (d >= h->Length || h->Bits[d] == 0) { ok = 0; break; }
						tb_huff(&w, h, d);
					}
					if (!ok) continue;
					for (i = uc; i < sc->E; ++i) tb_put(&w, (unsigned)sc->target[i], 5);
					if (w.err) continue;
					(*candidates)++;
					if (oracle_sf(sc, cbuf, (int)w.nbits, &consumed, sf) != 0 ||
					    consumed != (int)w.nbits) continue;
					for (i = 0; i < sc->E; ++i) if (sf[i] != sc->target[i]) { ok = 0; break; }
					if (!ok) continue;
					if (have && (int)w.nbits == *best_len) ties++;
					if (!have || (int)w.nbits < *best_len ||
					    ((int)w.nbits == *best_len &&
					     lex_bits_less(cbuf, (int)w.nbits, best, *best_len))) {
						memcpy(best, cbuf, (w.nbits + 7) / 8);
						*best_len = (int)w.nbits; have = 1;
					}
				}
			}
			continue;
		}
		if (mode == 3 && sc->ch == 1) {
			for (p = 0; p < 4; ++p) {
				int L = p + 2;
				const HuffmanCodebook *h = &HuffmanScaleFactorsSigned[L];
				int uc = Min(sc->E, sc->qprev), ok = 1, sf[RP_MAX_UNITS], consumed;
				TB w;
				memset(cbuf, 0, sizeof(cbuf));
				w.p = cbuf; w.cap = sizeof(cbuf); w.nbits = 0; w.err = 0;
				tb_put(&w, 3, 2); tb_put(&w, (unsigned)p, 2);
				for (i = 0; i < uc; ++i) {
					int diff = (sc->target[i] - sc->tbase[i]) & 31;
					int half = 1 << (L - 1), d, sym;
					if (diff < half) d = diff;
					else if (diff >= 32 - half) d = diff - 32;
					else { ok = 0; break; }
					sym = d & ((1 << L) - 1);
					if (sym >= h->Length || h->Bits[sym] == 0) { ok = 0; break; }
					tb_huff(&w, h, sym);
				}
				if (!ok) continue;
				for (i = uc; i < sc->E; ++i) tb_put(&w, (unsigned)sc->target[i], 5);
				if (w.err) continue;
				(*candidates)++;
				if (oracle_sf(sc, cbuf, (int)w.nbits, &consumed, sf) != 0 ||
				    consumed != (int)w.nbits) continue;
				for (i = 0; i < sc->E; ++i) if (sf[i] != sc->target[i]) { ok = 0; break; }
				if (!ok) continue;
				if (have && (int)w.nbits == *best_len) ties++;
				if (!have || (int)w.nbits < *best_len ||
				    ((int)w.nbits == *best_len &&
				     lex_bits_less(cbuf, (int)w.nbits, best, *best_len))) {
					memcpy(best, cbuf, (w.nbits + 7) / 8);
					*best_len = (int)w.nbits; have = 1;
				}
			}
		}
	}
	/* ties counts equal-length competitor events while scanning; the
	   lex-min selection above is the authoritative tie resolution and is
	   compared bit-for-bit against the library optimizer by the caller. */
	*tie_count = ties;
	return have ? 0 : 1;
}

static int case_coding_sf_exhaustive(void)
{
	struct sf_scenario sc[16];
	unsigned char optbits[256];
	int optlen = 0, i, ns = 0, tie_seen = 0;
	void *hinit;
	/* Ensure Huffman lookups are initialized even if run first. */
	{
		unsigned char cfg[4];
		t_cfg(cfg, 0, 0, 128, 0);
		hinit = Atrac9GetHandle();
		TASK_CHECK(hinit && Atrac9InitDecoder(hinit, cfg) == 0);
		Atrac9ReleaseHandle(hinit);
	}

	/* Scenario matrix: boundary mode2/3, stereo current prediction,
	   band-count tails (qprev < E), and larger sequences. */
	memset(sc, 0, sizeof(sc));
	/* S0: fixture ordinary SF, new boundary -> no time prediction. */
	sc[ns].ch = 0; sc[ns].E = 4; sc[ns].allow_time = 0; sc[ns].qprev = 4;
	for (i = 0; i < 4; ++i) { sc[ns].target[i] = 30; sc[ns].tbase[i] = 30; sc[ns].cur0[i] = 0; }
	ns++;
	/* S1: same sequence allowed time against identical prev (orig mode2). */
	sc[ns] = sc[0]; sc[ns].allow_time = 1; ns++;
	/* S2: mode3-style delta sequence with differing baseline. */
	sc[ns].ch = 0; sc[ns].E = 5; sc[ns].allow_time = 1; sc[ns].qprev = 5;
	{
		int tg[5] = {10, 12, 11, 15, 14};
		int bs[5] = {10, 12, 11, 15, 14};
		for (i = 0; i < 5; ++i) { sc[ns].target[i] = tg[i]; sc[ns].tbase[i] = bs[i]; }
	}
	ns++;
	/* S3: stereo ch1 current prediction, new boundary. */
	sc[ns].ch = 1; sc[ns].E = 4; sc[ns].allow_time = 0; sc[ns].qprev = 4;
	for (i = 0; i < 4; ++i) { sc[ns].target[i] = 25; sc[ns].cur0[i] = 20; }
	ns++;
	/* S4: stereo ch1 current with varying values. */
	sc[ns].ch = 1; sc[ns].E = 6; sc[ns].allow_time = 0;
	for (i = 0; i < 6; ++i) { sc[ns].target[i] = 18 + (i * 3) % 12; sc[ns].cur0[i] = 10 + (i * 5) % 14; }
	ns++;
	/* S5: ch0 time distance with qprev=8 < E=10 (raw tails). */
	sc[ns].ch = 0; sc[ns].E = 10; sc[ns].allow_time = 1; sc[ns].qprev = 8;
	for (i = 0; i < 10; ++i) sc[ns].target[i] = 5 + (i * 7) % 27;
	for (i = 0; i < 8; ++i) sc[ns].tbase[i] = (sc[ns].target[i] + 3 * i) % 32;
	ns++;
	/* S6: ch1 own time mode3 with tail. */
	sc[ns].ch = 1; sc[ns].E = 10; sc[ns].allow_time = 1; sc[ns].qprev = 8;
	for (i = 0; i < 10; ++i) sc[ns].target[i] = 8 + (i * 11) % 24;
	for (i = 0; i < 8; ++i) sc[ns].tbase[i] = (sc[ns].target[i] + 2) % 32;
	for (i = 0; i < 10; ++i) sc[ns].cur0[i] = sc[ns].target[i];
	ns++;
	/* S7: larger intra sequence E=16. */
	sc[ns].ch = 0; sc[ns].E = 16; sc[ns].allow_time = 0;
	for (i = 0; i < 16; ++i) sc[ns].target[i] = (i * 13 + 7) % 32;
	ns++;
	/* S8: tiny E=1 blind-friendly tie hunting. */
	sc[ns].ch = 0; sc[ns].E = 1; sc[ns].allow_time = 0;
	sc[ns].target[0] = 7; ns++;
	/* S9: ch1 E=1 current. */
	sc[ns].ch = 1; sc[ns].E = 1; sc[ns].allow_time = 0;
	sc[ns].target[0] = 3; sc[ns].cur0[0] = 2; ns++;
	/* S10: constant high SF (fixture ordinary style) ch0 intra. */
	sc[ns].ch = 0; sc[ns].E = 8; sc[ns].allow_time = 0;
	for (i = 0; i < 8; ++i) sc[ns].target[i] = 30; ns++;
	/* S11: ch0 allowed time with identical long base (mode2 winner). */
	sc[ns].ch = 0; sc[ns].E = 16; sc[ns].allow_time = 1; sc[ns].qprev = 16;
	for (i = 0; i < 16; ++i) { sc[ns].target[i] = 12 + (i % 5); sc[ns].tbase[i] = sc[ns].target[i]; }
	ns++;

	for (i = 0; i < ns; ++i) {
		unsigned char brute_bits[160];
		int brute_len = -1, ncand = 0, ties = 0;
		int sf[RP_MAX_UNITS], consumed;
		int st;
		memset(brute_bits, 0, sizeof(brute_bits));
		TASK_CHECK(brute_best_sf(&sc[i], brute_bits, &brute_len, &ncand, &ties) == 0);
		TASK_CHECK(brute_len > 0 && ncand > 0);
		if (ties > 0) tie_seen = 1;

		optlen = 0;
		TASK_CHECK(At9RepackOptimizeScaleFactors(
			sc[i].ch, sc[i].E, sc[i].target, sc[i].allow_time,
			sc[i].allow_time ? sc[i].tbase : 0, sc[i].qprev,
			(sc[i].ch == 1) ? sc[i].cur0 : 0,
			optbits, sizeof(optbits), &optlen) == RP_OK);
		TASK_CHECK(optlen == brute_len);
		TASK_CHECK(bit_cmp(optbits, 0, brute_bits, 0, optlen) == 0);

		/* The optimizer's own choice must decode exactly to target via
		   the real library decoder. */
		st = oracle_sf(&sc[i], optbits, optlen, &consumed, sf);
		TASK_CHECK(st == 0 && consumed == optlen);
		for (int u = 0; u < sc[i].E; ++u) TASK_CHECK(sf[u] == sc[i].target[u]);
		printf("  sf-scenario %2d ch=%d E=%2d time=%d best=%3d bits candidates=%d ties=%d\n",
		       i, sc[i].ch, sc[i].E, sc[i].allow_time, optlen, ncand, ties);
	}
	/* The matrix must actually exercise equal-length tie decisions. */
	TASK_CHECK(tie_seen == 1);
	return 0;
}

static int case_coding_boundary_modes_end_to_end(void)
{
	/* A 4-frame dual-mono stream whose odd frames use original mode 2;
	   regroup to target 0 (every frame first) and target 1 (pairs kept).
	   The repacked target-0 stream may not use time prediction on the
	   formerly-predictive frames; decode must still be sample identical. */
	enum { PAIRS = 4 };
	static unsigned char input[PAIRS * 256];
	unsigned char cfg[4], ocfg[4];
	size_t ob = 0;
	TASK_CHECK(build_fixture_pairs(input, sizeof(input), PAIRS, cfg, 128, 1)
	           == sizeof(input));
	TASK_CHECK(repack_and_check("boundary-t0", cfg, input, sizeof(input), 0,
	                           2 * PAIRS, 1, 0, ocfg, &ob) == 0);
	TASK_CHECK(repack_and_check("boundary-t1", cfg, input, sizeof(input), 1,
	                           2 * PAIRS, 1, 0, ocfg, &ob) == 0);

	/* Directly verify that at target 0 the optimizer refuses time modes
	   for a mode-2-style scenario while accepting them when allowed. */
	{
		int target[4] = {30, 30, 30, 30};
		int base[4] = {30, 30, 30, 30};
		unsigned char b0[64], b1[64];
		int l0 = 0, l1 = 0;
		TASK_CHECK(At9RepackOptimizeScaleFactors(0, 4, target, 0, 0, 4, 0,
		                                        b0, sizeof b0, &l0) == 0);
		TASK_CHECK(At9RepackOptimizeScaleFactors(0, 4, target, 1, base, 4, 0,
		                                        b1, sizeof b1, &l1) == 0);
		TASK_CHECK(l1 < l0); /* time mode-2 field (8 bits) beats intra */
		/* The time-allowed winner must start with mode bits 10 (mode 2). */
		TASK_CHECK(((b1[0] >> 6) & 3) == 2);
		/* The boundary (no-time) winner must start with an intra mode. */
		unsigned mode0 = (b0[0] >> 6) & 3;
		TASK_CHECK(mode0 == 0 || mode0 == 1);
	}
	return 0;
}

/* ================================================================== */
/* Case group: atomicity / validation / bounds                        */
/* ================================================================== */

static int case_atomic_corrupt_packet(void)
{
	enum { PAIRS = 4 };
	static unsigned char input[PAIRS * 256 + 64];
	unsigned char cfg[4], ocfg[4] = {0x11, 0x22, 0x33, 0x44};
	unsigned char *out;
	size_t ob = 0x12345678u;
	int rc;
	TASK_CHECK(build_fixture_pairs(input, PAIRS * 256, PAIRS, cfg, 128, 1)
	           == PAIRS * 256);

	out = malloc(1 << 20);
	TASK_CHECK(out != 0);
	memset(out, 0xA5, 1 << 20);

	/* Corrupt the LAST superframe's first frame band-count field so the
	   strict parser rejects it (BandCount 9 > max 8 at rate index 8). */
	input[(PAIRS - 1) * 256 + 0] |= 0x04;
	rc = Atrac9Repack(cfg, input, PAIRS * 256, 0, out, 1 << 20, &ob, ocfg);
	TASK_CHECK(rc != 0);
	TASK_CHECK(ob == 0x12345678u);
	TASK_CHECK(ocfg[0] == 0x11 && ocfg[1] == 0x22 &&
	           ocfg[2] == 0x33 && ocfg[3] == 0x44);
	{
		int untouched = 1;
		for (size_t i = 0; i < 4096; ++i) if (out[i] != 0xA5) { untouched = 0; break; }
		TASK_CHECK(untouched);
	}
	free(out);

	/* Corrupt a MIDDLE packet too: no prefix may be written. */
	{
		unsigned char *out2 = malloc(1 << 20);
		size_t ob2 = 0xDEADBEEFu;
		unsigned char oc2[4] = {1, 2, 3, 4};
		TASK_CHECK(out2 != 0);
		memset(out2, 0x5A, 1 << 20);
		/* Rebuild clean then corrupt superframe index 1. */
		TASK_CHECK(build_fixture_pairs(input, PAIRS * 256, PAIRS, cfg, 128, 1)
		           == PAIRS * 256);
		input[1 * 256 + 0] |= 0x04;
		rc = Atrac9Repack(cfg, input, PAIRS * 256, 2, out2, 1 << 20, &ob2, oc2);
		TASK_CHECK(rc != 0);
		TASK_CHECK(ob2 == 0xDEADBEEFu);
		TASK_CHECK(oc2[0] == 1 && oc2[3] == 4);
		{
			int untouched = 1;
			for (size_t i = 0; i < 4096; ++i) if (out2[i] != 0x5A) { untouched = 0; break; }
			TASK_CHECK(untouched);
		}
		free(out2);
	}
	return 0;
}

static int case_atomic_arguments_and_disabled_formats(void)
{
	static unsigned char input[8 * 256];
	unsigned char cfg[4], ocfg[4];
	unsigned char out[4096];
	size_t ob = 7;
	int rc;
	TASK_CHECK(build_fixture_pairs(input, sizeof(input), 8, cfg, 128, 1)
	           == sizeof(input));

	/* Bad target index. */
	rc = Atrac9Repack(cfg, input, sizeof(input), 4, out, sizeof(out), &ob, ocfg);
	TASK_CHECK(rc != 0 && ob == 7);

	/* Length not a multiple of SuperframeSize (256). */
	rc = Atrac9Repack(cfg, input, sizeof(input) - 1, 0, out, sizeof(out), &ob, ocfg);
	TASK_CHECK(rc != 0);

	/* Empty input. */
	rc = Atrac9Repack(cfg, input, 0, 0, out, sizeof(out), &ob, ocfg);
	TASK_CHECK(rc != 0);

	/* NULL pointers. */
	TASK_CHECK(Atrac9Repack(0, input, sizeof(input), 0, out, sizeof(out), &ob, ocfg) != 0);
	TASK_CHECK(Atrac9Repack(cfg, 0, sizeof(input), 0, out, sizeof(out), &ob, ocfg) != 0);
	TASK_CHECK(Atrac9Repack(cfg, input, sizeof(input), 0, 0, sizeof(out), &ob, ocfg) != 0);
	TASK_CHECK(Atrac9Repack(cfg, input, sizeof(input), 0, out, sizeof(out), 0, ocfg) != 0);
	TASK_CHECK(Atrac9Repack(cfg, input, sizeof(input), 0, out, sizeof(out), &ob, 0) != 0);

	/* Bad config header / validation bit. */
	{
		unsigned char bad[4] = {0x00, cfg[1], cfg[2], cfg[3]};
		rc = Atrac9Repack(bad, input, sizeof(input), 0, out, sizeof(out), &ob, ocfg);
		TASK_CHECK(rc != 0);
		bad[0] = 0xFE; bad[1] |= 0x01; /* validation bit */
		rc = Atrac9Repack(bad, input, sizeof(input), 0, out, sizeof(out), &ob, ocfg);
		TASK_CHECK(rc != 0);
	}

	/* LFE-containing channel config index 3 is disabled. */
	{
		unsigned char lfe_cfg[4];
		unsigned char lfe_in[256];
		t_cfg(lfe_cfg, 8, 3 /* Stereo,Mono,LFE,Stereo */, 128, 0);
		memset(lfe_in, 0, sizeof(lfe_in));
		rc = Atrac9Repack(lfe_cfg, lfe_in, sizeof(lfe_in), 0, out, sizeof(out), &ob, ocfg);
		TASK_CHECK(rc != 0);
	}

	/* BEX-enabled block is rejected. */
	{
		unsigned char bex_cfg[4];
		unsigned char bex_in[64];
		TB w;
		t_cfg(bex_cfg, 8, 0, 64, 0);
		memset(bex_in, 0, sizeof(bex_in));
		w.p = bex_in; w.cap = sizeof(bex_in); w.nbits = 0; w.err = 0;
		tb_put(&w, 0, 1); /* first */
		tb_put(&w, 0, 1); /* no reuse */
		tb_put(&w, 0, 4); /* band raw 0 -> BandCount 1 (high rate min 1) */
		tb_put(&w, 1, 1); /* BandExtensionEnabled */
		rc = Atrac9Repack(bex_cfg, bex_in, sizeof(bex_in), 0, out, sizeof(out), &ob, ocfg);
		TASK_CHECK(rc != 0);
	}

	/* Generic extension-data flag is rejected. */
	{
		unsigned char ext_cfg[4];
		unsigned char ext_in[64];
		TB w;
		t_cfg(ext_cfg, 8, 0, 64, 0);
		memset(ext_in, 0, sizeof(ext_in));
		w.p = ext_in; w.cap = sizeof(ext_in); w.nbits = 0; w.err = 0;
		tb_put(&w, 0, 1); /* first */
		tb_put(&w, 0, 1); /* no reuse */
		tb_put(&w, 0, 4); /* band raw */
		tb_put(&w, 0, 1); /* no BEX */
		/* gradient mode 0: 6+6+5+5+4 = 26 bits (fixture used start/end 0) */
		tb_put(&w, 0, 2);
		tb_put(&w, 0, 6); /* start unit */
		tb_put(&w, 0, 6); /* end unit - 1 */
		tb_put(&w, 20, 5);
		tb_put(&w, 20, 5);
		tb_put(&w, 0, 4); /* boundary */
		tb_put(&w, 1, 1); /* HasExtensionData */
		rc = Atrac9Repack(ext_cfg, ext_in, sizeof(ext_in), 0, out, sizeof(out), &ob, ocfg);
		TASK_CHECK(rc != 0);
	}

	/* Divisibility: 16 frames with target 3 works; an 8-frame... use a
	   6-frame-ish geometry via one pair? Here 8 fixture pairs = 16 frames
	   is divisible by all; craft a 2-source-superframe (4 frames) input
	   and request target 3 (8) -> geometry failure. */
	{
		static unsigned char four[2 * 256];
		unsigned char c4[4];
		size_t n = build_fixture_pairs(four, sizeof(four), 2, c4, 128, 1);
		TASK_CHECK(n == sizeof(four));
		rc = Atrac9Repack(c4, four, n, 3, out, sizeof(out), &ob, ocfg);
		TASK_CHECK(rc != 0);
	}
	return 0;
}

static int case_atomic_short_capacity_retry(void)
{
	enum { PAIRS = 2 };
	static unsigned char input[PAIRS * 256];
	unsigned char cfg[4], ocfg[4];
	unsigned char *out;
	size_t ob = 0xABCDEF00u;
	int rc;
	TASK_CHECK(build_fixture_pairs(input, sizeof(input), PAIRS, cfg, 128, 1)
	           == sizeof(input));

	/* Too-small capacity: failure and all caller state preserved. */
	out = malloc(64);
	TASK_CHECK(out != 0);
	memset(out, 0x77, 64);
	memset(ocfg, 0xEE, 4);
	rc = Atrac9Repack(cfg, input, sizeof(input), 0, out, 16, &ob, ocfg);
	TASK_CHECK(rc != 0);
	TASK_CHECK(ob == 0xABCDEF00u);
	TASK_CHECK(ocfg[0] == 0xEE && ocfg[3] == 0xEE);
	{
		int ok = 1; for (int i = 0; i < 64; ++i) if (out[i] != 0x77) ok = 0;
		TASK_CHECK(ok);
	}
	free(out);

	/* Retry with a large buffer: success. */
	out = calloc(1, 1 << 16);
	ob = 0;
	memset(ocfg, 0, 4);
	rc = Atrac9Repack(cfg, input, sizeof(input), 0, out, 1 << 16, &ob, ocfg);
	TASK_CHECK(rc == 0);
	TASK_CHECK(ob > 0 && ob <= (size_t)(1 << 16));
	TASK_CHECK(cfg_field(ocfg, 27, 2) == 0);

	/* Exact-capacity call with a guard canary right after the buffer.
	   Reuse the target-0 result size ob from the successful retry above. */
	{
		unsigned char *guarded = malloc(ob + 64);
		size_t ob2 = 0;
		unsigned char oc2[4];
		int canary_ok;
		TASK_CHECK(guarded != 0);
		memset(guarded + ob, 0xC3, 64);
		rc = Atrac9Repack(cfg, input, sizeof(input), 0, guarded, ob, &ob2, oc2);
		TASK_CHECK(rc == 0);
		TASK_CHECK(ob2 == ob);
		canary_ok = 1;
		for (size_t i = 0; i < 64; ++i) if (guarded[ob + i] != 0xC3) canary_ok = 0;
		TASK_CHECK(canary_ok);
		free(guarded);
	}
	free(out);
	return 0;
}

static int case_atomic_sentinels_and_long_stream(void)
{
	/* Out-of-bounds sentinels around input and output. */
	{
		enum { PAIRS = 4 };                 /* 8 frames, divisible by target 2 */
		size_t inbytes = PAIRS * 256;
		unsigned char *in = malloc(inbytes + 64);
		unsigned char cfg[4], ocfg[4];
		unsigned char *out;
		size_t ob = 0;
		int rc;
		TASK_CHECK(in != 0);
		TASK_CHECK(build_fixture_pairs(in, inbytes, PAIRS, cfg, 128, 1) == inbytes);
		memset(in + inbytes, 0xCC, 64);
		out = malloc(1 << 20);
		TASK_CHECK(out != 0);
		memset(out, 0x11, 1 << 20);
		rc = Atrac9Repack(cfg, in, inbytes, 2, out, 1 << 20, &ob, ocfg);
		TASK_CHECK(rc == 0 && ob > 0);
		{
			int in_guard = 1;
			for (int i = 0; i < 64; ++i) if (in[inbytes + i] != 0xCC) in_guard = 0;
			TASK_CHECK(in_guard);
		}
		{
			CmpResult cr = compare_streams("sentinel", cfg, in, inbytes, ocfg,
			                              out, ob, 2, 2 * PAIRS, 1);
			TASK_CHECK(cr.decode_error == 0 && cr.pcm_diff == 0 &&
			           cr.state_diff == 0 && cr.span_diff == 0 &&
			           cr.flag_diff == 0 && cr.tail_nonzero == 0);
		}
		free(in);
		free(out);
	}

	/* Long stream: many superframes, fixed workspace inside the library. */
	{
		enum { PAIRS = 120 };              /* 240 frames, 120 source SFs */
		size_t inbytes = (size_t)PAIRS * 256;
		unsigned char *in = calloc(1, inbytes);
		unsigned char cfg[4], ocfg[4];
		unsigned char *out = malloc(1 << 20);
		size_t ob = 0;
		int rc;
		int s;
		TASK_CHECK(in && out);
		t_cfg(cfg, 8, 1, 128, 1);
		for (s = 0; s < PAIRS; ++s) {
			unsigned char fr[1024];
			size_t n0 = fixture_frame(fr, 2, 1, (unsigned)(2 * s));
			memcpy(in + (size_t)s * 256, fr, n0);
			size_t n1 = fixture_predictive_frame(fr, 2, (unsigned)(2 * s + 1));
			memcpy(in + (size_t)s * 256 + n0, fr, n1);
		}
		rc = Atrac9Repack(cfg, in, inbytes, 3 /* 8 frames/SF; 240%8=0 */,
		                  out, 1 << 20, &ob, ocfg);
		TASK_CHECK(rc == 0);
		{
			unsigned F = cfg_field(ocfg, 16, 11) + 1;
			TASK_CHECK(cfg_field(ocfg, 27, 2) == 3);
			TASK_CHECK(ob == (size_t)240 * F);
			TASK_CHECK(F >= 1 && F <= 2048);
			/* Spot-decode the first and last few frames through the
			   public decoder using the same lockstep walker. */
			{
				CmpResult cr = compare_streams("long", cfg, in, inbytes, ocfg,
				                              out, ob, 3, 240, 0);
				TASK_CHECK(cr.decode_error == 0);
				TASK_CHECK(cr.pcm_diff == 0);
				TASK_CHECK(cr.state_diff == 0);
				TASK_CHECK(cr.flag_diff == 0);
				TASK_CHECK(cr.tail_nonzero == 0);
				TASK_CHECK(cr.frames_checked == 240);
			}
		}
		free(in);
		free(out);
	}
	return 0;
}

/* ================================================================== */
/* Case table                                                          */
/* ================================================================== */

const struct task_case task_cases[] = {
	{ "dependencies", "fixture_16frames_all_targets", case_dep_fixture_all_targets },
	{ "dependencies", "mono_lowrate_huffman_and_fine", case_dep_mono_lowrate_huffman },
	{ "dependencies", "stereo_joint_and_current_prediction", case_dep_stereo_joint_current },
	{ "dependencies", "mode3_and_band_count_changes", case_dep_mode3_and_band_changes },
	{ "dependencies", "tail_margin_and_zero_fill", case_dep_tail_margin_and_zero_fill },
	{ "dependencies", "frame256_highrate_direct_spectrum", case_dep_frame256_highrate },
	{ "coding", "sf_field_independent_exhaustive", case_coding_sf_exhaustive },
	{ "coding", "boundary_mode23_end_to_end", case_coding_boundary_modes_end_to_end },
	{ "atomic", "corrupt_last_and_middle_packet_atomic", case_atomic_corrupt_packet },
	{ "atomic", "arguments_truncation_disabled_formats", case_atomic_arguments_and_disabled_formats },
	{ "atomic", "short_capacity_retry_and_exact_buffer", case_atomic_short_capacity_retry },
	{ "atomic", "sentinels_and_long_bounded_stream", case_atomic_sentinels_and_long_stream },
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
