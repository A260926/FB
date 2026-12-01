/*
	Independent per-nibble reference model for Yamaha ADPCM-A.

	This is deliberately written from the hardware description rather than
	calling the production yma_step: 49 step sizes, 16 signed deltas,
	the 8 entry adjust table, 12 bit two's complement wrap-around, and
	negative deltas divided by 8 with truncation toward zero.  The tests
	compare production PCM and predictor states against this model.
*/

#ifndef REFERENCE_YMA_H
#define REFERENCE_YMA_H

#include <stdint.h>

typedef struct ref_state {
	int16_t history; /* sign extended 12 bit */
	uint8_t step;    /* 0..48 */
} ref_state;

static const uint16_t ref_step_table[49] = {
	16, 17, 19, 21, 23, 25, 28, 31,
	34, 37, 41, 45, 50, 55, 60, 66,
	73, 80, 88, 97, 107, 118, 130, 143,
	157, 173, 190, 209, 230, 253, 279, 307,
	337, 371, 408, 449, 494, 544, 598, 658,
	724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552
};

static const int16_t ref_delta_table[16] = {
	1, 3, 5, 7, 9, 11, 13, 15,
	-1, -3, -5, -7, -9, -11, -13, -15
};

static const int8_t ref_adjust_table[8] = {
	-1, -1, -1, -1, 2, 5, 7, 9
};

static int ref_floor_div8(int v)
{
	/* C's / truncates toward zero, which is what the hardware does for
	 * the negative deltas produced by nibbles 8..15. */
	return v / 8;
}

static void ref_step(uint8_t nibble, ref_state *state)
{
	int step_size = ref_step_table[state->step];
	int delta = ref_floor_div8(ref_delta_table[nibble & 15] * step_size);
	int ring = (state->history + delta) & 0x0fff;
	int out = (ring & 0x0800) ? (ring | ~0x0fff) : ring;
	int adjusted = state->step + ref_adjust_table[nibble & 7];
	if (adjusted < 0)
		adjusted = 0;
	if (adjusted > 48)
		adjusted = 48;
	state->history = (int16_t)out;
	state->step = (uint8_t)adjusted;
}

/* Decode `count` nibbles from a byte array starting at nibble offset. */
static void ref_decode(const uint8_t *bytes, uint64_t first_nibble,
                       uint64_t count, ref_state *state, int16_t *pcm)
{
	uint64_t i;
	for (i = 0; i < count; i++) {
		uint64_t at = first_nibble + i;
		uint8_t byte = bytes[at >> 1];
		uint8_t nib = (at & 1) ? (uint8_t)(byte & 15)
		                       : (uint8_t)(byte >> 4);
		ref_step(nib, state);
		if (pcm)
			pcm[i] = (int16_t)((uint16_t)state->history << 4);
	}
}

/* A logical reference timeline: a list of clips with no predictor reset
 * between them, used to check concat/repeat/slice compositions. */
typedef struct ref_piece {
	const uint8_t *bytes;
	uint64_t first_nibble;
	uint64_t count;
} ref_piece;

static void ref_decode_pieces(const ref_piece *pieces, size_t n,
                              ref_state *state, int16_t *pcm)
{
	size_t i;
	uint64_t out = 0;
	for (i = 0; i < n; i++) {
		ref_decode(pieces[i].bytes, pieces[i].first_nibble,
		           pieces[i].count, state, pcm ? pcm + out : NULL);
		out += pieces[i].count;
	}
}

#endif
