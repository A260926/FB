/*
	Example: looping a Yamaha ADPCM-A clip with a continuous predictor.

	Builds a small non-silent clip, repeats it, slices out a middle section
	and appends a tail, then prints the PCM at a position near the end of a
	logical track that is far too large to decode in full.  The predictor
	never resets at a cut or a loop boundary, so the samples differ from a
	loop that restarts the predictor each pass.
*/

#include <stdint.h>
#include <stdio.h>

#include "yma_timeline.h"

/* A short ADPCM-A phrase (high nibble first). */
static const uint8_t phrase[] = {
	0x77, 0x7f, 0xf0, 0x80, 0x12, 0x34,
	0x56, 0x78, 0x9a, 0xbc, 0xde, 0xf0,
};

static const uint8_t tail[] = {0x9d, 0x26, 0xeb, 0x50};

int main(void)
{
	const uint64_t phrase_nibbles = (uint64_t)sizeof(phrase) * 2;
	yma_clip *leaf, *looped, *mid, *tail_clip, *block, *track;
	yma_cursor *cursor;
	yma_seek_stats stats;
	int16_t pcm[6];
	size_t written = 0;
	uint64_t total, near_end, i;

	leaf = yma_clip_new(phrase, sizeof(phrase), 0, phrase_nibbles);
	looped = yma_clip_repeat(leaf, 1ULL << 40);
	/* Cut a window in the middle of the repeated phrase; odd length so the
	 * cut does not land on a byte boundary. */
	mid = yma_clip_slice(looped, 123456789ULL, 1001);
	tail_clip = yma_clip_new(tail, sizeof(tail), 0, (uint64_t)sizeof(tail) * 2);
	block = yma_clip_concat(mid, tail_clip);
	track = yma_clip_repeat(block, 1ULL << 32);

	if (!leaf || !looped || !mid || !tail_clip || !block || !track) {
		fprintf(stderr, "construction failed\n");
		return 1;
	}
	total = yma_clip_length(track);
	near_end = total - 6;

	cursor = yma_cursor_new(track);
	if (!cursor) {
		fprintf(stderr, "cursor failed\n");
		return 1;
	}
	if (yma_cursor_seek(cursor, near_end) != 0) {
		fprintf(stderr, "seek failed\n");
		return 1;
	}
	if (yma_cursor_read(cursor, pcm, 6, &written) != 0 || written != 6) {
		fprintf(stderr, "read failed\n");
		return 1;
	}
	yma_cursor_stats(cursor, &stats);

	printf("track length %llu samples, near-end position %llu\n",
	       (unsigned long long)total, (unsigned long long)near_end);
	printf("near-end PCM:");
	for (i = 0; i < written; i++)
		printf(" %d", pcm[i]);
	printf("\n");
	printf("seek/read stats: scalar_steps=%llu map_entries=%llu\n",
	       (unsigned long long)stats.scalar_steps,
	       (unsigned long long)stats.map_entries);

	printf("continuous predictor: cuts and loop repeats carry the state\n");
	printf("reset-every-loop: each pass restarts history=0 step_index=0\n");
	printf("TIMELINE_EXAMPLE_OK\n");

	yma_cursor_free(cursor);
	yma_clip_release(track);
	yma_clip_release(block);
	yma_clip_release(tail_clip);
	yma_clip_release(mid);
	yma_clip_release(looped);
	yma_clip_release(leaf);
	return 0;
}
