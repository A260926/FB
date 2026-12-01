/*
 * Compression-domain ATRAC9 superframe regrouping for LibAtrac9.
 *
 * The repack never touches PCM: it parses every source frame with strict
 * bounds checking, keeps all non-scale-factor field bits (gradient, stereo
 * parameters and the complete spectral region) verbatim, re-emits every
 * block with explicit band parameters, and re-encodes each channel's scale
 * factor field with the shortest legal representation for the new grouping.
 *
 * Two passes over the immutable input are used:
 *   pass 1 validates the whole stream and measures every rewritten frame
 *           (workspace is fixed size, independent of stream length);
 *   pass 2 re-parses and writes the output packets.
 * Caller-visible output state is only committed after pass 1 succeeded and
 * the capacity check passed, so any later corruption leaves the caller's
 * buffers untouched.
 */

#include "libatrac9.h"
#include "repack.h"

#include "bit_allocation.h"
#include "huffCodes.h"
#include "tables.h"

#include <stdint.h>
#include <string.h>

/* ------------------------------------------------------------------ */
/* Small helpers                                                       */
/* ------------------------------------------------------------------ */

static int rp_min_int(int a, int b) { return a < b ? a : b; }

static int rp_ranges_overlap(const unsigned char *a, size_t an,
                            const unsigned char *b, size_t bn)
{
	uintptr_t a0 = (uintptr_t)a;
	uintptr_t a1 = a0 + an;
	uintptr_t b0 = (uintptr_t)b;
	uintptr_t b1 = b0 + bn;
	return a0 < b1 && b0 < a1;
}

/* Write n bits of value MSB-first into a caller buffer. */
typedef struct {
	unsigned char *p;
	size_t cap_bytes;
	size_t bit_pos;
	int err;
} RpWriter;

static void rpw_put(RpWriter *w, unsigned value, int n)
{
	int i;
	if (w->err) return;
	if (n < 0 || w->bit_pos + (size_t)n > w->cap_bytes * 8u) {
		w->err = 1;
		return;
	}
	for (i = n - 1; i >= 0; --i) {
		size_t bp = w->bit_pos++;
		unsigned bit = (value >> i) & 1u;
		unsigned char mask = (unsigned char)(1u << (7 - (bp & 7)));
		if (bit) w->p[bp >> 3] |= mask;
		else w->p[bp >> 3] &= (unsigned char)~mask;
	}
}

static void rpw_put_bits(RpWriter *w, const unsigned char *bits, int nbits)
{
	int i;
	for (i = 0; i < nbits; ++i) {
		unsigned bit = (bits[i >> 3] >> (7 - (i & 7))) & 1u;
		rpw_put(w, bit, 1);
	}
}

/* Bounded MSB-first bit reader over a fixed byte region. */
typedef struct {
	const unsigned char *p;
	size_t nbytes;
	size_t pos;
	int err;
} RpReader;

static unsigned rpr_peek(RpReader *r, int n)
{
	int i;
	unsigned v = 0;
	if (r->err || n <= 0 || r->pos + (size_t)n > r->nbytes * 8u) {
		r->err = 1;
		return 0;
	}
	for (i = 0; i < n; ++i) {
		size_t bp = r->pos + (size_t)i;
		v = (v << 1) | ((r->p[bp >> 3] >> (7 - (bp & 7))) & 1u);
	}
	return v;
}

static unsigned rpr_read(RpReader *r, int n)
{
	unsigned v = rpr_peek(r, n);
	if (!r->err) r->pos += (size_t)n;
	return v;
}

static int rpr_huffman(RpReader *r, const HuffmanCodebook *h, int is_signed)
{
	int take, idx, sym;
	size_t avail;
	if (h->Length == 0 || h->MaxBitSize <= 0 || h->Lookup == 0) {
		r->err = 1;
		return 0;
	}
	avail = r->nbytes * 8u - r->pos;
	take = h->MaxBitSize;
	if ((size_t)take > avail) take = (int)avail;
	if (take <= 0) {
		r->err = 1;
		return 0;
	}
	{
		unsigned code = rpr_peek(r, take);
		if (r->err) return 0;
		idx = (take < h->MaxBitSize) ? (int)(code << (h->MaxBitSize - take)) : (int)code;
		if (idx < 0 || idx >= (1 << h->MaxBitSize)) {
			r->err = 1;
			return 0;
		}
		sym = h->Lookup[idx];
		if (sym >= h->Length || h->Bits[sym] == 0) {
			r->err = 1;
			return 0;
		}
		r->pos += (size_t)h->Bits[sym];
		if (r->pos > r->nbytes * 8u) {
			r->err = 1;
			return 0;
		}
	}
	if (is_signed) {
		int shift = 32 - h->ValueBits;
		return (int)(((unsigned)sym << shift) >> shift);
	}
	return sym;
}

static void rpr_align_byte(RpReader *r)
{
	r->pos = (r->pos + 7u) & ~(size_t)7u;
}

/* Read-modify-write an n-bit big-endian field inside a 4-byte config. */
static void rp_config_set_bits(unsigned char cfg[4], int pos, int n, unsigned value)
{
	int k;
	for (k = 0; k < n; ++k) {
		int bp = pos + k;
		unsigned bit = (value >> (n - 1 - k)) & 1u;
		unsigned char mask = (unsigned char)(1u << (7 - (bp & 7)));
		if (bit) cfg[bp >> 3] |= mask;
		else cfg[bp >> 3] &= (unsigned char)~mask;
	}
}

/* ------------------------------------------------------------------ */
/* Configuration                                                       */
/* ------------------------------------------------------------------ */

typedef struct {
	int sample_rate_index;
	int channel_config_index;
	int frame_bytes;
	int superframe_index;
	int frames_per_superframe;
	int high_sample_rate;
	int min_band_count;
	int max_band_count;
	int block_count;
	int channel_count;
	int block_types[RP_MAX_BLOCKS];
} RpConfig;

static int rp_parse_config(const unsigned char config[4], RpConfig *cfg)
{
	RpReader r;
	int header, validation;
	unsigned frame_bytes_raw;
	int i;

	r.p = config;
	r.nbytes = CONFIG_DATA_SIZE;
	r.pos = 0;
	r.err = 0;

	header = (int)rpr_read(&r, 8);
	cfg->sample_rate_index = (int)rpr_read(&r, 4);
	cfg->channel_config_index = (int)rpr_read(&r, 3);
	validation = (int)rpr_read(&r, 1);
	frame_bytes_raw = rpr_read(&r, 11);
	cfg->superframe_index = (int)rpr_read(&r, 2);

	if (r.err) return RP_ERR_CONFIG;
	if (header != 0xFE || validation != 0) return RP_ERR_CONFIG;
	if (cfg->channel_config_index >= 6) return RP_ERR_CONFIG;

	cfg->frame_bytes = (int)frame_bytes_raw + 1;
	cfg->frames_per_superframe = 1 << cfg->superframe_index;
	cfg->high_sample_rate = cfg->sample_rate_index > 7;
	cfg->min_band_count = MinBandCount[cfg->high_sample_rate];
	cfg->max_band_count = MaxBandCount[cfg->sample_rate_index];

	{
		const ChannelConfig *cc = &ChannelConfigs[cfg->channel_config_index];
		cfg->block_count = cc->BlockCount;
		cfg->channel_count = cc->ChannelCount;
		for (i = 0; i < RP_MAX_BLOCKS; ++i)
			cfg->block_types[i] = (i < cc->BlockCount) ? cc->Types[i] : -1;
	}

	return RP_OK;
}

