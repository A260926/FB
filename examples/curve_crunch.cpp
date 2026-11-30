/* Copyright 2022+ Signalsmith Audio Ltd. / Geraint Luff
MIT License - see LICENSE.txt and SUPPORT.txt */

// Synthetic-audio example for curve-driven Crunch.  `curveCrunchExample()` fills
// frame-major interleaved native double PCM using the public curve API and the
// fixture settings; `main()` (unless TASK_EXAMPLE_LIBRARY) writes exactly
// frames*3 native doubles to the given filename.

#include "signalsmith-basics/curve-crunch.h"
#include "task_support/fixture.h"

#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace {
std::vector<signalsmith::basics::CrunchCurvePoint> convert(
        const std::vector<fixture::P> &in) {
	std::vector<signalsmith::basics::CrunchCurvePoint> out;
	out.reserve(in.size());
	for (const auto &p : in) {
		signalsmith::basics::CrunchCurvePoint q;
		q.frame = p.frame;
		q.value = p.value;
		out.push_back(q);
	}
	return out;
}
} // namespace

int curveCrunchExample(double *interleaved, std::size_t frames) {
	using namespace signalsmith::basics;
	if (!interleaved) return 1;
	if (frames != fixture::frames) return 2;

	CrunchDouble fx(false); // autoGain off, as required for curve comparison
	fixture::settings(fx);
	if (!fx.configure(48000, fixture::frames, fixture::channels)) return 3;

	auto drive = convert(fixture::drive());
	auto fuzz = convert(fixture::fuzz());
	if (!setCrunchCurves(fx, drive, fuzz)) return 4;

	const std::size_t channels = fixture::channels;
	std::vector<std::vector<double>> in(channels, std::vector<double>(frames));
	std::vector<std::vector<double>> out(channels, std::vector<double>(frames));
	for (std::size_t i = 0; i < frames; ++i) {
		for (std::size_t c = 0; c < channels; ++c) in[c][i] = fixture::input(c, i);
	}
	std::vector<const double *> inPtr(channels);
	std::vector<double *> outPtr(channels);
	for (std::size_t c = 0; c < channels; ++c) {
		inPtr[c] = in[c].data();
		outPtr[c] = out[c].data();
	}
	processCrunchCurves(fx, inPtr.data(), outPtr.data(), frames);

	for (std::size_t i = 0; i < frames; ++i) {
		for (std::size_t c = 0; c < channels; ++c) {
			interleaved[i*channels + c] = out[c][i];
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
	std::FILE *file = std::fopen(argv[1], "wb");
	if (!file) {
		std::fprintf(stderr, "could not open %s\n", argv[1]);
		return 3;
	}
	std::size_t written = std::fwrite(pcm.data(), sizeof(double), pcm.size(), file);
	if (std::fclose(file) != 0 || written != pcm.size()) {
		std::fprintf(stderr, "could not write %s\n", argv[1]);
		return 4;
	}
	return 0;
}
#endif
