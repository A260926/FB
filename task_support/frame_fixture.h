#ifndef FRAME_FIXTURE_H
#define FRAME_FIXTURE_H
#include <stddef.h>
#include <stdint.h>
#include <string.h>
/* Synthetic MPEG-1 Layer III, table-1 pair (1,0), long blocks.
 * No downloaded audio or frozen decoder output. Input construction only. */
static void fixture_bits(unsigned char *out, unsigned *pos, unsigned value, unsigned count) {
    while(count) { --count; if((value>>count)&1u) out[*pos/8]|=(unsigned char)(1u<<(7-*pos%8)); ++*pos; }
}
static unsigned fixture_crc_bit(unsigned crc, unsigned bit) {
    unsigned msb=(crc>>15)^bit;
    return ((crc<<1)^((msb&1)?0x8005u:0u))&65535u;
}
static size_t fixture_frame(unsigned char *out, unsigned rate_index, unsigned channels,
                            unsigned padding, unsigned crc_on, unsigned phase) {
    static const unsigned rates[]={44100,48000,32000};
    if(rate_index>2 || (channels!=1 && channels!=2))return 0;
    size_t size=144u*128000u/rates[rate_index]+padding;
    memset(out,0,size);
    uint32_t head=0xfffb9000u|(rate_index<<10)|(padding<<9)|((channels==1?3u:0u)<<6);
    if(crc_on)head&=~(1u<<16);
    for(int i=0;i<4;i++)out[i]=(unsigned char)(head>>(24-8*i));
    unsigned side=4+(crc_on?2:0),pos=side*8;
    fixture_bits(out,&pos,0,9); /* main_data_begin */
    fixture_bits(out,&pos,0,channels==1?5:3);
    for(unsigned ch=0;ch<channels;ch++)fixture_bits(out,&pos,0,4); /* scfsi */
    for(unsigned gr=0;gr<2;gr++)for(unsigned ch=0;ch<channels;ch++) {
        fixture_bits(out,&pos,3,12); /* part2_3_length: one pair plus sign */
        fixture_bits(out,&pos,1,9); fixture_bits(out,&pos,230,8);
        fixture_bits(out,&pos,0,4); fixture_bits(out,&pos,0,1);
        fixture_bits(out,&pos,1,5); fixture_bits(out,&pos,0,5); fixture_bits(out,&pos,0,5);
        fixture_bits(out,&pos,0,4); fixture_bits(out,&pos,0,3);
        fixture_bits(out,&pos,0,1); fixture_bits(out,&pos,0,1); fixture_bits(out,&pos,0,1);
    }
    unsigned end=side+(channels==1?17:32);
    if(pos!=end*8)return 0;
    for(unsigned gr=0;gr<2;gr++)for(unsigned ch=0;ch<channels;ch++) {
        fixture_bits(out,&pos,1,2); /* Huffman table 1: 01 => (1,0) */
        fixture_bits(out,&pos,(phase+gr+ch)&1u,1);
    }
    if(crc_on) {
        unsigned crc=65535;
        for(unsigned i=16;i<32;i++)crc=fixture_crc_bit(crc,(head>>(31-i))&1u);
        for(unsigned i=side*8;i<end*8;i++)crc=fixture_crc_bit(crc,(out[i/8]>>(7-i%8))&1u);
        out[4]=(unsigned char)(crc>>8);out[5]=(unsigned char)crc;
    }
    return size;
}

/* =====================================================================
 * Rich deterministic sequence builder for damage tests / examples.
 *
 * Unlike fixture_frame() this builds a whole sequence of MPEG-1 Layer III
 * frames on the contract's logical tape (concatenated main-data slots),
 * with controllable bitrate/padding/CRC per frame, mono/stereo/joint/
 * dual modes, all four window types + mixed blocks, SCFSI reuse groups,
 * real scalefactor bits and several nonzero table-1 Huffman pairs per
 * span. Every frame's span geometry is reported in fx_map so the test can
 * independently place byte-accurate damage markers and compute the
 * expected suppression masks. No external encoder/decoder is used.
 * ===================================================================== */
#include <stdlib.h>

#define FX_MAX_FRAMES 48u
#define FX_TAPE_PER_FRAME 1500u