static int rp_tables_ready(void)
{
	static int ready = 0;
	int i, p, c, h;
	if (ready) return RP_OK;
	for (i = 1; i <= 6; ++i) InitHuffmanCodebook(&HuffmanScaleFactorsUnsigned[i]);
	for (i = 2; i <= 5; ++i) InitHuffmanCodebook(&HuffmanScaleFactorsSigned[i]);
	for (h = 0; h < 2; ++h)
		for (p = 0; p < 8; ++p)
			for (c = 0; c < 4; ++c)
				InitHuffmanCodebook(&HuffmanSpectrum[h][p][c]);
	GenerateGradientCurves();
	ready = 1;
	return RP_OK;
}

/* ------------------------------------------------------------------ */
/* Scale factor field decoding (mirror of scale_factors.c)             */
/* ------------------------------------------------------------------ */

typedef struct {
	int channel_index;
	int first_in_superframe;
	int extension_unit;
	int quantization_units_prev;
	const int *scale_factors_prev;   /* [31] this channel's previous frame */
	const int *current_primary_sf;   /* [31] block channel 0 of this frame */
	int scale_factors[RP_MAX_UNITS];
} RpSfDecode;

static int rp_sf_read_clc(RpReader *r, int E, int sf[RP_MAX_UNITS])
{
	int sel = (int)rpr_read(r, 2);
	int bit_length = sel + 2;
	int base_value = bit_length < 5 ? (int)rpr_read(r, 5) : 0;
	int i;
	if (r->err) return RP_ERR_PARSE;
	for (i = 0; i < E; ++i) {
		sf[i] = (int)rpr_read(r, bit_length) + base_value;
		if (r->err) return RP_ERR_PARSE;
	}
	return RP_OK;
}

static int rp_sf_read_delta(RpReader *r, int E, int sf[RP_MAX_UNITS])
{
	int weight_index = (int)rpr_read(r, 3);
	int base_value = (int)rpr_read(r, 5);
	int sel = (int)rpr_read(r, 2);
	int bit_length = sel + 3;
	const HuffmanCodebook *huff = &HuffmanScaleFactorsUnsigned[bit_length];
	int chain[RP_MAX_UNITS];
	int i;
	if (r->err) return RP_ERR_PARSE;

	chain[0] = (int)rpr_read(r, bit_length);
	for (i = 1; i < E; ++i) {
		int delta = rpr_huffman(r, huff, 0);
		if (r->err) return RP_ERR_PARSE;
		chain[i] = (chain[i - 1] + delta) & (huff->ValueMax - 1);
	}
	for (i = 0; i < E; ++i)
		sf[i] = chain[i] + base_value - ScaleFactorWeights[weight_index][i];
	return RP_OK;
}

static int rp_sf_read_distance(RpReader *r, int E, const int *baseline,
                               int baseline_length, int sf[RP_MAX_UNITS])
{
	int sel = (int)rpr_read(r, 2);
	int bit_length = sel + 2;
	const HuffmanCodebook *huff = &HuffmanScaleFactorsSigned[bit_length];
	int unit_count = rp_min_int(E, baseline_length);
	int i;
	if (r->err) return RP_ERR_PARSE;
	for (i = 0; i < unit_count; ++i) {
		int distance = rpr_huffman(r, huff, 1);
		if (r->err) return RP_ERR_PARSE;
		sf[i] = (baseline[i] + distance) & 31;
	}
	for (i = unit_count; i < E; ++i) {
		sf[i] = (int)rpr_read(r, 5);
		if (r->err) return RP_ERR_PARSE;
	}
	return RP_OK;
}

static int rp_sf_read_delta_with_baseline(RpReader *r, int E, const int *baseline,
                                          int baseline_length, int sf[RP_MAX_UNITS])
{
	int offset_raw = (int)rpr_read(r, 5);
	int base_value = offset_raw - 16; /* ReadOffsetBinary */
	int sel = (int)rpr_read(r, 2);
	int bit_length = sel + 1;
	const HuffmanCodebook *huff = &HuffmanScaleFactorsUnsigned[bit_length];
	int unit_count = rp_min_int(E, baseline_length);
	int chain[RP_MAX_UNITS];
	int i;
	if (r->err) return RP_ERR_PARSE;

	chain[0] = (int)rpr_read(r, bit_length);
	for (i = 1; i < unit_count; ++i) {
		int delta = rpr_huffman(r, huff, 0);
		if (r->err) return RP_ERR_PARSE;
		chain[i] = (chain[i - 1] + delta) & (huff->ValueMax - 1);
	}
	for (i = 0; i < unit_count; ++i)
		sf[i] = chain[i] + base_value + baseline[i];
	for (i = unit_count; i < E; ++i) {
		sf[i] = (int)rpr_read(r, 5);
		if (r->err) return RP_ERR_PARSE;
	}
	return RP_OK;
}

/* Decode a complete scale-factor field (the 2-bit mode is consumed here). */
static int rp_decode_scale_factors(RpReader *r, RpSfDecode *d)
{
	int mode = (int)rpr_read(r, 2);
	int status = RP_OK;
	int i;
	if (r->err) return RP_ERR_PARSE;

	if (d->channel_index == 0) {
		switch (mode) {
		case 0:
			status = rp_sf_read_delta(r, d->extension_unit, d->scale_factors);
			break;
		case 1:
			status = rp_sf_read_clc(r, d->extension_unit, d->scale_factors);
			break;
		case 2:
			if (d->first_in_superframe) return RP_ERR_PARSE;
			status = rp_sf_read_distance(r, d->extension_unit,
			                            d->scale_factors_prev,
			                            d->quantization_units_prev,
			                            d->scale_factors);
			break;
		case 3:
			if (d->first_in_superframe) return RP_ERR_PARSE;
			status = rp_sf_read_delta_with_baseline(r, d->extension_unit,
			                                       d->scale_factors_prev,
			                                       d->quantization_units_prev,
			                                       d->scale_factors);
			break;
		default:
			return RP_ERR_PARSE;
		}
	} else {
		switch (mode) {
		case 0:
			status = rp_sf_read_delta(r, d->extension_unit, d->scale_factors);
			break;
		case 1:
			status = rp_sf_read_distance(r, d->extension_unit,
			                            d->current_primary_sf,
			                            d->extension_unit,
			                            d->scale_factors);
			break;
		case 2:
			status = rp_sf_read_delta_with_baseline(r, d->extension_unit,
			                                       d->current_primary_sf,
			                                       d->extension_unit,
			                                       d->scale_factors);
			break;
		case 3:
			if (d->first_in_superframe) return RP_ERR_PARSE;
			status = rp_sf_read_distance(r, d->extension_unit,
			                            d->scale_factors_prev,
			                            d->quantization_units_prev,
			                            d->scale_factors);
			break;
		default:
			return RP_ERR_PARSE;
		}
	}
	if (status != RP_OK) return status;

	for (i = 0; i < d->extension_unit; ++i) {
		if (d->scale_factors[i] < 0 || d->scale_factors[i] > 31)
			return RP_ERR_PARSE;
	}
	return RP_OK;
}

