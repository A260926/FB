/*
   Example: turn decoded LTC labels into audio-sample bounds.

   A continuous 48 kHz / 25 fps LTC stream is generated locally with the
   encoder, fed through the real decoder in small chunks, and the first
   eight complete decoded frames are handed to an LTCClock. Once enough
   observations are accepted, each frame's absolute sample position is
   checked against the tight hull returned for its own label. The eight
   frames are then queried again from scratch; only when every query
   succeeds and contains the decoded sample is the demo line printed.
*/

#include "ltc.h"

#include <stdio.h>
#include <string.h>

#define WANTED 8

int main(void) {
	LTCEncoder *enc = ltc_encoder_create(48000, 25, LTC_TV_625_50, 0);
	LTCDecoder *dec = ltc_decoder_create(1920, 32);
	if (!enc || !dec) {
		fprintf(stderr, "encoder/decoder creation failed\n");
		return 1;
	}

	LTCClockConfig cfg;
	memset(&cfg, 0, sizeof(cfg));
	cfg.fps = 25;
	cfg.drop_frame = 0;
	cfg.direction = 1;
	/* The decoder locates frame starts within a couple of samples; the
	 * band and jitter comfortably cover that measured spread. */
	cfg.min_samples_per_frame = 1910;
	cfg.max_samples_per_frame = 1930;
	cfg.jitter = 32;
	cfg.capacity = 16;
	ltc_frame_reset(&cfg.origin);

	LTCClock *clock = ltc_clock_create(&cfg);
	if (!clock) {
		fprintf(stderr, "clock creation failed\n");
		return 1;
	}

	ltcsnd_sample_t pcm[4096];
	LTCFrameExt frames[WANTED];
	int decoded = 0;
	ltc_off_t pos = (ltc_off_t)1 << 33;

	for (int generated = 0; generated < 12 && decoded < WANTED; ++generated) {
		ltc_encoder_encode_frame(enc);
		int n = ltc_encoder_copy_buffer(enc, pcm);
		for (int p = 0; p < n;) {
			int take = n - p < 317 ? n - p : 317;
			ltc_decoder_write(dec, pcm + p, (size_t)take, pos + p);
			p += take;
		}
		pos += n;
		ltc_encoder_inc_timecode(enc);

		while (decoded < WANTED && ltc_decoder_read(dec, &frames[decoded]) == 1)
			++decoded;
	}

	if (decoded != WANTED) {
		fprintf(stderr, "only decoded %d frames\n", decoded);
		return 1;
	}

	int accepted = 0;
	for (int i = 0; i < decoded; ++i) {
		int rc = ltc_clock_add(clock, &frames[i]);
		if (rc != LTC_CLOCK_OK) {
			fprintf(stderr, "add %d failed: %d\n", i, rc);
			return 1;
		}
		++accepted;

		/* With four observations the clock is unlocked no longer: the
		 * sample just added must lie inside its own label's hull. */
		if (accepted >= 4) {
			double lo, hi;
			rc = ltc_clock_bounds(clock, &frames[i].ltc, &lo, &hi);
			if (rc != LTC_CLOCK_OK ||
			    (double)frames[i].off_start < lo ||
			    (double)frames[i].off_start > hi) {
				fprintf(stderr, "back-query %d failed rc=%d\n", i, rc);
				return 1;
			}
		}
	}

	int bounded = 0;
	for (int i = 0; i < decoded; ++i) {
		double lo, hi;
		int rc = ltc_clock_bounds(clock, &frames[i].ltc, &lo, &hi);
		if (rc != LTC_CLOCK_OK)
			continue;
		if ((double)frames[i].off_start >= lo &&
		    (double)frames[i].off_start <= hi)
			++bounded;
	}

	if (decoded == WANTED && bounded == WANTED)
		printf("CLOCK_DEMO decoded=%d bounded=%d\n", decoded, bounded);
	else
		fprintf(stderr, "demo incomplete decoded=%d bounded=%d\n",
		        decoded, bounded);

	ltc_clock_free(clock);
	ltc_decoder_free(dec);
	ltc_encoder_free(enc);
	return bounded == WANTED ? 0 : 1;
}
