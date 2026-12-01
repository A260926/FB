/*
 ** Task target cases for the fixed 3.0 (center SCE + L/R CPE) AAC-LC path.
 **
 ** The bit reader below is independent of the encoder's writer: it walks the
 ** ADTS header, both channel elements (real Huffman spectral decoding through
 ** the ROM code tables), the shared fill/END and the byte alignment purely from
 ** the emitted bytes. A separate 64-bit integer ledger reproduces the frame
 ** average-budget / byte-compensation / reservoir arithmetic from the spec.
 */
#include <assert.h>
#include <stdint.h>
#include <string.h>

#include "check.h"
#include "voAAC.h"
#include "cmnMemory.h"
#include "aac_rom.h"
#include "surround3.h"

/* ------------------------------------------------------------------ */
/* independent bit reader                                              */
/* ------------------------------------------------------------------ */

typedef struct {
	const unsigned char *p;
	unsigned pos;
} BitRd;

static unsigned br_get(BitRd *r, unsigned n)
{
	unsigned v = 0;
	while (n--) {
		v = (v << 1) | ((r->p[r->pos >> 3] >> (7 - (r->pos & 7))) & 1);
		r->pos++;
	}
	return v;
}

/* generic prefix-code match table (built from the encoder ROM tables) */
typedef struct { unsigned code, len, a, b, c, d, signedidx; } HuffEnt;

static int huff_match(BitRd *r, const HuffEnt *t, unsigned n,
                      unsigned *out, unsigned maxlen)
{
	unsigned acc = 0, k, i;
	for (k = 1; k <= maxlen; k++) {
		acc = (acc << 1) | br_get(r, 1);
		for (i = 0; i < n; i++) {
			if (t[i].len == k && t[i].code == acc) {
				*out = i;
				return (int)t[i].signedidx;
			}
		}
	}
	return -1;
}

/* codebook descriptors built lazily */
static HuffEnt cb_tab[12][4096];
static unsigned cb_n[12];
static unsigned cb_maxlen[12];

static void cb_build(void)
{
	unsigned a, b, c, d, n;

	/* book 1: four signed values in [-1,1] */
	n = 0;
	for (a = 0; a < 3; a++)
	for (b = 0; b < 3; b++)
	for (c = 0; c < 3; c++)
	for (d = 0; d < 3; d++) {
		cb_tab[1][n].code = huff_ctab1[a][b][c][d];
		cb_tab[1][n].len = (huff_ltab1_2[a][b][c][d] >> 8) & 0xff;
		cb_tab[1][n].a = a; cb_tab[1][n].b = b;
		cb_tab[1][n].c = c; cb_tab[1][n].d = d;
		cb_tab[1][n].signedidx = 1;
		n++;
	}
	cb_n[1] = n;

	/* book 2 */
	n = 0;
	for (a = 0; a < 3; a++)
	for (b = 0; b < 3; b++)
	for (c = 0; c < 3; c++)
	for (d = 0; d < 3; d++) {
		cb_tab[2][n].code = huff_ctab2[a][b][c][d];
		cb_tab[2][n].len = huff_ltab1_2[a][b][c][d] & 0xff;
		cb_tab[2][n].a = a; cb_tab[2][n].b = b;
		cb_tab[2][n].c = c; cb_tab[2][n].d = d;
		cb_tab[2][n].signedidx = 1;
		n++;
	}
	cb_n[2] = n;

	/* book 3/4: absolute 4-tuples in [0,2], explicit sign bits */
	n = 0;
	for (a = 0; a < 3; a++)
	for (b = 0; b < 3; b++)
	for (c = 0; c < 3; c++)
	for (d = 0; d < 3; d++) {
		cb_tab[3][n].code = huff_ctab3[a][b][c][d];
		cb_tab[3][n].len = (huff_ltab3_4[a][b][c][d] >> 8) & 0xff;
		cb_tab[4][n].code = huff_ctab4[a][b][c][d];
		cb_tab[4][n].len = huff_ltab3_4[a][b][c][d] & 0xff;
		cb_tab[3][n].a = cb_tab[4][n].a = a;
		cb_tab[3][n].b = cb_tab[4][n].b = b;
		cb_tab[3][n].c = cb_tab[4][n].c = c;
		cb_tab[3][n].d = cb_tab[4][n].d = d;
		n++;
	}
	cb_n[3] = cb_n[4] = n;

	/* book 5/6: signed pairs in [-4,4] */
	n = 0;
	for (a = 0; a < 9; a++)
	for (b = 0; b < 9; b++) {
		cb_tab[5][n].code = huff_ctab5[a][b];
		cb_tab[5][n].len = (huff_ltab5_6[a][b] >> 8) & 0xff;
		cb_tab[6][n].code = huff_ctab6[a][b];
		cb_tab[6][n].len = huff_ltab5_6[a][b] & 0xff;
		cb_tab[5][n].a = cb_tab[6][n].a = a;
		cb_tab[5][n].b = cb_tab[6][n].b = b;
		cb_tab[5][n].signedidx = cb_tab[6][n].signedidx = 1;
		n++;
	}
	cb_n[5] = cb_n[6] = n;

	/* book 7/8: absolute pairs [0,7] */
	n = 0;
	for (a = 0; a < 8; a++)
	for (b = 0; b < 8; b++) {
		cb_tab[7][n].code = huff_ctab7[a][b];
		cb_tab[7][n].len = (huff_ltab7_8[a][b] >> 8) & 0xff;
		cb_tab[8][n].code = huff_ctab8[a][b];
		cb_tab[8][n].len = huff_ltab7_8[a][b] & 0xff;
		cb_tab[7][n].a = cb_tab[8][n].a = a;
		cb_tab[7][n].b = cb_tab[8][n].b = b;
		n++;
	}
	cb_n[7] = cb_n[8] = n;

	/* book 9/10: absolute pairs [0,12] */
	n = 0;
	for (a = 0; a < 13; a++)
	for (b = 0; b < 13; b++) {
		cb_tab[9][n].code = huff_ctab9[a][b];
		cb_tab[9][n].len = (huff_ltab9_10[a][b] >> 8) & 0xff;
		cb_tab[10][n].code = huff_ctab10[a][b];
		cb_tab[10][n].len = huff_ltab9_10[a][b] & 0xff;
		cb_tab[9][n].a = cb_tab[10][n].a = a;
		cb_tab[9][n].b = cb_tab[10][n].b = b;
		n++;
	}
	cb_n[9] = cb_n[10] = n;

	/* book 11: absolute pairs [0,16], 16 marks an escape value */
	n = 0;
	for (a = 0; a < 17; a++)
	for (b = 0; b < 17; b++) {
		cb_tab[11][n].code = huff_ctab11[a][b];
		cb_tab[11][n].len = huff_ltab11[a][b];
		cb_tab[11][n].a = a;
		cb_tab[11][n].b = b;
		n++;
	}
	cb_n[11] = n;

	for (c = 1; c <= 11; c++) {
		unsigned ml = 0;
		for (unsigned i = 0; i < cb_n[c]; i++)
			if (cb_tab[c][i].len > ml)
				ml = cb_tab[c][i].len;
		cb_maxlen[c] = ml;
	}
}