/* ------------------------------------------------------------------ */
/* Per-superframe persistent parse state (mirrors the decoder Block    */
/* reuse/history that lives across the frames of one superframe).      */
/* ------------------------------------------------------------------ */

typedef struct {
	int have_band_params;
	int band_count;
	int stereo_band;
	int quant_units;
	int stereo_quant_units;
	int extension_unit;
	int quantization_units_prev;
	int scale_factors_prev[RP_MAX_CHANNELS][RP_MAX_UNITS];
} RpSrcBlockState;

/* Derive coarse/fine precisions exactly like bit_allocation.c and the
   spectrum codebook set like the static helper in unpack.c. Precision/mask
   are computed over the block's full QuantizationUnitCount; the codebook
   selection (and spectrum walk) uses the channel's CodedQuantUnits, which
   is StereoQuantizationUnit for the non-primary channel of a stereo block. */
static void rp_derive_quantization(const RpConfig *cfg, const RpBlockInfo *bi,
                                 int coded_units, const int sf[RP_MAX_UNITS],
                                 int precisions[30], int fine[30],
                                 int codebook_set[RP_MAX_UNITS])
{
	Block block;
	Channel channel;
	int sft[RP_MAX_UNITS];
	int q = bi->quant_units;
	int i;

	memset(&block, 0, sizeof(block));
	block.QuantizationUnitCount = q;
	block.GradientMode = bi->gradient_mode;
	block.GradientStartUnit = bi->gradient_start_unit;
	block.GradientStartValue = bi->gradient_start_value;
	block.GradientEndUnit = bi->gradient_end_unit;
	block.GradientEndValue = bi->gradient_end_value;
	block.GradientBoundary = bi->gradient_boundary;
	CreateGradient(&block);

	memset(&channel, 0, sizeof(channel));
	channel.Block = &block;
	memcpy(channel.ScaleFactors, sf, sizeof(int) * RP_MAX_UNITS);
	CalculateMask(&channel);
	CalculatePrecisions(&channel);
	memcpy(precisions, channel.Precisions, sizeof(int) * 30);
	memcpy(fine, channel.PrecisionsFine, sizeof(int) * 30);

	memset(codebook_set, 0, sizeof(int) * RP_MAX_UNITS);
	if (coded_units <= 1 || cfg->high_sample_rate) return;

	memcpy(sft, sf, sizeof(int) * RP_MAX_UNITS);
	{
		int original = sft[coded_units];
		int avg = 0;
		sft[coded_units] = sft[coded_units - 1];
		if (coded_units > 12) {
			for (i = 0; i < 12; ++i) avg += sft[i];
			avg = (avg + 6) / 12;
		}
		for (i = 8; i < coded_units; ++i) {
			int min_sf = rp_min_int(sft[i - 1], sft[i + 1]);
			if (sft[i] - min_sf >= 3 ||
			    sft[i] - sft[i - 1] + sft[i] - sft[i + 1] >= 3)
				codebook_set[i] = 1;
		}
		for (i = 12; i < coded_units; ++i) {
			if (codebook_set[i] == 0) {
				int min_sf = rp_min_int(sft[i - 1], sft[i + 1]);
				if (sft[i] - min_sf >= 2 &&
				    sft[i] >= avg - (QuantUnitToCoeffCount[i] == 16 ? 1 : 0))
					codebook_set[i] = 1;
			}
		}
		sft[coded_units] = original;
	}
}

static int rp_consume_spectrum(RpReader *r, const RpConfig *cfg,
                              int coded_units,
                              const int precisions[30], const int fine[30],
                              const int codebook_set[RP_MAX_UNITS])
{
	int max_huff_precision = MaxHuffPrecision[cfg->high_sample_rate];
	int i;

	for (i = 0; i < coded_units; ++i) {
		int subband_count = QuantUnitToCoeffCount[i];
		int precision = precisions[i] + 1;
		if (precision <= max_huff_precision) {
			const HuffmanCodebook *huff =
				&HuffmanSpectrum[codebook_set[i]][precision]
				               [QuantUnitToCodebookIndex[i]];
			int group_count = subband_count >> huff->ValueCountPower;
			int j;
			for (j = 0; j < group_count; ++j) {
				(void)rpr_huffman(r, huff, 0);
				if (r->err) return RP_ERR_PARSE;
			}
		} else {
			int first = QuantUnitToCoeffIndex[i];
			int last = QuantUnitToCoeffIndex[i + 1];
			int j;
			for (j = first; j < last; ++j) {
				(void)rpr_read(r, precision);
				if (r->err) return RP_ERR_PARSE;
			}
		}
	}

	for (i = 0; i < coded_units; ++i) {
		if (fine[i] > 0) {
			int overflow_bits = fine[i] + 1;
			int first = QuantUnitToCoeffIndex[i];
			int last = QuantUnitToCoeffIndex[i + 1];
			int j;
			for (j = first; j < last; ++j) {
				(void)rpr_read(r, overflow_bits);
				if (r->err) return RP_ERR_PARSE;
			}
		}
	}
	return RP_OK;
}

/* Parse one frame at the reader's current position. Block history in
   block_state is maintained across the frames of one source superframe. */