typedef struct {
    unsigned rate_index;        /* 0=44100 1=48000 2=32000 (fixed/session) */
    unsigned bitrate_index;     /* MPEG-1 L3 table index 1..14 (may vary) */
    unsigned channels;          /* 1 or 2 (fixed/session) */
    unsigned mode;              /* 0 stereo 1 joint 2 dual 3 mono */
    unsigned mode_ext;          /* joint-stereo extension bits */
    unsigned padding;           /* padding bit */
    unsigned crc;               /* 1 = CRC word present (protection=0) */
    unsigned win[2][2];         /* block type per gr/ch: 0 long,2 short,1/3 */
    unsigned mixed[2][2];       /* mixed_block_flag per gr/ch */
    unsigned scfsi[2][4];       /* SCFSI per channel and long group */
    unsigned sfc;                /* scalefac_compress 0..15 */
    unsigned sf_value;          /* value emitted for every scalefactor */
    unsigned pairs;             /* table-1 (1,1) Huffman pairs per span 1..6 */
    unsigned seed;              /* sign-pattern seed */
    unsigned global_gain;       /* global_gain field 0..255 */
    unsigned mdb;               /* main_data_begin (tape back-reference) */
} fx_spec;

typedef struct {
    size_t frame_off;           /* compressed offset of frame header */
    size_t frame_size;
    size_t main_off;             /* compressed offset of main-data slot */
    size_t C;                   /* tape coordinate of this slot's first byte */
    size_t S;                   /* main-data slot bytes */
    unsigned mdb;
    unsigned long long span_bit[4]; /* tape-absolute start bit of each span */
    unsigned span_len[4];           /* part2_3_length of each span */
    unsigned long long sf_bit[4][4];/* long-group scalefactor start (tape bit) */
    unsigned sf_len[4][4];           /* long-group scalefactor bit length */
    unsigned long long huff_bit[4];  /* Huffman region start (tape bit) */
    unsigned huff_len[4];            /* Huffman region bit length */
    unsigned span_total_bits;
} fx_map;

static const unsigned fx_bitrates_l3[15] = {
    0,32000,40000,48000,56000,64000,80000,96000,
    112000,128000,160000,192000,224000,256000,320000
};
static const unsigned fx_rates[3] = {44100,48000,32000};
static const unsigned fx_sf_sizes[16][2] = {
    {0,0},{0,1},{0,2},{0,3},{3,0},{1,1},{1,2},{1,3},
    {2,1},{2,2},{2,3},{3,1},{3,2},{3,3},{4,2},{4,3}
};
/* Long scalefactor band boundaries per rate index (copied from the
 * decoder's g_sf_band_indices so region counts match). */
static const unsigned fx_lbands[3][23] = {
    {0,4,8,12,16,20,24,30,36,44,52,62,74,90,110,134,162,196,238,288,342,418,576},
    {0,4,8,12,16,20,24,30,36,42,50,60,72,88,106,128,156,190,230,276,330,384,576},
    {0,4,8,12,16,20,24,30,36,44,54,66,82,102,126,156,194,240,296,364,448,550,576}
};

static void fx_spec_default(fx_spec *c, unsigned channels, unsigned mode) {
    memset(c, 0, sizeof(*c));
    c->rate_index = 0;
    c->bitrate_index = 9;       /* 128 kbps */
    c->channels = channels;
    c->mode = mode;
    c->mode_ext = 0;
    c->padding = 0;
    c->crc = 0;
    c->sfc = 0;                 /* zero-length scalefactor bits */
    c->sf_value = 0;
    c->pairs = 2;               /* four nonzero lines per span */
    c->seed = 1;
    c->global_gain = 230;       /* strong requantized level */
    c->mdb = 0;
    for (unsigned gr = 0; gr < 2; gr++)
        for (unsigned ch = 0; ch < 2; ch++) {
            c->win[gr][ch] = 0; /* long blocks */
            c->mixed[gr][ch] = 0;
        }
}

static void fx_putbits_ll(unsigned char *out, unsigned long long *pos,
                          unsigned value, unsigned count) {
    while (count) {
        --count;
        if ((value >> count) & 1u)
            out[*pos / 8u] |= (unsigned char)(1u << (7u - (*pos % 8u)));
        ++*pos;
    }
}

/* Number of scalefactor bits emitted by one span (mirrors the production
 * Read_Main_L3 scalefactor layout, including SCFSI reuse). */