/* scalefactor delta prefix table (delta in [-60,60], codes up to 19 bits).
 * The encoder stores the natural MSB-first codeword integer. */
static struct { unsigned code, len; int delta; } scf_tab[121];

static void scf_build(void)
{
	int i;
	for (i = 0; i < 121; i++) {
		scf_tab[i].delta = i - 60;
		scf_tab[i].code = huff_ctabscf[i];
		scf_tab[i].len = huff_ltabscf[i];
	}
}

static int scf_decode(BitRd *r, int *delta)
{
	unsigned acc = 0, k, i;
	for (k = 1; k <= 19; k++) {
		acc = (acc << 1) | br_get(r, 1);
		for (i = 0; i < 121; i++)
			if (scf_tab[i].len == k && scf_tab[i].code == acc) {
				*delta = scf_tab[i].delta;
				return 0;
			}
	}
	return -1;
}

/* decode one escape (book 11) magnitude after the 16 marker */
static unsigned esc_decode(BitRd *r)
{
	unsigned n = 0;
	while (br_get(r, 1))
		n++;
	{
		unsigned bits = n + 4;
		return (1u << bits) + br_get(r, bits);
	}
}

typedef struct {
	unsigned lines;        /* spectral lines actually decoded */
	unsigned coded_total;  /* lines the bitstream is expected to code */
	unsigned nonzero;      /* non-zero quantized samples */
	int block_type;        /* ics window sequence */
} ChanParse;

typedef struct {
	unsigned sce_bits, cpe_bits;
	unsigned sce_nonzero, cpe_nonzero;
	int sce_type, cpe_type;
	unsigned n_sce, n_cpe, n_fil;
	unsigned end_pos;    /* bit position of the END element */
	unsigned fill_bits;
	int ok;
} FrameParse;

static void parse_tns(BitRd *r, int is_short)
{
	unsigned windows = is_short ? 8 : 1;
	unsigned w;
	if (!br_get(r, 1))
		return; /* data_present = 0 */
	for (w = 0; w < windows; w++) {
		unsigned active = br_get(r, is_short ? 1 : 2);
		if (active) {
			unsigned coef_bits, order, k;
			br_get(r, 1);                  /* coef resolution/parity bit */
			br_get(r, is_short ? 4 : 6);  /* length */
			order = br_get(r, is_short ? 3 : 5);
			if (order) {
				br_get(r, 1); /* filter direction */
				coef_bits = (is_short ? 3 : 4) - br_get(r, 1);
				for (k = 0; k < order; k++)
					br_get(r, coef_bits);
			}
		}
	}
}

/* decode one individual channel stream.
 * For a common-window CPE channel the ics info is supplied by the caller. */
