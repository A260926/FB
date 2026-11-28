/*
	wav_cues.c

	This is example code only sensible to be considered in the public domain.

	Write a short WAV file with nonzero PCM audio and a couple of named
	chapters (cue points) using libout123's WAV writer.

	Usage: wav_cues <output.wav>
*/

#include <out123.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RATE     48000
#define CHANNELS 2

/* Fill the buffer with nonzero samples for the given encoding. */
static void fill_audio(unsigned char *buf, size_t bytes, int encoding)
{
	size_t i;
	unsigned seed = 22222;
	for(i = 0; i < bytes; ++i)
	{
		seed = seed*1103515245u + 12345u;
		buf[i] = (unsigned char)(1 + (seed >> 16) % 250);
	}
	if(encoding == MPG123_ENC_FLOAT_32)
	{
		/* Keep float magnitudes small but nonzero. */
		for(i = 0; i + 4 <= bytes; i += 4)
		{
			buf[i+3] = 0x3e; /* exponent for ~0.25 */
		}
	}
}

int main(int argc, char **argv)
{
	out123_handle *ao = NULL;
	unsigned char buffer[16384];
	const char *outfile;
	int encoding = MPG123_ENC_SIGNED_16;
	size_t framesize;
	int ret = 1;

	if(argc != 2)
	{
		fprintf(stderr, "Usage: %s <output.wav>\n", argv[0]);
		return 1;
	}
	outfile = argv[1];

	ao = out123_new();
	if(!ao)
	{
		fprintf(stderr, "Cannot allocate output handle.\n");
		goto cleanup;
	}
	if(out123_open(ao, "wav", outfile))
	{
		fprintf(stderr, "Cannot open output file %s.\n", outfile);
		goto cleanup;
	}
	if(out123_start(ao, RATE, CHANNELS, encoding))
	{
		fprintf(stderr, "Cannot start WAV output.\n");
		goto cleanup;
	}
	framesize = (size_t)out123_encsize(encoding) * CHANNELS;

	/* First chunk of audio, then a chapter. */
	fill_audio(buffer, sizeof(buffer), encoding);
	if(out123_play(ao, buffer, framesize * 4800) != framesize * 4800)
	{
		fprintf(stderr, "Short write for first chunk.\n");
		goto cleanup;
	}
	if(out123_wav_cue(ao, 1, "Opening") != 0)
	{
		fprintf(stderr, "Cannot register first chapter: %s\n"
		,	out123_strerror(ao));
		goto cleanup;
	}

	/* Second chunk, then another named chapter. */
	fill_audio(buffer, sizeof(buffer), encoding);
	if(out123_play(ao, buffer, framesize * 3600) != framesize * 3600)
	{
		fprintf(stderr, "Short write for second chunk.\n");
		goto cleanup;
	}
	if(out123_wav_cue(ao, 2, "Second part") != 0)
	{
		fprintf(stderr, "Cannot register second chapter: %s\n"
		,	out123_strerror(ao));
		goto cleanup;
	}

	/* Some more audio after the last chapter. */
	fill_audio(buffer, sizeof(buffer), encoding);
	if(out123_play(ao, buffer, framesize * 2400) != framesize * 2400)
	{
		fprintf(stderr, "Short write for final chunk.\n");
		goto cleanup;
	}

	out123_stop(ao);
	if(out123_errcode(ao) != 0)
	{
		fprintf(stderr, "Output error: %s\n", out123_strerror(ao));
		goto cleanup;
	}
	ret = 0;

cleanup:
	out123_del(ao);
	if(ret == 0)
		printf("Wrote %s with 2 chapters.\n", outfile);
	return ret;
}