static int rp_parse_frame(RpReader *r, const RpConfig *cfg,
                          RpSrcBlockState block_state[RP_MAX_BLOCKS],
                          RpFrameInfo *frame, int frame_index_in_superframe)
{
	int b, c;

	memset(frame, 0, sizeof(*frame));
	frame->frame_start_bit = (int)r->pos;
	frame->block_count = cfg->block_count;

	for (b = 0; b < cfg->block_count; ++b) {
		RpBlockInfo *bi = &frame->blocks[b];
		RpSrcBlockState *st = &block_state[b];
		int first_raw, reuse_raw;

		bi->type = cfg->block_types[b];
		if (bi->type == 2 /* LFE */) return RP_ERR_FORMAT;

		first_raw = (int)rpr_read(r, 1);
		reuse_raw = (int)rpr_read(r, 1);
		if (r->err) return RP_ERR_PARSE;
		bi->first_in_superframe = !first_raw;
		bi->reuse_band_params = reuse_raw;

		if (bi->first_in_superframe && frame_index_in_superframe != 0)
			return RP_ERR_PARSE;
		if (bi->first_in_superframe && bi->reuse_band_params)
			return RP_ERR_PARSE;

		if (!bi->reuse_band_params) {
			int band_raw = (int)rpr_read(r, 4);
			int band_extension_enabled;
			bi->band_count = band_raw + cfg->min_band_count;
			if (r->err) return RP_ERR_PARSE;
			if (bi->band_count > cfg->max_band_count)
				return RP_ERR_PARSE;

			if (bi->type == 1 /* Stereo */) {
				int stereo_raw = (int)rpr_read(r, 4);
				bi->stereo_band = stereo_raw + cfg->min_band_count;
				if (r->err) return RP_ERR_PARSE;
				if (bi->stereo_band > bi->band_count)
					return RP_ERR_PARSE;
				bi->stereo_quant_units =
					BandToQuantUnitCount[bi->stereo_band];
			} else {
				bi->stereo_band = bi->band_count;
				bi->stereo_quant_units =
					BandToQuantUnitCount[bi->band_count];
			}

			band_extension_enabled = (int)rpr_read(r, 1);
			if (r->err) return RP_ERR_PARSE;
			if (band_extension_enabled)
				return RP_ERR_FORMAT; /* BEX input is not supported */

			bi->quant_units = BandToQuantUnitCount[bi->band_count];
			bi->extension_unit = bi->quant_units;

			st->have_band_params = 1;
			st->band_count = bi->band_count;
			st->stereo_band = bi->stereo_band;
			st->quant_units = bi->quant_units;
			st->stereo_quant_units = bi->stereo_quant_units;
			st->extension_unit = bi->extension_unit;
		} else {
			if (!st->have_band_params) return RP_ERR_PARSE;
			bi->band_count = st->band_count;
			bi->stereo_band = st->stereo_band;
			bi->quant_units = st->quant_units;
			bi->stereo_quant_units = st->stereo_quant_units;
			bi->extension_unit = st->extension_unit;
		}

		/* Gradient parameters. */
		bi->gradient_mode = (int)rpr_read(r, 2);
		if (bi->gradient_mode > 0) {
			bi->gradient_start_unit = (int)rpr_read(r, 5);
			bi->gradient_start_value = (int)rpr_read(r, 5);
			bi->gradient_end_unit = 31;
			bi->gradient_end_value = 31;
		} else {
			bi->gradient_start_unit = (int)rpr_read(r, 6);
			bi->gradient_end_unit = (int)rpr_read(r, 6) + 1;
			bi->gradient_start_value = (int)rpr_read(r, 5);
			bi->gradient_end_value = (int)rpr_read(r, 5);
		}
		bi->gradient_boundary = (int)rpr_read(r, 4);
		if (r->err) return RP_ERR_PARSE;

		if (bi->gradient_boundary > bi->quant_units) return RP_ERR_PARSE;
		if (bi->gradient_start_unit >= 48 || bi->gradient_end_unit >= 48)
			return RP_ERR_PARSE;
		if (bi->gradient_start_unit > bi->gradient_end_unit)
			return RP_ERR_PARSE;
		if (bi->gradient_start_value >= 32 || bi->gradient_end_value >= 32)
			return RP_ERR_PARSE;

		/* Stereo parameters. */
		if (bi->type == 1) {
			int i;
			bi->primary_channel_index = (int)rpr_read(r, 1);
			bi->has_joint_stereo_signs = (int)rpr_read(r, 1);
			if (bi->has_joint_stereo_signs) {
				for (i = bi->stereo_quant_units; i < bi->quant_units; ++i)
					bi->joint_stereo_signs[i] = (int)rpr_read(r, 1);
			}
			if (r->err) return RP_ERR_PARSE;
		}

		/* Extension parameters: with BEX disabled there is only the
		   HasExtensionData flag; any extension data is rejected. */
		bi->has_extension_data = (int)rpr_read(r, 1);
		if (r->err) return RP_ERR_PARSE;
		if (bi->has_extension_data) return RP_ERR_FORMAT;

		bi->channel_count = (bi->type == 1) ? 2 : 1;

		for (c = 0; c < bi->channel_count; ++c) {
			RpSfDecode sd;
			int precisions[30];
			int fine[30];
			int codebook_set[RP_MAX_UNITS];
			int coded_units;
			int status;

			memset(&sd, 0, sizeof(sd));
			sd.channel_index = c;
			sd.first_in_superframe = bi->first_in_superframe;
			sd.extension_unit = bi->extension_unit;
			sd.quantization_units_prev = st->quantization_units_prev;
			sd.scale_factors_prev = st->scale_factors_prev[c];
			sd.current_primary_sf = (c == 1) ? bi->scale_factors[0] : 0;

			status = rp_decode_scale_factors(r, &sd);
			if (status != RP_OK) return status;
			memcpy(bi->scale_factors[c], sd.scale_factors,
			       sizeof(int) * RP_MAX_UNITS);

			coded_units = (bi->type == 1 &&
			               bi->primary_channel_index != c)
			              ? bi->stereo_quant_units : bi->quant_units;

			rp_derive_quantization(cfg, bi, coded_units,
			                        bi->scale_factors[c],
			                        precisions, fine, codebook_set);

			bi->spectrum_start_bit[c] = (int)r->pos;
			status = rp_consume_spectrum(r, cfg, coded_units,
			                             precisions, fine, codebook_set);
			if (status != RP_OK) return status;
			bi->spectrum_end_bit[c] = (int)r->pos;

			memcpy(st->scale_factors_prev[c], bi->scale_factors[c],
			       sizeof(int) * RP_MAX_UNITS);
		}

		st->quantization_units_prev = bi->quant_units;

		/* Each block is byte aligned by the decoder after unpacking. */
		rpr_align_byte(r);
		if (r->err) return RP_ERR_PARSE;
	}

	frame->frame_end_bit = (int)r->pos;
	return RP_OK;
}

/* ------------------------------------------------------------------ */
/* Optimal scale-factor field encoding                                */
/* ------------------------------------------------------------------ */

typedef struct {
	unsigned char bits[512];
	int nbits;
	int err;
} RpBitBuffer;

typedef struct {
	int channel_index;
	int E;
	const int *target;
	int allow_time_prediction;
	const int *time_base;
	int time_base_length;
	const int *current_channel_zero;
} RpSfRequest;

static void rpb_init(RpBitBuffer *b)
{
	memset(b, 0, sizeof(*b));
}

static void rpb_put(RpBitBuffer *b, unsigned value, int n)
{
	int i;
	if (b->err) return;
	if (n < 0 || b->nbits + n > (int)sizeof(b->bits) * 8) {
		b->err = 1;
		return;
	}
	for (i = n - 1; i >= 0; --i) {
		unsigned bit = (value >> i) & 1u;
		if (bit) b->bits[b->nbits >> 3] |=
			(unsigned char)(1u << (7 - (b->nbits & 7)));
		b->nbits++;
	}
}