static int parse_channel(BitRd *r, int common_window, int cw_block_type,
                         unsigned cw_max_sfb, int cw_is_short,
                         unsigned cw_groups, const unsigned *cw_group_len,
                         ChanParse *cp)
{
	unsigned max_sfb, is_short, block_type, groups, g;
	unsigned group_len[8];
	const short *off;
	short goff[MAX_GROUPED_SFB + 1];
	/* global ordered section list: codebook, absolute sfb start, count */
	struct { unsigned cb, start, cnt; } sec[128];
	unsigned nsec = 0;

	br_get(r, 8); /* global gain */
	cp->lines = 0;
	cp->nonzero = 0;
	cp->coded_total = 0;

	if (!common_window) {
		br_get(r, 1);                 /* reserved bit */
		block_type = br_get(r, 2);
		br_get(r, 1);                 /* window shape */
		if (block_type == 2) {
			unsigned mask, w, gg = 0;
			is_short = 1;
			max_sfb = br_get(r, 4);
			mask = br_get(r, 7);       /* grouping mask */
			group_len[0] = 1;
			for (w = 1; w < 8; w++) {
				if (mask & (1u << (6 - (w - 1))))
					group_len[gg]++;
				else
					group_len[++gg] = 1;
			}
			groups = gg + 1;
		} else {
			is_short = 0;
			max_sfb = br_get(r, 6);
			br_get(r, 1);             /* predictor data present = 0 */
			groups = 1;
			group_len[0] = 1;
		}
	} else {
		is_short = cw_is_short;
		block_type = cw_block_type;
		max_sfb = cw_max_sfb;
		groups = cw_groups;
		for (g = 0; g < groups; g++)
			group_len[g] = cw_group_len[g];
	}
	cp->block_type = block_type;
	{
		/* build the effective (grouped for short windows) sfb offset table
		 * exactly like the encoder's groupShortData. The grouped table always
		 * spans the full short sfb count (14) per group, even though only
		 * max_sfb bands carry coded data. */
		const short *raw = sfBandTabShort + sfBandTabShortOffset[3];
		const unsigned short_sfb_cnt = 14;
		if (is_short) {
			unsigned ii = 0, acc = 0, gg2, sf2;
			for (gg2 = 0; gg2 < groups; gg2++) {
				for (sf2 = 0; sf2 < short_sfb_cnt; sf2++) {
					goff[ii] = (short)(acc + raw[sf2] * group_len[gg2]);
					ii++;
				}
				acc += group_len[gg2] * (FRAME_LEN_LONG / 8);
			}
			goff[ii] = FRAME_LEN_LONG;
			off = goff;
		} else {
			off = sfBandTabLong + sfBandTabLongOffset[3];
		}
	}

	/* section data, one set of sections per group, stored in global order */
	for (g = 0; g < groups; g++) {
		unsigned sfb = 0;
		while (sfb < max_sfb) {
			unsigned cb = br_get(r, 4);
			unsigned cnt = 0;
			if (is_short) {
				/* mirror the writer: escape value 7 is always followed by a
				 * trailing field (even when it lands on the band limit); only
				 * a non-escape value terminates the sequence */
				for (;;) {
					unsigned v = br_get(r, 3);
					cnt += v;
					if (v != 7)
						break;
				}
			} else {
				for (;;) {
					unsigned v = br_get(r, 5);
					cnt += v;
					if (v != 31)
						break;
				}
			}
			sec[nsec].cb = cb;
			/* grouped short tables stride by the full 14 sfb per group;
			 * long windows have a single group striding by max_sfb */
			sec[nsec].start = is_short ? (g * 14 + sfb) : (g * max_sfb + sfb);
			sec[nsec].cnt = cnt;
			nsec++;
			sfb += cnt;
		}
	}

	/* scale factor data, coded across the global section order */
	{
		int last_scf = 0, started = 0, s, k;
		for (s = 0; s < (int)nsec; s++) {
			if (sec[s].cb == 0)
				continue;
			for (k = 0; k < (int)sec[s].cnt; k++) {
				int delta;
				if (!started) {
					started = 1;
					if (scf_decode(r, &last_scf))
						return -1;
				} else {
					if (scf_decode(r, &delta))
						return -1;
					last_scf += delta;
				}
			}
		}
	}

	br_get(r, 1);                 /* pulse data present = 0 */
	parse_tns(r, is_short);
	br_get(r, 1);                 /* gain control data present = 0 */

	/* total lines actually covered by the emitted sections (a max_sfb of 0, or a
	 * terminal all-zero remainder, means those bands carry no spectral code) */
	{
		unsigned s2;
		unsigned stride = is_short ? 14 : max_sfb;
		for (s2 = 0; s2 < nsec; s2++) {
			unsigned gs2 = sec[s2].start;
			unsigned lg2 = gs2 - (gs2 / stride) * stride;
			unsigned avail2 = max_sfb - lg2;
			unsigned cnt2 = sec[s2].cnt > avail2 ? avail2 : sec[s2].cnt;
			unsigned sf2;
			for (sf2 = 0; sf2 < cnt2; sf2++) {
				unsigned w_one = off[gs2 + sf2 + 1] - off[gs2 + sf2];
				cp->coded_total += w_one;
			}
		}
	}

	/* spectral data: every section, every line, real Huffman decoding */
	for (g = 0; g < groups; g++) {
		unsigned s;
		unsigned stride = is_short ? 14 : max_sfb;
		for (s = 0; s < nsec; s++) {
			unsigned global_sfb = sec[s].start; /* global grouped-sfb index */
			unsigned local_grp = global_sfb / stride;
			unsigned local_sfb = global_sfb - local_grp * stride;
			unsigned cb, kk, width = 0, sf;
			if (local_grp != g)
				continue;
			cb = sec[s].cb;
			{
				/* never index past the coded band limit */
				unsigned avail = (local_sfb < max_sfb) ? (max_sfb - local_sfb) : 0;
				unsigned cnt = sec[s].cnt > avail ? avail : sec[s].cnt;
				for (sf = 0; sf < cnt; sf++) {
					/* off is the long table or the grouped short table,
					 * indexed by the global sfb position */
					unsigned w_one = off[global_sfb + sf + 1] - off[global_sfb + sf];
					width += w_one;
				}
			}
			if (cb == 0) {
				cp->lines += width;
				continue;
			}
			if (cb == 1 || cb == 2) {
				unsigned q;
				for (q = 0; q < width; q += 4) {
					unsigned idx, k;
					HuffEnt e;
					int vals[4];
					if (huff_match(r, cb_tab[cb], cb_n[cb], &idx, cb_maxlen[cb]) < 0)
						return -1;
					e = cb_tab[cb][idx];
					vals[0] = (int)e.a - 1; vals[1] = (int)e.b - 1;
					vals[2] = (int)e.c - 1; vals[3] = (int)e.d - 1;
					for (k = 0; k < 4; k++) {
						cp->lines++;
						if (vals[k])
							cp->nonzero++;
					}
				}
			} else if (cb == 5 || cb == 6) {
				unsigned q;
				for (q = 0; q < width; q += 2) {
					unsigned idx, k;
					HuffEnt e;
					int vals[2];
					if (huff_match(r, cb_tab[cb], cb_n[cb], &idx, cb_maxlen[cb]) < 0)
						return -1;
					e = cb_tab[cb][idx];
					vals[0] = (int)e.a - 4;
					vals[1] = (int)e.b - 4;
					for (k = 0; k < 2; k++) {
						cp->lines++;
						if (vals[k])
							cp->nonzero++;
					}
				}
			} else if (cb == 3 || cb == 4 || cb == 7 || cb == 8 ||
			           cb == 9 || cb == 10) {
				unsigned per = (cb == 3 || cb == 4) ? 4 : 2;
				unsigned q;
				for (q = 0; q < width; q += per) {
					unsigned idx;
					HuffEnt e;
					int mag[4], signs = 0, nsign = 0;
					if (huff_match(r, cb_tab[cb], cb_n[cb], &idx, cb_maxlen[cb]) < 0)
						return -1;
					e = cb_tab[cb][idx];
					mag[0] = e.a; mag[1] = e.b; mag[2] = e.c; mag[3] = e.d;
					for (kk = 0; kk < per; kk++)
						if (mag[kk])
							nsign++;
					if (nsign)
						signs = br_get(r, nsign);
					for (kk = 0; kk < per; kk++) {
						int v = mag[kk];
						if (v) {
							if (signs & (1 << (nsign - 1)))
								v = -v;
							nsign--;
							cp->nonzero++;
						}
						cp->lines++;
					}
				}
			} else if (cb == 11) {
				unsigned q;
				for (q = 0; q < width; q += 2) {
					unsigned idx;
					HuffEnt e;
					int mag[2], signs = 0, nsign = 0, kk2;
					if (huff_match(r, cb_tab[cb], cb_n[cb], &idx, cb_maxlen[cb]) < 0)
						return -1;
					e = cb_tab[cb][idx];
					{
						/* AAC order for the escape book: Huffman codeword, then
						 * sign bits for both values, then escape payload(s) */
						int is_esc0 = (e.a == 16), is_esc1 = (e.b == 16);
						if (e.a) nsign++;
						if (e.b) nsign++;
						if (nsign)
							signs = br_get(r, nsign);
						mag[0] = is_esc0 ? (int)esc_decode(r) : (int)e.a;
						mag[1] = is_esc1 ? (int)esc_decode(r) : (int)e.b;
						for (kk2 = 0; kk2 < 2; kk2++) {
							int v = mag[kk2];
							if (v) {
								if (signs & (1 << (nsign - 1)))
									v = -v;
								nsign--;
								cp->nonzero++;
							}
							cp->lines++;
						}
					}
				}
			} else {
				return -1;
			}
		}
	}
	return 0;
}

