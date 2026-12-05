/* Copyright 2022+ Signalsmith Audio Ltd. / Geraint Luff
MIT License - see LICENSE.txt and SUPPORT.txt */
#include "signalsmith-basics/curve-crunch.h"
#include "task_support/fixture.h"

#include <cstddef>
#include <cstdio>
#include <fstream>
#include <vector>

using namespace signalsmith::basics;

// Fills frame-major, interleaved native double PCM for exactly
// `fixture::frames` frames of `fixture::channels` channels, using the same
// public curve API, settings, input waveform and curves as the fixture.
int curveCrunchExample(double *interleaved, std::size_t frames) {
	if (!interleaved) return 1;
	if (frames != fixture::frames) return 2;

	CrunchDouble fx(false);
	fixture::settings(fx);
	if (!fx.configure(48000, fixture::frames, fixture::channels)) return 3;
	if (!setCrunchCurves(fx, fixture::drive(), fixture::fuzz())) return 4;

	std::vector<std::vector<double>> in(fixture::channels,
		std::vector<double>(fixture::frames));
	for (std::size_t i = 0; i < fixture::frames; ++i) {
		for (std::size_t c = 0; c < fixture::channels; ++c) {
			in[c][i] = fixture::input(c, i);
		}
	}
	std::vector<std::vector<double>> out = in;
	const double *inPtrs[fixture::channels];
	double *outPtrs[fixture::channels];
	for (std::size_t c = 0; c < fixture::channels; ++c) {
		inPtrs[c] = in[c].data();
		outPtrs[c] = out[c].data();
	}
	processCrunchCurves(fx, inPtrs, outPtrs, fixture::frames);

	for (std::size_t i = 0; i < fixture::frames; ++i) {
		for (std::size_t c = 0; c < fixture::channels; ++c) {
			interleaved[i*fixture::channels + c] = out[c][i];
		}
	}
	return 0;
}

#ifndef TASK_EXAMPLE_LIBRARY
int main(int argc, char **argv) {
	if (argc != 2) {
		std::fprintf(stderr, "usage: %s <output.pcm>\n", argv[0]);
		return 1;
	}
	std::vector<double> pcm(fixture::frames*fixture::channels);
	if (curveCrunchExample(pcm.data(), fixture::frames) != 0) {
		std::fprintf(stderr, "curveCrunchExample failed\n");
		return 2;
	}
	std::ofstream file(argv[1], std::ios::binary);
	if (!file) {
		std::fprintf(stderr, "cannot open %s\n", argv[1]);
		return 3;
	}
	file.write(reinterpret_cast<const char *>(pcm.data()),
		std::streamsize(pcm.size()*sizeof(double)));
	if (!file) {
		std::fprintf(stderr, "write failed\n");
		return 4;
	}
	return 0;
}
#endif