static void rpb_huffman(RpBitBuffer *b, const HuffmanCodebook *huff, int symbol)
{
	if (symbol < 0 || symbol >= huff->Length || huff->Bits[symbol] == 0) {
		b->err = 1;
		return;
	}
	rpb_put(b, (unsigned)huff->Codes[symbol], huff->Bits[symbol]);
}

static int rpb_lex_less(const RpBitBuffer *a, const RpBitBuffer *b)
{
	int i;
	for (i = 0; i < a->nbits; ++i) {
		int ba = (a->bits[i >> 3] >> (7 - (i & 7))) & 1;
		int bb = (b->bits[i >> 3] >> (7 - (i & 7))) & 1;
		if (ba != bb) return ba < bb;
	}
	return 0;
}

/* Build a candidate field and confirm the library syntax mirror decodes
   it back to exactly the requested sequence. */
static int rpb_candidate_matches(const RpBitBuffer *cand, const RpSfRequest *req)
{
	RpReader r;
	RpSfDecode d;
	int i;

	if (cand->err || cand->nbits <= 0) return 0;
	r.p = cand->bits;
	r.nbytes = (size_t)((cand->nbits + 7) / 8);
	r.pos = 0;
	r.err = 0;

	memset(&d, 0, sizeof(d));
	d.channel_index = req->channel_index;
	d.first_in_superframe = !req->allow_time_prediction;
	d.extension_unit = req->E;
	d.quantization_units_prev = req->time_base_length;
	d.scale_factors_prev = req->time_base;
	d.current_primary_sf = req->current_channel_zero;

	if (rp_decode_scale_factors(&r, &d) != RP_OK) return 0;
	if (r.err || (int)r.pos != cand->nbits) return 0;
	for (i = 0; i < req->E; ++i)
		if (d.scale_factors[i] != req->target[i]) return 0;
	return 1;
}

static void rpb_consider(RpBitBuffer *best, int *have_best,
                         RpBitBuffer *cand, const RpSfRequest *req)
{
	if (!rpb_candidate_matches(cand, req)) return;
	if (!*have_best || cand->nbits < best->nbits ||
	    (cand->nbits == best->nbits && rpb_lex_less(cand, best))) {
		memcpy(best->bits, cand->bits, sizeof(best->bits));
		best->nbits = cand->nbits;
		best->err = 0;
		*have_best = 1;
	}
}

/* Resolve the signed Huffman symbol index for a distance-to-baseline
   encoding. Returns -1 when this bit length cannot represent the distance. */
static int rp_distance_symbol(int L, int diff_mod32)
{
	int half = 1 << (L - 1);
	int distance;
	int symbol;
	if (diff_mod32 < half) {
		distance = diff_mod32;
	} else if (diff_mod32 >= 32 - half) {
		distance = diff_mod32 - 32;
	} else {
		return -1;
	}
	symbol = distance & ((1 << L) - 1);
	return symbol;
}