/* parse one raw_data_block starting at the bit reader position */
static int parse_raw(BitRd *r, FrameParse *fp)
{
	ChanParse cp[3];
	unsigned id;
	memset(fp, 0, sizeof(*fp));
	memset(cp, 0, sizeof(cp));

	for (;;) {
		unsigned start = r->pos;
		id = br_get(r, 3);
		if (id == 7) { /* ID_END */
			fp->end_pos = start;
			break;
		}
		if (id == 0 || id == 1)
			br_get(r, 4); /* element instance tag (SCE/CPE only; FIL has none) */
		if (id == 0) { /* SCE (center) */
			fp->n_sce++;
			if (parse_channel(r, 0, 0, 0, 0, 0, 0, &cp[0]))
				return -1;
			fp->sce_bits += r->pos - start;
			fp->sce_nonzero += cp[0].nonzero;
			fp->sce_type = cp[0].block_type;
		} else if (id == 1) { /* CPE (L/R) */
			unsigned block_type, is_short, max_sfb;
			unsigned groups = 1, group_len[8] = {1,0,0,0,0,0,0,0};
			unsigned cw;
			fp->n_cpe++;
			cw = br_get(r, 1); /* common window (always 1 from this encoder) */
			br_get(r, 1);      /* reserved */
			block_type = br_get(r, 2);
			br_get(r, 1);      /* window shape */
			if (block_type == 2) {
				unsigned mask, w, gg = 0;
				is_short = 1;
				max_sfb = br_get(r, 4);
				mask = br_get(r, 7);
				group_len[0] = 1;
				for (w = 1; w < 8; w++) {
					if (mask & (1u << (6 - (w - 1))))
						group_len[gg]++;
					else
						group_len[++gg] = 1;
				}
				groups = gg + 1;
			} else {
				is_short = 0;
				max_sfb = br_get(r, 6);
				br_get(r, 1);
			}
			(void)cw;
			/* M/S info (mask bits count grouped sfb, not all 8 windows) */
			{
				unsigned digest = br_get(r, 2);
				if (digest == 1)
					br_get(r, groups * max_sfb);
			}
			if (parse_channel(r, 1, block_type, max_sfb, is_short,
			                  groups, group_len, &cp[1]))
				return -1;
			if (parse_channel(r, 1, block_type, max_sfb, is_short,
			                  groups, group_len, &cp[2]))
				return -1;
			cp[1].block_type = block_type;
			cp[2].block_type = block_type;
			fp->cpe_bits += r->pos - start;
			fp->cpe_nonzero += cp[1].nonzero + cp[2].nonzero;
			fp->cpe_type = block_type;
			if ((cp[1].coded_total != 0 && cp[1].lines != cp[1].coded_total) ||
			    (cp[2].coded_total != 0 && cp[2].lines != cp[2].coded_total))
				return -1;
		} else if (id == 6) { /* ID_FIL (possibly several, with escape count) */
			unsigned cnt = br_get(r, 4);
			unsigned payload = cnt;
			if (cnt == 15) {
				unsigned esc = br_get(r, 8);
				payload = cnt + esc - 1;
			}
			br_get(r, payload * 8);
			fp->n_fil++;
			fp->fill_bits += 7 + payload * 8;
		} else {
			return -1; /* unexpected element id */
		}
	}

	/* byte alignment padding */
	br_get(r, (8 - (r->pos & 7)) & 7);

	/* a max_sfb of 0 means the whole channel was quantized to zero */
	if (cp[0].coded_total != 0 && cp[0].lines != cp[0].coded_total)
		return -1;
	if (fp->n_sce != 1 || fp->n_cpe != 1)
		return -1;
	fp->ok = 1;
	return 0;
}

/* parse a full ADTS (or raw) access unit; returns raw_data_block bit count */
static int parse_frame(const unsigned char *buf, unsigned len, int adts,
                       FrameParse *fp, unsigned *raw_bits_out)
{
	BitRd r;
	unsigned raw_bits;
	r.p = buf;
	r.pos = 0;

	if (adts) {
		unsigned frame_len, chcfg, sridx;
		TASK_CHECK(len > 7);
		TASK_CHECK(br_get(&r, 12) == 0xFFF);
		TASK_CHECK(br_get(&r, 1) == 1);   /* MPEG-4 */
		br_get(&r, 2);                    /* layer */
		TASK_CHECK(br_get(&r, 1) == 1);   /* protection absent */
		TASK_CHECK(br_get(&r, 2) == 1);   /* AAC-LC */
		sridx = br_get(&r, 4);
		TASK_CHECK(sridx == 3);           /* 48 kHz */
		br_get(&r, 1);                    /* private */
		chcfg = br_get(&r, 3);
		TASK_CHECK(chcfg == 3);           /* fixed 3.0 layout */
		br_get(&r, 1); br_get(&r, 1);
		br_get(&r, 1); br_get(&r, 1);
		frame_len = br_get(&r, 13);
		TASK_CHECK(frame_len == len);
		br_get(&r, 11);                   /* buffer fullness */
		TASK_CHECK(br_get(&r, 2) == 0);   /* one raw block */
		TASK_CHECK(r.pos == 56);
	}
	raw_bits = len * 8 - (adts ? 56u : 0u);
	if (parse_raw(&r, fp))
		return -1;
	TASK_CHECK(r.pos == (adts ? 56u : 0u) + raw_bits);
	*raw_bits_out = raw_bits;
	return 0;
}

