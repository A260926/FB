/*
 * examples/bandlimited.c
 *
 * Loads the bundled non-musical fixture, enables the band-limited mode and
 * renders 512 stereo signed 16 bit little endian PCM frames into the file
 * given as the first argument.  Exits non zero on any failure.
 */
#include "hxcmod.h"
#include "task_support/fixture.h"

#include <stdio.h>
#include <stdlib.h>

int main(int argc, char ** argv)
{
	modcontext ctx;
	unsigned char mod[TASK_MOD_BYTES];
	msample pcm[512 * 2];
	FILE * f;
	int i;

	if (argc != 2)
	{
		fputs("usage: bandlimited <output.pcm>\n", stderr);
		return 1;
	}

	task_fixture(mod, 0);

	if (!hxcmod_init(&ctx))
		return 2;
	if (!hxcmod_setcfg(&ctx, 44100, 0, 0))
		return 3;
	if (!hxcmod_load(&ctx, mod, sizeof mod))
		return 4;
	if (hxcmod_set_bandlimited(&ctx, 1) != 1)
		return 5;

	hxcmod_fillbuffer(&ctx, pcm, 512, NULL);

	f = fopen(argv[1], "wb");
	if (!f)
		return 6;

	for (i = 0; i < 512 * 2; i++)
	{
		unsigned char bytes[2];
		unsigned short v = (unsigned short)pcm[i];
		bytes[0] = (unsigned char)(v & 0xff);
		bytes[1] = (unsigned char)((v >> 8) & 0xff);
		if (fwrite(bytes, 1, 2, f) != 2)
		{
			fclose(f);
			return 7;
		}
	}

	if (fclose(f) != 0)
		return 8;

	hxcmod_unload(&ctx);
	return 0;
}