static int RpOptimizeScaleFactors(const RpSfRequest *req, RpBitBuffer *best)
{
	int E = req->E;
	int cidx = req->channel_index;
	int allow_time = req->allow_time_prediction;
	int have_best = 0;
	RpBitBuffer cand;
	int p, i;

	if (E <= 0 || E > RP_MAX_UNITS || req->target == 0)
		return RP_ERR_ARG;

	rpb_init(best);

	/* ---- Mode 0: VLC delta offset with weights (both channels) ---- */
	for (p = 0; p < 8; ++p) {                 /* weight index, 3 bits */
		int base_value;
		for (base_value = 0; base_value < 32; ++base_value) { /* 5 bits */
			int sel;
			for (sel = 0; sel < 4; ++sel) { /* bit length 3..6 */
				int L = sel + 3;
				int range = 1 << L;
				int chain[RP_MAX_UNITS];
				int ok = 1;
				rpb_init(&cand);
				rpb_put(&cand, 0, 2);                 /* mode 0 */
				rpb_put(&cand, (unsigned)p, 3);
				rpb_put(&cand, (unsigned)base_value, 5);
				rpb_put(&cand, (unsigned)sel, 2);
				for (i = 0; i < E; ++i) {
					chain[i] = req->target[i] - base_value
					           + ScaleFactorWeights[p][i];
					if (chain[i] < 0 || chain[i] >= range) {
						ok = 0;
						break;
					}
				}
				if (!ok) continue;
				rpb_put(&cand, (unsigned)chain[0], L);
				for (i = 1; i < E; ++i) {
					int delta = (chain[i] - chain[i - 1]) & (range - 1);
					const HuffmanCodebook *huff =
						&HuffmanScaleFactorsUnsigned[L];
					if (delta >= huff->Length || huff->Bits[delta] == 0) {
						ok = 0;
						break;
					}
					rpb_huffman(&cand, huff, delta);
				}
				if (ok) rpb_consider(best, &have_best, &cand, req);
			}
		}
	}

	if (cidx == 0) {
		/* ---- Mode 1 for channel 0: CLC offset ---- */
		for (p = 0; p < 4; ++p) {            /* bit length 2..5 */
			int L = p + 2;
			int range = 1 << L;
			int base_count = (L < 5) ? 32 : 1;
			int base_value;
			for (base_value = 0; base_value < base_count; ++base_value) {
				int ok = 1;
				rpb_init(&cand);
				rpb_put(&cand, 1, 2);            /* mode 1 */
				rpb_put(&cand, (unsigned)p, 2);  /* selector */
				if (L < 5) rpb_put(&cand, (unsigned)base_value, 5);
				for (i = 0; i < E; ++i) {
					int v = req->target[i] - base_value;
					if (v < 0 || v >= range) { ok = 0; break; }
					rpb_put(&cand, (unsigned)v, L);
				}
				if (ok) rpb_consider(best, &have_best, &cand, req);
			}
		}

		/* ---- Mode 2 for channel 0: distance to previous frame ---- */
		if (allow_time && req->time_base != 0) {
			int base_len = req->time_base_length;
			for (p = 0; p < 4; ++p) {
				int L = p + 2;
				const HuffmanCodebook *huff =
					&HuffmanScaleFactorsSigned[L];
				int unit_count = rp_min_int(E, base_len);
				int ok = 1;
				rpb_init(&cand);
				rpb_put(&cand, 2, 2);
				rpb_put(&cand, (unsigned)p, 2);
				for (i = 0; i < unit_count; ++i) {
					int diff = (req->target[i] -
					            req->time_base[i]) & 31;
					int sym = rp_distance_symbol(L, diff);
					if (sym < 0 || sym >= huff->Length ||
					    huff->Bits[sym] == 0) { ok = 0; break; }
					rpb_huffman(&cand, huff, sym);
				}
				if (!ok) continue;
				for (i = unit_count; i < E; ++i)
					rpb_put(&cand, (unsigned)req->target[i], 5);
				rpb_consider(best, &have_best, &cand, req);
			}
		}

		/* ---- Mode 3 for channel 0: delta with previous baseline ---- */
		if (allow_time && req->time_base != 0) {
			int base_len = req->time_base_length;
			for (p = 0; p < 32; ++p) {        /* offset binary base, 5 bits */
				int base_value = p - 16;
				int sel;
				for (sel = 0; sel < 4; ++sel) { /* bit length 1..4 */
					int L = sel + 1;
					int range = 1 << L;
					const HuffmanCodebook *huff =
						&HuffmanScaleFactorsUnsigned[L];
					int unit_count = rp_min_int(E, base_len);
					int chain[RP_MAX_UNITS];
					int ok = 1;
					rpb_init(&cand);
					rpb_put(&cand, 3, 2);
					rpb_put(&cand, (unsigned)p, 5);
					rpb_put(&cand, (unsigned)sel, 2);
					for (i = 0; i < unit_count; ++i) {
						chain[i] = req->target[i] - base_value
						           - req->time_base[i];
						if (chain[i] < 0 || chain[i] >= range) {
							ok = 0; break;
						}
					}
					if (!ok) continue;
					rpb_put(&cand, (unsigned)chain[0], L);
					for (i = 1; i < unit_count; ++i) {
						int delta = (chain[i] - chain[i - 1]) & (range - 1);
						if (delta >= huff->Length || huff->Bits[delta] == 0) {
							ok = 0; break;
						}
						rpb_huffman(&cand, huff, delta);
					}
					if (!ok) continue;
					for (i = unit_count; i < E; ++i)
						rpb_put(&cand, (unsigned)req->target[i], 5);
					rpb_consider(best, &have_best, &cand, req);
				}
			}
		}
	} else {
		/* ---- Channel 1, mode 1: distance to current channel 0 ---- */
		if (req->current_channel_zero != 0) {
			for (p = 0; p < 4; ++p) {
				int L = p + 2;
				const HuffmanCodebook *huff =
					&HuffmanScaleFactorsSigned[L];
				int ok = 1;
				rpb_init(&cand);
				rpb_put(&cand, 1, 2);
				rpb_put(&cand, (unsigned)p, 2);
				for (i = 0; i < E; ++i) {
					int diff = (req->target[i] -
					            req->current_channel_zero[i]) & 31;
					int sym = rp_distance_symbol(L, diff);
					if (sym < 0 || sym >= huff->Length ||
					    huff->Bits[sym] == 0) { ok = 0; break; }
					rpb_huffman(&cand, huff, sym);
				}
				if (ok) rpb_consider(best, &have_best, &cand, req);
			}

			/* ---- Channel 1, mode 2: delta with current ch0 baseline ---- */
			for (p = 0; p < 32; ++p) {
				int base_value = p - 16;
				int sel;
				for (sel = 0; sel < 4; ++sel) {
					int L = sel + 1;
					int range = 1 << L;
					const HuffmanCodebook *huff =
						&HuffmanScaleFactorsUnsigned[L];
					int chain[RP_MAX_UNITS];
					int ok = 1;
					rpb_init(&cand);
					rpb_put(&cand, 2, 2);
					rpb_put(&cand, (unsigned)p, 5);
					rpb_put(&cand, (unsigned)sel, 2);
					for (i = 0; i < E; ++i) {
						chain[i] = req->target[i] - base_value
						           - req->current_channel_zero[i];
						if (chain[i] < 0 || chain[i] >= range) {
							ok = 0; break;
						}
					}
					if (!ok) continue;
					rpb_put(&cand, (unsigned)chain[0], L);
					for (i = 1; i < E; ++i) {
						int delta = (chain[i] - chain[i - 1]) & (range - 1);
						if (delta >= huff->Length || huff->Bits[delta] == 0) {
							ok = 0; break;
						}
						rpb_huffman(&cand, huff, delta);
					}
					if (ok) rpb_consider(best, &have_best, &cand, req);
				}
			}
		}

		/* ---- Channel 1, mode 3: distance to its own previous frame ---- */
		if (allow_time && req->time_base != 0) {
			int base_len = req->time_base_length;
			for (p = 0; p < 4; ++p) {
				int L = p + 2;
				const HuffmanCodebook *huff =
					&HuffmanScaleFactorsSigned[L];
				int unit_count = rp_min_int(E, base_len);
				int ok = 1;
				rpb_init(&cand);
				rpb_put(&cand, 3, 2);
				rpb_put(&cand, (unsigned)p, 2);
				for (i = 0; i < unit_count; ++i) {
					int diff = (req->target[i] -
					            req->time_base[i]) & 31;
					int sym = rp_distance_symbol(L, diff);
					if (sym < 0 || sym >= huff->Length ||
					    huff->Bits[sym] == 0) { ok = 0; break; }
					rpb_huffman(&cand, huff, sym);
				}
				if (!ok) continue;
				for (i = unit_count; i < E; ++i)
					rpb_put(&cand, (unsigned)req->target[i], 5);
				rpb_consider(best, &have_best, &cand, req);
			}
		}
	}

	if (!have_best) return RP_ERR_UNREPRESENTABLE;
	return RP_OK;
}

int At9RepackOptimizeScaleFactors(int channel_index, int E,
                                  const int *target, int allow_time,
                                  const int *time_base, int time_base_len,
                                  const int *cur0,
                                  unsigned char *out_bits, size_t out_capacity,
                                  int *out_bit_count)
{
	RpSfRequest req;
	RpBitBuffer best;
	int status;

	if (channel_index < 0 || channel_index > 1 || E <= 0 || E > RP_MAX_UNITS ||
	    target == 0 || out_bits == 0 || out_bit_count == 0)
		return RP_ERR_ARG;
	rp_tables_ready();

	memset(&req, 0, sizeof(req));
	req.channel_index = channel_index;
	req.E = E;
	req.target = target;
	req.allow_time_prediction = allow_time ? 1 : 0;
	req.time_base = time_base;
	req.time_base_length = time_base_len;
	req.current_channel_zero = cur0;

	status = RpOptimizeScaleFactors(&req, &best);
	if (status != RP_OK) return status;
	if (out_capacity * 8u < (size_t)best.nbits) return RP_ERR_CAPACITY;
	memcpy(out_bits, best.bits, (size_t)((best.nbits + 7) / 8));
	*out_bit_count = best.nbits;
	return RP_OK;
}

/* ------------------------------------------------------------------ */
/* New-grouping baseline state (immediately preceding audio frame)     */
/* ------------------------------------------------------------------ */

typedef struct {
	int quantization_units_prev[RP_MAX_BLOCKS];
	int scale_factors_prev[RP_MAX_BLOCKS][RP_MAX_CHANNELS][RP_MAX_UNITS];
} RpNewGroupState;