/* ------------------------------------------------------------------ */
/* encoder helpers / PCM generators                                    */
/* ------------------------------------------------------------------ */

static VO_AUDIO_CODECAPI api;
static VO_MEM_OPERATOR mem;

static void __attribute__((constructor)) codec_api_init(void)
{
	assert(voGetAACEncAPI(&api) == VO_ERR_NONE);
	mem.Alloc = cmnMemAlloc;
	mem.Copy = cmnMemCopy;
	mem.Free = cmnMemFree;
	mem.Set = cmnMemSet;
	mem.Check = cmnMemCheck;
}

static VO_HANDLE make_encoder(int bitrate, int adts)
{
	VO_HANDLE h = 0;
	VO_CODEC_INIT_USERDATA u = { 0 };
	AACENC_PARAM p = { 0 };
	u.memflag = VO_IMF_USERMEMOPERATOR;
	u.memData = &mem;
	if (api.Init(&h, VO_AUDIO_CodingAAC, &u) != VO_ERR_NONE || h == 0)
		return 0;
	p.sampleRate = 48000;
	p.bitRate = bitrate;
	p.nChannels = 3;
	p.adtsUsed = adts;
	if (api.SetParam(h, VO_PID_AAC_ENCPARAM, &p) != VO_ERR_NONE) {
		api.Uninit(h);
		return 0;
	}
	return h;
}

#define NEED_ENC(handle) TASK_CHECK((handle) != 0)

/* scenario: 0 = center complex / L,R quiet, 1 = center quiet / L,R complex */
static void gen_pcm(short *pcm, unsigned frame, int scenario)
{
	uint32_t rng = 2463534242u ^ (frame * 2654435761u) ^ (scenario ? 0x9e3779b9u : 0x12345u);
	int i;
	for (i = 0; i < 1024; i++) {
		short c, lr;
		rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
		if (scenario == 0) {
			c = (short)((rng >> 8) % 22000 - 11000);     /* busy center */
			lr = (short)(((i * 37 + frame) % 200) - 100); /* calm L/R */
		} else {
			c = (short)(((i * 53 + frame) % 160) - 80);    /* calm center */
			lr = (short)((rng >> 8) % 22000 - 11000);      /* busy L/R */
		}
		pcm[3 * i + 0] = c;
		pcm[3 * i + 1] = lr;
		pcm[3 * i + 2] = (short)(lr - (i % 7));
	}
}

static unsigned encode_one(VO_HANDLE h, const short *pcm, unsigned char *out,
                           unsigned outcap)
{
	VO_CODECBUFFER in = { 0 }, ob = { 0 };
	VO_AUDIO_OUTPUTINFO info = { 0 };
	in.Buffer = (VO_PBYTE)pcm;
	in.Length = 1024 * 3 * 2;
	TASK_CHECK(api.SetInputData(h, &in) == VO_ERR_NONE);
	ob.Buffer = out;
	ob.Length = outcap;
	TASK_CHECK(api.GetOutputData(h, &ob, &info) == VO_ERR_NONE);
	TASK_CHECK(ob.Length > 7);
	return ob.Length;
}

/* ------------------------------------------------------------------ */
/* ELEMENTS group                                                      */
/* ------------------------------------------------------------------ */

static int case_elements_walk(void)
{
	VO_HANDLE h = make_encoder(192000, 1);
	short pcm[3072];
	unsigned char out[20480];
	unsigned f;
	NEED_ENC(h);
	for (f = 0; f < 10; f++) {
		unsigned len, raw;
		FrameParse fp;
		gen_pcm(pcm, f, f & 1);
		len = encode_one(h, pcm, out, sizeof out);
		TASK_CHECK(parse_frame(out, len, 1, &fp, &raw) == 0);
		TASK_CHECK(fp.ok == 1);
		TASK_CHECK(fp.n_sce == 1 && fp.n_cpe == 1);
		TASK_CHECK(fp.sce_bits > 0 && fp.cpe_bits > 0);
		TASK_CHECK(fp.end_pos > fp.sce_bits);
	}
	TASK_CHECK(api.Uninit(h) == VO_ERR_NONE);
	return 0;
}

static int case_elements_raw_mode(void)
{
	VO_HANDLE h = make_encoder(160000, 0);
	short pcm[3072];
	unsigned char out[20480];
	unsigned f;
	NEED_ENC(h);
	for (f = 0; f < 6; f++) {
		unsigned len, raw;
		FrameParse fp;
		gen_pcm(pcm, f, 0);
		len = encode_one(h, pcm, out, sizeof out);
		TASK_CHECK(len > 0);
		TASK_CHECK(parse_frame(out, len, 0, &fp, &raw) == 0);
		TASK_CHECK(raw == len * 8);          /* no ADTS, all bytes are raw */
		TASK_CHECK(fp.n_sce == 1 && fp.n_cpe == 1);
	}
	TASK_CHECK(api.Uninit(h) == VO_ERR_NONE);
	return 0;
}

static int case_elements_transient_independent(void)
{
	VO_HANDLE h = make_encoder(192000, 1);
	short pcm[3072];
	unsigned char out[20480];
	unsigned f;
	int saw_difference = 0;
	TASK_CHECK(h != 0);
	for (f = 0; f < 10; f++) {
		unsigned len, raw;
		FrameParse fp;
		int i;
		memset(pcm, 0, sizeof pcm);
		/* sharp impulse only in the center channel on a few frames */
		if (f == 3 || f == 4) {
			for (i = 400; i < 430; i++)
				pcm[3 * i + 0] = 24000;
		}
		/* steady low-level tone on L/R */
		for (i = 0; i < 1024; i++) {
			short v = (short)(120 * ((i % 17) - 8));
			pcm[3 * i + 1] = v;
			pcm[3 * i + 2] = v;
		}
		len = encode_one(h, pcm, out, sizeof out);
		TASK_CHECK(parse_frame(out, len, 1, &fp, &raw) == 0);
		/* center transient must not be force-synchronized onto L/R */
		if (fp.sce_type != fp.cpe_type)
			saw_difference = 1;
	}
	TASK_CHECK(saw_difference == 1);
	TASK_CHECK(api.Uninit(h) == VO_ERR_NONE);
	return 0;
}