static unsigned fx_span_sf_bits(const fx_spec *c, unsigned gr, unsigned ch) {
    unsigned s1 = fx_sf_sizes[c->sfc][0];
    unsigned s2 = fx_sf_sizes[c->sfc][1];
    unsigned bits = 0;
    if (c->win[gr][ch] == 2) {
        if (c->mixed[gr][ch]) {
            unsigned sfb;
            bits += 8u * s1;
            for (sfb = 3; sfb < 12; sfb++) {
                unsigned nb = (sfb < 6) ? s1 : s2;
                bits += 3u * nb;
            }
        } else {
            unsigned sfb;
            for (sfb = 0; sfb < 12; sfb++) {
                unsigned nb = (sfb < 6) ? s1 : s2;
                bits += 3u * nb;
            }
        }
    } else {
        static const unsigned lo[4] = {0, 6, 11, 16};
        static const unsigned hi[4] = {6, 11, 16, 21};
        unsigned g;
        for (g = 0; g < 4; g++) {
            unsigned cnt = hi[g] - lo[g]; /* 6,5,5,5 long scalefactor bands */
            unsigned nb = (g < 2) ? s1 : s2;
            if (gr == 1 && c->scfsi[ch][g]) continue; /* copied from gr0 */
            bits += cnt * nb;
        }
    }
    return bits;
}

/* Emit one span's scalefactor bits at tape bit position *pos. */
static void fx_emit_sf(unsigned char *tape, unsigned long long *pos,
                       const fx_spec *c, unsigned gr, unsigned ch,
                       fx_map *m, unsigned k) {
    unsigned s1 = fx_sf_sizes[c->sfc][0];
    unsigned s2 = fx_sf_sizes[c->sfc][1];
    if (c->win[gr][ch] == 2) {
        if (c->mixed[gr][ch]) {
            unsigned sfb, win;
            for (sfb = 0; sfb < 8; sfb++)
                fx_putbits_ll(tape, pos, c->sf_value & ((1u << s1) - 1u), s1);
            for (sfb = 3; sfb < 12; sfb++) {
                unsigned nb = (sfb < 6) ? s1 : s2;
                for (win = 0; win < 3; win++)
                    fx_putbits_ll(tape, pos, c->sf_value & ((1u << nb) - 1u), nb);
            }
        } else {
            unsigned sfb, win;
            for (sfb = 0; sfb < 12; sfb++) {
                unsigned nb = (sfb < 6) ? s1 : s2;
                for (win = 0; win < 3; win++)
                    fx_putbits_ll(tape, pos, c->sf_value & ((1u << nb) - 1u), nb);
            }
        }
        return;
    }
    for (unsigned g = 0; g < 4; g++) {
        static const unsigned lo[4] = {0, 6, 11, 16};
        static const unsigned hi[4] = {6, 11, 16, 21};
        unsigned a = lo[g], b = hi[g];
        unsigned nb = (g < 2) ? s1 : s2;
        unsigned cnt = b - a;
        unsigned sfb;
        if (gr == 1 && c->scfsi[ch][g]) {
            if (m) m->sf_len[k][g] = 0; /* no bits; reused from gr0 */
            continue;
        }
        if (m) { m->sf_bit[k][g] = *pos; m->sf_len[k][g] = (unsigned long long)cnt * nb; }
        for (sfb = a; sfb < b; sfb++)
            fx_putbits_ll(tape, pos,
                          nb ? (c->sf_value & ((1u << nb) - 1u)) : 0u, nb);
    }
}

/* Emit table-1 (1,1) pairs. The table-1 tree encodes (1,1) as code 000;
 * each of the two nonzero coordinates then gets one sign bit
 * (bit=1 -> negative), matching Huffman_Decode(). */
static void fx_emit_huff_t1(unsigned char *tape, unsigned long long *pos,
                            const fx_spec *c, unsigned gr, unsigned ch) {
    for (unsigned p = 0; p < c->pairs; p++) {
        unsigned sx = (c->seed + p * 5u + gr * 7u + ch * 3u) & 1u;
        unsigned sy = (c->seed + p * 11u + gr * 5u + ch * 13u + 1u) & 1u;
        fx_putbits_ll(tape, pos, 0u, 3u);  /* code 000 -> (x=1,y=1) */
        fx_putbits_ll(tape, pos, sx, 1u);  /* sign of x */
        fx_putbits_ll(tape, pos, sy, 1u);  /* sign of y */
    }
}