static void rp_make_sf_request(const RpBlockInfo *bi, int channel,
                               int allow_time, const RpNewGroupState *ng,
                               int block_index, RpSfRequest *req)
{
	memset(req, 0, sizeof(*req));
	req->channel_index = channel;
	req->E = bi->extension_unit;
	req->target = bi->scale_factors[channel];
	req->allow_time_prediction = allow_time;
	req->time_base = ng->scale_factors_prev[block_index][channel];
	req->time_base_length = ng->quantization_units_prev[block_index];
	req->current_channel_zero = (channel == 1) ? bi->scale_factors[0] : 0;
}

/* Exact rewritten size of one block in bytes (including per-block byte
   alignment). Must stay in sync with rp_emit_block below. */
static size_t rp_measure_block(const RpBlockInfo *bi, int new_first,
                               const RpNewGroupState *ng, int block_index)
{
	int allow_time = !new_first;
	int bits = 2; /* FirstInSuperframe raw bit + ReuseBandParams=0 */
	int c;

	bits += 4 + (bi->type == 1 ? 4 : 0) + 1; /* explicit band params + BEX flag */
	bits += 2 + (bi->gradient_mode > 0 ? 10 : 22) + 4; /* gradient params */
	if (bi->type == 1)
		bits += 1 + 1 + (bi->has_joint_stereo_signs
		                 ? bi->quant_units - bi->stereo_quant_units : 0);
	bits += 1; /* HasExtensionData = 0 */

	for (c = 0; c < bi->channel_count; ++c) {
		RpSfRequest req;
		RpBitBuffer best;
		rp_make_sf_request(bi, c, allow_time, ng, block_index, &req);
		if (RpOptimizeScaleFactors(&req, &best) != RP_OK)
			return (size_t)-1;
		bits += best.nbits;
		bits += bi->spectrum_end_bit[c] - bi->spectrum_start_bit[c];
	}
	return (size_t)((bits + 7) / 8);
}

/* Write one rewritten block to the output writer. */
static int rp_emit_block(RpWriter *w, const RpConfig *cfg,
                        const RpBlockInfo *bi, int new_first,
                        const RpNewGroupState *ng, int block_index,
                        const unsigned char *source_superframe)
{
	int allow_time = !new_first;
	int ch;

	rpw_put(w, new_first ? 0u : 1u, 1); /* raw = !FirstInSuperframe */
	rpw_put(w, 0, 1);                    /* ReuseBandParams = 0 */

	/* Explicit band parameters (every block now carries them). */
	rpw_put(w, (unsigned)(bi->band_count - cfg->min_band_count), 4);
	if (bi->type == 1)
		rpw_put(w, (unsigned)(bi->stereo_band - cfg->min_band_count), 4);
	rpw_put(w, 0, 1); /* BandExtensionEnabled */

	/* Gradient parameters, re-encoded from the parsed values. */
	rpw_put(w, (unsigned)bi->gradient_mode, 2);
	if (bi->gradient_mode > 0) {
		rpw_put(w, (unsigned)bi->gradient_start_unit, 5);
		rpw_put(w, (unsigned)bi->gradient_start_value, 5);
	} else {
		rpw_put(w, (unsigned)bi->gradient_start_unit, 6);
		rpw_put(w, (unsigned)(bi->gradient_end_unit - 1), 6);
		rpw_put(w, (unsigned)bi->gradient_start_value, 5);
		rpw_put(w, (unsigned)bi->gradient_end_value, 5);
	}
	rpw_put(w, (unsigned)bi->gradient_boundary, 4);

	/* Stereo parameters. */
	if (bi->type == 1) {
		int i;
		rpw_put(w, (unsigned)bi->primary_channel_index, 1);
		rpw_put(w, (unsigned)bi->has_joint_stereo_signs, 1);
		if (bi->has_joint_stereo_signs)
			for (i = bi->stereo_quant_units; i < bi->quant_units; ++i)
				rpw_put(w, (unsigned)bi->joint_stereo_signs[i], 1);
	}

	rpw_put(w, 0, 1); /* HasExtensionData = 0 */

	for (ch = 0; ch < bi->channel_count; ++ch) {
		RpSfRequest req;
		RpBitBuffer best;
		int status;
		int span_bits;
		int i;

		rp_make_sf_request(bi, ch, allow_time, ng, block_index, &req);
		status = RpOptimizeScaleFactors(&req, &best);
		if (status != RP_OK) return status;
		rpw_put_bits(w, best.bits, best.nbits);

		/* Spectral region: copy the original valid bits verbatim. */
		span_bits = bi->spectrum_end_bit[ch] - bi->spectrum_start_bit[ch];
		for (i = 0; i < span_bits; ++i) {
			size_t src_bit = (size_t)bi->spectrum_start_bit[ch] + (size_t)i;
			unsigned bit = (source_superframe[src_bit >> 3]
			                >> (7 - (src_bit & 7))) & 1u;
			rpw_put(w, bit, 1);
		}
	}

	/* Pad this block to a byte boundary with zero bits, per existing rules. */
	while (w->bit_pos & 7u) rpw_put(w, 0, 1);
	return w->err ? RP_ERR_INTERNAL : RP_OK;
}

static void rp_advance_new_group_state(RpNewGroupState *ng, const RpFrameInfo *fi)
{
	int b, c;
	for (b = 0; b < fi->block_count; ++b) {
		const RpBlockInfo *bi = &fi->blocks[b];
		ng->quantization_units_prev[b] = bi->quant_units;
		for (c = 0; c < bi->channel_count; ++c)
			memcpy(ng->scale_factors_prev[b][c], bi->scale_factors[c],
			       sizeof(int) * RP_MAX_UNITS);
	}
}

/* ------------------------------------------------------------------ */
/* Public entry point                                                  */
/* ------------------------------------------------------------------ */