static int case_elements_legacy_bytes(void)
{
	/* mono and stereo keep their original output bytes */
	int ch;
	for (ch = 1; ch <= 2; ch++) {
		VO_HANDLE h = 0;
		VO_CODEC_INIT_USERDATA u = { 0 };
		AACENC_PARAM p = { 0 };
		short pcm[2048];
		unsigned char a[20480], b[20480];
		unsigned ua = 0, ub = 0, f;
		uint32_t rng = 1;
		u.memflag = VO_IMF_USERMEMOPERATOR;
		u.memData = &mem;
		TASK_CHECK(api.Init(&h, VO_AUDIO_CodingAAC, &u) == VO_ERR_NONE);
		p.sampleRate = 48000;
		p.bitRate = ch * 64000;
		p.nChannels = ch;
		p.adtsUsed = 1;
		TASK_CHECK(api.SetParam(h, VO_PID_AAC_ENCPARAM, &p) == VO_ERR_NONE);
		for (f = 0; f < 24; f++) {
			int i;
			for (i = 0; i < 1024 * ch; i++) {
				rng = rng * 1664525u + 1013904223u;
				pcm[i] = (short)((int)((rng >> 19) & 8191) - 4096 +
				                 ((i * 31 + (int)f * 77) % 12000) - 6000);
			}
			ua += encode_one(h, pcm, a + ua, (unsigned)sizeof a - ua);
		}
		TASK_CHECK(api.Uninit(h) == VO_ERR_NONE);
		/* second independent run must be byte-identical */
		TASK_CHECK(api.Init(&h, VO_AUDIO_CodingAAC, &u) == VO_ERR_NONE);
		TASK_CHECK(api.SetParam(h, VO_PID_AAC_ENCPARAM, &p) == VO_ERR_NONE);
		rng = 1;
		for (f = 0; f < 24; f++) {
			int i;
			for (i = 0; i < 1024 * ch; i++) {
				rng = rng * 1664525u + 1013904223u;
				pcm[i] = (short)((int)((rng >> 19) & 8191) - 4096 +
				                 ((i * 31 + (int)f * 77) % 12000) - 6000);
			}
			ub += encode_one(h, pcm, b + ub, (unsigned)sizeof b - ub);
		}
		TASK_CHECK(api.Uninit(h) == VO_ERR_NONE);
		TASK_CHECK(ua == ub);
		TASK_CHECK(memcmp(a, b, ua) == 0);
		TASK_CHECK(ch == 1 ? ua == 4096 : ua == 8199);
	}
	return 0;
}

/* ------------------------------------------------------------------ */
/* BUDGET group                                                        */
/* ------------------------------------------------------------------ */

static int case_budget_ledger(void)
{
	const int bitrate = 192000, sr = 48000;
	VO_HANDLE h = make_encoder(bitrate, 1);
	short pcm[3072];
	unsigned char out[20480];
	unsigned long long phase = 0;
	unsigned long long res;
	unsigned long long avg_exact;
	unsigned long long res_max;
	unsigned f;
	NEED_ENC(h);

	avg_exact = ((unsigned long long)bitrate * 1024) / sr;
	res_max = ((unsigned long long)6144 * 3 - avg_exact);
	res_max = (res_max / 8) * 8;
	res = res_max; /* reservoir starts at its upper limit */

	for (f = 0; f < 12; f++) {
		unsigned len, raw;
		FrameParse fp;
		SURROUND3_LEDGER led;
		unsigned long long avg_bytes, avg_bits;
		gen_pcm(pcm, f, f & 1);
		len = encode_one(h, pcm, out, sizeof out);
		TASK_CHECK(parse_frame(out, len, 1, &fp, &raw) == 0);

		/* independent 64-bit ledger */
		phase += (unsigned long long)bitrate * 1024;
		avg_bytes = phase / ((unsigned long long)8 * sr);
		phase -= avg_bytes * 8 * sr;
		avg_bits = avg_bytes * 8;

		TASK_CHECK(Surround3GetLedger(h, &led) == 0);
		TASK_CHECK((long long)led.phase == (long long)phase);
		TASK_CHECK((unsigned)led.averageBytes == (unsigned)avg_bytes);
		TASK_CHECK((unsigned)led.averageBits == (unsigned)avg_bits);
		TASK_CHECK((unsigned)led.reservoirMax == (unsigned)res_max);
		TASK_CHECK((unsigned)led.frameCapBits == 18432u);

		/* reservoir update using the real raw block bits */
		{
			long long nr = (long long)res + (long long)avg_bits - (long long)raw;
			if (nr < 0)
				nr = 0;
			if (nr > (long long)res_max)
				nr = (long long)res_max;
			res = (unsigned long long)nr;
		}
		TASK_CHECK((unsigned)led.reservoirBits == (unsigned)res);
		TASK_CHECK(raw <= 18432);
	}
	TASK_CHECK(api.Uninit(h) == VO_ERR_NONE);
	return 0;
}

static int case_budget_dynamic_realloc(void)
{
	int scenario;
	unsigned long long sce_busy = 0, cpe_busy = 0;
	unsigned long long sce_calm = 0, cpe_calm = 0;
	unsigned long long nz_sce_busy = 0, nz_cpe_calm = 0;
	unsigned long long nz_sce_calm = 0, nz_cpe_busy = 0;
	for (scenario = 0; scenario < 2; scenario++) {
		VO_HANDLE h = make_encoder(200000, 1);
		short pcm[3072];
		unsigned char out[20480];
		unsigned f;
		NEED_ENC(h);
		for (f = 2; f < 10; f++) { /* skip reservoir-fill warm-up frames */
			unsigned len, raw;
			FrameParse fp;
			gen_pcm(pcm, f, scenario);
			len = encode_one(h, pcm, out, sizeof out);
			TASK_CHECK(parse_frame(out, len, 1, &fp, &raw) == 0);
			if (scenario == 0) {
				sce_busy += fp.sce_bits;
				cpe_calm += fp.cpe_bits;
				nz_sce_busy += fp.sce_nonzero;
				nz_cpe_calm += fp.cpe_nonzero;
			} else {
				sce_calm += fp.sce_bits;
				cpe_busy += fp.cpe_bits;
				nz_sce_calm += fp.sce_nonzero;
				nz_cpe_busy += fp.cpe_nonzero;
			}
		}
		TASK_CHECK(api.Uninit(h) == VO_ERR_NONE);
	}
	/* budget follows demand, not a fixed 1:2 split */
	TASK_CHECK(sce_busy > sce_calm);
	TASK_CHECK(cpe_busy > cpe_calm);
	/* and the reallocation changes the real quantization */
	TASK_CHECK(nz_sce_busy > nz_sce_calm);
	TASK_CHECK(nz_cpe_busy > nz_cpe_calm);
	return 0;
}

