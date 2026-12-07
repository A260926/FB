/*
Output delivery cursor / rate-switch example.

Runs one 48 kHz stereo Signal through the NULLDRIVER with POINT resampling
and switches the root output rate between mixes. For each output block it
writes one CSV record:

  rate,frames,outputSeconds,sourceFrame,lastLeft,lastRight

where sourceFrame is the frame in the original source most recently
delivered to the root output (queried through getOutputCursor), and the
last two columns are the actual PCM written into the output buffer.
*/

#include "signal.hpp"
#include <cstdio>
#include <cstdlib>
#include <vector>

using namespace SoLoud;

int main(int argc, char **argv)
{
	if (argc != 2)
	{
		std::fprintf(stderr, "usage: %s <csv-output-path>\n", argv[0]);
		return 2;
	}

	Signal signal(48000, 2);

	Soloud engine;
	if (engine.init(0, Soloud::NULLDRIVER, 48000, 512, 2) != SO_NO_ERROR)
	{
		std::fprintf(stderr, "init failed\n");
		return 1;
	}
	engine.setPostClipScaler(1);
	engine.setMainResampler(Soloud::RESAMPLER_POINT);

	// Default pan and unit volume; no warm-up before the first block.
	handle voice = engine.play(signal);
	if (engine.prepareOutputTracking() != SO_NO_ERROR)
	{
		std::fprintf(stderr, "prepareOutputTracking failed\n");
		return 1;
	}

	struct Block { unsigned int rate; unsigned int frames; };
	const Block blocks[3] = {
		{ 48000, 513 },
		{ 44100, 257 },
		{ 32000, 701 },
	};

	FILE *csv = std::fopen(argv[1], "w");
	if (!csv)
	{
		std::fprintf(stderr, "cannot open %s\n", argv[1]);
		return 1;
	}

	for (unsigned int b = 0; b < 3; b++)
	{
		if (engine.setOutputSamplerate(blocks[b].rate) != SO_NO_ERROR)
		{
			std::fprintf(stderr, "setOutputSamplerate(%u) failed\n", blocks[b].rate);
			std::fclose(csv);
			return 1;
		}
		std::vector<float> buffer((size_t)blocks[b].frames * 2);
		engine.mix(buffer.data(), blocks[b].frames);

		OutputCursor cursor;
		if (engine.getOutputCursor(voice, &cursor) != SO_NO_ERROR)
		{
			std::fprintf(stderr, "getOutputCursor failed\n");
			std::fclose(csv);
			return 1;
		}

		unsigned int last = blocks[b].frames - 1;
		std::fprintf(csv, "%u,%u,%.9f,%llu,%.9g,%.9g\n",
			blocks[b].rate,
			blocks[b].frames,
			engine.getOutputStreamTime(),
			(unsigned long long)cursor.sourceFrame,
			buffer[last * 2 + 0],
			buffer[last * 2 + 1]);
	}

	std::fclose(csv);
	engine.deinit();
	return 0;
}