int Atrac9Repack(const unsigned char input_config[4],
                 const unsigned char *input, size_t input_bytes,
                 unsigned target_superframe_index,
                 unsigned char *output, size_t capacity,
                 size_t *output_bytes, unsigned char output_config[4])
{
	RpConfig cfg;
	size_t original_superframe_size;
	size_t source_superframe_count;
	size_t total_frames;
	unsigned target_frames;
	size_t target_superframe_count;
	size_t target_packet_size;
	size_t required_bytes;
	unsigned new_frame_bytes;
	unsigned long long longest_target_superframe = 0;
	unsigned long long current_target_superframe = 0;
	size_t s;
	RpNewGroupState group_state;
	unsigned char new_config[CONFIG_DATA_SIZE];

	if (input_config == 0 || input == 0 || output == 0 ||
	    output_bytes == 0 || output_config == 0)
		return RP_ERR_ARG;
	if (target_superframe_index > 3)
		return RP_ERR_ARG;

	if (rp_parse_config(input_config, &cfg) != RP_OK)
		return RP_ERR_CONFIG;

	/* Only Mono/Stereo block layouts are supported; LFE is rejected by
	   the config layout and every parsed block is checked again. */
	{
		int b;
		for (b = 0; b < cfg.block_count; ++b)
			if (cfg.block_types[b] == 2) return RP_ERR_FORMAT;
	}

	original_superframe_size =
		(size_t)cfg.frame_bytes * (size_t)cfg.frames_per_superframe;
	if (input_bytes == 0 || input_bytes % original_superframe_size != 0)
		return RP_ERR_GEOMETRY;

	source_superframe_count = input_bytes / original_superframe_size;
	total_frames = source_superframe_count * (size_t)cfg.frames_per_superframe;
	target_frames = 1u << target_superframe_index;
	if (total_frames % target_frames != 0)
		return RP_ERR_GEOMETRY;
	target_superframe_count = total_frames / target_frames;

	if (rp_ranges_overlap(input, input_bytes, output, capacity))
		return RP_ERR_ARG;

	rp_tables_ready();

	/* ---------------- Pass 1: validate + measure ---------------- */
	memset(&group_state, 0, sizeof(group_state));
	for (s = 0; s < source_superframe_count; ++s) {
		RpReader reader;
		RpSrcBlockState block_state[RP_MAX_BLOCKS];
		const unsigned char *sf_base = input + s * original_superframe_size;
		int k;

		reader.p = sf_base;
		reader.nbytes = original_superframe_size;
		reader.pos = 0;
		reader.err = 0;
		memset(block_state, 0, sizeof(block_state));

		for (k = 0; k < cfg.frames_per_superframe; ++k) {
			RpFrameInfo frame;
			size_t global_frame = s * (size_t)cfg.frames_per_superframe + (size_t)k;
			int new_first = (global_frame % target_frames) == 0;
			size_t frame_bytes = 0;
			int b;

			if (rp_parse_frame(&reader, &cfg, block_state, &frame, k) != RP_OK)
				return RP_ERR_PARSE;

			for (b = 0; b < frame.block_count; ++b) {
				size_t block_bytes = rp_measure_block(
					&frame.blocks[b], new_first, &group_state, b);
				if (block_bytes == (size_t)-1)
					return RP_ERR_UNREPRESENTABLE;
				frame_bytes += block_bytes;
			}

			current_target_superframe += (unsigned long long)frame_bytes;
			if (global_frame % target_frames == target_frames - 1) {
				if (current_target_superframe > longest_target_superframe)
					longest_target_superframe = current_target_superframe;
				current_target_superframe = 0;
			}

			rp_advance_new_group_state(&group_state, &frame);
		}
	}

	/* Smallest FrameBytes whose packet (FrameBytes * target frames) holds
	   the longest rewritten target superframe. */
	new_frame_bytes = (unsigned)((longest_target_superframe + target_frames - 1)
	                             / target_frames);
	if (new_frame_bytes < 1) new_frame_bytes = 1;
	if (new_frame_bytes > 2048)
		return RP_ERR_UNREPRESENTABLE;

	target_packet_size = (size_t)new_frame_bytes * target_frames;
	required_bytes = target_superframe_count * target_packet_size;
	if (capacity < required_bytes)
		return RP_ERR_CAPACITY;

	/* Shared output config: preserve every bit except FrameBytes and
	   SuperframeIndex. */
	memcpy(new_config, input_config, CONFIG_DATA_SIZE);
	rp_config_set_bits(new_config, 16, 11, (unsigned)(new_frame_bytes - 1));
	rp_config_set_bits(new_config, 27, 2, target_superframe_index);

	/* ---------------- Pass 2: emit ---------------- */
	memset(&group_state, 0, sizeof(group_state));
	{
		size_t target_sf_index = 0;
		size_t packet_offset = 0;

		for (s = 0; s < source_superframe_count; ++s) {
			RpReader reader;
			RpSrcBlockState block_state[RP_MAX_BLOCKS];
			const unsigned char *sf_base = input + s * original_superframe_size;
			int k;

			reader.p = sf_base;
			reader.nbytes = original_superframe_size;
			reader.pos = 0;
			reader.err = 0;
			memset(block_state, 0, sizeof(block_state));

			for (k = 0; k < cfg.frames_per_superframe; ++k) {
				RpFrameInfo frame;
				size_t global_frame =
					s * (size_t)cfg.frames_per_superframe + (size_t)k;
				int new_first = (global_frame % target_frames) == 0;
				RpWriter writer;
				int b;
				int emit_status = RP_OK;

				if (rp_parse_frame(&reader, &cfg, block_state, &frame, k) != RP_OK)
					return RP_ERR_PARSE; /* cannot happen after pass 1 */

				if (global_frame % target_frames == 0) {
					target_sf_index = global_frame / target_frames;
					packet_offset = 0;
				}

				writer.p = output + target_sf_index * target_packet_size
				                 + packet_offset;
				writer.cap_bytes = target_packet_size - packet_offset;
				writer.bit_pos = 0;
				writer.err = 0;

				for (b = 0; b < frame.block_count; ++b) {
					emit_status = rp_emit_block(&writer, &cfg,
					                           &frame.blocks[b], new_first,
					                           &group_state, b, sf_base);
					if (emit_status != RP_OK) break;
				}
				if (emit_status != RP_OK || writer.err)
					return RP_ERR_INTERNAL;

				packet_offset += writer.bit_pos / 8u;

				rp_advance_new_group_state(&group_state, &frame);

				if (global_frame % target_frames == target_frames - 1) {
					size_t tail = target_packet_size - packet_offset;
					memset(output + target_sf_index * target_packet_size
					       + packet_offset, 0, tail);
				}
			}
		}
	}

	*output_bytes = required_bytes;
	memcpy(output_config, new_config, CONFIG_DATA_SIZE);
	return RP_OK;
}

/* ------------------------------------------------------------------ */
/* Test/inspection helper                                              */
/* ------------------------------------------------------------------ */

int At9RepackInspectSuperframe(const unsigned char config[4],
                               const unsigned char *superframe,
                               size_t superframe_bytes,
                               RpFrameInfo *frames, int max_frames,
                               int *out_frame_count)
{
	RpConfig cfg;
	RpReader reader;
	RpSrcBlockState block_state[RP_MAX_BLOCKS];
	int n, k;

	if (config == 0 || superframe == 0 || frames == 0 || max_frames <= 0)
		return RP_ERR_ARG;
	rp_tables_ready();
	if (rp_parse_config(config, &cfg) != RP_OK) return RP_ERR_CONFIG;
	{
		int b;
		for (b = 0; b < cfg.block_count; ++b)
			if (cfg.block_types[b] == 2) return RP_ERR_FORMAT;
	}

	reader.p = superframe;
	reader.nbytes = superframe_bytes;
	reader.pos = 0;
	reader.err = 0;
	memset(block_state, 0, sizeof(block_state));

	n = cfg.frames_per_superframe;
	if (n > max_frames) n = max_frames;
	for (k = 0; k < n; ++k) {
		int status = rp_parse_frame(&reader, &cfg, block_state, &frames[k], k);
		if (status != RP_OK) return status;
	}
	if (out_frame_count != 0) *out_frame_count = cfg.frames_per_superframe;
	return RP_OK;
}