static int case_budget_single_reservoir(void)
{
	VO_HANDLE h = make_encoder(128000, 1);
	short pcm[3072];
	unsigned char out[20480];
	unsigned f;
	int prev_res = -1;
	int saw_rise = 0, saw_fall = 0;
	NEED_ENC(h);
	for (f = 0; f < 12; f++) {
		unsigned len, raw;
		FrameParse fp;
		SURROUND3_LEDGER led;
		gen_pcm(pcm, f, f % 3);
		len = encode_one(h, pcm, out, sizeof out);
		TASK_CHECK(parse_frame(out, len, 1, &fp, &raw) == 0);
		TASK_CHECK(Surround3GetLedger(h, &led) == 0);
		/* one reservoir, always legal; element bits + tail equal the raw block */
		TASK_CHECK(led.reservoirBits <= led.reservoirMax);
		TASK_CHECK((fp.sce_bits + fp.cpe_bits + 3 + fp.fill_bits) <= raw + 8);
		if (prev_res >= 0) {
			if ((int)led.reservoirBits > prev_res)
				saw_rise = 1;
			if ((int)led.reservoirBits < prev_res)
				saw_fall = 1;
		}
		prev_res = (int)led.reservoirBits;
	}
	/* a real reservoir actually moves with demand in both directions */
	TASK_CHECK(saw_rise == 1 && saw_fall == 1);
	TASK_CHECK(api.Uninit(h) == VO_ERR_NONE);
	return 0;
}

static int case_budget_range(void)
{
	VO_HANDLE h;
	AACENC_PARAM p = { 0 };
	VO_CODEC_INIT_USERDATA u = { 0 };
	u.memflag = VO_IMF_USERMEMOPERATOR;
	u.memData = &mem;
	/* boundaries accepted */
	TASK_CHECK(api.Init(&h, VO_AUDIO_CodingAAC, &u) == VO_ERR_NONE);
	p.sampleRate = 48000; p.nChannels = 3; p.adtsUsed = 1;
	p.bitRate = 96000;
	TASK_CHECK(api.SetParam(h, VO_PID_AAC_ENCPARAM, &p) == VO_ERR_NONE);
	p.bitRate = 288000;
	TASK_CHECK(api.SetParam(h, VO_PID_AAC_ENCPARAM, &p) == VO_ERR_NONE);
	TASK_CHECK(api.Uninit(h) == VO_ERR_NONE);
	/* out-of-range / wrong rate rejected */
	TASK_CHECK(api.Init(&h, VO_AUDIO_CodingAAC, &u) == VO_ERR_NONE);
	p.bitRate = 95999;
	TASK_CHECK(api.SetParam(h, VO_PID_AAC_ENCPARAM, &p) != VO_ERR_NONE);
	p.bitRate = 288001;
	TASK_CHECK(api.SetParam(h, VO_PID_AAC_ENCPARAM, &p) != VO_ERR_NONE);
	p.bitRate = 192000;
	p.sampleRate = 44100;
	TASK_CHECK(api.SetParam(h, VO_PID_AAC_ENCPARAM, &p) != VO_ERR_NONE);
	TASK_CHECK(api.Uninit(h) == VO_ERR_NONE);
	return 0;
}

/* ------------------------------------------------------------------ */
/* STREAM group                                                        */
/* ------------------------------------------------------------------ */

static int case_stream_chunked_input(void)
{
	VO_HANDLE h = make_encoder(192000, 1);
	short pcm[3072 * 6];
	unsigned char ref[20480], got[20480];
	unsigned f, rlen = 0, glen = 0;
	uint32_t rng = 99;
	NEED_ENC(h);
	/* reference: whole frames at once */
	for (f = 0; f < 6; f++) {
		int i;
		for (i = 0; i < 3072; i++) {
			rng = rng * 1664525u + 1013904223u;
			pcm[3072 * f + i] = (short)(rng >> 17);
		}
		rlen += encode_one(h, pcm + 3072 * f, ref + rlen, sizeof ref - rlen);
	}
	TASK_CHECK(api.Uninit(h) == VO_ERR_NONE);

	/* chunked: irregular even-byte fragments */
	h = make_encoder(192000, 1);
	NEED_ENC(h);
	{
		const unsigned chunk_bytes[6] = { 600, 1536, 384, 2048, 768, 960 };
		unsigned total = 6 * 3072 * 2;
		unsigned off = 0, ci = 0;
		while (off < total) {
			VO_CODECBUFFER in = { 0 }, ob = { 0 };
			VO_AUDIO_OUTPUTINFO info = { 0 };
			unsigned n = chunk_bytes[ci % 6];
			ci++;
			if (n > total - off)
				n = total - off;
			in.Buffer = (VO_PBYTE)((unsigned char *)pcm + off);
			in.Length = n;
			TASK_CHECK(api.SetInputData(h, &in) == VO_ERR_NONE);
			off += n;
			for (;;) {
				int st;
				ob.Buffer = got + glen;
				ob.Length = sizeof got - glen;
				st = api.GetOutputData(h, &ob, &info);
				if ((VO_U32)(unsigned int)st == VO_ERR_INPUT_BUFFER_SMALL)
					break;
				TASK_CHECK(st == VO_ERR_NONE);
				glen += ob.Length;
			}
		}
	}
	TASK_CHECK(api.Uninit(h) == VO_ERR_NONE);
	TASK_CHECK(glen == rlen);
	TASK_CHECK(memcmp(ref, got, glen) == 0);
	return 0;
}

