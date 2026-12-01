/*
 * aac960_gen.h - C generator for the raw AAC-LC 960/120 test streams.
 *
 * The generator emits real raw_data_block AUs (the same bit syntax the
 * Helix parser consumes) against the geometry tables in
 * src/libhelix-aac/aac960_geom.c, so every field (sample rate index,
 * window sequence, grouping, SFB boundaries, Huffman codes, scale
 * factors, TNS/PNS/MS/intensity data) has a documented source:
 *
 *   - geometry tables: ISO 14496-3 SFB tables scaled 1024->960 and
 *     128->120 (factor 15/16), quantized to 4-coefficient boundaries
 *   - Huffman codes: the library's own huffTabSpec/huffTabScaleFact
 *     canonical tables (the generator inverts the canonical mapping)
 *   - window formulas: the AAC sine and Kaiser-Bessel synthesis windows
 *
 * The same generator is used by tests/aac960_contract.c and by
 * examples/aac960.c (which includes aac960_gen.c directly).
 */
#ifndef AAC960_GEN_H
#define AAC960_GEN_H

#include "aacdec.h"

#ifdef __cplusplus
extern "C" {
#endif

#define AAC960_GEN_MAX_AU_BYTES 4096

/* Map a supported sample rate (Hz) to the sampRateTab index. */
int aac960GenRateIdx(int rate);

/* Configure a decoder handle for raw 960 mode.  rate must be one of
 * 22050/32000/44100/48000 and nChans 1 or 2.  Returns 0 on success. */
int aac960GenConfigure(HAACDecoder d, int rate, int nChans);

typedef struct _Aac960GenFrame {
    int rate;            /* 22050 / 32000 / 44100 / 48000 */
    int nChans;          /* 1 = SCE, 2 = CPE with common window */
    int winSeq;          /* 0 ONLY_LONG, 1 LONG_START, 2 EIGHT_SHORT, 3 LONG_STOP */
    int winShape;        /* 0 = sine, 1 = KBD */
    int maxSFB;          /* coded scalefactor bands per window group */
    unsigned sfGroup;    /* 7-bit short grouping field (0 => 8 singleton groups) */
    int globalGain;      /* 8-bit global gain; plain CB1 bands use sf == globalGain */

    /* Per-band codebooks for the LEFT (or mono) channel, length maxSFB.
     * 0 = zero band, 1 = CB1 signed quad, 13 = PNS, 14/15 = intensity.
     * NULL means all bands use codebook 1. */
    const unsigned char *cbL;
    /* Right-channel codebooks for a CPE (NULL => same as cbL / all CB1). */
    const unsigned char *cbR;

    /* Quantized spectral pattern for the left/mono channel.
     * Long:  q[k], k = 0..959 (only the first maxSFB bands are coded).
     * Short: q[win*120 + k], win = 0..7.
     * CB1 components must be in {-1,0,+1}.  NULL => silence. */
    const signed char *qL;
    const signed char *qR;

    /* Scalefactor differential payloads.  For plain CB1 bands the generator
     * emits delta 0 so the band scalefactor equals globalGain.  For a PNS
     * band (cb 13) the FIRST PNS energy is emitted as the raw 9-bit value
     * pnsEnergy9 (set so decoded nrg ~= globalGain: pnsEnergy9 = gg+346).
     * For intensity bands (cb 14/15) isDelta is emitted (cumulative
     * intensity weight starts at 0). */
    int pnsEnergy9;
    int isDelta;

    /* Stereo tools (CPE only) */
    int msMaskPresent;   /* 0 none, 1 explicit per-SFB mask, 2 all-MS */
    const unsigned char *msMaskBits; /* packed bits, group*maxSFB bits; NULL=>all zero */

    /* TNS payload (simple deterministic presets) */
    int tns;             /* 0 absent, 1 present */
    int tnsPreset;       /* 0 = low-band long filter, 1 = high-band long,
                          * 2 = short filters on several windows */
} Aac960GenFrame;

/* Build one raw AU.  Returns the AU length in bytes (>0), or -1 on error.
 * The buffer must hold at least AAC960_GEN_MAX_AU_BYTES. */
int aac960GenBuild(unsigned char *out, int cap, const Aac960GenFrame *f);

/* Fill a CB1-safe deterministic tonal pattern (components in {-1,0,1})
 * into q[0..frameN-1] with frameN = 960 (long) or 960 laid out as
 * 8x120 (short).  The pattern puts a low-frequency tone in every window
 * so long and short synthesis are visibly non-silent. */
void aac960GenTonePattern(signed char *q, int winSeq, int seed);

/* The canonical continuity cycle used by the contract and example:
 * five frames long(sin) -> start(sin) -> short(sin, grouped) ->
 * stop(sin) -> long(KBD), all at 48 kHz mono, with a fresh tone pattern
 * per frame.  Fills frames[0..4] (caller owns the q storage; the returned
 * frames point at the supplied q arrays).  Returns 5. */
int aac960GenContinuityCycle(Aac960GenFrame *frames, signed char *q[5],
                            int rate);

/* Build a legacy 1024-sample mono LC raw AU (ONLY_LONG, sin, maxSFB=4,
 * one CB1 section; q[0..15] holds the four quads in {-1,0,+1}; every
 * coded band uses scalefactor == gg via delta-0).  The raw AU carries no
 * rate field, so the caller configures the decoder with the old API at
 * any supported rate (the first four long SFB boundaries are 0,4,8,12,16
 * in every rate table).  Returns AU length or -1. */
int aac960GenBuild1024Tone(unsigned char *out, int cap,
                           const signed char *q, int gg);

#ifdef __cplusplus
}
#endif

#endif /* AAC960_GEN_H */