/* Build a sequence. Returns total compressed bytes written, or 0 on
 * invalid arguments / insufficient capacity. maps may be NULL.
 * Two passes: all headers/side info and all tape payloads are produced
 * first (so cross-frame main_data_begin back-references can land in
 * earlier slots), then every slot is copied from the tape into its frame. */
static size_t fx_build_sequence(unsigned char *out, size_t out_cap,
                                const fx_spec *specs, unsigned n,
                                fx_map *maps) {
    unsigned char *tape;
    size_t total = 0, C = 0;
    unsigned i, k;
    if (!out || !specs || n == 0 || n > FX_MAX_FRAMES) return 0;
    tape = (unsigned char *)calloc((size_t)n * FX_TAPE_PER_FRAME, 1);
    if (!tape) return 0;

    for (i = 0; i < n; i++) {
        const fx_spec *c = &specs[i];
        unsigned nch = (c->channels == 1) ? 1u : 2u;
        unsigned side_size = (nch == 1) ? 17u : 32u;
        unsigned overhead = 4u + (c->crc ? 2u : 0u);
        unsigned F = (unsigned)((144u * fx_bitrates_l3[c->bitrate_index]) /
                               fx_rates[c->rate_index]) + c->padding;
        size_t S = (size_t)F - overhead - side_size;
        unsigned side = 4u + (c->crc ? 2u : 0u);
        uint32_t head;
        unsigned long long spos;
        unsigned p23[4];
        unsigned long long tpos, cum;
        fx_map *m = maps ? &maps[i] : NULL;

        if (c->rate_index > 2 || c->bitrate_index == 0 || c->bitrate_index > 14) goto fail;
        if (c->channels != 1 && c->channels != 2) goto fail;
        if (c->pairs == 0 || c->pairs > 6) goto fail;
        if ((unsigned long long)c->mdb > C || S == 0 || S > FX_TAPE_PER_FRAME) goto fail;
        if (total + F > out_cap) goto fail;

        memset(out + total, 0, F);
        head = 0xfffb9000u;
        head &= ~0x0000f000u;
        head |= (c->bitrate_index << 12);
        head |= (c->rate_index << 10);
        head |= (c->padding ? (1u << 9) : 0u);
        head |= ((nch == 1 ? 3u : (c->mode & 3u)) << 6);
        head |= ((c->mode_ext & 3u) << 4);
        if (c->crc) head &= ~(1u << 16); /* protection_bit = 0 -> CRC */
        for (unsigned b = 0; b < 4; b++)
            out[total + b] = (unsigned char)(head >> (24 - 8 * b));

        if (m) {
            memset(m, 0, sizeof(*m));
            m->frame_off = total;
            m->frame_size = F;
            m->main_off = total + overhead + side_size;
            m->C = C;
            m->S = S;
            m->mdb = c->mdb;
        }

        /* ---- side information (exact decoder field order) ---- */
        spos = (unsigned long long)side * 8u;
        fx_putbits_ll(out + total, &spos, c->mdb, 9);
        fx_putbits_ll(out + total, &spos, 0, nch == 1 ? 5 : 3);
        for (unsigned ch = 0; ch < nch; ch++)
            for (unsigned g = 0; g < 4; g++)
                fx_putbits_ll(out + total, &spos, c->scfsi[ch][g] & 1u, 1);
        for (unsigned gr = 0; gr < 2; gr++) {
            for (unsigned ch = 0; ch < nch; ch++) {
                unsigned sf_bits = fx_span_sf_bits(c, gr, ch);
                unsigned huff_bits = 5u * c->pairs;
                unsigned kk = gr * nch + ch;
                p23[kk] = sf_bits + huff_bits;
                fx_putbits_ll(out + total, &spos, p23[kk], 12);
                fx_putbits_ll(out + total, &spos, 2u * c->pairs, 9); /* big_values */
                fx_putbits_ll(out + total, &spos, c->global_gain, 8);
                fx_putbits_ll(out + total, &spos, c->sfc & 0xfu, 4);
                fx_putbits_ll(out + total, &spos, c->win[gr][ch] ? 1u : 0u, 1);
                if (c->win[gr][ch]) {
                    fx_putbits_ll(out + total, &spos, c->win[gr][ch] & 3u, 2); /* block_type */
                    fx_putbits_ll(out + total, &spos, c->mixed[gr][ch] & 1u, 1);
                    fx_putbits_ll(out + total, &spos, 1u, 5); /* table0 = 1 */
                    fx_putbits_ll(out + total, &spos, 0u, 5);
                    for (unsigned w = 0; w < 3; w++)
                        fx_putbits_ll(out + total, &spos, 0u, 3); /* subblock_gain */
                } else {
                    /* Choose region0_count so all big_values lines stay in
                     * region 0 (Huffman table 1). */
                    unsigned r0 = 0;
                    for (unsigned j = 1; j <= 22; j++) {
                        if (fx_lbands[c->rate_index][j] > 2u * (c->pairs - 1u)) {
                            r0 = j - 1;
                            break;
                        }
                    }
                    fx_putbits_ll(out + total, &spos, 1u, 5); /* table0 */
                    fx_putbits_ll(out + total, &spos, 0u, 5);
                    fx_putbits_ll(out + total, &spos, 0u, 5);
                    fx_putbits_ll(out + total, &spos, r0 & 0xfu, 4);
                    fx_putbits_ll(out + total, &spos, 0u, 3); /* region1 */
                }
                fx_putbits_ll(out + total, &spos, 0u, 1); /* preflag */
                fx_putbits_ll(out + total, &spos, 0u, 1); /* scalefac_scale */
                fx_putbits_ll(out + total, &spos, 0u, 1); /* count1 table */
            }
        }
        if (spos != (unsigned long long)(side + side_size) * 8u) goto fail;

        /* ---- CRC over header/side bits (decoder does not validate) ---- */
        if (c->crc) {
            unsigned crc = 65535;
            for (unsigned b = 16; b < 32; b++)
                crc = fixture_crc_bit(crc, (head >> (31 - b)) & 1u);
            for (unsigned b = (unsigned)side * 8u;
                 b < (unsigned)(side + side_size) * 8u; b++)
                crc = fixture_crc_bit(crc,
                    (out[total + b / 8u] >> (7 - b % 8u)) & 1u);
            out[total + 4] = (unsigned char)(crc >> 8);
            out[total + 5] = (unsigned char)crc;
        }

        /* ---- span payloads on the logical tape ---- */
        tpos = 8ULL * ((unsigned long long)C - c->mdb);
        cum = 0;
        for (k = 0; k < 2u * nch; k++) {
            unsigned gr = k / nch, ch = k % nch;
            unsigned long long start = tpos + cum;
            unsigned long long here = start;
            if (m) { m->span_bit[k] = start; m->span_len[k] = p23[k]; }
            fx_emit_sf(tape, &here, c, gr, ch, m, k);
            if (m) { m->huff_bit[k] = here; m->huff_len[k] = 5u * c->pairs; }
            fx_emit_huff_t1(tape, &here, c, gr, ch);
            if (here - start != p23[k]) goto fail;
            if (here > 8ULL * ((unsigned long long)C + S)) goto fail;
            cum += p23[k];
        }
        if (m) m->span_total_bits = (unsigned)cum;

        total += F;
        C += S;
    }

    /* ---- pass 2: place every slot into its frame's main-data area ---- */
    for (i = 0; i < n; i++) {
        const fx_map *m = maps ? &maps[i] : NULL;
        if (m)
            memcpy(out + m->main_off, tape + m->C, m->S);
    }
    free(tape);
    return total;
fail:
    free(tape);
    return 0;
}

/* Map a logical tape byte coordinate to its compressed stream offset.
 * maps[i].main_off is already the absolute compressed offset of frame
 * i's slot start (frame_off + header/CRC/sideinfo). Returns (size_t)-1
 * when the coordinate is outside the built slots. */
static size_t fx_tape_to_file(const fx_map *maps, unsigned n,
                              unsigned long long tape_byte) {
    unsigned i;
    for (i = 0; i < n; i++) {
        if ((unsigned long long)maps[i].C <= tape_byte &&
            tape_byte < (unsigned long long)maps[i].C + maps[i].S)
            return maps[i].main_off +
                   (size_t)(tape_byte - (unsigned long long)maps[i].C);
    }
    return (size_t)-1;
}

#endif