static int case_stream_two_instances(void)
{
	VO_HANDLE h1 = make_encoder(128000, 1);
	VO_HANDLE h2 = make_encoder(256000, 1);
	short p1[3072], p2[3072];
	unsigned char a1[20480], a2[20480], b1[20480], b2[20480];
	unsigned u1 = 0, u2 = 0, v1 = 0, v2 = 0, f;
	NEED_ENC(h1);
	NEED_ENC(h2);
	for (f = 0; f < 10; f++) {
		gen_pcm(p1, f, 0);
		gen_pcm(p2, f, 1);
		/* interleave calls between the two isolated instances */
		u1 += encode_one(h1, p1, a1 + u1, sizeof a1 - u1);
		u2 += encode_one(h2, p2, a2 + u2, sizeof a2 - u2);
	}
	TASK_CHECK(api.Uninit(h1) == VO_ERR_NONE);
	TASK_CHECK(api.Uninit(h2) == VO_ERR_NONE);
	/* fresh instances with the same histories reproduce identical streams */
	h1 = make_encoder(128000, 1);
	h2 = make_encoder(256000, 1);
	NEED_ENC(h1);
	NEED_ENC(h2);
	for (f = 0; f < 10; f++) {
		gen_pcm(p1, f, 0);
		gen_pcm(p2, f, 1);
		v1 += encode_one(h1, p1, b1 + v1, sizeof b1 - v1);
		v2 += encode_one(h2, p2, b2 + v2, sizeof b2 - v2);
	}
	TASK_CHECK(api.Uninit(h1) == VO_ERR_NONE);
	TASK_CHECK(api.Uninit(h2) == VO_ERR_NONE);
	TASK_CHECK(u1 == v1 && memcmp(a1, b1, u1) == 0);
	TASK_CHECK(u2 == v2 && memcmp(a2, b2, u2) == 0);
	TASK_CHECK(memcmp(a1, a2, u1 < u2 ? u1 : u2) != 0);
	return 0;
}

static int case_stream_full_and_tail(void)
{
	VO_HANDLE h = make_encoder(192000, 1);
	short pcm[3072 * 5 + 128];
	unsigned char out[20480];
	unsigned frames = 0, f;
	uint32_t rng = 7;
	NEED_ENC(h);
	for (f = 0; f < 5; f++) {
		int i;
		for (i = 0; i < 3072; i++) {
			rng = rng * 1103515245u + 12345u;
			pcm[3072 * f + i] = (short)(rng >> 17);
		}
	}
	/* feed all complete frames plus an incomplete even-byte tail */
	{
		VO_CODECBUFFER in = { 0 }, ob = { 0 };
		VO_AUDIO_OUTPUTINFO info = { 0 };
		int st;
		in.Buffer = (VO_PBYTE)pcm;
		in.Length = 5 * 3072 * 2 + 256; /* 128 extra shorts = 256 bytes */
		TASK_CHECK(api.SetInputData(h, &in) == VO_ERR_NONE);
		for (;;) {
			ob.Buffer = out;
			ob.Length = sizeof out;
			st = api.GetOutputData(h, &ob, &info);
			if ((VO_U32)(unsigned int)st == VO_ERR_INPUT_BUFFER_SMALL)
				break;
			TASK_CHECK(st == VO_ERR_NONE);
			frames++;
		}
	}
	TASK_CHECK(frames == 5); /* tail is buffered, never emitted as a frame */
	/* completing the tail now yields exactly one more frame */
	{
		VO_CODECBUFFER in = { 0 }, ob = { 0 };
		VO_AUDIO_OUTPUTINFO info = { 0 };
		int st;
		in.Buffer = (VO_PBYTE)pcm;
		in.Length = 3072 * 2 - 256;
		TASK_CHECK(api.SetInputData(h, &in) == VO_ERR_NONE);
		ob.Buffer = out;
		ob.Length = sizeof out;
		st = api.GetOutputData(h, &ob, &info);
		TASK_CHECK(st == VO_ERR_NONE);
		frames++;
	}
	TASK_CHECK(frames == 6);
	TASK_CHECK(api.Uninit(h) == VO_ERR_NONE);
	return 0;
}

static int case_stream_determinism(void)
{
	VO_HANDLE h1 = make_encoder(192000, 1);
	VO_HANDLE h2 = make_encoder(192000, 1);
	short pcm[3072];
	unsigned char a[20480], b[20480];
	unsigned ua = 0, ub = 0, f;
	NEED_ENC(h1);
	NEED_ENC(h2);
	for (f = 0; f < 8; f++) {
		gen_pcm(pcm, f, f & 1);
		ua += encode_one(h1, pcm, a + ua, sizeof a - ua);
		ub += encode_one(h2, pcm, b + ub, sizeof b - ub);
	}
	TASK_CHECK(ua == ub && memcmp(a, b, ua) == 0);
	TASK_CHECK(api.Uninit(h1) == VO_ERR_NONE);
	TASK_CHECK(api.Uninit(h2) == VO_ERR_NONE);
	return 0;
}

/* ------------------------------------------------------------------ */
/* registration                                                        */
/* ------------------------------------------------------------------ */

const struct task_case task_cases[] = {
	{ "elements", "walk_two_elements_and_tail", case_elements_walk },
	{ "elements", "raw_mode_same_elements", case_elements_raw_mode },
	{ "elements", "center_transient_not_synced_to_lr", case_elements_transient_independent },
	{ "elements", "legacy_mono_stereo_bytes", case_elements_legacy_bytes },

	{ "budget", "average_budget_64bit_ledger", case_budget_ledger },
	{ "budget", "dynamic_reallocation_follows_pe", case_budget_dynamic_realloc },
	{ "budget", "single_shared_reservoir", case_budget_single_reservoir },
	{ "budget", "bitrate_range_validation", case_budget_range },

	{ "stream", "irregular_even_byte_chunks", case_stream_chunked_input },
	{ "stream", "two_interleaved_instances", case_stream_two_instances },
	{ "stream", "full_input_with_buffered_tail", case_stream_full_and_tail },
	{ "stream", "deterministic_output", case_stream_determinism },
};
const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);

/* one-time table construction */
static void __attribute__((constructor)) tables_init(void)
{
	cb_build();
	scf_build();
}
